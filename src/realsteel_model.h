// realsteel - the game's model format (JBOY, as tools/pac/jboy.py and
// tools/mods/jboy_write.py) and the inflater for PNG files. Used by the mod builders.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace realsteel::mods::model {

namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;

struct BuildError : std::runtime_error {
  using std::runtime_error::runtime_error;
};

// Names as UTF-8 whatever the system's own character set is (fs::path::string()
// fails on Windows for characters outside it).
inline std::string Utf8(const fs::path& p) {
  const auto u = p.u8string();
  return std::string(u.begin(), u.end());
}

inline Bytes read_all(const fs::path& path) {
  std::ifstream f(path, std::ios::binary);
  if (!f) throw BuildError("cannot read " + Utf8(path.filename()));
  return Bytes(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

inline uint32_t be32(const uint8_t* p) { return (uint32_t(p[0]) << 24) | (p[1] << 16) | (p[2] << 8) | p[3]; }
inline void put_be32(uint8_t* p, uint32_t v) { p[0] = uint8_t(v >> 24); p[1] = uint8_t(v >> 16); p[2] = uint8_t(v >> 8); p[3] = uint8_t(v); }
inline void app_be32(Bytes& b, uint32_t v) { b.insert(b.end(), {uint8_t(v >> 24), uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v)}); }
inline void app_be16(Bytes& b, uint32_t v) { b.insert(b.end(), {uint8_t(v >> 8), uint8_t(v)}); }
inline void app_bef(Bytes& b, double v) {
  const float f = float(v);
  uint32_t u;
  std::memcpy(&u, &f, 4);
  app_be32(b, u);
}
inline float get_bef(const uint8_t* p) {
  const uint32_t u = be32(p);
  float f;
  std::memcpy(&f, &u, 4);
  return f;
}
inline void put_bef(uint8_t* p, double v) {
  const float f = float(v);
  uint32_t u;
  std::memcpy(&u, &f, 4);
  put_be32(p, u);
}
inline float get_lef(const uint8_t* p) {
  float f;
  std::memcpy(&f, p, 4);   // little-endian hosts only (all our targets)
  return f;
}
inline void put_lef(uint8_t* p, double v) {
  const float f = float(v);
  std::memcpy(p, &f, 4);
}

// --- inflate (zlib streams in PNGs) -------------------------------------------

class Inflate {
 public:
  Inflate(const uint8_t* data, size_t size) : in_(data), size_(size) {}

  Bytes Run() {
    if (size_ < 2) throw BuildError("damaged PNG data");
    pos_ = 2;   // zlib header (CMF, FLG); the adler-32 at the end is not checked
    int last = 0;
    while (!last) {
      last = Bits(1);
      const int type = Bits(2);
      if (type == 0) Stored();
      else if (type == 1) Fixed();
      else if (type == 2) Dynamic();
      else throw BuildError("damaged PNG data");
    }
    return std::move(out_);
  }

 private:
  struct Huffman {
    std::array<int16_t, 16> count{};
    std::vector<int16_t> symbol;
  };

  int Bits(int need) {
    uint64_t val = bitbuf_;
    while (bitcnt_ < need) {
      if (pos_ >= size_) throw BuildError("damaged PNG data");
      val |= uint64_t(in_[pos_++]) << bitcnt_;
      bitcnt_ += 8;
    }
    bitbuf_ = val >> need;
    bitcnt_ -= need;
    return int(val & ((1ull << need) - 1));
  }

  void Stored() {
    bitbuf_ = 0;
    bitcnt_ = 0;
    if (pos_ + 4 > size_) throw BuildError("damaged PNG data");
    const unsigned len = in_[pos_] | (in_[pos_ + 1] << 8);
    pos_ += 4;
    if (pos_ + len > size_) throw BuildError("damaged PNG data");
    out_.insert(out_.end(), in_ + pos_, in_ + pos_ + len);
    pos_ += len;
  }

  static void Build(Huffman& h, const int16_t* lengths, int n) {
    h.count.fill(0);
    for (int s = 0; s < n; ++s) h.count[lengths[s]]++;
    std::array<int16_t, 16> offs{};
    for (int len = 1; len < 15; ++len) offs[len + 1] = int16_t(offs[len] + h.count[len]);
    h.symbol.assign(n, 0);
    for (int s = 0; s < n; ++s)
      if (lengths[s] != 0) h.symbol[offs[lengths[s]]++] = int16_t(s);
  }

  int Decode(const Huffman& h) {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len <= 15; ++len) {
      code |= Bits(1);
      const int count = h.count[len];
      if (code - count < first) return h.symbol[index + (code - first)];
      index += count;
      first += count;
      first <<= 1;
      code <<= 1;
    }
    throw BuildError("damaged PNG data");
  }

  void Codes(const Huffman& lencode, const Huffman& distcode) {
    static const int16_t kLenBase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
                                         35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const int16_t kLenExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
                                          3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static const int16_t kDistBase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129,
                                          193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097,
                                          6145, 8193, 12289, 16385, 24577};
    static const int16_t kDistExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
                                           7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
    for (;;) {
      int symbol = Decode(lencode);
      if (symbol < 256) {
        out_.push_back(uint8_t(symbol));
      } else if (symbol == 256) {
        return;
      } else {
        symbol -= 257;
        if (symbol >= 29) throw BuildError("damaged PNG data");
        const int len = kLenBase[symbol] + Bits(kLenExtra[symbol]);
        const int dsym = Decode(distcode);
        if (dsym >= 30) throw BuildError("damaged PNG data");
        const size_t dist = size_t(kDistBase[dsym]) + size_t(Bits(kDistExtra[dsym]));
        if (dist > out_.size()) throw BuildError("damaged PNG data");
        const size_t from = out_.size() - dist;
        for (int i = 0; i < len; ++i) out_.push_back(out_[from + i]);
      }
    }
  }

  void Fixed() {
    if (!fixed_built_) {
      int16_t lengths[288 + 30];
      int s = 0;
      for (; s < 144; ++s) lengths[s] = 8;
      for (; s < 256; ++s) lengths[s] = 9;
      for (; s < 280; ++s) lengths[s] = 7;
      for (; s < 288; ++s) lengths[s] = 8;
      Build(fixed_len_, lengths, 288);
      for (s = 0; s < 30; ++s) lengths[s] = 5;
      Build(fixed_dist_, lengths, 30);
      fixed_built_ = true;
    }
    Codes(fixed_len_, fixed_dist_);
  }

  void Dynamic() {
    static const int kOrder[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    const int nlen = Bits(5) + 257, ndist = Bits(5) + 1, ncode = Bits(4) + 4;
    if (nlen > 286 || ndist > 30) throw BuildError("damaged PNG data");
    int16_t lengths[320] = {};
    for (int i = 0; i < ncode; ++i) lengths[kOrder[i]] = int16_t(Bits(3));
    Huffman lencode, distcode;
    Build(lencode, lengths, 19);
    int index = 0;
    while (index < nlen + ndist) {
      int symbol = Decode(lencode);
      if (symbol < 16) {
        lengths[index++] = int16_t(symbol);
      } else {
        int len = 0, repeat;
        if (symbol == 16) {
          if (index == 0) throw BuildError("damaged PNG data");
          len = lengths[index - 1];
          repeat = 3 + Bits(2);
        } else if (symbol == 17) {
          repeat = 3 + Bits(3);
        } else {
          repeat = 11 + Bits(7);
        }
        if (index + repeat > nlen + ndist) throw BuildError("damaged PNG data");
        while (repeat--) lengths[index++] = int16_t(len);
      }
    }
    Build(lencode, lengths, nlen);
    Build(distcode, lengths + nlen, ndist);
    Codes(lencode, distcode);
  }

  const uint8_t* in_;
  size_t size_, pos_ = 0;
  uint64_t bitbuf_ = 0;
  int bitcnt_ = 0;
  Bytes out_;
  Huffman fixed_len_, fixed_dist_;
  bool fixed_built_ = false;
};

// --- PNG (8-bit, not interlaced), alpha kept -----------------------------------

struct RgbaImage {
  int w = 0, h = 0;
  Bytes px;   // h * w * 4, top row first
};

inline RgbaImage read_png_rgba(const fs::path& path) {
  const Bytes d = read_all(path);
  static const uint8_t kSig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
  if (d.size() < 8 || std::memcmp(d.data(), kSig, 8) != 0) throw BuildError(Utf8(path.filename()) + " is not a PNG file");
  size_t pos = 8;
  int w = 0, h = 0, ctype = -1;
  Bytes idat, palette, clear;
  while (pos + 8 <= d.size()) {
    const uint32_t n = be32(&d[pos]);
    const char* kind = reinterpret_cast<const char*>(&d[pos + 4]);
    if (pos + 12 + size_t(n) > d.size()) throw BuildError(Utf8(path.filename()) + " is damaged");
    const uint8_t* body = &d[pos + 8];
    if (std::memcmp(kind, "IHDR", 4) == 0) {
      if (n < 13) throw BuildError(Utf8(path.filename()) + " is damaged");
      w = int(be32(body));
      h = int(be32(body + 4));
      const int depth = body[8], interlace = body[12];
      ctype = body[9];
      if (depth != 8 || interlace != 0 || !(ctype == 0 || ctype == 2 || ctype == 3 || ctype == 4 || ctype == 6))
        throw BuildError(Utf8(path.filename()) + ": only 8-bit, non-interlaced PNGs are supported");
    } else if (std::memcmp(kind, "PLTE", 4) == 0) {
      palette.assign(body, body + n);
    } else if (std::memcmp(kind, "tRNS", 4) == 0) {
      clear.assign(body, body + n);
    } else if (std::memcmp(kind, "IDAT", 4) == 0) {
      idat.insert(idat.end(), body, body + n);
    }
    pos += 12 + n;
  }
  if (w <= 0 || h <= 0 || w > 8192 || h > 8192) throw BuildError(Utf8(path.filename()) + " has no usable picture");
  const int ch = ctype == 0 ? 1 : ctype == 2 ? 3 : ctype == 3 ? 1 : ctype == 4 ? 2 : 4;
  const Bytes raw = Inflate(idat.data(), idat.size()).Run();
  const size_t stride = size_t(w) * ch;
  if (raw.size() < (stride + 1) * h) throw BuildError(Utf8(path.filename()) + " is damaged");
  Bytes px(stride * h);
  for (int y = 0; y < h; ++y) {
    const uint8_t f = raw[y * (stride + 1)];
    const uint8_t* line = &raw[y * (stride + 1) + 1];
    uint8_t* cur = &px[y * stride];
    const uint8_t* prev = y > 0 ? &px[(y - 1) * stride] : nullptr;
    for (size_t i = 0; i < stride; ++i) {
      const int a = i >= size_t(ch) ? cur[i - ch] : 0;
      const int b = prev ? prev[i] : 0;
      const int c = (prev && i >= size_t(ch)) ? prev[i - ch] : 0;
      int pred = 0;
      switch (f) {
        case 0: pred = 0; break;
        case 1: pred = a; break;
        case 2: pred = b; break;
        case 3: pred = (a + b) >> 1; break;
        case 4: {
          const int p = a + b - c, pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
          pred = (pa <= pb && pa <= pc) ? a : (pb <= pc ? b : c);
          break;
        }
        default: throw BuildError(Utf8(path.filename()) + " is damaged");
      }
      cur[i] = uint8_t(line[i] + pred);
    }
  }
  RgbaImage img;
  img.w = w;
  img.h = h;
  img.px.resize(size_t(w) * h * 4);
  for (size_t i = 0; i < size_t(w) * h; ++i) {
    uint8_t* o = &img.px[i * 4];
    const uint8_t* s = &px[i * ch];
    o[3] = 255;
    if (ctype == 3) {
      const size_t k = size_t(s[0]) * 3;
      if (k + 3 > palette.size()) throw BuildError(Utf8(path.filename()) + " has a bad palette");
      std::memcpy(o, &palette[k], 3);
      if (s[0] < clear.size()) o[3] = clear[s[0]];
    } else if (ch <= 2) {
      o[0] = o[1] = o[2] = s[0];
      if (ch == 2) o[3] = s[1];
    } else {
      std::memcpy(o, s, 3);
      if (ch == 4) o[3] = s[3];
    }
  }
  return img;
}

// --- the model format (JBOY), as jboy.py / jboy_write.py ------------------------

constexpr size_t kHeaderSize = 0x40, kMeshSize = 0xB4;

struct JMesh {
  size_t offset = 0;   // in the file
  std::vector<uint32_t> bones;
  uint32_t weights = 0, param_count = 0, param_table = 0, vertex_block = 0, group = 0;
};

struct JModel {
  const Bytes* data = nullptr;
  uint32_t bone_count = 0, texture_count = 0, bone_table = 0, texture_table = 0, group_table = 0, group_count = 0;
  std::vector<JMesh> meshes;
};

inline JModel parse_model(const Bytes& d) {
  if (d.size() < 8 + kHeaderSize || std::memcmp(d.data(), "JBOY", 4) != 0) throw BuildError("damaged base model");
  JModel m;
  m.data = &d;
  auto h = [&](int k) { return be32(&d[4 + k * 4]); };
  const uint32_t mesh_count = h(5) & 0x7FFFFFFF, mesh_table = h(6);
  m.bone_count = h(7);
  m.texture_count = h(8);
  m.bone_table = h(9);
  m.texture_table = h(10);
  m.group_table = h(11);
  m.group_count = h(12);
  for (uint32_t i = 0; i < mesh_count; ++i) {
    JMesh mesh;
    mesh.offset = 8 + mesh_table + size_t(i) * kMeshSize;
    if (mesh.offset + kMeshSize > d.size()) throw BuildError("damaged base model");
    const uint8_t* o = &d[mesh.offset];
    for (int b = 0; b < 20; ++b) {
      const uint32_t bone = be32(o + 0x0C + b * 4);
      if (bone != 0xFFFFFFFF) mesh.bones.push_back(bone);
    }
    mesh.weights = be32(o + 0x5C);
    mesh.vertex_block = be32(o + 0x68);
    mesh.group = be32(o + 0x74);
    mesh.param_count = be32(o + 0x90);
    mesh.param_table = be32(o + 0x94);
    m.meshes.push_back(std::move(mesh));
  }
  return m;
}

struct MeshSpec {
  const JMesh* tmpl = nullptr;
  std::vector<uint32_t> bones;
  uint32_t weights = 1;
  int group = -1;                  // -1: the template's
  std::vector<std::array<double, 6>> vertices;
  std::vector<uint32_t> colours;   // 0xAARRGGBB per vertex; empty = white
  std::vector<std::vector<std::pair<uint32_t, double>>> vertex_weights;
  std::vector<std::array<double, 2>> uvs;
  std::vector<uint16_t> strip;
};

inline Bytes encode_pof0(std::vector<uint32_t> positions) {
  std::sort(positions.begin(), positions.end());
  Bytes body;
  uint32_t last = 0;
  for (uint32_t pos : positions) {
    const uint32_t delta = (pos - last) / 4;
    if (delta < 0x40) {
      body.push_back(uint8_t(0x40 | delta));
    } else if (delta < 0x4000) {
      body.push_back(uint8_t(0x80 | (delta >> 8)));
      body.push_back(uint8_t(delta & 0xFF));
    } else {
      body.push_back(uint8_t(0xC0 | (delta >> 24)));
      body.push_back(uint8_t((delta >> 16) & 0xFF));
      body.push_back(uint8_t((delta >> 8) & 0xFF));
      body.push_back(uint8_t(delta & 0xFF));
    }
    last = pos;
  }
  while (body.size() % 4) body.push_back(0);
  Bytes out = {'P', 'O', 'F', '0'};
  app_be32(out, uint32_t(body.size()));
  out.insert(out.end(), body.begin(), body.end());
  return out;
}

inline std::array<double, 4> sphere_of(const std::vector<std::array<double, 6>>& vertices) {
  if (vertices.empty()) return {0.0, 0.0, 0.0, 0.05};
  double lo[3], hi[3], centre[3];
  for (int k = 0; k < 3; ++k) {
    lo[k] = hi[k] = vertices[0][k];
    for (const auto& v : vertices) {
      lo[k] = std::min(lo[k], v[k]);
      hi[k] = std::max(hi[k], v[k]);
    }
    centre[k] = (lo[k] + hi[k]) / 2;
  }
  double radius = 0.0;
  bool first = true;
  for (const auto& v : vertices) {
    double s = 0.0;
    for (int k = 0; k < 3; ++k) s = s + std::pow(v[k] - centre[k], 2.0);
    const double r = std::pow(s, 0.5);
    if (first || r > radius) radius = r;
    first = false;
  }
  return {centre[0], centre[1], centre[2], radius};
}

inline Bytes write_model(const JModel& t, const std::vector<MeshSpec>& specs, const Bytes& bone_table) {
  const Bytes& td = *t.data;
  Bytes out(kHeaderSize + kMeshSize * specs.size(), 0);
  std::vector<uint32_t> pointers = {0x14, 0x20, 0x24, 0x28};
  std::memcpy(out.data(), &td[8], kHeaderSize);
  put_be32(&out[0x10], 0x80000000u | uint32_t(specs.size()));
  put_be32(&out[0x14], uint32_t(kHeaderSize));
  for (size_t i = 0; i < specs.size(); ++i) {
    const MeshSpec& spec = specs[i];
    const JMesh& tm = *spec.tmpl;
    const size_t mo = kHeaderSize + i * kMeshSize;
    std::memcpy(&out[mo], &td[tm.offset], kMeshSize);
    const size_t n = spec.vertices.size();
    put_be32(&out[mo], uint32_t(n));
    put_be32(&out[mo + 4], 1);
    put_be32(&out[mo + 8], uint32_t(spec.bones.size()));
    for (int b = 0; b < 20; ++b) put_be32(&out[mo + 0x0C + b * 4], b < int(spec.bones.size()) ? spec.bones[b] : 0xFFFFFFFFu);
    put_be32(&out[mo + 0x5C], spec.weights);
    put_be32(&out[mo + 0x74], spec.group < 0 ? tm.group : uint32_t(spec.group));
    // shader parameters: the template's block, pointers moved
    const uint32_t param_table = uint32_t(out.size());
    if (8 + size_t(tm.vertex_block) > td.size() || tm.vertex_block < tm.param_table) throw BuildError("damaged base model");
    out.insert(out.end(), td.begin() + 8 + tm.param_table, td.begin() + 8 + tm.vertex_block);
    const int64_t delta = int64_t(param_table) - int64_t(tm.param_table);
    for (uint32_t k = 0; k < tm.param_count; ++k) {
      const uint32_t p = uint32_t(int64_t(be32(&td[8 + tm.param_table + k * 4])) + delta);
      put_be32(&out[param_table + k * 4], p);
      pointers.push_back(param_table + k * 4);
    }
    put_be32(&out[mo + 0x94], param_table);
    const uint32_t vertex_block = uint32_t(out.size());
    app_be32(out, vertex_block + 4);
    pointers.push_back(vertex_block);
    for (size_t v = 0; v < n; ++v) {
      for (int k = 0; k < 6; ++k) app_bef(out, spec.vertices[v][k]);
      app_be32(out, v < spec.colours.size() ? spec.colours[v] : 0xFFFFFFFFu);
    }
    put_be32(&out[mo + 0x68], vertex_block);
    const uint32_t weight_block = uint32_t(out.size());
    for (const auto& entry : spec.vertex_weights)
      for (const auto& [slot, weight] : entry) {
        app_be32(out, slot);
        app_bef(out, weight);
      }
    put_be32(&out[mo + 0x6C], weight_block);
    const uint32_t uv_block = uint32_t(out.size());
    for (const auto& uv : spec.uvs) {
      app_bef(out, uv[0]);
      app_bef(out, uv[1]);
    }
    put_be32(&out[mo + 0x70], uv_block);
    const uint32_t strip_table = uint32_t(out.size());
    app_be32(out, 6);
    app_be32(out, uint32_t(spec.strip.size()));
    app_be32(out, strip_table + 12);
    pointers.push_back(strip_table + 8);
    for (uint16_t s : spec.strip) app_be16(out, s);
    while (out.size() % 4) out.push_back(0);
    put_be32(&out[mo + 0x98], strip_table);
    put_be32(&out[mo + 0x9C], uint32_t(n));
    const auto sphere = sphere_of(spec.vertices);
    for (int k = 0; k < 4; ++k) put_bef(&out[mo + 0xA4 + k * 4], sphere[k]);
    for (uint32_t off : {0x68u, 0x6Cu, 0x70u, 0x94u, 0x98u}) pointers.push_back(uint32_t(mo) + off);
  }
  while (out.size() % 16) out.push_back(0);
  const uint32_t bone_off = uint32_t(out.size());
  out.insert(out.end(), bone_table.begin(), bone_table.end());
  put_be32(&out[0x20], bone_off);
  const uint32_t texture_table = uint32_t(out.size());
  out.insert(out.end(), td.begin() + 8 + t.texture_table, td.begin() + 8 + t.texture_table + 16 * size_t(t.texture_count));
  put_be32(&out[0x24], texture_table);
  const uint32_t group_table = uint32_t(out.size());
  Bytes groups(td.begin() + 8 + t.group_table, td.begin() + 8 + t.group_table + 32 * size_t(t.group_count));
  if (t.group_count == 1) {
    put_be32(&groups[20], 0);
    put_be32(&groups[24], uint32_t(specs.size()));
  }
  out.insert(out.end(), groups.begin(), groups.end());
  put_be32(&out[0x28], group_table);
  const uint32_t fixups = uint32_t(out.size());
  const Bytes pof = encode_pof0(pointers);
  out.insert(out.end(), pof.begin(), pof.end());
  put_be32(&out[0x04], fixups);
  Bytes data(td.begin(), td.begin() + 8);
  data.insert(data.end(), out.begin(), out.end());
  put_be32(&data[4], fixups);
  put_be32(&data[0x0C], fixups);
  return data;
}

}  // namespace realsteel::mods::model
