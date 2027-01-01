// Local multiplayer robot select: the "Equalise" option (realsteel_versus.h).
//
// The game's battle rating (sub_820C8F10, from a robot's totals block) is
//   S = HP * L(damage recovery) + attack * L(punch speed)
//     + defense * L(mobility) * L(resilience)
//     + power charge * L(movement speed) * L(power recovery) + a body bonus
//   rating = (S * c2)^2 * c3,  L(x) = 1 + c * x
// so a robot is brought to another rating by scaling its four big figures
// together: health, attack, defense and power keep their proportions. The
// speed and recovery levels (whole numbers, 1 to 10) follow by a small part of
// the change, and the big figures are then solved for the exact rating.
#include "realsteel_versus.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <string>

#include <rex/cvar.h>
#include <rex/logging.h>

#include "generated/default_final/realsteel_init.h"
#include "realsteel_ui_text.h"

REXCVAR_DEFINE_BOOL(realsteel_equalise, false, "Real Steel",
                    "Local multiplayer: bring all robots to about the same battle rating");

namespace realsteel::versus {
#ifdef RS_DEV_STATE
void DevState(uint8_t* base);
extern uint32_t g_dev_object;
#endif
namespace {

constexpr uint32_t kLocalTitle = 217;     // string id of the screen's title "LOCAL MULTIPLAYER"
constexpr uint32_t kArenaChange = 25105;  // "ARENA CHANGE" in the button bar
constexpr uint32_t kMatchMenuHelp = 0x821574F4u;  // the match menu looking up its help line
constexpr uint16_t kButtonY = 0x8000;

// All robots end up within 2 * kSpread of each other; a stronger robot stays a
// little ahead of a weaker one. The middle is about Zeus' own rating.
constexpr double kMiddle = 2500.0, kSpread = 230.0;

std::atomic<bool> g_local{false};         // in local multiplayer
std::atomic<bool> g_select_open{false};   // its robot select was set up
std::atomic<int64_t> g_figures_ms{0};     // when a figure was last put up
std::atomic<uint32_t> g_bar{0};           // that screen's button bar

double Float(uint8_t* base, uint32_t address) {
  const uint32_t bits = REX_LOAD_U32(address);
  float v;
  std::memcpy(&v, &bits, 4);
  return v;
}

int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

// The robot select is on screen: it asks for the robots' figures every frame.
// Y is a punch in the fight that follows, so having been set up is not enough.
bool SelectShown() {
  return g_select_open.load(std::memory_order_relaxed) &&
         NowMs() - g_figures_ms.load(std::memory_order_relaxed) < 200;
}

void ShowOption() {
  ui_text::Set(kArenaChange, std::string("ARENA CHANGE   \xEE\x80\x95 EQUALISE: ") +
                                 (REXCVAR_GET(realsteel_equalise) ? "ON" : "OFF"));
}

}  // namespace

bool LocalMultiplayer() { return g_local.load(std::memory_order_relaxed); }

bool Equalising() { return g_local.load(std::memory_order_relaxed) && REXCVAR_GET(realsteel_equalise); }

double EqualRating(double rating) {
  return kMiddle + kSpread * std::tanh(std::log(std::max(rating, 1.0) / kMiddle));
}

Figures EqualFigures(const Figures& f, double rating, uint8_t* base) {
  const double c = Float(base, 0x8200214Cu), c2 = Float(base, 0x82004344u), c3 = Float(base, 0x820020DCu);
  if (rating < 1.0 || c2 <= 0.0 || c3 <= 0.0) return f;
  auto level = [c](int x) { return 1.0 + c * x; };
  auto big = [&](const Figures& v) {
    return v.hp * level(v.damage_recovery) + v.attack * level(v.punch) +
           v.defense * level(v.mobility) * level(v.resilience) +
           v.power * level(v.movement) * level(v.power_recovery);
  };
  const double now = std::sqrt(rating / c3) / c2, bonus = now - big(f);
  const double wanted = std::sqrt(EqualRating(rating) / c3) / c2;
  Figures out = f;
  const double step = std::pow(wanted / now, 0.35);
  for (int* v : {&out.mobility, &out.movement, &out.punch, &out.resilience, &out.damage_recovery, &out.power_recovery})
    if (*v > 0) *v = std::clamp(int(std::lround(*v * step)), 1, std::max(10, *v));
  const double sum = big(out);
  if (sum <= 0.0 || wanted <= bonus) return f;
  const double scale = (wanted - bonus) / sum;
  for (double* v : {&out.hp, &out.power, &out.attack, &out.defense}) *v *= scale;
  return out;
}

// The rating goes with percent squared, as if all four large figures were that
// much higher. But a blow does attack minus defense, half its worth at least: a
// slow, heavy robot with both health and defense multiplied could hardly be
// hurt. So its speeds and recoveries go up too, and the large figures move
// towards an even mix; then they are scaled to the same rating.
Figures StrongFigures(const Figures& f, double rating, int percent, uint8_t* base) {
  const double c = Float(base, 0x8200214Cu), c2 = Float(base, 0x82004344u), c3 = Float(base, 0x820020DCu);
  const double sum = f.hp + f.power + f.attack + f.defense;
  if (percent <= 100 || rating < 1.0 || c2 <= 0.0 || c3 <= 0.0 || sum <= 0.0) return f;
  auto level = [c](int x) { return 1.0 + c * x; };
  auto big = [&](const Figures& v) {
    return v.hp * level(v.damage_recovery) + v.attack * level(v.punch) +
           v.defense * level(v.mobility) * level(v.resilience) +
           v.power * level(v.movement) * level(v.power_recovery);
  };
  const double strength = percent / 100.0, more = 1.0 - 1.0 / strength;
  const double now = std::sqrt(rating / c3) / c2, bonus = now - big(f), wanted = now * strength;
  if (wanted <= bonus) return f;
  Figures out = f;
  for (int* v : {&out.mobility, &out.movement, &out.punch, &out.resilience, &out.damage_recovery, &out.power_recovery})
    if (*v < 10) *v = int(std::lround(*v + (10 - *v) * more));
  const double mix = std::min(1.0, more * 2.0);
  auto blend = [&](double own, double even) { return own * (1.0 - mix) + sum * even * mix; };
  out.hp = blend(f.hp, .38);
  out.power = blend(f.power, .20);
  out.attack = blend(f.attack, .20);
  out.defense = blend(f.defense, .22);
  const double scale = (wanted - bonus) / big(out);
  for (double* v : {&out.hp, &out.power, &out.attack, &out.defense}) *v *= scale;
  return out;
}

void Pad(PPCContext& ctx, uint8_t* base, uint32_t user, uint16_t buttons) {
#ifdef RS_DEV_STATE
  if (user == 0) DevState(base);
#endif
  static uint16_t last[2] = {};
  const uint16_t pressed = uint16_t(buttons & ~last[user & 1]);
  last[user & 1] = buttons;
  if (!(pressed & kButtonY) || !SelectShown()) return;
  REXCVAR_SET(realsteel_equalise, !REXCVAR_GET(realsteel_equalise));
  ShowOption();
  // the bar draws its text once: have the game build it again
  if (const uint32_t bar = g_bar.load(std::memory_order_relaxed)) {
    const PPCContext saved = ctx;
    ctx.r3.u64 = bar;
    __imp__sub_82156AC0(ctx, base);
    ctx = saved;
  }
  REXLOG_INFO("[versus] equalise {}", REXCVAR_GET(realsteel_equalise) ? "on" : "off");
}

void FigureShown() {
  if (g_select_open.load(std::memory_order_relaxed)) g_figures_ms.store(NowMs(), std::memory_order_relaxed);
}

void TextLookup(uint32_t, uint32_t caller) {
  if (caller != kMatchMenuHelp) return;
  g_local.store(false, std::memory_order_relaxed);
  g_select_open.store(false, std::memory_order_relaxed);
}

}  // namespace realsteel::versus

// The button bar at the bottom puts up its entries (r3 = the bar).
extern "C" REX_FUNC(sub_82156AC0) {
  using namespace realsteel::versus;
  if (g_select_open.load(std::memory_order_relaxed)) g_bar.store(ctx.r3.u32, std::memory_order_relaxed);
  __imp__sub_82156AC0(ctx, base);
}

// The versus screen's set-up (r3 = its settings, +76 the title's string id):
// the same screen serves career stages, local and online matches.
extern "C" REX_FUNC(sub_82409B48) {
  using namespace realsteel::versus;
#ifdef RS_DEV_STATE
  g_dev_object = ctx.r3.u32;
#endif
  const bool local = REX_LOAD_U32(ctx.r3.u32 + 76) == kLocalTitle;
  g_local.store(local, std::memory_order_relaxed);
  g_select_open.store(local, std::memory_order_relaxed);
  if (local) {
    ShowOption();
  } else {
    realsteel::ui_text::Set(kArenaChange, "ARENA CHANGE");
  }
  __imp__sub_82409B48(ctx, base);
}
