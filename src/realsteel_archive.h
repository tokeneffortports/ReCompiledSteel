// realsteel - the game's archives: EPAC files, PACH containers, BPE blocks and
// the index files (a port of tools/pac/paclib.py). Used by the mod builders.
#pragma once

#include "realsteel_model.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace realsteel::mods::archive {

namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;

struct Failure : std::runtime_error {
  using std::runtime_error::runtime_error;
};

// --- little helpers --------------------------------------------------------

inline uint32_t le32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (uint32_t(p[3]) << 24); }
inline uint16_t le16(const uint8_t* p) { return uint16_t(p[0] | (p[1] << 8)); }
inline void put_le32(uint8_t* p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
inline void put_le16(uint8_t* p, uint32_t v) { p[0] = v; p[1] = v >> 8; }
inline uint32_t be32(const uint8_t* p) { return (uint32_t(p[0]) << 24) | (p[1] << 16) | (p[2] << 8) | p[3]; }
inline void put_be32(uint8_t* p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
inline void app_le32(Bytes& b, uint32_t v) { uint8_t t[4]; put_le32(t, v); b.insert(b.end(), t, t + 4); }
inline void app_le16(Bytes& b, uint32_t v) { uint8_t t[2]; put_le16(t, v); b.insert(b.end(), t, t + 2); }
inline void app_be32(Bytes& b, uint32_t v) { b.insert(b.end(), {uint8_t(v >> 24), uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v)}); }
inline void app_be16(Bytes& b, uint32_t v) { b.insert(b.end(), {uint8_t(v >> 8), uint8_t(v)}); }
inline void app(Bytes& b, const Bytes& o) { b.insert(b.end(), o.begin(), o.end()); }
inline void app(Bytes& b, const std::string& s) { b.insert(b.end(), s.begin(), s.end()); }
inline void pad_to(Bytes& b, size_t align) { while (b.size() % align) b.push_back(0); }

inline Bytes read_file(const fs::path& path) {
  std::ifstream f(path, std::ios::binary);
  if (!f) throw Failure("cannot read " + mods::model::Utf8(path));
  return Bytes(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

inline void write_file(const fs::path& path, const Bytes& data) {
  fs::create_directories(path.parent_path());
  std::ofstream f(path, std::ios::binary);
  if (!f) throw Failure("cannot write " + mods::model::Utf8(path));
  f.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
}

inline std::string hex4(uint32_t v) {
  char b[8];
  std::snprintf(b, sizeof(b), "%04X", v);
  return b;
}

inline std::string hex3(uint32_t v) {
  char b[8];
  std::snprintf(b, sizeof(b), "%03X", v);
  return b;
}

// --- BPE blocks ------------------------------------------------------------

inline bool is_bpe(const Bytes& d) { return d.size() >= 16 && std::memcmp(d.data(), "BPE ", 4) == 0; }

// Philip Gage's byte-pair encoding as the game stores it (tools/pac/yukes_bpe.py).
inline Bytes bpe_decode(const Bytes& d) {
  const uint32_t csize = le32(&d[8]), usize = le32(&d[12]);
  const uint8_t* src = d.data() + 16;
  const size_t n = std::min<size_t>(csize, d.size() - 16);
  Bytes out;
  out.reserve(usize);
  size_t p = 0;
  while (p < n && out.size() < usize) {
    uint8_t left[256], right[256] = {0};
    for (int i = 0; i < 256; ++i) left[i] = uint8_t(i);
    int count = src[p++];
    int c = 0;
    while (true) {
      if (count > 127) {
        c += count - 127;
        count = 0;
      }
      if (c == 256) break;
      for (int k = 0; k <= count; ++k) {
        if (p >= n) throw Failure("bad BPE block");
        left[c] = src[p++];
        if (c != left[c]) right[c] = src[p++];
        ++c;
      }
      if (c == 256) break;
      count = src[p++];
    }
    const size_t size = src[p] | (src[p + 1] << 8);
    p += 2;
    const size_t end = p + size;
    std::vector<uint8_t> stack;
    while (true) {
      int ch;
      if (!stack.empty()) {
        ch = stack.back();
        stack.pop_back();
      } else if (p < end) {
        ch = src[p++];
      } else {
        break;
      }
      if (ch == left[ch]) {
        out.push_back(uint8_t(ch));
      } else {
        stack.push_back(right[ch]);
        stack.push_back(left[ch]);
      }
    }
  }
  out.resize(std::min<size_t>(out.size(), usize));
  return out;
}

// A BPE block with identity tables: no compression, but the game's reader
// accepts it (paclib.bpe_store).
inline Bytes bpe_store(const Bytes& data) {
  Bytes body;
  for (size_t i = 0; i < data.size(); i += 0x1000) {
    const size_t n = std::min<size_t>(0x1000, data.size() - i);
    body.insert(body.end(), {0xFF, 0x80, 0xFE});
    app_le16(body, uint32_t(n));
    body.insert(body.end(), data.begin() + i, data.begin() + i + n);
  }
  Bytes out;
  app(out, std::string("BPE "));
  app_le32(out, 0x100);
  app_le32(out, uint32_t(body.size()));
  app_le32(out, uint32_t(data.size()));
  app(out, body);
  return out;
}

// --- PACH trees ------------------------------------------------------------

struct Node {
  std::string name;              // entry name (EPAC) or %04X item id (PACH)
  Bytes raw;                     // as stored in the parent
  bool packed = false;           // raw is a BPE block
  Bytes data;                    // decoded
  bool has_children = false;
  std::vector<std::unique_ptr<Node>> children;
  size_t align = 16;             // item alignment inside the container
  bool dirty = false;
  Node* parent = nullptr;
  uint32_t sector = 0, units = 0;  // where Archive::save put it

  explicit Node(std::string n, Bytes r) : name(std::move(n)), raw(std::move(r)) {
    packed = is_bpe(raw);
    data = packed ? bpe_decode(raw) : raw;
    parse_children();
  }

  void parse_children() {
    has_children = false;
    children.clear();
    if (data.size() < 8 || std::memcmp(data.data(), "PACH", 4) != 0) return;
    const uint32_t count = le32(&data[4]);
    const size_t base = 8 + size_t(count) * 12;
    if (count > 0x4000 || base > data.size()) return;
    std::vector<std::unique_ptr<Node>> items;
    size_t a = 16;
    for (uint32_t i = 0; i < count; ++i) {
      const uint32_t id = le32(&data[8 + i * 12]), off = le32(&data[12 + i * 12]), size = le32(&data[16 + i * 12]);
      if (base + size_t(off) + size > data.size()) return;
      if ((base + off) % 16) a = 4;
      items.push_back(std::make_unique<Node>(hex4(id), Bytes(data.begin() + base + off, data.begin() + base + off + size)));
    }
    has_children = true;
    align = a;
    children = std::move(items);
    for (auto& c : children) c->parent = this;
  }

  void touch() {
    for (Node* n = this; n != nullptr; n = n->parent) n->dirty = true;
  }

  void set_data(Bytes d) {
    data = std::move(d);
    has_children = false;
    children.clear();
    touch();
  }

  Node* child(const std::string& n) {
    for (auto& c : children)
      if (c->name == n) return c.get();
    return nullptr;
  }

  Bytes build_data() {
    if (!has_children) return data;
    Bytes table, body;
    const size_t base = 8 + children.size() * 12;
    for (auto& c : children) {
      Bytes r = c->build();
      while ((base + body.size()) % align) body.push_back(0);
      app_le32(table, uint32_t(std::strtoul(c->name.c_str(), nullptr, 16)));
      app_le32(table, uint32_t(body.size()));
      app_le32(table, uint32_t(r.size()));
      app(body, r);
    }
    Bytes out;
    app(out, std::string("PACH"));
    app_le32(out, uint32_t(children.size()));
    app(out, table);
    app(out, body);
    return out;
  }

  Bytes build() {
    if (!dirty) return raw;
    Bytes d = build_data();
    return packed ? bpe_store(d) : d;
  }

  template <typename F>
  void walk(F&& f) {
    f(*this);
    for (auto& c : children) c->walk(f);
  }
};

// --- EPAC archives ---------------------------------------------------------

constexpr size_t kDataStart = 0x4000;

struct Group {
  std::string name;  // 4 characters
  std::vector<std::unique_ptr<Node>> nodes;
};

struct Archive {
  std::vector<Group> groups;
  uint32_t kind = 7;
  Bytes trailer;

  explicit Archive(const fs::path& path) {
    Bytes d = read_file(path);
    if (d.size() < kDataStart || std::memcmp(d.data(), "EPAC", 4) != 0) throw Failure("not an EPAC archive: " + mods::model::Utf8(path));
    const uint32_t dir_size = le32(&d[4]), data_size = le32(&d[8]);
    kind = le32(&d[12]);
    trailer.assign(d.begin() + std::min(d.size(), kDataStart + size_t(data_size)), d.end());
    size_t off = 0x800;
    const size_t end = 0x800 + dir_size;
    while (off < end) {
      Group g;
      g.name.assign(reinterpret_cast<const char*>(&d[off]), 4);
      const uint32_t words = le32(&d[off + 4]);
      off += 12;
      for (uint32_t i = 0; i < words / 3; ++i) {
        std::string name(reinterpret_cast<const char*>(&d[off]), 4);
        const uint32_t sector = le32(&d[off + 4]), size = le32(&d[off + 8]);
        const size_t start = kDataStart + size_t(sector) * 0x800;
        if (start + size_t(size) * 0x100 > d.size()) throw Failure("truncated archive: " + mods::model::Utf8(path));
        g.nodes.push_back(std::make_unique<Node>(name, Bytes(d.begin() + start, d.begin() + start + size_t(size) * 0x100)));
        off += 12;
      }
      groups.push_back(std::move(g));
    }
  }

  Group* group(const std::string& name) {
    for (auto& g : groups) {
      std::string n = g.name;
      while (!n.empty() && n.back() == ' ') n.pop_back();
      if (n == name) return &g;
    }
    return nullptr;
  }

  // "/BATS/INIT/001D/0003/0001"
  Node* find(const std::string& path) {
    std::vector<std::string> parts;
    std::stringstream ss(path);
    std::string item;
    while (std::getline(ss, item, '/'))
      if (!item.empty()) parts.push_back(item);
    if (parts.size() < 2) return nullptr;
    Group* g = group(parts[0]);
    if (g == nullptr) return nullptr;
    Node* node = nullptr;
    for (auto& n : g->nodes) {
      std::string name = n->name;
      while (!name.empty() && name.back() == ' ') name.pop_back();
      if (name == parts[1]) node = n.get();
    }
    for (size_t i = 2; node != nullptr && i < parts.size(); ++i) node = node->child(parts[i]);
    return node;
  }

  Bytes save(const fs::path& path) {
    Bytes directory, body;
    for (auto& g : groups) {
      app(directory, g.name);
      app_le32(directory, uint32_t(g.nodes.size() * 3));
      app_le32(directory, 0);
      for (auto& n : g.nodes) {
        Bytes raw = n->build();
        pad_to(raw, 0x100);
        n->sector = uint32_t(body.size() / 0x800);
        n->units = uint32_t(raw.size() / 0x100);
        app(directory, n->name);
        app_le32(directory, n->sector);
        app_le32(directory, n->units);
        app(body, raw);
        pad_to(body, 0x800);
      }
    }
    if (directory.size() > kDataStart - 0x800) throw Failure("archive directory too large");
    Bytes out;
    app(out, std::string("EPAC"));
    app_le32(out, uint32_t(directory.size()));
    app_le32(out, uint32_t(body.size()));
    app_le32(out, kind);
    out.resize(0x800, 0);
    app(out, directory);
    out.resize(kDataStart, 0);
    app(out, body);
    app(out, trailer);
    write_file(path, out);
    return out;
  }

  // Its section of an index file (after save).
  Bytes index_section() const {
    Bytes out;
    for (auto& g : groups) {
      app(out, g.name);
      app_be32(out, uint32_t(g.nodes.size() * 3) << 20);
      app_be32(out, 0);
      for (auto& n : g.nodes) {
        app(out, n->name);
        app_be32(out, n->sector);
        app_be32(out, n->units);
      }
    }
    return out;
  }
};

// --- index files (catalog_hd.arc / catalog_sd.arc) --------------------------

inline std::vector<Bytes> arc_sections(const Bytes& d) {
  if (d.size() < 4 || d[0] != 0xFF || d[1] != 0 || d[2] != 0 || d[3] != 0) throw Failure("bad index file");
  std::vector<Bytes> sections;
  size_t pos = 4, start = 4;
  while (pos + 4 <= d.size()) {
    if (d[pos] == 0xFF && d[pos + 1] == 0xFF) {
      sections.emplace_back(d.begin() + start, d.begin() + pos);
      if (d[pos + 2] == 0xFF && d[pos + 3] == 0xFF) return sections;
      pos += 4;
      start = pos;
      continue;
    }
    const uint32_t head = be32(&d[pos + 4]);
    const size_t name_len = (head & 0x1000) ? 8 : 4;
    pos += 12 + size_t(head >> 20) / (2 + name_len / 4) * (name_len + 8);
  }
  sections.emplace_back(d.begin() + start, d.begin() + std::min(pos, d.size()));
  return sections;
}

inline Bytes arc_join(const std::vector<Bytes>& sections) {
  Bytes out = {0xFF, 0, 0, 0};
  for (size_t i = 0; i < sections.size(); ++i) {
    if (i) {
      app_be16(out, 0xFFFF);
      app_be16(out, uint32_t(i));
    }
    app(out, sections[i]);
  }
  out.insert(out.end(), {0xFF, 0xFF, 0xFF, 0xFF});
  return out;
}

}  // namespace realsteel::mods::archive
