// realsteel - mod arenas made from their source files. See the header.
#include "realsteel_achievements.h"
#include "realsteel_mods_leagues.h"
#include "realsteel_mods_arena.h"
#include "realsteel_mods_ids.h"
#include "realsteel_mods_list.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <numeric>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

#include <rex/logging.h>

#include "realsteel_archive.h"
#include "realsteel_arenas.h"
#include "realsteel_model.h"
#include "realsteel_mods_pack.h"

namespace realsteel::mods {
namespace {

namespace fs = std::filesystem;
using archive::app;
using archive::app_le32;
using archive::Archive;
using archive::Bytes;
using archive::Failure;
using archive::hex4;
using archive::le32;
using archive::Node;
using model::RgbaImage;

constexpr int kFloorModel = 953;                       // the mat
constexpr double kMatHeight = 12.0;                    // the robots stand this far above the ring's foot
constexpr int kSeatModel = 973;                       // with 974: pieces for the ring's corners, in no stock arena
constexpr double kSeatHeight = 5.2;                   // up to the sitting surface
constexpr int kFirstModel = 300, kLastModel = 899;     // numbers no stock arena gives a meaning to
constexpr size_t kMaxFaces = 3500;                     // a mesh is one strip of at most ~24000 indices
constexpr size_t kMaxPeople = 2000;
// What an arena may take in memory: stock ones take 10.9 and 11.9 MB, 18 MB crashed.
constexpr double kMaxMegabytes = 13.0;
constexpr const char* kBuilder = "arena builder 2";    // change when the files made here change
constexpr const char* kLogoFile = "arenas.pac";

// --- small helpers -----------------------------------------------------------

std::string Lower(std::string s) {
  for (char& c : s) c = char(std::tolower(uint8_t(c)));
  return s;
}

std::string Trim(const std::string& s) {
  const size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
  return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

using model::Utf8;

fs::path FromUtf8(const std::string& s) {
  try {
    return fs::path(std::u8string(s.begin(), s.end()));
  } catch (const std::exception&) {
    return {};   // not UTF-8: no such file
  }
}

// A file name without any folder or drive: pictures come from the arena's folder only.
std::string PlainName(std::string s) {
  const size_t slash = s.find_last_of("/\\:");
  if (slash != std::string::npos) s = s.substr(slash + 1);
  return s == "." || s == ".." ? std::string() : s;
}

using Keys = std::map<std::string, std::string>;

std::string Get(const Keys& keys, const char* key, const char* fallback = "") {
  const auto it = keys.find(key);
  return it == keys.end() ? fallback : it->second;
}

double Number(const Keys& keys, const char* key, double fallback) {
  const auto it = keys.find(key);
  if (it == keys.end()) return fallback;
  char* end = nullptr;
  const double v = std::strtod(it->second.c_str(), &end);
  if (end == it->second.c_str() || !std::isfinite(v)) throw Failure(std::string("arena.txt: ") + key + " needs a number");
  return v;
}

std::array<double, 3> Three(const Keys& keys, const char* key) {
  std::array<double, 3> v{0.0, 0.0, 0.0};
  const auto it = keys.find(key);
  if (it == keys.end()) return v;
  std::istringstream in(it->second);
  std::string word;
  for (double& x : v) {
    char* end = nullptr;
    if (!(in >> word) || (x = std::strtod(word.c_str(), &end), end == word.c_str()) || !std::isfinite(x))
      throw Failure(std::string("arena.txt: ") + key + " needs three numbers");
  }
  return v;
}

bool Yes(const Keys& keys, const char* key) {
  const std::string v = Lower(Get(keys, key));
  return v == "yes" || v == "1" || v == "true";
}

struct Settings {
  Keys top;
  std::map<std::string, Keys> materials, objects;

  const Keys& material(const std::string& name) const { return find(materials, name); }
  const Keys& object(const std::string& name) const { return find(objects, Lower(name)); }

 private:
  static const Keys& find(const std::map<std::string, Keys>& all, const std::string& name) {
    static const Keys kNone;
    const auto it = all.find(name);
    return it == all.end() ? kNone : it->second;
  }
};

Settings ReadSettings(const fs::path& path) {
  Settings out;
  std::ifstream in(path, std::ios::binary);
  Keys* cur = &out.top;
  std::string line;
  bool first = true;
  while (std::getline(in, line)) {
    if (first && line.rfind("\xEF\xBB\xBF", 0) == 0) line.erase(0, 3);
    first = false;
    line = Trim(line.substr(0, line.find('#')));
    if (line.size() > 2 && line.front() == '[' && line.back() == ']') {
      const std::string head = Trim(line.substr(1, line.size() - 2));
      const size_t space = head.find_first_of(" \t");
      const std::string kind = Lower(head.substr(0, space));
      const std::string name = space == std::string::npos ? "" : Lower(Trim(head.substr(space)));
      if (kind == "material" && !name.empty()) cur = &out.materials[name];
      else if (kind == "object" && !name.empty()) cur = &out.objects[name];
      continue;
    }
    const size_t eq = line.find('=');
    if (eq != std::string::npos) (*cur)[Lower(Trim(line.substr(0, eq)))] = Trim(line.substr(eq + 1));
  }
  return out;
}

std::string ArenaName(const Settings& settings, const fs::path& folder) {
  std::string out;
  for (char c : Get(settings.top, "name"))
    if (c >= 32 && c < 127 && out.size() < 32) out.push_back(char(std::toupper(uint8_t(c))));
  if (Trim(out).empty()) {   // no name: the folder's, as far as a sign can show it
    out.clear();
    for (char c : Utf8(folder.filename()))
      if (c >= 32 && c < 127 && out.size() < 32) out.push_back(char(std::toupper(uint8_t(c))));
  }
  return Trim(out).empty() ? "ARENA" : Trim(out);
}

// --- pictures: RGBA -> DXT1 / DXT5 ---------------------------------------------

struct Pixels {
  int w = 0, h = 0;
  std::vector<float> v;   // h * w * 4
  float* at(int x, int y) { return &v[(size_t(y) * w + x) * 4]; }
  const float* at(int x, int y) const { return &v[(size_t(y) * w + x) * 4]; }
};

Pixels Halved(const Pixels& p, bool across, bool down) {
  Pixels o;
  o.w = across ? p.w / 2 : p.w;
  o.h = down ? p.h / 2 : p.h;
  o.v.resize(size_t(o.w) * o.h * 4);
  const int sx = across ? 2 : 1, sy = down ? 2 : 1;
  for (int y = 0; y < o.h; ++y)
    for (int x = 0; x < o.w; ++x)
      for (int c = 0; c < 4; ++c) {
        float sum = 0;
        for (int j = 0; j < sy; ++j)
          for (int i = 0; i < sx; ++i) sum += p.at(x * sx + i, y * sy + j)[c];
        o.at(x, y)[c] = sum / float(sx * sy);
      }
  return o;
}

uint32_t Pack565(const float* c) {
  auto q = [](float v, int top) { return uint32_t(std::clamp(std::nearbyint(v * float(top) / 255.0f), 0.0f, float(top))); };
  return (q(c[0], 31) << 11) | (q(c[1], 63) << 5) | q(c[2], 31);
}

void EncodeBlock(const float (&px)[16][4], bool alpha, Bytes& out) {
  if (alpha) {
    float hi = 0, lo = 255;
    for (const auto& p : px) hi = std::max(hi, p[3]), lo = std::min(lo, p[3]);
    const int a0 = int(std::nearbyint(hi)), a1 = int(std::nearbyint(lo));
    float pal[8] = {float(a0), float(a1)};
    for (int k = 1; k < 7; ++k) pal[k + 1] = float((7 - k) * a0 + k * a1) / 7.0f;
    uint64_t bits = 0;
    if (a0 != a1)
      for (int i = 0; i < 16; ++i) {
        int best = 0;
        for (int k = 1; k < 8; ++k)
          if (std::fabs(px[i][3] - pal[k]) < std::fabs(px[i][3] - pal[best])) best = k;
        bits |= uint64_t(best) << (3 * i);
      }
    out.push_back(uint8_t(a0));
    out.push_back(uint8_t(a1));
    for (int k = 0; k < 6; ++k) out.push_back(uint8_t(bits >> (8 * k)));
  }
  // the colours' main direction, and their extent along it
  float mean[3] = {}, cov[3][3] = {}, axis[3] = {.3f, .59f, .11f};
  for (const auto& p : px)
    for (int c = 0; c < 3; ++c) mean[c] += p[c] / 16.0f;
  for (const auto& p : px)
    for (int a = 0; a < 3; ++a)
      for (int b = 0; b < 3; ++b) cov[a][b] += (p[a] - mean[a]) * (p[b] - mean[b]);
  for (int round = 0; round < 6; ++round) {
    float next[3], len = 0;
    for (int a = 0; a < 3; ++a) next[a] = cov[a][0] * axis[0] + cov[a][1] * axis[1] + cov[a][2] * axis[2] + 1e-9f;
    for (float n : next) len += n * n;
    len = std::sqrt(len);
    for (int a = 0; a < 3; ++a) axis[a] = next[a] / len;
  }
  float t0 = 1e9f, t1 = -1e9f;
  for (const auto& p : px) {
    const float t = (p[0] - mean[0]) * axis[0] + (p[1] - mean[1]) * axis[1] + (p[2] - mean[2]) * axis[2];
    t0 = std::min(t0, t);
    t1 = std::max(t1, t);
  }
  float lo[3], hi[3];
  for (int c = 0; c < 3; ++c) lo[c] = mean[c] + axis[c] * t0, hi[c] = mean[c] + axis[c] * t1;
  uint32_t c0 = Pack565(hi), c1 = Pack565(lo), bits = 0;
  if (c0 < c1) std::swap(c0, c1);
  if (c0 != c1) {
    float pal[4][3];
    auto unpack = [](uint32_t c, float* o) {
      o[0] = float(c >> 11) * 255 / 31, o[1] = float(c >> 5 & 63) * 255 / 63, o[2] = float(c & 31) * 255 / 31;
    };
    unpack(c0, pal[0]);
    unpack(c1, pal[1]);
    for (int c = 0; c < 3; ++c) pal[2][c] = (2 * pal[0][c] + pal[1][c]) / 3, pal[3][c] = (pal[0][c] + 2 * pal[1][c]) / 3;
    for (int i = 0; i < 16; ++i) {
      uint32_t best = 0;
      float least = 1e12f;
      for (uint32_t k = 0; k < 4; ++k) {
        float d = 0;
        for (int c = 0; c < 3; ++c) d += (px[i][c] - pal[k][c]) * (px[i][c] - pal[k][c]);
        if (d < least) least = d, best = k;
      }
      bits |= best << (2 * i);
    }
  }
  archive::app_le16(out, c0);
  archive::app_le16(out, c1);
  app_le32(out, bits);
}

void Encode(const Pixels& p, bool alpha, bool cut, Bytes& out) {
  for (int by = 0; by < std::max(1, p.h / 4); ++by)
    for (int bx = 0; bx < std::max(1, p.w / 4); ++bx) {
      float px[16][4];
      for (int i = 0; i < 16; ++i) {
        // pictures smaller than a block are repeated to fill it
        const int x = p.w >= 4 ? bx * 4 + i % 4 : (i % 4) * p.w / 4, y = p.h >= 4 ? by * 4 + i / 4 : (i / 4) * p.h / 4;
        std::memcpy(px[i], p.at(x, y), sizeof(px[i]));
        // hard edges at every size: half-clear pixels would hide what stands behind them
        if (cut) px[i][3] = std::clamp((px[i][3] - 96.0f) * 6.0f, 0.0f, 255.0f);
      }
      EncodeBlock(px, alpha, out);
    }
}

// A DDS picture with mips; sides become powers of two up to |max_side|.
Bytes MakeDds(const RgbaImage& img, int max_side, bool cut, bool mips = true) {
  auto side = [&](int v) { return std::clamp(1 << int(std::nearbyint(std::log2(double(std::max(v, 1))))), 4, max_side); };
  const int W = side(img.w), H = side(img.h);
  Pixels p;
  p.w = img.w;
  p.h = img.h;
  p.v.assign(img.px.begin(), img.px.end());
  while (p.w >= 2 * W) p = Halved(p, true, false);
  while (p.h >= 2 * H) p = Halved(p, false, true);
  if (p.w != W || p.h != H) {
    Pixels q;
    q.w = W;
    q.h = H;
    q.v.resize(size_t(W) * H * 4);
    for (int y = 0; y < H; ++y)
      for (int x = 0; x < W; ++x) std::memcpy(q.at(x, y), p.at(int(int64_t(x) * p.w / W), int(int64_t(y) * p.h / H)), 16);
    p = std::move(q);
  }
  bool alpha = false;
  for (size_t i = 3; i < p.v.size(); i += 4) alpha = alpha || p.v[i] < 250.0f;
  Bytes body;
  uint32_t top = 0, count = 0;
  while (true) {
    Encode(p, alpha, cut, body);
    if (++count == 1) top = uint32_t(body.size());
    if (!mips || (p.w == 1 && p.h == 1)) break;
    p = Halved(p, p.w > 1, p.h > 1);
  }
  Bytes out;
  app(out, std::string("DDS "));
  for (uint32_t v : {124u, mips ? 0xA1007u : 0x81007u, uint32_t(H), uint32_t(W), top, 0u, mips ? count : 0u}) app_le32(out, v);
  out.resize(out.size() + 44, 0);
  app_le32(out, 32);
  app_le32(out, 4);
  app(out, std::string(alpha ? "DXT5" : "DXT1"));
  for (int i = 0; i < 5; ++i) app_le32(out, 0);
  app_le32(out, mips ? 0x401008 : 0x1000);
  for (int i = 0; i < 4; ++i) app_le32(out, 0);
  app(out, body);
  return out;
}

RgbaImage Flat(int w, int h, int r, int g, int b) {
  RgbaImage img;
  img.w = w;
  img.h = h;
  img.px.resize(size_t(w) * h * 4);
  for (size_t i = 0; i < img.px.size(); i += 4) img.px[i] = uint8_t(r), img.px[i + 1] = uint8_t(g), img.px[i + 2] = uint8_t(b), img.px[i + 3] = 255;
  return img;
}

// A DXT1 / DXT5 picture made brighter by scaling its blocks' two colours, never
// past full, so colours keep their hue.
void Brighten(uint8_t* dds, size_t size, double gain) {
  const bool wide = std::memcmp(dds + 84, "DXT1", 4) != 0;
  const size_t block = wide ? 16 : 8;
  for (size_t at = 128; at + block <= size; at += block) {
    uint8_t* c = dds + at + (wide ? 8 : 0);
    const uint32_t before[2] = {archive::le16(c), archive::le16(c + 2)};
    uint32_t after[2];
    for (int k = 0; k < 2; ++k) {
      const double r = (before[k] >> 11) / 31.0, g = (before[k] >> 5 & 63) / 63.0, b = (before[k] & 31) / 31.0;
      const double f = std::min(gain, 1.0 / std::max({r, g, b, 1e-3}));
      after[k] = (uint32_t(std::nearbyint(r * f * 31)) << 11) | (uint32_t(std::nearbyint(g * f * 63)) << 5) | uint32_t(std::nearbyint(b * f * 31));
    }
    // the block keeps its kind; one that became flat gets one colour
    if (before[0] > before[1] && after[0] <= after[1]) {
      if (after[0] < after[1]) std::swap(after[0], after[1]);
      std::memset(c + 4, 0, 4);
    }
    archive::put_le16(c, after[0]);
    archive::put_le16(c + 2, after[1]);
  }
}

// A picture file: 16 byte header, a 32 byte record each (name, "dds", size, offset).
struct Picture {
  std::string name;
  Bytes data;
};

std::vector<Picture> ReadPictures(const Bytes& d) {
  std::vector<Picture> out;
  const uint32_t n = d.size() >= 16 ? le32(d.data()) : 0;
  if (n > 4096 || 16 + size_t(n) * 32 > d.size()) throw Failure("the game's arena has unexpected textures");
  for (uint32_t i = 0; i < n; ++i) {
    const uint8_t* r = &d[16 + size_t(i) * 32];
    const uint32_t size = le32(r + 20), at = le32(r + 24);
    if (size_t(at) + size > d.size()) throw Failure("the game's arena has unexpected textures");
    const char* name = reinterpret_cast<const char*>(r);
    out.push_back({std::string(name, strnlen(name, 16)), Bytes(d.begin() + at, d.begin() + at + size)});
  }
  return out;
}

Bytes WritePictures(const std::vector<Picture>& pictures) {
  Bytes out, blob;
  for (uint32_t v : {uint32_t(pictures.size()), 0x100u, 0u, 0x10u}) app_le32(out, v);
  const size_t at = 16 + 32 * pictures.size();
  for (const Picture& p : pictures) {
    Bytes name(p.name.begin(), p.name.end());
    name.resize(16, 0);
    app(out, name);
    app(out, std::string("dds"));
    out.push_back(0);
    app_le32(out, uint32_t(p.data.size()));
    app_le32(out, uint32_t(at + blob.size()));
    app_le32(out, 0);
    app(blob, p.data);
    archive::pad_to(blob, 16);
  }
  app(out, blob);
  return out;
}

// --- the arena's model (OBJ) ----------------------------------------------------

using Vec3 = std::array<double, 3>;

struct Corner {
  Vec3 pos{}, normal{};
  std::array<double, 2> uv{};
  Vec3 colour{1.0, 1.0, 1.0};
};
using Face = std::array<Corner, 3>;

struct Object {
  std::string name;
  std::vector<std::pair<std::string, std::vector<Face>>> by_material;   // in the file's order
  std::vector<Vec3> points;                                             // every vertex listed under it

  std::vector<Face>& faces(const std::string& material) {
    for (auto& [name_, f] : by_material)
      if (name_ == material) return f;
    by_material.emplace_back(material, std::vector<Face>());
    return by_material.back().second;
  }
};

std::vector<Object> ReadObj(const fs::path& path, bool flip, const Settings& settings) {
  Bytes text = archive::read_file(path);
  text.push_back('\n');
  text.push_back(0);
  std::vector<Vec3> V, C, N;
  std::vector<std::array<double, 2>> T;
  std::vector<Object> out;
  std::string material = "default";
  bool people = false;
  std::vector<Corner> corners;
  std::vector<bool> has_normal;
  const char* p = reinterpret_cast<const char*>(text.data());
  int line_number = 0;
  auto fail = [&](const char* what) { throw Failure("arena.obj line " + std::to_string(line_number) + ": " + what); };
  while (*p != 0) {
    const char* end = std::strchr(p, '\n');
    if (end == nullptr) break;   // a zero byte inside the file
    ++line_number;
    std::string_view line(p, size_t(end - p));
    const char* next = end + 1;
    while (!line.empty() && std::isspace(uint8_t(line.front()))) line.remove_prefix(1);
    size_t word = 0;
    while (word < line.size() && !std::isspace(uint8_t(line[word]))) ++word;
    const std::string_view kind = line.substr(0, word);
    const std::string rest = Trim(std::string(line.substr(word)));
    auto numbers = [&](double* v, int want) {
      const char* s = rest.c_str();
      int n = 0;
      while (n < want) {
        char* stop = nullptr;
        v[n] = std::strtod(s, &stop);
        if (stop == s) break;
        if (!std::isfinite(v[n])) fail("not a usable number");
        s = stop;
        ++n;
      }
      return n;
    };
    double v[6];
    if (kind == "v") {
      const int n = numbers(v, 6);
      if (n < 3) fail("a vertex needs three numbers");
      V.push_back(flip ? Vec3{v[0], -v[1], -v[2]} : Vec3{v[0], v[1], v[2]});
      C.push_back(n >= 6 ? Vec3{v[3], v[4], v[5]} : Vec3{1.0, 1.0, 1.0});
      if (people) out.back().points.push_back(V.back());
    } else if (kind == "vt") {
      if (numbers(v, 2) < 2) fail("a texture point needs two numbers");
      T.push_back({v[0], 1.0 - v[1]});
    } else if (kind == "vn") {
      if (numbers(v, 3) < 3) fail("a normal needs three numbers");
      N.push_back(flip ? Vec3{v[0], -v[1], -v[2]} : Vec3{v[0], v[1], v[2]});
    } else if (kind == "o" || kind == "g") {
      out.push_back({rest.empty() ? "object" : rest, {}, {}});
      people = Yes(settings.object(out.back().name), "people");
    } else if (kind == "usemtl") {
      material = Lower(rest);
    } else if (kind == "f") {
      if (out.empty()) out.push_back({"object", {}, {}});
      corners.clear();
      has_normal.clear();
      const char* s = rest.c_str();
      while (*s != 0) {
        int64_t index[3] = {-1, -1, -1};
        const size_t sizes[3] = {V.size(), T.size(), N.size()};
        for (int k = 0; k < 3; ++k) {
          char* stop = nullptr;
          const long long i = std::strtoll(s, &stop, 10);
          if (stop != s && i != 0) {
            index[k] = i > 0 ? i - 1 : int64_t(sizes[k]) + i;
            if (index[k] < 0 || index[k] >= int64_t(sizes[k])) fail("a face points at something that is not there");
          }
          s = stop;
          if (*s != '/') break;
          ++s;
        }
        if (index[0] < 0) fail("a face corner needs a vertex number");
        while (*s != 0 && !std::isspace(uint8_t(*s))) ++s;
        while (*s != 0 && std::isspace(uint8_t(*s))) ++s;
        Corner c;
        c.pos = V[size_t(index[0])];
        c.colour = C[size_t(index[0])];
        if (index[1] >= 0) c.uv = T[size_t(index[1])];
        if (index[2] >= 0) c.normal = N[size_t(index[2])];
        corners.push_back(c);
        has_normal.push_back(index[2] >= 0);
      }
      if (corners.size() < 3) fail("a face needs three corners");
      std::vector<Face>& faces = out.back().faces(material);
      Vec3 made{};
      for (size_t j = 1; j + 1 < corners.size(); ++j) {
        const size_t pick[3] = {0, j, j + 1};
        Face f{corners[0], corners[j], corners[j + 1]};
        if (!has_normal[0] || !has_normal[j] || !has_normal[j + 1]) {
          Vec3 u, w;
          for (int k = 0; k < 3; ++k) u[k] = f[1].pos[k] - f[0].pos[k], w[k] = f[2].pos[k] - f[0].pos[k];
          made = {u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0]};
          double len = std::sqrt(made[0] * made[0] + made[1] * made[1] + made[2] * made[2]);
          if (len == 0.0) len = 1.0;
          for (double& m : made) m /= len;
        }
        for (int k = 0; k < 3; ++k)
          if (!has_normal[pick[k]]) f[k].normal = made;
        faces.push_back(f);
      }
    }
    p = next;
  }
  return out;
}

// material -> its picture, from the .mtl files Blender writes
Keys ReadMtl(const fs::path& folder) {
  Keys out;
  std::vector<fs::path> files;
  for (auto& e : fs::directory_iterator(folder))
    if (e.is_regular_file() && Lower(Utf8(e.path().extension())) == ".mtl") files.push_back(e.path());
  std::sort(files.begin(), files.end());
  for (const fs::path& f : files) {
    std::ifstream in(f, std::ios::binary);
    std::string line, material;
    while (std::getline(in, line)) {
      line = Trim(line);
      const size_t space = line.find_first_of(" \t");
      if (space == std::string::npos) continue;
      const std::string kind = Lower(line.substr(0, space)), value = Trim(line.substr(space));
      if (kind == "newmtl") material = Lower(value);
      else if (kind == "map_kd" && !material.empty()) out[material] = PlainName(value);
    }
  }
  return out;
}

// --- models -----------------------------------------------------------------------

struct Part {
  const Keys* settings = nullptr;
  uint32_t texture = 0;
  std::vector<Face> faces;
};

// Overwrites a named shader parameter of a mesh in a built model.
void SetParam(Bytes& d, const model::JMesh& mesh, const char* name, const std::vector<double>& values, bool integer = false) {
  for (uint32_t k = 0; k < mesh.param_count; ++k) {
    const size_t p = 8 + size_t(archive::be32(&d.at(8 + size_t(mesh.param_table) + 4 * size_t(k))));
    if (p + 24 > d.size()) break;
    const char* n = reinterpret_cast<const char*>(&d[p]);
    const size_t len = strnlen(n, 24);
    if (std::string_view(n, len) != name) continue;
    size_t q = p + (len + 4) / 4 * 4;
    while (q + 4 <= d.size() && archive::be32(&d[q]) == 0) q += 4;
    if (q + 4 + 4 * values.size() > d.size()) break;
    for (size_t i = 0; i < values.size(); ++i) {
      if (integer) model::put_be32(&d[q + 4 + 4 * i], uint32_t(values[i]));
      else model::put_bef(&d[q + 4 + 4 * i], values[i]);
    }
    return;
  }
  throw Failure(std::string("the game's arena lacks the material setting ") + name);
}

struct VertexKey {
  std::array<double, 8> v;
  uint32_t colour;
  bool operator==(const VertexKey& o) const { return v == o.v && colour == o.colour; }
};
struct VertexHash {
  size_t operator()(const VertexKey& k) const {
    uint64_t h = k.colour * 0x9E3779B97F4A7C15ull;
    for (double d : k.v) {
      uint64_t u;
      d += 0.0;   // -0 and 0 are the same place
      std::memcpy(&u, &d, 8);
      h = (h ^ u) * 0x100000001B3ull;
      h ^= h >> 29;
    }
    return size_t(h);
  }
};

// The seat between rounds of an arena without a ring that brings none of its own:
// a riveted steel drum with a wider top, shaded by its colours. Game axes (y down,
// the ground at 0), |height| up to the sitting surface.
std::vector<Face> PlainSeat(double height, double radius) {
  std::vector<Face> out;
  constexpr int kSides = 20;
  const double turn = 2 * 3.14159265358979 / kSides;
  auto point = [&](int side, double r, double up, double light) {
    const double a = side * turn;
    Corner c;
    c.pos = {r * std::cos(a), -up, r * std::sin(a)};
    c.normal = {std::cos(a), 0.0, std::sin(a)};
    c.uv = {double(side) / kSides * 3, 1 - up / height};
    light *= .82 + .18 * std::cos(a - .9);
    c.colour = {.60 * light, .62 * light, .66 * light};
    return c;
  };
  struct Ring { double r, up, light; };
  const Ring rings[] = {{.98, 0, .30}, {.98, .06, .46}, {.90, .08, .42}, {.90, .46, .62}, {.95, .49, .82}, {.95, .53, .80},
                        {.90, .56, .58}, {.90, .84, .60}, {1.06, .87, .50}, {1.06, .98, .92}, {1.01, 1.0, 1.0}, {.0, 1.0, .84}};
  for (size_t i = 0; i + 1 < std::size(rings); ++i)
    for (int s = 0; s < kSides; ++s) {
      const Ring &a = rings[i], &b = rings[i + 1];
      const Corner p = point(s, a.r * radius, a.up * height, a.light), q = point(s + 1, a.r * radius, a.up * height, a.light);
      const Corner r = point(s + 1, b.r * radius, b.up * height, b.light), t = point(s, b.r * radius, b.up * height, b.light);
      out.push_back({p, q, r});
      if (b.r > 0) out.push_back({p, r, t});
    }
  return out;
}

// One bone, one mesh per part (or more: a mesh holds kMaxFaces).
Bytes MakeModel(const Bytes& template_data, const std::string& name, const std::vector<Part>& parts, bool floor) {
  const model::JModel base = model::parse_model(template_data);
  if (base.meshes.empty()) throw Failure("the game's arena has an unexpected model");
  std::vector<model::MeshSpec> specs;
  std::vector<const Part*> use;
  for (const Part& part : parts)
    for (size_t at = 0; at < part.faces.size(); at += kMaxFaces) {
      model::MeshSpec spec;
      spec.tmpl = &base.meshes[0];
      spec.bones = base.meshes[0].bones;
      spec.weights = base.meshes[0].weights;
      std::unordered_map<VertexKey, uint16_t, VertexHash> index;
      // painted light only: directions unused, so corners can be shared
      const bool plain = !floor && Number(*part.settings, "lit", 0) == 0 && Number(*part.settings, "shine", 0) == 0;
      for (size_t i = at; i < std::min(at + kMaxFaces, part.faces.size()); ++i) {
        uint16_t ids[3];
        for (int k = 0; k < 3; ++k) {
          const Corner& c = part.faces[i][k];
          uint32_t colour = 0xFF000000u;
          for (int s = 0; s < 3; ++s) colour |= uint32_t(std::clamp(c.colour[s], 0.0, 1.0) * 255 + .5) << (16 - 8 * s);
          const Vec3 n = plain ? Vec3{0.0, 1.0, 0.0} : Vec3{-c.normal[0], -c.normal[1], -c.normal[2]};
          const VertexKey key{{c.pos[0], c.pos[1], c.pos[2], n[0], n[1], n[2], c.uv[0], c.uv[1]}, colour};
          const auto [it, added] = index.emplace(key, uint16_t(spec.vertices.size()));
          if (added) {
            spec.vertices.push_back({c.pos[0], c.pos[1], c.pos[2], n[0], n[1], n[2]});
            spec.colours.push_back(colour);
            spec.uvs.push_back(c.uv);
            spec.vertex_weights.push_back({{0u, 1.0}});
          }
          ids[k] = it->second;
        }
        for (uint16_t id : {ids[0], ids[0], ids[1], ids[2], ids[2], ids[2]}) spec.strip.push_back(id);
      }
      specs.push_back(std::move(spec));
      use.push_back(&part);
    }
  if (base.meshes[0].weights != 1) throw Failure("the game's arena has an unexpected model");
  const size_t bones = 8 + size_t(base.bone_table);
  if (bones + 0x50 > template_data.size()) throw Failure("the game's arena has an unexpected model");
  Bytes bone(template_data.begin() + bones, template_data.begin() + bones + 0x50 * size_t(floor ? base.bone_count : 1));
  if (!floor)
    for (size_t i = 0; i < 16; ++i) bone[i] = i < 15 && i < name.size() ? uint8_t(name[i]) : 0;
  Bytes data = model::write_model(base, specs, bone);
  const model::JModel made = model::parse_model(data);
  if (!floor) std::copy(bone.begin(), bone.begin() + 16, data.begin() + 8 + made.group_table);
  for (size_t i = 0; i < made.meshes.size(); ++i) {
    const model::JMesh& m = made.meshes[i];
    const Keys& conf = *use[i]->settings;
    const double light = Number(conf, "brightness", 1);
    if (floor) {   // the mat's own material: its colours suit the arena's lights
      SetParam(data, m, "g_f4MatAmbCol", {.4 * light, .9 * light, .2 * light, 1.0});
      SetParam(data, m, "g_f4MatDifCol", {1.8 * light, 1.48 * light, 2.1 * light, 1.0});
      SetParam(data, m, "g_fSpecularLev", {Number(conf, "shine", .6)});
      SetParam(data, m, "g_fReflectAlpha", {Number(conf, "reflect", .2)});
      continue;
    }
    const double shade = Number(conf, "lit", 0);
    SetParam(data, m, "g_f4MatAmbCol", {light, light, light, 1.0});
    SetParam(data, m, "g_f4MatDifCol", {shade, shade, shade, 1.0});
    SetParam(data, m, "g_fSpecularLev", {Number(conf, "shine", 0)});
    SetParam(data, m, "texDiffuse", {double(use[i]->texture)}, true);
  }
  return data;
}

// The model with its texture name table replaced (it sits before the group table).
Bytes WithTextures(const Bytes& d, const std::vector<std::string>& names) {
  const model::JModel m = model::parse_model(d);
  const uint32_t fixups = archive::be32(&d[4]);
  Bytes out(d.begin(), d.begin() + 8 + m.texture_table);
  for (const std::string& n : names)
    for (size_t i = 0; i < 16; ++i) out.push_back(i < 15 && i < n.size() ? uint8_t(n[i]) : 0);
  const uint32_t group = m.texture_table + 16 * uint32_t(names.size());
  out.insert(out.end(), d.begin() + 8 + m.group_table, d.begin() + 8 + m.group_table + 32 * size_t(m.group_count));
  const uint32_t fix = group + 32 * m.group_count;
  out.insert(out.end(), d.begin() + 8 + fixups, d.end());
  model::put_be32(&out[4], fix);
  model::put_be32(&out[12], fix);
  model::put_be32(&out[4 + 4 * 8], uint32_t(names.size()));
  model::put_be32(&out[4 + 4 * 11], group);
  return out;
}

std::vector<std::string> TextureNames(const Bytes& d) {
  const model::JModel m = model::parse_model(d);
  std::vector<std::string> out;
  for (uint32_t i = 0; i < m.texture_count; ++i) {
    const char* n = reinterpret_cast<const char*>(&d.at(8 + size_t(m.texture_table) + 16 * size_t(i)));
    out.push_back(Lower(std::string(n, strnlen(n, 16))));
  }
  return out;
}

// The game's crowd list: who stands where, each turned to the middle. Header,
// one box per zone (what the camera can't see is skipped), 20 kinds of person
// with their places' range, then the people.
Bytes SeatTable(std::vector<Vec3> people) {
  std::stable_sort(people.begin(), people.end(), [](const Vec3& a, const Vec3& b) { return std::atan2(a[2], a[0]) < std::atan2(b[2], b[0]); });
  const size_t n = people.size(), size = (n + 11) / 12, zones = (n - 1) / size + 1;
  Bytes out;
  for (uint32_t v : {1u, 20u, uint32_t(n), uint32_t(zones)}) model::app_be32(out, v);
  for (size_t z = 0; z < zones; ++z) {
    Vec3 lo = people[z * size], hi = lo;
    for (size_t i = z * size; i < std::min(n, (z + 1) * size); ++i)
      for (int a = 0; a < 3; ++a) lo[a] = std::min(lo[a], people[i][a]), hi[a] = std::max(hi[a], people[i][a]);
    for (const Vec3& corner : {lo, hi})
      for (double v : corner) model::app_bef(out, v);
  }
  Bytes seats;
  uint32_t at = 0;
  for (int turn = 1; turn <= 20; ++turn) {   // kinds 2..20, then 1
    const size_t kind = size_t(turn % 20);
    uint32_t count = 0;
    for (size_t i = 0; i < n; ++i) {
      if (i * 7 % 20 != kind) continue;
      ++count;
      const Vec3& p = people[i];
      seats.insert(seats.end(), {uint8_t(kind + 1), 0, uint8_t(i / size), 0});
      for (double v : {p[0], p[1] - .64, p[2], std::atan2(-p[2], p[0]) * 180.0 / 3.14159265358979323846}) model::app_bef(seats, v);
    }
    model::app_be32(out, at);
    model::app_be32(out, count);
    out.insert(out.end(), {uint8_t(kind + 1), 0, 0, 0});
    at += count;
  }
  app(out, seats);
  return out;
}

// --- the arena file ------------------------------------------------------------------

int ModelNumber(const Node& n) { return int(std::strtoul(n.name.c_str(), nullptr, 16)); }
bool IsModel(const Node& n) { return n.data.size() > 4 && std::memcmp(n.data.data(), "JBOY", 4) == 0; }

// The stock arena an arena is made on (ring = underworld / wrb / none).
fs::path BaseFile(const Settings& settings, const fs::path& game) {
  const std::string ring = Lower(Get(settings.top, "ring", "underworld"));
  if (ring != "underworld" && ring != "wrb" && ring != "none") throw Failure("arena.txt: ring is underworld, wrb or none");
  return game / "pac" / "bg" / (ring == "wrb" ? "bg02.pac" : "bg01.pac");
}

void BuildArena(const fs::path& folder, const Settings& settings, const fs::path& base_file, int stage, const fs::path& out) {
  // the ring's skirt and mat, the four posts, the four ropes, the photographers' flashes
  static const std::set<int> kRing = {6, 953, 968, 969, 970, 971, 1000, 1001, 1002, 1003, 31000};
  const bool own_ground = Lower(Get(settings.top, "ring")) == "none";
  const std::set<int> ring = own_ground ? std::set<int>{31000} : kRing;
  const bool wrb = Lower(Get(settings.top, "ring")) == "wrb";

  Archive arc(base_file);
  archive::Group* group = arc.group("STG");
  if (group == nullptr || group->nodes.empty()) throw Failure("the game's arena file is not as expected");
  Node& root = *group->nodes[0];
  char number[8];
  std::snprintf(number, sizeof(number), "%04d", stage);
  root.name = number;
  auto need = [](Node* parent, const char* name) -> Node& {
    Node* n = parent->child(name);
    if (n == nullptr) throw Failure(std::string("the game's arena file lacks ") + name);
    return *n;
  };

  Bytes template_data, mat_data;
  std::set<std::string> ring_textures;
  for (auto& c : root.children) {
    if (!IsModel(*c)) continue;
    const int id = ModelNumber(*c);
    if (id == kFloorModel) mat_data = c->data;
    if (ring.count(id) != 0) {
      for (const std::string& t : TextureNames(c->data)) ring_textures.insert(t);
    } else if (id == (wrb ? 0 : 8)) {
      template_data = c->data;
    }
  }
  if (template_data.empty()) throw Failure("the game's arena file is not as expected");

  // textures: what the ring uses, then the folder's
  std::vector<Picture> textures;
  for (Picture& t : ReadPictures(need(&root, "0190").data)) {
    const std::string n = Lower(t.name);
    if (ring_textures.count(n) != 0 || n.rfind("beam", 0) == 0 || n.rfind("aud", 0) == 0 || n.rfind("photo", 0) == 0)
      textures.push_back(std::move(t));
  }
  const int max_side = std::clamp(int(Number(settings.top, "texture_size", 1024)), 64, 1024);
  const Keys mtl = ReadMtl(folder);
  std::map<std::pair<std::string, bool>, std::string> names;
  auto texture = [&](std::string file, const std::string& blend, bool bump) {
    const bool solid = blend == "none";   // transparency only counts where it is asked for
    file = PlainName(file);
    const auto known = names.find({file, solid});
    if (known != names.end()) return known->second;
    RgbaImage img;
    const fs::path picture = FromUtf8(file);
    if (!picture.empty() && fs::is_regular_file(folder / picture)) {
      img = model::read_png_rgba(folder / picture);
      if (img.w > 4096 || img.h > 4096) throw Failure(file + " is larger than 4096 pixels");
    } else {
      if (!file.empty()) REXLOG_WARN("[mods] arena {}: {} is missing, a plain colour is used", Utf8(folder.filename()), file);
      img = bump ? Flat(8, 8, 128, 128, 255) : Flat(8, 8, 200, 200, 200);
    }
    if (solid)
      for (size_t i = 3; i < img.px.size(); i += 4) img.px[i] = 255;
    char name[24];
    std::string stem;
    for (char c : file.substr(0, file.rfind('.')))
      if ((std::isalnum(uint8_t(c)) || c == '_') && stem.size() < 8) stem.push_back(c);
    std::snprintf(name, sizeof(name), "mod%02d_%s", int(names.size()), stem.c_str());
    names[{file, solid}] = name;
    textures.push_back({name, MakeDds(img, max_side, blend == "cutout")});
    return std::string(name);
  };
  auto blend_of = [&](const std::string& material) {
    const std::string b = Lower(Get(settings.material(material), "blend", "none"));
    if (b != "none" && b != "cutout" && b != "blend" && b != "add") throw Failure("arena.txt: blend is none, cutout, blend or add");
    return b;
  };
  auto material_texture = [&](const std::string& material) {
    std::string file = Get(settings.material(material), "texture");
    if (file.empty()) file = Get(mtl, material.c_str());
    if (file.empty()) file = material + ".png";
    return texture(file, blend_of(material), false);
  };
  if (settings.top.count("crowd_light") != 0) {   // the light laid over the crowd: red green blue, 0..1
    const auto c = Three(settings.top, "crowd_light");
    int v[3];
    for (int k = 0; k < 3; ++k) v[k] = std::clamp(int(c[k] * 255 + .5), 0, 255);
    textures.erase(std::remove_if(textures.begin(), textures.end(), [](const Picture& t) { return Lower(t.name) == "aud_lightmap"; }), textures.end());
    textures.push_back({"aud_lightmap", MakeDds(Flat(512, 256, v[0], v[1], v[2]), 512, false)});
  }

  // models
  std::vector<Object> objects = ReadObj(folder / "arena.obj", Lower(Get(settings.top, "axes", "y_up")) != "game", settings);
  std::array<double, 3> move = Three(settings.top, "move");
  if (own_ground) move[1] -= kMatHeight;   // the arena's own ground takes the mat's place
  const double scale = Number(settings.top, "scale", 1);
  auto place = [&](Vec3 p) {
    for (int k = 0; k < 3; ++k) p[k] = p[k] * scale + move[k];
    return p;
  };
  std::vector<Vec3> people;
  std::vector<std::string> flags;
  std::map<int, Bytes> added;
  int next_model = kFirstModel;
  for (Object& object : objects) {
    const Keys& conf = settings.object(object.name);
    if (Yes(conf, "people")) {
      for (const Vec3& p : object.points) people.push_back(place(p));
      continue;
    }
    if (object.by_material.empty()) continue;
    const bool seat = Yes(conf, "seat");
    for (auto& [material, faces] : object.by_material)
      for (Face& f : faces)
        for (Corner& c : f) {
          c.pos = place(c.pos);
          if (seat)   // stays at the middle: only the ground's height counts
            for (int k : {0, 2}) c.pos[k] -= move[k];
        }
    if (seat && !own_ground) continue;
    if (seat) {   // modelled at the arena's middle, shown in the two corners between rounds
      if (!added.count(kSeatModel)) {
        std::vector<std::string> tex;
        std::vector<Part> parts;
        for (auto& [material, faces] : object.by_material) {
          Part part;
          part.settings = &settings.material(material);
          part.texture = uint32_t(tex.size());
          part.faces = std::move(faces);
          tex.push_back(material_texture(material));
          parts.push_back(std::move(part));
        }
        added[kSeatModel] = WithTextures(MakeModel(template_data, object.name, parts, false), tex);
      }
      continue;
    }
    if (Yes(conf, "floor")) {   // takes the mat's place: robots' shadows and reflections fall on it
      if (object.by_material.size() != 1 || added.count(kFloorModel) != 0) throw Failure("the floor must be one object with one material");
      if (mat_data.empty()) throw Failure("this ring has no mat a floor could replace");
      auto& [material, faces] = object.by_material[0];
      const Keys& look = settings.material(material);
      const std::string top = material_texture(material), bump = texture(Get(look, "normal"), "none", true);
      std::vector<Part> parts(1);
      parts[0].settings = &look;
      parts[0].faces = std::move(faces);
      added[kFloorModel] = WithTextures(MakeModel(mat_data, object.name, parts, true), {top, bump, "cube00", top, bump});
      continue;
    }
    std::vector<std::string> kinds;
    for (const auto& [material, faces] : object.by_material)
      if (std::find(kinds.begin(), kinds.end(), blend_of(material)) == kinds.end()) kinds.push_back(blend_of(material));
    for (const std::string& kind : kinds) {
      std::vector<std::string> tex;
      std::vector<Part> parts;
      for (auto& [material, faces] : object.by_material) {
        if (blend_of(material) != kind) continue;
        const std::string t = material_texture(material);
        auto at = std::find(tex.begin(), tex.end(), t);
        if (at == tex.end()) at = tex.insert(tex.end(), t);
        if (kind == "cutout") {   // farthest first
          auto reach = [](const Face& f) {
            double sum = 0;
            for (const Corner& c : f) sum += c.pos[0] * c.pos[0] + c.pos[2] * c.pos[2];
            return sum;
          };
          std::stable_sort(faces.begin(), faces.end(), [&](const Face& a, const Face& b) { return reach(a) > reach(b); });
        }
        Part part;
        part.settings = &settings.material(material);
        part.texture = uint32_t(at - tex.begin());
        part.faces = std::move(faces);
        parts.push_back(std::move(part));
      }
      if (next_model > kLastModel) throw Failure("arena.obj has too many objects (600 at most): join some in Blender");
      added[next_model] = WithTextures(MakeModel(template_data, object.name, parts, false), tex);
      flags.push_back(std::to_string(next_model) + (kind == "cutout" ? " c n" : kind == "blend" ? " s n" : kind == "add" ? " a z n" : " n"));
      ++next_model;
    }
  }
  if (added.empty()) throw Failure("arena.obj has no faces");
  // The robots sit down between rounds. In a ring the corner hides that there is
  // nothing under them; in the open they get a seat (drawn by realsteel_arenas.cpp).
  if (own_ground && Lower(Get(settings.top, "seats", "yes")) != "no") {
    if (added.count(kSeatModel) == 0) {
      static const Keys kSteel = {{"brightness", "1.1"}};
      Part part;
      part.settings = &kSteel;
      part.faces = PlainSeat(kSeatHeight, 3.9);
      for (Face& f : part.faces)
        for (Corner& c : f) c.pos[1] -= kMatHeight;
      added[kSeatModel] = WithTextures(MakeModel(template_data, "seat", {part}, false), {texture("", "none", false)});
    }
    added[kSeatModel + 1] = added[kSeatModel];   // the game wants both kinds of its corner pieces
  } else {
    added.erase(kSeatModel);
  }
  if (people.size() > kMaxPeople) throw Failure("more than " + std::to_string(kMaxPeople) + " people in the crowd");

  // what stays of the stock arena, and the display list that goes with it
  std::set<int> stay;
  auto& kids = root.children;
  kids.erase(std::remove_if(kids.begin(), kids.end(),
                            [&](const std::unique_ptr<Node>& c) {
                              const int id = ModelNumber(*c);
                              if (!IsModel(*c)) return false;
                              if (ring.count(id) == 0 || added.count(id) != 0) return true;
                              stay.insert(id);
                              return false;
                            }),
             kids.end());
  Node& list = need(&root, "C351");
  std::string text(list.data.begin(), list.data.end()), lines;
  text = text.substr(0, text.find("//"));
  std::istringstream in(text);
  for (std::string line; std::getline(in, line);) {
    std::istringstream words(line);
    std::string first;
    if (!(words >> first) || first.find_first_not_of("0123456789") != std::string::npos || stay.count(std::atoi(first.c_str())) == 0) continue;
    while (!line.empty() && line.back() == '\r') line.pop_back();
    lines += line + "\r\n";
  }
  for (const std::string& f : flags) lines += f + "\r\n";
  list.set_data(Bytes(lines.begin(), lines.end()));
  const std::string tree = "NODE MY_NAME = VT_ROOT\r\n{\r\n\t-5000.0 -5000.0 -5000.0 5000.0 5000.0 5000.0\r\n}\r\n0\r\n";
  need(&root, "C364").set_data(Bytes(tree.begin(), tree.end()));

  // the crowd: the folder's own places, or the stock arena's (all / ringside / none)
  Node& crowd = need(&root, "4E20");
  const std::string seats = people.empty() ? Lower(Get(settings.top, "crowd", "ringside")) : "own";
  auto drop = [](Node& parent, const char* name) {
    auto& c = parent.children;
    c.erase(std::remove_if(c.begin(), c.end(), [&](const std::unique_ptr<Node>& n) { return n->name == name; }), c.end());
    parent.touch();
  };
  auto put = [](Node& parent, const std::string& name, Bytes data) {
    auto node = std::make_unique<Node>(name, std::move(data));
    node->parent = &parent;
    const int id = ModelNumber(*node);
    auto at = parent.children.begin();
    while (at != parent.children.end() && ModelNumber(**at) < id) ++at;
    parent.children.insert(at, std::move(node));
    parent.touch();
  };
  if (seats != "all") drop(crowd, "52D6");
  if (seats == "none" || seats == "own") drop(crowd, "52D5");
  if (!people.empty()) {   // the nearer ones get the detailed list, the rest the other one
    std::stable_sort(people.begin(), people.end(), [](const Vec3& a, const Vec3& b) { return std::hypot(a[0], a[2]) < std::hypot(b[0], b[2]); });
    const size_t close = people.size() * 2 / 5;
    if (close > 0) put(crowd, "52D5", SeatTable({people.begin(), people.begin() + close}));
    put(crowd, "52D6", SeatTable({people.begin() + close, people.end()}));
  }
  const double gain = Number(settings.top, "crowd_brightness", 1);
  if (gain != 1) {
    Node& clothes = need(&crowd, "5208");
    std::vector<Picture> pictures = ReadPictures(clothes.data);
    Bytes d = clothes.data;
    for (size_t i = 0; i < pictures.size(); ++i) {
      const uint8_t* r = &d[16 + i * 32];
      const uint32_t size = le32(r + 20), at = le32(r + 24);
      const std::string& n = pictures[i].name;
      if (size >= 128 && std::memcmp(&d[at], "DDS ", 4) == 0 && !n.empty() && n.back() != 'n') Brighten(&d[at], size, std::clamp(gain, 0.0, 8.0));
    }
    clothes.set_data(std::move(d));
  }

  need(&root, "0190").set_data(WritePictures(textures));
  for (auto& [id, data] : added) put(root, hex4(uint32_t(id)), std::move(data));
  double megabytes = 0;
  for (auto& c : kids) megabytes += double(c->build_data().size()) / 1e6;
  if (megabytes > kMaxMegabytes) {
    char msg[200];
    std::snprintf(msg, sizeof(msg), "too big: it takes %.1f MB and an arena can take %.0f MB (fewer faces, or texture_size = 512)", megabytes, kMaxMegabytes);
    throw Failure(msg);
  }
  arc.save(out);
  REXLOG_INFO("[mods] arena {}: {} models, {} textures, {} people, {:.1f} MB in memory", Utf8(folder.filename()), added.size(), names.size(),
              people.size(), megabytes);
}

// --- the sign on the versus screen -------------------------------------------------------

// Letters as strokes: points on a grid 4 wide and 6 high, a space lifts the pen.
const char* Strokes(char c) {
  static const std::map<char, const char*> kStrokes = {
      {'A', "060110304146 0444"}, {'B', "06003041423344453606 0333"}, {'C', "4130100105163645"},
      {'D', "00304145360600"}, {'E', "40000646 0333"}, {'F', "400006 0333"}, {'G', "413010010516364543 4323"},
      {'H', "0006 4046 0343"}, {'I', "0006"}, {'J', "404536160504"}, {'K', "0006 400346"}, {'L', "000646"},
      {'M', "0600336066"}, {'N', "06004640"}, {'O', "103041453616050110"}, {'P', "06003041423303"},
      {'Q', "103041453616050110 3446"}, {'R', "06003041423303 2346"}, {'S', "413010010213334445361605"},
      {'T', "0040 2026"}, {'U', "000516364540"}, {'V', "002640"}, {'W', "0016325660"}, {'X', "0046 4006"},
      {'Y', "002340 2326"}, {'Z', "00400646"}, {'0', "103041453616050110"}, {'1', "022026"}, {'2', "01103041420646"},
      {'3', "011030414233444536 361605 1333"}, {'4', "36300444"}, {'5', "400002324345361605"},
      {'6', "4130100105163645443303"}, {'7', "004016"}, {'8', "13020110304142334445361605041333"},
      {'9', "0516364541301001021343"}, {'-', "0333"}, {'\'', "0001"}, {'.', "0606"}, {'!', "0004 0606"},
      {'&', "46021020310405163644"}, {':', "0202 0505"}};
  const auto it = kStrokes.find(c);
  return it == kStrokes.end() ? nullptr : it->second;
}

struct Stroke {
  double x0, y0, x1, y1;
};

// |text| as strokes with letters 1 high, from (0, 0); returns its width.
double Write(const std::string& text, std::vector<Stroke>& out) {
  double x = 0;
  for (char c : text) {
    const char* s = Strokes(c);
    if (s == nullptr) {
      x += .45;
      continue;
    }
    double width = 0, px = 0, py = 0;
    bool down = false;
    for (; *s != 0; s += *s == ' ' ? 1 : 2) {
      if (*s == ' ') {
        down = false;
        continue;
      }
      const double gx = (s[0] - '0') / 6.0 * 1.05, gy = (s[1] - '0') / 6.0;
      width = std::max(width, gx);
      if (down) out.push_back({x + px, py, x + gx, gy});
      px = gx;
      py = gy;
      down = true;
    }
    x += width + .34;
  }
  return x - .34;
}

double Distance(const Stroke& s, double x, double y) {
  const double dx = s.x1 - s.x0, dy = s.y1 - s.y0, len = dx * dx + dy * dy;
  const double t = len > 0 ? std::clamp(((x - s.x0) * dx + (y - s.y0) * dy) / len, 0.0, 1.0) : 0.0;
  // square rather than round: the larger of the two sides
  return std::max(std::fabs(x - s.x0 - t * dx), std::fabs(y - s.y0 - t * dy)) * .35 + std::hypot(x - s.x0 - t * dx, y - s.y0 - t * dy) * .65;
}

// The arena's name on a steel plate, 512 x 256 like the stock signs.
RgbaImage DrawSign(const std::string& name) {
  constexpr int W = 512, H = 256;
  // one line, or two of about the same length
  std::vector<std::string> lines = {name};
  if (name.size() > 9) {
    size_t best = std::string::npos;
    for (size_t i = 1; i + 1 < name.size(); ++i)
      if (name[i] == ' ' && (best == std::string::npos || std::abs(int(2 * i) - int(name.size())) < std::abs(int(2 * best) - int(name.size())))) best = i;
    if (best != std::string::npos) lines = {name.substr(0, best), Trim(name.substr(best))};
  }
  std::vector<std::vector<Stroke>> strokes(lines.size());
  std::vector<double> widths;
  double widest = .5;
  for (size_t i = 0; i < lines.size(); ++i) {
    widths.push_back(Write(lines[i], strokes[i]));
    widest = std::max(widest, widths.back());
  }
  const double size = std::min(lines.size() == 1 ? 46.0 : 36.0, 232.0 / widest);   // letter height
  const double gap = size * .42, tall = double(lines.size()) * size + double(lines.size() - 1) * gap;
  const double half_w = widest * size / 2 + 30, half_h = tall / 2 + 17;
  RgbaImage img;
  img.w = W;
  img.h = H;
  img.px.assign(size_t(W) * H * 4, 0);
  for (int py = 0; py < H; ++py)
    for (int px = 0; px < W; ++px) {
      double sum[4] = {};
      for (int s = 0; s < 4; ++s) {   // four samples a pixel
        const double sx = px + .25 + .5 * (s & 1) - W / 2.0, sy = py + .25 + .5 * (s >> 1) - 128.0;
        // the stock signs lean: turned a little, letters slanted
        const double c = std::cos(-.07), n = std::sin(-.07), x = sx * c + sy * n, y = -sx * n + sy * c;
        const double cut = std::fabs(x) + std::fabs(y) * .8 - (half_w + half_h * .8 - 20);
        const double plate = std::max({std::fabs(x) - half_w, std::fabs(y) - half_h, x * y > 0 ? cut : -1e9});   // > 0 outside
        double r = 0, g = 0, b = 0, a = 0;
        const double grain = .92 + .08 * std::sin(x * .9 + std::sin(y * 2.3) * 2) * std::sin(y * 1.7 + x * .13);
        if (plate < 0) {
          a = 1;
          if (plate > -5) {
            const double edge = (y < 0 ? 205 : 120) * grain;   // steel rim, lit from above
            r = edge, g = edge * 1.01, b = edge * 1.03;
          } else {
            const double base = (30 - 10 * y / half_h) * grain;
            r = base, g = base * 1.02, b = base * 1.08;
          }
        } else if (plate < 7) {
          a = .55 * (1 - plate / 7);   // a soft shadow
        }
        double nearest = 1e9, row = 0;
        for (size_t i = 0; i < lines.size(); ++i) {
          const double top = -tall / 2 + double(i) * (size + gap), ly = (y - top) / size;
          if (ly < -.4 || ly > 1.4) continue;
          const double lx = (x + widths[i] * size / 2) / size + (ly - .5) * .18;
          for (const Stroke& st : strokes[i]) {
            const double d = Distance(st, lx, ly);
            if (d < nearest) nearest = d, row = ly;
          }
        }
        if (plate < 0 && nearest < .155) {
          if (nearest < .115) {
            const double v = (238 - 92 * std::clamp(row, 0.0, 1.0)) * grain;
            r = v, g = v * 1.005, b = v * 1.02;
          } else {
            r = g = b = 8;
          }
        }
        sum[0] += r * a, sum[1] += g * a, sum[2] += b * a, sum[3] += a;
      }
      uint8_t* o = &img.px[(size_t(py) * W + px) * 4];
      if (sum[3] <= 0) continue;
      for (int c = 0; c < 3; ++c) o[c] = uint8_t(std::clamp(sum[c] / sum[3], 0.0, 255.0));
      o[3] = uint8_t(sum[3] / 4 * 255 + .5);
    }
  return img;
}

// A folder's own sign (logo.png, any size) fitted where the stock signs are.
RgbaImage FitSign(const RgbaImage& src) {
  constexpr int W = 512, H = 256;
  const double f = std::min(300.0 / src.w, 134.0 / src.h);
  const double w = src.w * f, h = src.h * f, x0 = (W - w) / 2, y0 = (H - h) / 2;
  RgbaImage img;
  img.w = W;
  img.h = H;
  img.px.assign(size_t(W) * H * 4, 0);
  const int n = std::clamp(int(std::ceil(1 / f)), 2, 8);
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x) {
      double sum[4] = {};
      for (int j = 0; j < n; ++j)
        for (int i = 0; i < n; ++i) {
          const double u = (x + (i + .5) / n - x0) / f, v = (y + (j + .5) / n - y0) / f;
          if (u < 0 || v < 0 || u >= src.w || v >= src.h) continue;
          const uint8_t* s = &src.px[(size_t(v) * src.w + size_t(u)) * 4];
          for (int c = 0; c < 3; ++c) sum[c] += double(s[c]) * s[3];
          sum[3] += s[3];
        }
      uint8_t* o = &img.px[(size_t(y) * W + x) * 4];
      if (sum[3] <= 0) continue;
      for (int c = 0; c < 3; ++c) o[c] = uint8_t(sum[c] / sum[3] + .5);
      o[3] = uint8_t(sum[3] / (n * n) + .5);
    }
  return img;
}

// --- finding and installing ------------------------------------------------------------------

struct Arena {
  fs::path folder, base;
  Settings settings;
  std::string name, key;
  int place = -1;   // the file it goes to
  int stage = 0;    // the same once it is made
};

std::string Stamp(const fs::path& f) {
  std::error_code ec;
  const auto size = static_cast<unsigned long long>(fs::file_size(f, ec));
  const auto time = static_cast<long long>(fs::last_write_time(f, ec).time_since_epoch().count());
  return Utf8(f.filename()) + " " + std::to_string(size) + " " + std::to_string(time) + "\n";
}

std::string Hash(const std::string& s) {
  uint64_t h = 1469598103934665603ull;
  for (char c : s) h = (h ^ uint8_t(c)) * 1099511628211ull;
  char out[24];
  std::snprintf(out, sizeof(out), "%016llx", static_cast<unsigned long long>(h));
  return out;
}

std::vector<Arena> FindArenas(const std::vector<fs::path>& places) {
  std::vector<Arena> out;
  std::set<std::string> seen;
  for (const fs::path& place : places) {
    std::error_code ec;
    std::vector<fs::path> here;
    if (fs::is_directory(place, ec))
      for (auto& e : fs::directory_iterator(place, ec))
        if (e.is_directory() && Utf8(e.path().filename())[0] != '.' && fs::is_regular_file(e.path() / "arena.txt")) here.push_back(e.path());
    std::sort(here.begin(), here.end());
    for (const fs::path& folder : here) {
      if (ModOff(folder)) continue;
      // the first of a name counts: a player's own copy before the bundled one
      if (!seen.insert(Lower(Utf8(folder.filename()))).second) continue;
      Arena a;
      a.folder = folder;
      a.settings = ReadSettings(folder / "arena.txt");
      a.name = ArenaName(a.settings, folder);
      out.push_back(std::move(a));
    }
  }
  return out;
}

// The game's own signs: the add-ons' set has more of them than the disc's.
Archive OwnSigns(const fs::path& game, const fs::path& addon) {
  for (const fs::path& f : {addon / "pac" / "DLC_HD.pac", game / "pac" / "DLC_HD.pac"}) {
    std::error_code ec;
    if (f.is_relative() || !fs::is_regular_file(f, ec)) continue;
    Archive arc(f);
    if (arc.find("/MENU/AREN/0000") != nullptr) return arc;
  }
  throw Failure("the game's arena signs were not found");
}

// All signs, stock and ours, as one small archive: /MENU/MODA instead of /MENU/AREN.
void WriteSigns(const std::vector<Arena>& arenas, const fs::path& game, const fs::path& addon, const fs::path& out) {
  Archive arc = OwnSigns(game, addon);
  archive::Group* menu = arc.group("MENU");
  auto& nodes = menu->nodes;
  nodes.erase(std::remove_if(nodes.begin(), nodes.end(), [](const std::unique_ptr<Node>& n) { return n->name.rfind("AREN", 0) != 0; }), nodes.end());
  // under a name of its own: an add-on's set would come before one of the same
  // name (realsteel_arenas.cpp asks for this one)
  nodes.at(0)->name = "MODA";
  Node* list = nodes.at(0)->child("0000");
  for (const Arena& a : arenas) {
    RgbaImage sign;
    const fs::path own = a.folder / "logo.png";
    if (fs::is_regular_file(own)) {
      try {
        sign = FitSign(model::read_png_rgba(own));
      } catch (const std::exception& e) {
        AddNotice(a.name + ": its logo.png was not used: " + e.what());
      }
    }
    if (sign.px.empty()) sign = DrawSign(a.name);
    auto node = std::make_unique<Node>(hex4(uint32_t(a.stage)), MakeDds(sign, 512, false, false));
    node->parent = list;
    list->children.push_back(std::move(node));
  }
  std::sort(list->children.begin(), list->children.end(),
            [](const std::unique_ptr<Node>& a, const std::unique_ptr<Node>& b) { return ModelNumber(*a) < ModelNumber(*b); });
  list->touch();
  archive::Group only;
  only.name = menu->name;
  only.nodes = std::move(nodes);
  arc.groups.clear();
  arc.groups.push_back(std::move(only));
  arc.trailer.clear();
  arc.save(out);
}

// Our own copy of the title update's files (hard links where possible), for a
// game without robots' one. The player's files are never written to.
void CopyUpdate(const fs::path& from, const fs::path& to) {
  std::string stamp;
  std::vector<fs::path> files;
  for (auto& e : fs::recursive_directory_iterator(from))
    if (e.is_regular_file()) files.push_back(e.path());
  std::sort(files.begin(), files.end());
  for (const fs::path& f : files) stamp += fs::relative(f, from).generic_string() + " " + Stamp(f);
  std::ifstream in(to / "copy.txt", std::ios::binary);
  if (in && std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()) == stamp) return;
  in.close();
  fs::remove_all(to);
  for (const fs::path& f : files) {
    const fs::path target = to / fs::relative(f, from);
    fs::create_directories(target.parent_path());
    std::error_code ec;
    fs::create_hard_link(f, target, ec);
    if (ec) fs::copy_file(f, target, fs::copy_options::overwrite_existing);
  }
  archive::write_file(to / "copy.txt", Bytes(stamp.begin(), stamp.end()));
}

void InstallFound(rex::PathConfig& paths, const std::vector<fs::path>& places) {
  std::vector<Arena> arenas = FindArenas(places);
  const fs::path user = paths.user_data_root, ours = user / "update_mods";
  const fs::path update = paths.update_data_root;
  std::error_code ec;
  const bool patched = !update.empty() && fs::equivalent(update, ours, ec);
  if (arenas.empty() && !patched) return;
  if (update.empty() || !fs::is_regular_file(update / "pac" / "misc.pac")) {
    AddNotice("Arenas not loaded: the title update is missing");
    return;
  }
  const fs::path root = patched ? ours : user / "update_arenas";
  if (!patched) CopyUpdate(update, root);
  const fs::path files = root / "pac" / "bg";
  auto file_of = [&](int stage) {
    char f[16];
    std::snprintf(f, sizeof(f), "bg%02d.pac", stage);
    return files / f;
  };

  // what the last start made: "<key> <stage>" or "<key> - <why not>"
  std::map<std::string, std::string> before;
  {
    std::ifstream in(root / "arenas.txt");
    for (std::string line; std::getline(in, line);) {
      const size_t space = line.find(' ');
      if (space != std::string::npos) before[line.substr(0, space)] = line.substr(space + 1);
    }
  }
  std::map<std::string, std::string> now;
  std::set<int> taken;
  std::vector<Arena> ready;
  for (Arena& a : arenas) {
    try {
      a.base = BaseFile(a.settings, paths.game_data_root);
      if (!fs::is_regular_file(a.base)) throw Failure("the game's " + Utf8(a.base.filename()) + " is missing");
      std::vector<fs::path> own;
      for (auto& e : fs::directory_iterator(a.folder)) {
        const std::string ext = Lower(Utf8(e.path().extension()));
        if (e.is_regular_file() && (ext == ".txt" || ext == ".obj" || ext == ".mtl" || ext == ".png")) own.push_back(e.path());
      }
      std::sort(own.begin(), own.end());
      std::string sig = std::string(kBuilder) + "\n" + Utf8(a.folder) + "\n" + Stamp(a.base);
      for (const fs::path& f : own) sig += Stamp(f);
      a.key = Hash(sig);
      ready.push_back(std::move(a));
    } catch (const std::exception& e) {
      AddNotice(a.name + " not loaded: " + e.what());
    }
  }
  // Its place 1..9: "id = N", else from its name. It is written down, and an
  // arena made before that is still in its place keeps its file.
  {
    const fs::path file = user / "arenas_registry.txt";
    IdBook book = ReadIds(file);
    const IdBook written = book;
    std::vector<IdItem> items;
    for (const Arena& a : ready) {
      IdItem item;
      item.key = Lower(Utf8(a.folder.filename()));
      item.folder = Utf8(a.folder.filename());
      const int n = std::atoi(Get(a.settings.top, "id").c_str());
      if (n >= 1 && n <= arenas::kLastStage - arenas::kFirstStage + 1) item.claim = arenas::kFirstStage + n - 1;
      const auto it = before.find(a.key);   // from before ids were written down
      const int had = it == before.end() ? 0 : std::atoi(it->second.c_str());
      if (book.count(item.key) == 0 && arenas::IsModStage(uint32_t(had)) &&
          std::none_of(book.begin(), book.end(), [&](const auto& e) { return e.second == had; }))
        book[item.key] = had;
      item.start = uint32_t(std::strtoul(Hash(item.key).substr(8).c_str(), nullptr, 16));
      items.push_back(std::move(item));
    }
    // nine places only: arenas that are gone or off keep none
    for (auto it = book.begin(); it != book.end();)
      it = std::none_of(items.begin(), items.end(), [&](const IdItem& i) { return i.key == it->first; }) ? book.erase(it) : std::next(it);
    AssignIds(book, items, arenas::kFirstStage, arenas::kLastStage);
    if (book != written) WriteIds(file, book);
    for (size_t i = 0; i < ready.size(); ++i) {
      ready[i].place = items[i].id;
      SetModNumber(items[i].folder, items[i].id < 0 ? -1 : items[i].id - arenas::kFirstStage + 1, items[i].clash);
      const auto it = before.find(ready[i].key);
      const int had = it == before.end() ? 0 : std::atoi(it->second.c_str());
      if (had == items[i].id && had > 0 && fs::is_regular_file(file_of(had))) {
        ready[i].stage = had;
        taken.insert(had);
      }
    }
  }
  std::vector<Arena> made;
  for (Arena& a : ready) {
    if (a.stage == 0) {
      const auto it = before.find(a.key);
      if (it != before.end() && it->second.rfind("- ", 0) == 0) {   // nothing changed: the same reason
        now[a.key] = it->second;
        AddNotice(a.name + " not loaded: " + it->second.substr(2));
        continue;
      }
      const int stage = a.place;
      if (stage < 0) {
        AddNotice(a.name + " not loaded: the game has room for " + std::to_string(arenas::kLastStage - arenas::kFirstStage + 1) + " extra arenas");
        continue;
      }
      const auto t0 = std::chrono::steady_clock::now();
      try {
        fs::remove(file_of(stage), ec);
        if (!fs::is_regular_file(a.folder / "arena.obj")) throw Failure("its folder has no arena.obj");
        BuildArena(a.folder, a.settings, a.base, stage, file_of(stage));
      } catch (const std::exception& e) {
        fs::remove(file_of(stage), ec);
        std::string why = e.what();
        std::replace(why.begin(), why.end(), '\n', ' ');
        now[a.key] = "- " + why;
        AddNotice(a.name + " not loaded: " + why);
        continue;
      }
      a.stage = stage;
      taken.insert(stage);
      REXLOG_INFO("[mods] arena {} made in {} ms", a.name,
                  std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count());
    }
    now[a.key] = std::to_string(a.stage);
    made.push_back(std::move(a));
  }
  for (int stage = arenas::kFirstStage; stage <= arenas::kLastStage; ++stage)
    if (taken.count(stage) == 0) fs::remove(file_of(stage), ec);

  // the signs, made again when the set of arenas or the add-ons changed
  const fs::path addon = AddonFolder(user), signs = files / kLogoFile;
  std::string signs_key = "signs 2 " + Utf8(addon);
  for (const Arena& a : made) signs_key += " " + a.key + ":" + std::to_string(a.stage);
  signs_key = Hash(signs_key);
  bool have_signs = false;
  if (made.empty()) {
    fs::remove(signs, ec);
  } else {
    const auto it = before.find("signs");
    have_signs = it != before.end() && it->second == signs_key && fs::is_regular_file(signs);
    if (!have_signs) {
      try {
        WriteSigns(made, paths.game_data_root, addon, signs);
        have_signs = true;
      } catch (const std::exception& e) {
        fs::remove(signs, ec);
        REXLOG_WARN("[mods] arenas have no signs of their own: {}", e.what());
      }
    }
    if (have_signs) now["signs"] = signs_key;
  }
  std::string text;
  for (const auto& [key, value] : now) text += key + " " + value + "\n";
  std::string old;
  for (const auto& [key, value] : before) old += key + " " + value + "\n";
  if (text != old) {
    fs::remove(root / "arenas.txt", ec);
    archive::write_file(root / "arenas.txt", Bytes(text.begin(), text.end()));
  }
  std::vector<int> stages;
  for (const Arena& a : made) {
    stages.push_back(a.stage);
    achievements::NameArena(a.stage, a.name);
    LeagueArenaIs(a.name, a.stage);
    REXLOG_INFO("[mods] arena {} is stage {}", a.name, a.stage);
  }
  if (!made.empty()) paths.update_data_root = root;
  arenas::SetInstalled(stages, have_signs);
}

}  // namespace

void InstallArenas(rex::PathConfig& paths, const std::vector<fs::path>& places) {
  try {
    InstallFound(paths, places);
  } catch (const std::exception& e) {
    AddNotice(std::string("Arenas not loaded: ") + e.what());
  }
}

}  // namespace realsteel::mods
