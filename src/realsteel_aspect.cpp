// realsteel - the game's culling for picture shapes other than 16:9
// (2026-10-12).
//
// The renderer shows more than the game's 16:9 view (taller at 4:3, wider at
// 21:9, see vk_backend.cpp), but the game still culled to its own 16:9
// frustum: things in the extra strips popped in and out (seen on a
// 4:3 screen). sub_82104688 builds the view frustum for culling (this r3, fov f1 -
// vertical, its half used as an angle; near f2, far f3; horizontal half =
// fov / 2 * 16/9, picked from the video mode as the projection does in
// sub_821B03E8). Its fov is widened so the frustum covers the whole picture;
// the projection the picture is drawn with is untouched.

#include <algorithm>
#include <cmath>
#include <cstring>

#include <rex/cvar.h>

#include "realsteel_native_present.h"

#include <rex/logging.h>
#include "generated/default_final/realsteel_init.h"

REXCVAR_DEFINE_DOUBLE(realsteel_cull_margin, 1.25, "Real Steel",
                      "How far past the edges of the picture the game still draws things "
                      "(1 = to the edge exactly: spectators can vanish while part of them shows)");
REXCVAR_DEFINE_BOOL(realsteel_cull_whole_picture, true, "Real Steel",
                    "Picture shapes other than 16:9: cull to the whole picture, not the "
                    "game's 16:9 view (off shows the pop-in in the extra strips)");

extern "C" REX_FUNC(sub_82104688) {
  // The main camera (fov f1 vertical, near f2, far f3) for the renderer's
  // own effects (ambient occlusion). One caller, the game's camera setup.
  realsteel::native_present::NoteCamera(float(ctx.f1.f64), float(ctx.f2.f64), float(ctx.f3.f64));
  const double game = 16.0 / 9.0;
  double aspect = realsteel::native_present::CurrentPictureAspect();
  if (!(aspect > 0.0) || !REXCVAR_GET(realsteel_cull_whole_picture)) aspect = game;
  // 2026-12-30: and some room around it. The game tests each spectator's fixed
  // box, and an animated one can reach out of it, so they vanished while still
  // partly in the picture.
  const double margin = std::clamp(double(REXCVAR_GET(realsteel_cull_margin)), 1.0, 2.0);
  {
    const double half = ctx.f1.f64 * 0.5;
    double wanted = half;
    if (aspect < game) {
      // Taller: the vertical extent grows by game / aspect.
      wanted = std::atan(std::tan(half) * margin * game / aspect);
    } else {
      // Wider: the horizontal one grows by aspect / game.
      wanted = std::max(std::atan(std::tan(std::min(half * game, 1.5)) * margin * aspect / game) / game,
                        std::atan(std::tan(half) * margin));
    }
    wanted = std::min(wanted, 1.45 / game);  // keep both angles well below 90 degrees
    ctx.f1.f64 = std::max(half, wanted) * 2.0;
  }
  __imp__sub_82104688(ctx, base);
}

// --- spectators at the edges of the picture -------------------------------------------
//
// The game hides the spectators who are out of its 16:9 picture, with two tests
// of its own that the frustum above does not reach. At 4:3 more shows above and
// below, at 21:9 left and right, and there they vanished and came back with
// every move of the camera (THE OLD ZOO's back rows stand right there). After
// each test, the ones it hid are looked at again, for the picture shown.

REXCVAR_DEFINE_BOOL(realsteel_crowd_edges, true, "Real Steel",
                    "Picture shapes other than 16:9: show the spectators in all of the "
                    "picture (off shows them vanish in the extra strips)");

namespace {

float GuestFloat(uint8_t* base, uint32_t address) {
  const uint32_t bits = REX_LOAD_U32(address);
  float v;
  std::memcpy(&v, &bits, 4);
  return v;
}

struct CrowdView {
  float to[4][4];          // world to clip, row vectors
  float wide, tall;        // how large one unit is, at a distance of one
  float limit_x, limit_y;  // the edges of the picture shown, in the game's picture
  bool ok = false;

  // How far away a spectator standing at |at| is, or -1 when out of the picture.
  float Distance(uint8_t* base, uint32_t at, float radius) const {
    const float v[4] = {GuestFloat(base, at), GuestFloat(base, at + 4) - 10.0f, GuestFloat(base, at + 8), 1.0f};
    float p[4] = {};
    for (int c = 0; c < 4; ++c)
      for (int r = 0; r < 4; ++r) p[c] += v[r] * to[r][c];
    if (!(p[3] >= 2.0f)) return -1.0f;
    if (std::abs(p[0]) - radius * wide > limit_x * p[3] || std::abs(p[1]) - radius * tall > limit_y * p[3]) return -1.0f;
    return p[3];
  }
};

CrowdView CrowdCamera(uint8_t* base) {
  CrowdView view;
  if (!REXCVAR_GET(realsteel_crowd_edges)) return view;
  const uint32_t scene = REX_LOAD_U32(0x824D4AC8u);
  const uint32_t camera = scene ? REX_LOAD_U32(scene + 256) : 0;
  if (camera == 0) return view;
  float lens[4][4], place[4][4];
  for (int i = 0; i < 16; ++i) {
    lens[i / 4][i % 4] = GuestFloat(base, camera + 176 + 4 * i);
    place[i / 4][i % 4] = GuestFloat(base, camera + 240 + 4 * i);
  }
  for (int r = 0; r < 4; ++r)
    for (int c = 0; c < 4; ++c) {
      view.to[r][c] = 0.0f;
      for (int k = 0; k < 4; ++k) view.to[r][c] += place[r][k] * lens[k][c];
    }
  constexpr float kRadius = 12.0f;
  view.wide = std::abs(lens[0][0]) * kRadius;
  view.tall = std::abs(lens[1][1]) * kRadius;
  const double game = 16.0 / 9.0;
  double aspect = realsteel::native_present::CurrentPictureAspect();
  if (!(aspect > 0.0) || !REXCVAR_GET(realsteel_cull_whole_picture)) aspect = game;
  view.limit_x = float(std::max(1.0, aspect / game));
  view.limit_y = float(std::max(1.0, game / aspect));
  view.ok = view.limit_x > 1.0f || view.limit_y > 1.0f;   // at 16:9 the game's own test is right
  return view;
}

constexpr uint32_t kHidden = 0x80000000u;

}  // namespace

// The far ones, one kind: r3 = how many, r4 = places (16 bytes), r5 = sizes,
// r6 = marks, r7 = which of the three models.
extern "C" REX_FUNC(__imp__sub_820BFCF0);
extern "C" REX_FUNC(sub_820BFCF0) {
  const int32_t count = ctx.r3.s32;
  const uint32_t places = ctx.r4.u32, sizes = ctx.r5.u32, marks = ctx.r6.u32, models = ctx.r7.u32;
  __imp__sub_820BFCF0(ctx, base);
  const CrowdView view = CrowdCamera(base);
  if (!view.ok) return;
  for (int32_t i = 0; i < count; ++i) {
    const uint32_t mark = marks + 4 * uint32_t(i), word = REX_LOAD_U32(mark);
    if (!(word & kHidden)) continue;
    const float away = view.Distance(base, places + 16 * uint32_t(i), GuestFloat(base, sizes + 4 * uint32_t(i)));
    if (away < 0.0f) continue;
    // as the game does it: a model up to 978 away (finer below 78 and 378), a flat picture past it
    REX_STORE_U32(models + 4 * uint32_t(i), away < 78.0f ? 0u : away < 378.0f ? 1u : 2u);
    REX_STORE_U32(mark, (word & 0x1FFFFFFFu) | (away < 978.0f ? 0x20000000u : 0x40000000u));
  }
}

// The near ones: r3 = the crowd. Those close to the camera stay hidden.
extern "C" REX_FUNC(__imp__sub_820C0270);
extern "C" REX_FUNC(sub_820C0270) {
  const uint32_t crowd = ctx.r3.u32;
  __imp__sub_820C0270(ctx, base);
  const CrowdView view = CrowdCamera(base);
  if (!view.ok) return;
  float closest = GuestFloat(base, 0x8243159Cu);
  if (REX_LOAD_U32(0x8247C818u) != 0) closest *= 0.3f;
  for (uint32_t kind = 0; kind < 52; ++kind) {
    const uint32_t group = REX_LOAD_U32(crowd + 64 + 4 * kind);
    if (group == 0) continue;
    const int32_t count = int32_t(REX_LOAD_U32(group + 20));
    const uint32_t people = REX_LOAD_U32(group + 56);
    if (people == 0) continue;
    for (int32_t i = 0; i < count; ++i) {
      const uint32_t person = people + 160 * uint32_t(i);
      const uint32_t place = REX_LOAD_U32(person + 148), shape = REX_LOAD_U32(person + 144);
      if (place == 0 || shape == 0) continue;
      const uint32_t word = REX_LOAD_U32(place + 12);
      if (!(word & kHidden)) continue;
      if (view.Distance(base, place, GuestFloat(base, shape + 20)) >= closest) REX_STORE_U32(place + 12, word & ~kHidden);
    }
  }
}
