// realsteel - mod robots built by the game from their source files. See the header.
//
// Check against the Python reference: start the game with the environment
// variable REALSTEEL_MODS_DUMP=<folder>; every part file made here is also
// written there as <robot>/ed<slot>_<kind>_<item>.bin, the names
// robot_folder.py build uses, so a binary compare with its output works.

#include "realsteel_mods_build.h"

#include "realsteel_model.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <numeric>
#include <set>
#include <stdexcept>
#include <unordered_map>

#include <rex/logging.h>

namespace realsteel::mods {
namespace {

using namespace model;

// --- PNG (8-bit, not interlaced) -> RGB, as pngio.read_png -----------------------

struct Image {
  int w = 0, h = 0;
  Bytes rgb;   // h * w * 3, top row first
  const uint8_t* at(int x, int y) const { return &rgb[(size_t(y) * w + x) * 3]; }
};

Image read_png(const fs::path& path) {
  const RgbaImage src = read_png_rgba(path);
  Image img;
  img.w = src.w;
  img.h = src.h;
  img.rgb.resize(size_t(img.w) * img.h * 3);
  for (size_t i = 0; i < size_t(img.w) * img.h; ++i) std::memcpy(&img.rgb[i * 3], &src.px[i * 4], 3);
  return img;
}

Image resize_nearest(const Image& img, int w, int h) {
  Image out;
  out.w = w;
  out.h = h;
  out.rgb.resize(size_t(w) * h * 3);
  for (int y = 0; y < h; ++y) {
    const int sy = int(int64_t(y) * img.h / h);
    for (int x = 0; x < w; ++x) {
      const int sx = int(int64_t(x) * img.w / w);
      std::memcpy(&out.rgb[(size_t(y) * w + x) * 3], img.at(sx, sy), 3);
    }
  }
  return out;
}

// pngio.resize: averages down by whole multiples (rounding half to even, as
// numpy's rint), otherwise nearest.
Image resize(const Image& img, int w, int h) {
  if (img.w == w && img.h == h) return img;
  if (img.w % w != 0 || img.h % h != 0) return resize_nearest(img, w, h);
  const int fx = img.w / w, fy = img.h / h;
  Image out;
  out.w = w;
  out.h = h;
  out.rgb.resize(size_t(w) * h * 3);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x)
      for (int c = 0; c < 3; ++c) {
        int sum = 0;
        for (int j = 0; j < fy; ++j)
          for (int i = 0; i < fx; ++i) sum += img.at(x * fx + i, y * fy + j)[c];
        const float mean = float(sum) / float(fx * fy);
        out.rgb[(size_t(y) * w + x) * 3 + c] = uint8_t(std::nearbyint(mean));
      }
  return out;
}

// pngio.quantize: up to |most| (256) colours as they are; more are binned at 5 bits a
// channel, the |most| fullest bins become the palette (ties: lower bin first)
// and every bin takes its nearest palette colour.
void quantize(const Image& img, std::vector<std::array<uint8_t, 3>>& palette, Bytes& index, size_t most = 256) {
  const size_t n = size_t(img.w) * img.h;
  std::vector<uint32_t> keys(n);
  for (size_t i = 0; i < n; ++i) {
    const uint8_t* p = &img.rgb[i * 3];
    keys[i] = (uint32_t(p[0]) << 16) | (uint32_t(p[1]) << 8) | p[2];
  }
  std::vector<uint32_t> uniq = keys;
  std::sort(uniq.begin(), uniq.end());
  uniq.erase(std::unique(uniq.begin(), uniq.end()), uniq.end());
  index.resize(n);
  palette.clear();
  if (uniq.size() <= most) {
    for (uint32_t k : uniq) palette.push_back({uint8_t(k >> 16), uint8_t(k >> 8), uint8_t(k)});
    for (size_t i = 0; i < n; ++i)
      index[i] = uint8_t(std::lower_bound(uniq.begin(), uniq.end(), keys[i]) - uniq.begin());
    return;
  }
  std::vector<uint32_t> coarse(n);
  for (size_t i = 0; i < n; ++i) {
    const uint8_t* p = &img.rgb[i * 3];
    coarse[i] = (uint32_t(p[0] >> 3) << 10) | (uint32_t(p[1] >> 3) << 5) | uint32_t(p[2] >> 3);
  }
  std::vector<uint32_t> bins = coarse;
  std::sort(bins.begin(), bins.end());
  bins.erase(std::unique(bins.begin(), bins.end()), bins.end());
  std::vector<int64_t> counts(bins.size(), 0);
  std::vector<std::array<double, 3>> sums(bins.size(), {0.0, 0.0, 0.0});
  std::vector<uint32_t> binv(n);
  for (size_t i = 0; i < n; ++i) {
    const uint32_t b = uint32_t(std::lower_bound(bins.begin(), bins.end(), coarse[i]) - bins.begin());
    binv[i] = b;
    counts[b]++;
    const uint8_t* p = &img.rgb[i * 3];
    for (int c = 0; c < 3; ++c) sums[b][c] += p[c];
  }
  std::vector<uint32_t> order(bins.size());
  std::iota(order.begin(), order.end(), 0u);
  std::stable_sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) { return counts[a] > counts[b]; });
  const size_t colours = std::min<size_t>(most, order.size());
  std::vector<std::array<int, 3>> pal(colours);
  for (size_t k = 0; k < colours; ++k)
    for (int c = 0; c < 3; ++c) pal[k][c] = int(std::nearbyint(sums[order[k]][c] / double(counts[order[k]])));
  std::vector<uint8_t> nearest(bins.size());
  for (size_t b = 0; b < bins.size(); ++b) {
    double centre[3];
    for (int c = 0; c < 3; ++c) centre[c] = sums[b][c] / double(counts[b]);
    double best = 0.0;
    size_t best_k = 0;
    for (size_t k = 0; k < colours; ++k) {
      double dist = 0.0;
      for (int c = 0; c < 3; ++c) {
        const double d = centre[c] - double(pal[k][c]);
        dist += d * d;
      }
      if (k == 0 || dist < best) {
        best = dist;
        best_k = k;
      }
    }
    nearest[b] = uint8_t(best_k);
  }
  for (const auto& p : pal) palette.push_back({uint8_t(p[0]), uint8_t(p[1]), uint8_t(p[2])});
  for (size_t i = 0; i < n; ++i) index[i] = nearest[binv[i]];
}

// A TGA like the template (the stock texture) but w x h (robot_folder.tga).
Bytes tga(const Bytes& tmpl, int w, int h, const Bytes& pixels, const Bytes* palette) {
  if (tmpl.size() < 18) throw BuildError("damaged base texture");
  Bytes out(tmpl.begin(), tmpl.begin() + 18);
  out[12] = uint8_t(w);
  out[13] = uint8_t(w >> 8);
  out[14] = uint8_t(h);
  out[15] = uint8_t(h >> 8);
  if (palette != nullptr) {
    out.insert(out.end(), palette->begin(), palette->end());
    out.insert(out.end(), pixels.begin(), pixels.end());
    return out;
  }
  const size_t old_w = tmpl[12] | (tmpl[13] << 8), old_h = tmpl[14] | (tmpl[15] << 8);
  out.insert(out.end(), pixels.begin(), pixels.end());
  const size_t tail = 18 + old_w * old_h * 4;
  if (tail < tmpl.size()) out.insert(out.end(), tmpl.begin() + tail, tmpl.end());
  return out;
}

// --- the folder's models (robot_folder.read_obj / read_weights) -------------------

struct PartDef {
  const char* name;
  int slot;
  std::vector<std::pair<const char*, uint32_t>> groups;   // group -> bone
  std::array<double, 4> rect;                              // where its texture sits (comet_robot.SLOTS)
};

const std::vector<PartDef>& part_defs() {
  static const std::vector<PartDef> kParts = {
      {"body", 1, {{"chest", 3}, {"abdomen", 2}, {"hips", 1}}, {0.0, 0.5, 1.0, 0.5}},
      {"legs", 2, {{"thigh_l", 26}, {"shin_l", 27}, {"foot_l", 28}, {"toe_l", 29},
                   {"thigh_r", 30}, {"shin_r", 31}, {"foot_r", 32}, {"toe_r", 33}}, {0.0, 0.5, 1.0, 0.5}},
      {"head", 3, {{"head", 5}}, {0.0, 0.0, 0.5, 0.5}},
      {"arm_l", 4, {{"upper", 11}, {"forearm", 13}}, {0.5, 0.0, 0.5, 0.5}},
      {"arm_r", 5, {{"upper", 19}, {"forearm", 21}}, {0.0, 0.0, 0.5, 0.5}},
      {"fist_l", 6, {{"fist", 14}}, {0.5, 0.0, 0.5, 0.25}},
      {"fist_r", 7, {{"fist", 22}}, {0.5, 0.25, 0.5, 0.25}},
  };
  return kParts;
}

using Weights = std::vector<std::pair<uint32_t, double>>;

struct Corner {
  std::array<double, 3> pos{}, normal{};
  double u = 0.0, v = 0.0;    // v measured from the top of the texture
  int blend = -1;             // index into Part::blends, -1 = rigid
};

struct Face {
  std::array<Corner, 4> c;
  int n = 0;
  int area = -1;              // see area_of
};

// The garage's Designer paints a part in up to four areas, and a mesh says
// which one it is in by its group number: the part's first number + 0 to 3,
// or + 4 for what is never painted. A creator picks it with the face's
// material: area_1 to area_4, area_none (anything after that, such as
// ".001", is fine). A part without any is all one area; in a part with some,
// the faces without one are never painted.
//
// The paint itself goes by the colour texture: each area has its own range of
// the 256 palette entries (kAreaLast, as in the game's own parts), the entries
// after the last one are never painted.
int area_of(const std::string& material) {
  static const std::pair<const char*, int> kAreas[] = {{"area_1", 0}, {"area_2", 1}, {"area_3", 2}, {"area_4", 3}, {"area_none", 4}};
  for (const auto& [name, area] : kAreas) {
    const std::string n = name;
    if (material.rfind(n, 0) == 0 && (material.size() == n.size() || !std::isalnum(uint8_t(material[n.size()])))) return area;
  }
  return -1;
}
constexpr uint32_t kFirstArea[8] = {0, 0, 7, 14, 24, 31, 38, 45};   // by slot
constexpr int kNeverPainted = 4;
constexpr uint8_t kAreaLast[5][4] = {{}, {0x7F}, {0x5F, 0xBF}, {0x4F, 0x8F, 0xCF}, {0x3F, 0x6F, 0x9F, 0xCF}};   // by number of areas

std::string lower(std::string s) {
  for (char& c : s) c = char(std::tolower(uint8_t(c)));
  return s;
}

std::vector<std::string> split_ws(const std::string& line) {
  std::vector<std::string> out;
  size_t i = 0;
  while (i < line.size()) {
    while (i < line.size() && std::isspace(uint8_t(line[i]))) ++i;
    const size_t start = i;
    while (i < line.size() && !std::isspace(uint8_t(line[i]))) ++i;
    if (i > start) out.push_back(line.substr(start, i - start));
  }
  return out;
}

double to_double(const std::string& s, bool& ok) {
  char* end = nullptr;
  const double v = std::strtod(s.c_str(), &end);
  ok = end != s.c_str() && *end == 0;
  return v;
}

}  // namespace

struct RobotSource::Part {
  const PartDef* def = nullptr;
  std::vector<std::pair<uint32_t, std::vector<Face>>> faces;   // by bone, in the file's order
  std::vector<Weights> blends;
  std::map<std::string, std::optional<Image>> images;          // role -> picture (loaded on first use)
  int areas = 0;                                               // how many its materials name, 0: none, all is one

  // Once all faces are read: areas numbered from 0 without gaps, as the
  // Designer lists them.
  void SortAreas() {
    std::set<int> used;
    for (const auto& [bone, list] : faces)
      for (const Face& f : list)
        if (f.area >= 0 && f.area < kNeverPainted) used.insert(f.area);
    bool named = !used.empty();
    for (const auto& [bone, list] : faces)
      for (const Face& f : list) named = named || f.area == kNeverPainted;
    areas = int(used.size());
    for (auto& [bone, list] : faces)
      for (Face& f : list) {
        if (!named) f.area = 0;
        else if (f.area < 0 || f.area >= kNeverPainted) f.area = kNeverPainted;
        else f.area = int(std::distance(used.begin(), used.find(f.area)));
      }
    plain = !named;
  }
  bool plain = true;

  // Which area each pixel of its w x h colour texture belongs to, from the
  // faces that show it; the pixels between them go with the nearest.
  std::vector<int8_t> AreaMap(int w, int h) const {
    std::vector<int8_t> map(size_t(w) * h, -1);
    for (const auto& [bone, list] : faces)
      for (const Face& f : list)
        for (int t = 2; t < f.n; ++t) {
          const Corner* c[3] = {&f.c[0], &f.c[t - 1], &f.c[t]};
          double x[3], y[3];
          for (int k = 0; k < 3; ++k) x[k] = c[k]->u * w - .5, y[k] = c[k]->v * h - .5;
          const double size = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
          if (std::abs(size) < 1e-9) continue;
          const int x0 = std::max(0, int(std::floor(std::min({x[0], x[1], x[2]})))), x1 = std::min(w - 1, int(std::ceil(std::max({x[0], x[1], x[2]}))));
          const int y0 = std::max(0, int(std::floor(std::min({y[0], y[1], y[2]})))), y1 = std::min(h - 1, int(std::ceil(std::max({y[0], y[1], y[2]}))));
          for (int py = y0; py <= y1; ++py)
            for (int px = x0; px <= x1; ++px) {
              const double a = ((x[1] - px) * (y[2] - py) - (x[2] - px) * (y[1] - py)) / size;
              const double b = ((x[2] - px) * (y[0] - py) - (x[0] - px) * (y[2] - py)) / size;
              if (a >= -1e-6 && b >= -1e-6 && a + b <= 1 + 1e-6) map[size_t(py) * w + px] = int8_t(f.area);
            }
        }
    std::vector<uint32_t> edge;
    for (uint32_t i = 0; i < map.size(); ++i)
      if (map[i] >= 0) edge.push_back(i);
    if (edge.empty()) return std::vector<int8_t>(map.size(), int8_t(kNeverPainted));
    for (std::vector<uint32_t> next; !edge.empty(); edge.swap(next), next.clear())
      for (uint32_t i : edge) {
        const int px = int(i % uint32_t(w)), py = int(i / uint32_t(w));
        auto fill = [&](bool inside, uint32_t j) {
          if (inside && map[j] < 0) map[j] = map[i], next.push_back(j);
        };
        fill(px > 0, i - 1);
        fill(px + 1 < w, i + 1);
        fill(py > 0, i - uint32_t(w));
        fill(py + 1 < h, i + uint32_t(w));
      }
    return map;
  }
};

namespace {

// Lines of a text file (the OBJ / weights files can be large).
std::vector<std::string> read_lines(const fs::path& path) {
  const Bytes data = read_all(path);
  std::vector<std::string> lines;
  size_t start = 0;
  for (size_t i = 0; i <= data.size(); ++i) {
    if (i == data.size() || data[i] == '\n') {
      size_t end = i;
      if (end > start && data[end - 1] == '\r') --end;
      lines.emplace_back(reinterpret_cast<const char*>(data.data()) + start, end - start);
      start = i + 1;
    }
  }
  return lines;
}

}  // namespace

std::array<double, 4> PartTextureRect(int slot) {
  for (const PartDef& def : part_defs())
    if (def.slot == slot) return def.rect;
  return {0.0, 0.0, 1.0, 1.0};
}

RobotSource::RobotSource(fs::path folder) : folder_(std::move(folder)) {}
RobotSource::~RobotSource() = default;

bool RobotSource::HasSource(const fs::path& folder) { return fs::is_regular_file(folder / "body.obj"); }

std::vector<fs::path> RobotSource::SourceFiles(const fs::path& folder) {
  std::vector<fs::path> files;
  for (const PartDef& def : part_defs()) {
    for (const char* suffix : {".obj", "_weights.txt", "_diffuse.png", "_normal.png", "_gloss.png", "_ao.png", "_glow.png"}) {
      const fs::path p = folder / (std::string(def.name) + suffix);
      if (fs::is_regular_file(p)) files.push_back(p);
    }
  }
  if (fs::is_regular_file(folder / "skeleton_scale.txt")) files.push_back(folder / "skeleton_scale.txt");
  return files;
}

std::vector<std::string> RobotSource::Check() {
  std::vector<std::string> problems;
  parts_.clear();
  skeleton_scale_ = 1.0;
  if (fs::is_regular_file(folder_ / "skeleton_scale.txt")) {
    std::ifstream f(folder_ / "skeleton_scale.txt");
    std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    bool ok = false;
    std::string trimmed = text;
    while (!trimmed.empty() && std::isspace(uint8_t(trimmed.back()))) trimmed.pop_back();
    while (!trimmed.empty() && std::isspace(uint8_t(trimmed.front()))) trimmed.erase(trimmed.begin());
    const double s = to_double(trimmed, ok);
    if (!ok || !(s > 0.2 && s < 5.0)) problems.push_back("skeleton_scale.txt must hold one number (the robot's size)");
    else skeleton_scale_ = s;
  }
  for (const PartDef& def : part_defs()) {
    auto part = std::make_unique<Part>();
    part->def = &def;
    const std::string name = def.name;
    const fs::path obj = folder_ / (name + ".obj");
    if (!fs::is_regular_file(obj)) {
      problems.push_back(name + ".obj is missing");
      continue;
    }
    std::map<std::string, uint32_t> groups;
    for (const auto& [g, bone] : def.groups) groups[g] = bone;
    std::map<long long, int> blend_of;   // OBJ vertex number -> blends index
    std::vector<std::string> local;      // this file's problems (the first few are kept)
    try {
      const fs::path weights = folder_ / (name + "_weights.txt");
      if (fs::is_regular_file(weights)) {
        int number = 0;
        for (const std::string& raw : read_lines(weights)) {
          ++number;
          const std::vector<std::string> t = split_ws(raw.substr(0, raw.find('#')));
          if (t.empty()) continue;
          bool ok = t.size() >= 3 && (t.size() - 1) % 2 == 0;
          Weights pairs;
          double total = 0.0;
          long long vertex = 0;
          if (ok) {
            char* end = nullptr;
            vertex = std::strtoll(t[0].c_str(), &end, 10);
            ok = *end == 0;
          }
          for (size_t k = 1; ok && k + 1 < t.size(); k += 2) {
            const auto it = groups.find(lower(t[k]));
            const double w = to_double(t[k + 1], ok);
            if (it == groups.end()) ok = false;
            if (ok) {
              total += w;
              if (w > 0) pairs.push_back({it->second, w});
            }
          }
          if (!ok || t.size() > 9 || std::fabs(total - 1.0) > 0.01) {
            local.push_back(name + "_weights.txt line " + std::to_string(number) + ": expected <vertex> <group> <weight> ..., weights summing to 1");
            continue;
          }
          blend_of[vertex] = int(part->blends.size());
          part->blends.push_back(pairs);
        }
      }
      std::vector<std::array<double, 3>> verts, normals;
      std::vector<std::array<double, 2>> uvs;
      std::string group;
      bool have_group = false;
      int area = -1;
      int number = 0;
      for (const std::string& line : read_lines(obj)) {
        ++number;
        if (local.size() >= 20) break;
        const std::vector<std::string> t = split_ws(line);
        if (t.empty() || t[0][0] == '#') continue;
        bool ok = true;
        if (t[0] == "v" && t.size() >= 4) {
          verts.push_back({to_double(t[1], ok), to_double(t[2], ok), to_double(t[3], ok)});
        } else if (t[0] == "vt" && t.size() >= 3) {
          uvs.push_back({to_double(t[1], ok), to_double(t[2], ok)});
        } else if (t[0] == "vn" && t.size() >= 4) {
          normals.push_back({to_double(t[1], ok), to_double(t[2], ok), to_double(t[3], ok)});
        } else if (t[0] == "g" || t[0] == "o") {
          group = t.size() > 1 ? lower(t[1]) : std::string();
          have_group = t.size() > 1;
          // tolerate exporter decorations such as "chest_Mesh.001"
          std::string best;
          for (const auto& [g, bone] : groups)
            if (group == g || group.rfind(g + "_", 0) == 0 || group.rfind(g + ".", 0) == 0)
              if (g.size() > best.size()) best = g;
          if (!best.empty()) group = best;
        } else if (t[0] == "usemtl") {
          area = t.size() > 1 ? area_of(lower(t[1])) : -1;
        } else if (t[0] == "f") {
          const auto gi = groups.find(group);
          if (!have_group || gi == groups.end()) {
            local.push_back(name + ".obj line " + std::to_string(number) + ": face in group '" + group + "' - not one of this part's groups");
            continue;
          }
          std::vector<Corner> corners;
          std::vector<bool> has_normal;
          bool bad = false;
          for (size_t k = 1; k < t.size() && !bad; ++k) {
            std::string idx[3];
            size_t part_no = 0;
            for (char c : t[k]) {
              if (c == '/') {
                if (++part_no > 2) break;
              } else {
                idx[part_no] += c;
              }
            }
            auto resolve = [](const std::string& s, size_t count) -> long long {
              const long long i = std::strtoll(s.c_str(), nullptr, 10);
              return i > 0 ? i - 1 : (i == 0 ? 0 : (long long)count + i);
            };
            long long vi = std::strtoll(idx[0].c_str(), nullptr, 10);
            vi = vi > 0 ? vi : (long long)verts.size() + 1 + vi;
            if (vi < 1 || vi > (long long)verts.size()) {
              local.push_back(name + ".obj line " + std::to_string(number) + ": bad vertex number");
              bad = true;
              break;
            }
            if (idx[1].empty()) {
              local.push_back(name + ".obj line " + std::to_string(number) + ": face corner without a texture coordinate");
              bad = true;
              break;
            }
            const long long ti = resolve(idx[1], uvs.size());
            if (ti < 0 || ti >= (long long)uvs.size()) {
              local.push_back(name + ".obj line " + std::to_string(number) + ": bad texture coordinate number");
              bad = true;
              break;
            }
            Corner c;
            c.pos = verts[size_t(vi - 1)];
            c.u = uvs[size_t(ti)][0];
            c.v = uvs[size_t(ti)][1];
            bool hn = false;
            if (!idx[2].empty()) {
              const long long ni = resolve(idx[2], normals.size());
              if (ni >= 0 && ni < (long long)normals.size()) {
                c.normal = normals[size_t(ni)];
                hn = true;
              }
            }
            const auto bl = blend_of.find(vi);
            c.blend = bl == blend_of.end() ? -1 : bl->second;
            corners.push_back(c);
            has_normal.push_back(hn);
          }
          if (bad || corners.size() < 3) continue;
          // the face's own normal, for corners without one
          const auto& p0 = corners[0].pos;
          const auto& p1 = corners[1].pos;
          const auto& p2 = corners[2].pos;
          const double a[3] = {p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]};
          const double b[3] = {p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2]};
          double fn[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
          const double len = std::sqrt(fn[0] * fn[0] + fn[1] * fn[1] + fn[2] * fn[2]);
          if (len < 1e-12) continue;   // degenerate face: nothing to draw
          for (double& x : fn) x /= len;
          for (size_t k = 0; k < corners.size(); ++k) {
            Corner& c = corners[k];
            if (!(-0.001 <= c.u && c.u <= 1.001 && -0.001 <= c.v && c.v <= 1.001)) {
              char msg[160];
              std::snprintf(msg, sizeof(msg), ".obj line %d: texture coordinate %.3f, %.3f outside 0..1", number, c.u, c.v);
              local.push_back(name + msg);
            }
            if (!has_normal[k]) c.normal = {fn[0], fn[1], fn[2]};
            c.u = std::min(1.0, std::max(0.0, c.u));
            c.v = 1 - std::min(1.0, std::max(0.0, c.v));
          }
          const uint32_t bone = gi->second;
          auto slot = std::find_if(part->faces.begin(), part->faces.end(), [&](const auto& e) { return e.first == bone; });
          if (slot == part->faces.end()) {
            part->faces.push_back({bone, {}});
            slot = part->faces.end() - 1;
          }
          if (corners.size() <= 4) {
            Face f;
            f.n = int(corners.size());
            f.area = area;
            for (size_t k = 0; k < corners.size(); ++k) f.c[k] = corners[k];
            slot->second.push_back(f);
          } else {   // n-gon: fan of triangles
            for (size_t k = 1; k + 1 < corners.size(); ++k) {
              Face f;
              f.n = 3;
              f.area = area;
              f.c[0] = corners[0];
              f.c[1] = corners[k];
              f.c[2] = corners[k + 1];
              slot->second.push_back(f);
            }
          }
        }
        if (!ok) local.push_back(name + ".obj line " + std::to_string(number) + ": not a number");
      }
    } catch (const std::exception& e) {
      local.push_back(e.what());
    }
    for (const auto& [bone, faces] : part->faces) {
      if (faces.size() > 20000) {
        std::string gname;
        for (const auto& [g, b] : def.groups)
          if (b == bone) gname = g;
        local.push_back(name + ".obj group " + gname + " has " + std::to_string(faces.size()) + " faces, the limit is 20000");
      }
    }
    if (part->faces.empty() && local.empty()) local.push_back(name + ".obj has no faces");
    if (!fs::is_regular_file(folder_ / (name + "_diffuse.png"))) local.push_back(name + "_diffuse.png is missing");
    if (local.size() > 20) local.resize(20);
    problems.insert(problems.end(), local.begin(), local.end());
    part->SortAreas();
    parts_[def.slot] = std::move(part);
  }
  return problems;
}

namespace {

// The vertex-sharing key of robot_folder.build: position, flipped normal,
// texture coordinate and weights, compared as numbers (so -0.0 == 0.0).
struct VertexKey {
  std::array<double, 8> v;
  Weights w;
  bool operator==(const VertexKey& o) const {
    if (w.size() != o.w.size()) return false;
    for (int i = 0; i < 8; ++i)
      if (!(v[i] == o.v[i])) return false;
    for (size_t i = 0; i < w.size(); ++i)
      if (w[i].first != o.w[i].first || !(w[i].second == o.w[i].second)) return false;
    return true;
  }
};
struct VertexKeyHash {
  size_t operator()(const VertexKey& k) const {
    size_t h = 1469598103934665603ull;
    auto mix = [&](double d) {
      if (d == 0.0) d = 0.0;   // -0.0 hashes as 0.0
      uint64_t u;
      std::memcpy(&u, &d, 8);
      h = (h ^ u) * 1099511628211ull;
    };
    for (double d : k.v) mix(d);
    for (const auto& [b, w] : k.w) {
      h = (h ^ b) * 1099511628211ull;
      mix(w);
    }
    return h;
  }
};

}  // namespace

std::array<uint8_t, 4> RobotSource::PaintAreas(int slot) const {
  std::array<uint8_t, 4> last{};
  const auto it = parts_.find(slot);
  if (it == parts_.end() || it->second->plain) last[0] = 0xFF;
  else std::copy(std::begin(kAreaLast[it->second->areas]), std::end(kAreaLast[it->second->areas]), last.begin());
  return last;
}

std::optional<Bytes> RobotSource::Build(int slot, char kind, uint32_t item, const Bytes& template_data) {
  auto it = parts_.find(slot);
  if (it == parts_.end()) return std::nullopt;
  Part& part = *it->second;
  const PartDef& def = *part.def;
  const double bones = skeleton_scale_;

  if (kind == 'M' && item == uint32_t(2000 + slot)) {
    const JModel model = parse_model(template_data);
    std::vector<MeshSpec> specs;
    std::set<int> areas;
    for (const auto& [bone, all_faces] : part.faces)
      for (const Face& f : all_faces) areas.insert(f.area);
    for (const int area : areas)   // the stock models have their meshes in this order too
    for (const auto& [bone, all_faces] : part.faces) {
      std::vector<const Face*> rigid, blended;
      for (const Face& f : all_faces) {
        if (f.area != area) continue;
        bool any = false;
        for (int k = 0; k < f.n; ++k) any = any || f.c[k].blend >= 0;
        (any ? blended : rigid).push_back(&f);
      }
      for (const std::vector<const Face*>* faces : {&rigid, &blended}) {
        if (faces->empty()) continue;
        std::vector<uint32_t> others;
        uint32_t entries = 1;
        for (const Face* f : *faces)
          for (int k = 0; k < f->n; ++k)
            if (f->c[k].blend >= 0) {
              const Weights& w = part.blends[f->c[k].blend];
              entries = std::max<uint32_t>(entries, uint32_t(w.size()));
              for (const auto& [b, x] : w)
                if (b != bone) others.push_back(b);
            }
        std::sort(others.begin(), others.end());
        others.erase(std::unique(others.begin(), others.end()), others.end());
        std::vector<uint32_t> mesh_bones = {bone};
        mesh_bones.insert(mesh_bones.end(), others.begin(), others.end());
        const JMesh* source = nullptr;
        if (entries == 1) {
          for (const JMesh& m : model.meshes)
            if (!source && m.bones.size() == 1 && m.bones[0] == bone && m.weights == 1) source = &m;
        } else {
          for (const JMesh& m : model.meshes)
            if (!source && m.weights == entries && std::find(m.bones.begin(), m.bones.end(), bone) != m.bones.end()) source = &m;
          for (const JMesh& m : model.meshes)
            if (!source && m.weights == entries) source = &m;
        }
        if (!source) {
          if (model.meshes.empty()) throw BuildError("damaged base model");
          source = &model.meshes[0];
        }
        MeshSpec* spec = nullptr;
        std::unordered_map<VertexKey, uint32_t, VertexKeyHash> index;
        for (const Face* f : *faces) {
          std::array<Corner, 4> corners;
          for (int k = 0; k < f->n; ++k) {
            corners[k] = f->c[k];
            corners[k].u = def.rect[0] + f->c[k].u * def.rect[2];
            corners[k].v = def.rect[1] + f->c[k].v * def.rect[3];
          }
          if (f->n == 3) corners[3] = corners[2];   // a triangle is a quad with a repeated corner
          if (spec == nullptr || spec->vertices.size() > 65000) {
            specs.emplace_back();
            spec = &specs.back();
            spec->tmpl = source;
            if (area >= 0) spec->group = int(kFirstArea[slot]) + area;
            spec->bones = mesh_bones;
            spec->weights = entries;
            index.clear();
          }
          uint32_t ids[4];
          for (int k = 0; k < 4; ++k) {
            const Corner& c = corners[k];
            VertexKey key;
            key.v = {c.pos[0], c.pos[1], c.pos[2], -c.normal[0], -c.normal[1], -c.normal[2], c.u, c.v};
            key.w = c.blend >= 0 ? part.blends[c.blend] : Weights{{bone, 1.0}};
            const auto found = index.find(key);
            if (found != index.end()) {
              ids[k] = found->second;
              continue;
            }
            const uint32_t id = uint32_t(spec->vertices.size());
            index.emplace(key, id);
            spec->vertices.push_back({key.v[0], key.v[1], key.v[2], key.v[3], key.v[4], key.v[5]});
            std::vector<std::pair<uint32_t, double>> entry;
            for (const auto& [b, w] : key.w) {
              const uint32_t pos = uint32_t(std::find(mesh_bones.begin(), mesh_bones.end(), b) - mesh_bones.begin());
              entry.push_back({pos << 24, w});
            }
            while (entry.size() < entries) entry.push_back({0xFFu << 24, 0.0});
            spec->vertex_weights.push_back(entry);
            spec->uvs.push_back({c.u, c.v});
            ids[k] = id;
          }
          const uint32_t a = ids[0], b = ids[1], c = ids[2], e = ids[3];
          for (uint32_t s : {a, a, b, e, c, c}) spec->strip.push_back(uint16_t(s));
        }
      }
    }
    const Bytes& td = template_data;
    if (8 + model.bone_table + 0x50 * size_t(model.bone_count) > td.size()) throw BuildError("damaged base model");
    Bytes bone_table(td.begin() + 8 + model.bone_table, td.begin() + 8 + model.bone_table + 0x50 * size_t(model.bone_count));
    if (bones != 1.0)
      for (uint32_t i = 0; i < model.bone_count; ++i)
        for (int k = 0; k < 3; ++k) {
          uint8_t* p = &bone_table[i * 0x50 + 16 + k * 4];
          put_bef(p, double(get_bef(p)) * bones);
        }
    return write_model(model, specs, bone_table);
  }

  if (kind == 'M' && item == uint32_t(2400 + slot)) {
    // the part's joint records: 20-byte entries (joint, bone, x, y, z) saying
    // where the neighbouring parts plug in - the sockets move with the skeleton
    Bytes data = template_data;
    for (size_t o = 0; o + 19 < data.size(); o += 20)
      for (int k = 0; k < 3; ++k) {
        uint8_t* p = &data[o + 8 + k * 4];
        put_lef(p, double(get_lef(p)) * bones);
      }
    return data;
  }

  if (kind != 'T') return std::nullopt;
  const char* role = nullptr;
  if (item == uint32_t(1000 + slot - 1)) role = "diffuse";
  else if (item == uint32_t(1100 + slot - 1)) role = "normal";
  else if (item == uint32_t(1400 + slot - 1)) role = "ao";
  else if (item == uint32_t(1600 + slot - 1)) role = "glow";
  if (role == nullptr) return std::nullopt;
  auto image = [&](const std::string& r) -> const Image* {
    auto found = part.images.find(r);
    if (found == part.images.end()) {
      const fs::path p = folder_ / (std::string(def.name) + "_" + r + ".png");
      std::optional<Image> img;
      if (fs::is_regular_file(p)) img = read_png(p);
      found = part.images.emplace(r, std::move(img)).first;
    }
    return found->second ? &*found->second : nullptr;
  };
  if (template_data.size() < 18) throw BuildError("damaged base texture");
  const int w = template_data[12] | (template_data[13] << 8), h = template_data[14] | (template_data[15] << 8);
  const std::string r = role;
  if (r == "diffuse") {
    const Image* diffuse = image("diffuse");
    if (!diffuse) throw BuildError(std::string(def.name) + "_diffuse.png is missing");
    std::vector<std::array<uint8_t, 3>> palette;
    Bytes index;
    if (part.plain) {
      quantize(resize_nearest(*diffuse, w, h), palette, index);
    } else {
      const Image picture = resize_nearest(*diffuse, w, h);
      const std::vector<int8_t> map = part.AreaMap(w, h);
      palette.assign(256, {0, 0, 0});
      index.assign(size_t(w) * h, 0);
      for (int range = 0; range <= part.areas; ++range) {
        const int area = range < part.areas ? range : kNeverPainted;
        const int first = range == 0 ? 0 : kAreaLast[part.areas][range - 1] + 1;
        const int last = area == kNeverPainted ? 255 : kAreaLast[part.areas][range];
        std::vector<uint32_t> at;
        for (uint32_t i = 0; i < map.size(); ++i)
          if (map[i] == area) at.push_back(i);
        if (at.empty()) continue;
        Image some;
        some.w = int(at.size());
        some.h = 1;
        some.rgb.resize(at.size() * 3);
        for (size_t i = 0; i < at.size(); ++i) std::memcpy(&some.rgb[i * 3], &picture.rgb[size_t(at[i]) * 3], 3);
        std::vector<std::array<uint8_t, 3>> colours;
        Bytes which;
        quantize(some, colours, which, size_t(last - first + 1));
        std::copy(colours.begin(), colours.end(), palette.begin() + first);
        for (size_t i = 0; i < at.size(); ++i) index[at[i]] = uint8_t(first + which[i]);
      }
    }
    Bytes table(1024, 0);
    for (size_t i = 0; i < palette.size(); ++i) {
      table[i * 4] = palette[i][2];
      table[i * 4 + 1] = palette[i][1];
      table[i * 4 + 2] = palette[i][0];
      table[i * 4 + 3] = 255;
    }
    Bytes rows(size_t(w) * h);
    for (int y = 0; y < h; ++y) std::memcpy(&rows[size_t(y) * w], &index[size_t(h - 1 - y) * w], size_t(w));
    return tga(template_data, w, h, rows, &table);
  }
  if (r == "ao") {
    Bytes shade(size_t(w) * h, 255);
    if (const Image* ao = image("ao")) {
      const Image s = resize(*ao, w, h);
      for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) shade[size_t(y) * w + x] = s.at(x, h - 1 - y)[0];
    }
    Bytes ramp;
    for (int i = 0; i < 256; ++i) ramp.insert(ramp.end(), {uint8_t(i), uint8_t(i), uint8_t(i), 255});
    return tga(template_data, w, h, shade, &ramp);
  }
  if (r == "normal") {
    // blue green red = the normal's z y x (green turned over), alpha = gloss
    Bytes px(size_t(w) * h * 4);
    for (size_t i = 0; i < size_t(w) * h; ++i) {
      px[i * 4] = 0xFF;
      px[i * 4 + 1] = 0x80;
      px[i * 4 + 2] = 0x80;
      px[i * 4 + 3] = 0x50;
    }
    if (const Image* normal = image("normal")) {
      const Image n = resize(*normal, w, h);
      for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
          const uint8_t* s = n.at(x, h - 1 - y);
          uint8_t* d = &px[(size_t(y) * w + x) * 4];
          d[0] = s[2];
          d[2] = s[0];
          d[1] = uint8_t(255 - s[1]);
        }
    }
    if (const Image* gloss = image("gloss")) {
      const Image g = resize(*gloss, w, h);
      for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) px[(size_t(y) * w + x) * 4 + 3] = g.at(x, h - 1 - y)[0];
    }
    return tga(template_data, w, h, px, nullptr);
  }
  // glow: the mask in red (the glow colour picked in the game)
  Bytes px(size_t(w) * h * 4, 0);
  if (const Image* glow = image("glow")) {
    const Image g = resize(*glow, w, h);
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x) {
        const uint8_t* s = g.at(x, h - 1 - y);
        px[(size_t(y) * w + x) * 4 + 2] = std::max(s[0], std::max(s[1], s[2]));
      }
  }
  return tga(template_data, w, h, px, nullptr);
}

}  // namespace realsteel::mods
