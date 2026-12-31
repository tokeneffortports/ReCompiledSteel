// realsteel - character-select pictures of mod fighters. See the header.
#include "realsteel_mods_portrait.h"

#include <algorithm>
#include <cmath>

#include "../tools/primport/primport_icons.h"
#include "realsteel_mods_build.h"
#include "realsteel_model.h"

namespace realsteel::mods {

namespace {

namespace pp = rs::primport;
using pp::operator+, pp::operator-, pp::operator*;

// The game's part textures: 8 bits with a palette or 32 bits, bottom row first.
pp::Image read_tga(const std::vector<uint8_t>& d) {
  pp::Image img;
  if (d.size() < 18) throw pp::Error("damaged part texture");
  const int w = d[12] | (d[13] << 8), h = d[14] | (d[15] << 8), bits = d[16];
  const size_t n = size_t(w) * h;
  const uint8_t* palette = d.data() + 18;
  const uint8_t* px = bits == 8 ? palette + 1024 : palette;
  if (w <= 0 || h <= 0 || (bits != 8 && bits != 32) || size_t(px - d.data()) + n * (bits / 8) > d.size())
    throw pp::Error("unknown part texture");
  img.w = w, img.h = h;
  img.px.resize(n * 4);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      const size_t i = size_t(h - 1 - y) * w + x;
      const uint8_t* s = bits == 8 ? palette + px[i] * 4 : px + i * 4;
      uint8_t* o = img.at(x, y);
      o[0] = s[2], o[1] = s[1], o[2] = s[0], o[3] = 255;
    }
  return img;
}

// Bones of one part's model by name, each placed on its parent's frame.
struct Frame {
  pp::Mat3 r;
  pp::Vec3 t{0, 0, 0};
};
Frame step(const Frame& f, const pp::Model& m, const char* name) {
  for (const pp::Bone& b : m.bones)
    if (b.name == name) return {f.r * pp::euler(b.rot[0], b.rot[1], b.rot[2]), f.t + f.r * b.pos};
  throw pp::Error(std::string("no bone ") + name);
}

pp::Image picture_of_parts(const std::map<int, PartFiles>& parts, uint32_t lights, int w, int h) {
  // Each part has its own space, in the direction of the robot's: the body's
  // and the legs' at the hips, the head's at the chest bone, an arm's at the
  // collar bone, a fist's at the forearm bone.
  std::map<int, pp::Model> models;
  for (const auto& [slot, files] : parts) models.emplace(slot, pp::Model(files.model));
  if (!models.count(1) || !models.count(3) || !models.count(4) || !models.count(5)) throw pp::Error("parts missing");
  const Frame chest = step(step(step({}, models.at(1), "root"), models.at(1), "koshi"), models.at(1), "mune");
  std::map<int, pp::Vec3> at = {{1, {0, 0, 0}}, {2, {0, 0, 0}}, {3, chest.t}};
  std::map<int, pp::Vec3> pivot;
  for (int side = 0; side < 2; ++side) {
    const std::string p = side == 0 ? "l_" : "r_";
    at[4 + side] = step(chest, models.at(1), (p + "sakotsu").c_str()).t;
    const Frame shoulder = step({}, models.at(4 + side), (p + "ninoude").c_str());
    pivot[4 + side] = pivot[6 + side] = at[4 + side] + shoulder.t;
    at[6 + side] = at[4 + side] + step(shoulder, models.at(4 + side), (p + "kote").c_str()).t;
  }
  std::vector<pp::RenderMesh> meshes;
  std::map<int, pp::Image> colour, glow;
  double top = 1e30, floor = -1e30;
  for (const auto& [slot, model] : models) {
    const PartFiles& files = parts.at(slot);
    colour[slot] = read_tga(files.colour);
    if (!files.glow.empty()) glow[slot] = read_tga(files.glow);
    const std::array<double, 4> rect = PartTextureRect(slot);
    // as standing in the menu: the arms a little out
    const double out = slot < 4 ? 0.0 : (slot % 2 == 0 ? -1 : 1) * 11 * 3.14159265358979 / 180;
    const pp::Mat3 turn = pp::euler(0, 0, out);
    for (const pp::Mesh& m : model.meshes) {
      std::vector<std::array<double, 6>> v;
      model.vertices(m, &v, nullptr);
      pp::RenderMesh r;
      for (const auto& p : v) {
        pp::Vec3 pos = pp::Vec3{p[0], p[1], p[2]} + at.at(slot), nrm = {p[3], p[4], p[5]};
        if (slot >= 4) pos = turn * (pos - pivot.at(slot)) + pivot.at(slot), nrm = turn * nrm;
        if (slot == 3) top = std::min(top, pos[1]);
        floor = std::max(floor, pos[1]);
        r.pos.push_back(pos);
        r.nrm.push_back(nrm);
      }
      for (const auto& uv : model.uvs(m)) r.uv.push_back({(uv[0] - rect[0]) / rect[2], (uv[1] - rect[1]) / rect[3]});
      r.tris = model.triangles(m);
      r.texture = &colour.at(slot);
      r.lights = {(lights >> 16 & 255) / 255.0, (lights >> 8 & 255) / 255.0, (lights & 255) / 255.0};
      r.glow = glow.count(slot) ? &glow.at(slot) : nullptr;
      if (r.uv.size() == r.pos.size()) meshes.push_back(std::move(r));
    }
  }
  if (meshes.empty() || floor <= top) throw pp::Error("nothing to draw");
  const double half_w = 0.17 * (floor - top), half_h = half_w * h / w;
  return pp::render(meshes, colour.begin()->second, nullptr, {0.0, top - 0.02 * (floor - top) + half_h, 0.0}, half_w, half_h, w, h,
                    0.35, -0.12, 3, 1.9);
}

// The middle of the author's picture, filling w x h.
pp::Image fitted(const model::RgbaImage& src, int w, int h) {
  pp::Image out;
  out.w = w, out.h = h;
  out.px.assign(size_t(w) * h * 4, 0);
  const double scale = std::min(double(src.w) / w, double(src.h) / h);
  const double x0 = (src.w - w * scale) / 2, y0 = (src.h - h * scale) / 2;
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      // the average of the pixels it covers, weighted by how solid they are
      const int xa = std::clamp(int(x0 + x * scale), 0, src.w - 1), xb = std::clamp(int(std::ceil(x0 + (x + 1) * scale)), xa + 1, src.w);
      const int ya = std::clamp(int(y0 + y * scale), 0, src.h - 1), yb = std::clamp(int(std::ceil(y0 + (y + 1) * scale)), ya + 1, src.h);
      double c[3] = {0, 0, 0}, a = 0;
      for (int sy = ya; sy < yb; ++sy)
        for (int sx = xa; sx < xb; ++sx) {
          const uint8_t* p = &src.px[(size_t(sy) * src.w + sx) * 4];
          for (int k = 0; k < 3; ++k) c[k] += double(p[k]) * p[3];
          a += p[3];
        }
      uint8_t* o = out.at(x, y);
      for (int k = 0; k < 3; ++k) o[k] = a > 0 ? uint8_t(std::clamp(c[k] / a + 0.5, 0.0, 255.0)) : 0;
      o[3] = uint8_t(a / (double(xb - xa) * (yb - ya)) + 0.5);
    }
  return out;
}

}  // namespace

std::map<std::string, std::vector<uint8_t>> MakePortrait(const std::filesystem::path& game_icons, const std::filesystem::path& icon,
                                                         const std::map<int, PartFiles>& parts, uint32_t lights) {
  const pp::Archive stock(game_icons);
  if (!icon.empty()) {
    const model::RgbaImage png = model::read_png_rgba(icon);
    return pp::frame_icons(stock, [&](int w, int h) { return fitted(png, w, h); });
  }
  return pp::frame_icons(stock, [&](int w, int h) { return picture_of_parts(parts, lights, w, h); });
}

}  // namespace realsteel::mods
