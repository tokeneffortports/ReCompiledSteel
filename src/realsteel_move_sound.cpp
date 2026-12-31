// The sound of a move mod's impact (2026-12-31, docs/moves.md: hush, impact):
// the fight goes dull and quiet with a crackle over it, then a deep blow.
// Made here, sample by sample, in the game's own mix just before it hands it
// over (sub_822D9688 is the last thing it does to one): 256 samples of six
// channels, one after the other, big-endian floats at 48 kHz.
#include "realsteel_move_sound.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>

#include "generated/default_final/realsteel_init.h"

namespace realsteel::move_sound {
namespace {

constexpr int kSamples = 256, kChannels = 6;   // front left, right, centre, low, back left, right
constexpr float kRate = 48000.0f;

std::atomic<int64_t> g_hush_until{0};
std::atomic<uint32_t> g_blows{0};
std::atomic<float> g_blow_strength{0.0f};

int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// The audio thread's own.
struct State {
  float hush = 0;                       // 0 the mix as it is, 1 fully dull
  float low[kChannels][2] = {};         // two low-pass steps a channel
  float level = 0;                      // how loud the game has been lately
  float spark = 0, spark_last = 0;      // the crackle's current snap
  uint32_t blows = 0;
  float blow = -1, phase = 0, rumble = 0, strength = 0;   // seconds since the blow, -1 none
  uint32_t random = 0x9E3779B9u;

  float Random() {   // -1 to 1
    random ^= random << 13;
    random ^= random >> 17;
    random ^= random << 5;
    return float(int32_t(random)) * (1.0f / 2147483648.0f);
  }
};

void Mix(uint8_t* base, uint32_t buffer) {
  static State s;
  const uint32_t blows = g_blows.load(std::memory_order_acquire);
  if (blows != s.blows) {
    s.blows = blows;
    s.blow = 0;
    s.phase = 0;
    s.strength = g_blow_strength.load();
  }
  const bool hushed = NowMs() < g_hush_until.load();
  if (!hushed && s.blow < 0 && s.hush < 0.001f) {   // nearly always: only listen how loud it is
    float peak = 0;
    for (uint32_t i = 0; i < kSamples * 2; i += 4) peak = std::max(peak, std::abs(std::bit_cast<float>(REX_LOAD_U32(buffer + i * 4))));
    s.level = std::max(std::min(peak, 1.0f), s.level * 0.9985f);
    s.hush = 0;
    return;
  }
  // As loud as the game is: silent when its volume is turned down.
  const float loud = std::min(1.0f, s.level * 2.4f);
  const float a = 1.0f - std::exp(-6.2831853f * 420.0f / kRate);
  for (uint32_t i = 0; i < kSamples; ++i) {
    s.hush += ((hushed ? 1.0f : 0.0f) - s.hush) * (hushed ? 0.0009f : 0.004f);
    float add = 0, deep = 0;
    if (s.hush > 0.05f) {
      if (hushed && std::abs(s.Random()) < 0.0011f * s.hush) s.spark = 0.35f + 0.65f * std::abs(s.Random());
      const float snap = s.Random() * s.spark;
      add += (snap - s.spark_last) * 0.34f * s.hush * loud;   // the difference: only its sharp part
      s.spark_last = snap;
      s.spark *= 0.988f;
    }
    float duck = 1.0f;
    if (s.blow >= 0) {
      const float t = s.blow;
      s.phase += 6.2831853f * (34.0f + 120.0f * std::exp(-t * 15.0f)) / kRate;
      if (s.phase > 6.2831853f) s.phase -= 6.2831853f;
      s.rumble += (s.Random() - s.rumble) * (0.02f + 0.35f * std::exp(-t * 40.0f));
      const float body = std::sin(s.phase) * std::exp(-t * 3.4f) * 1.5f;
      const float burst = s.rumble * (1.6f * std::exp(-t * 22.0f) + 1.1f * std::exp(-t * 4.0f));
      deep = std::tanh((body + burst) * 1.5f) * 0.72f * s.strength * loud * std::min(1.0f, t * 900.0f) * std::min(1.0f, (1.6f - t) * 5.0f);
      duck = 1.0f - 0.45f * s.strength * std::exp(-t * 6.0f);
      s.blow += 1.0f / kRate;
      if (s.blow >= 1.6f) s.blow = -1;
    }
    for (uint32_t c = 0; c < kChannels; ++c) {
      const uint32_t at = buffer + (c * kSamples + i) * 4;
      float v = std::bit_cast<float>(REX_LOAD_U32(at));
      if (!std::isfinite(v)) v = 0;
      s.low[c][0] += (v - s.low[c][0]) * a;
      s.low[c][1] += (s.low[c][0] - s.low[c][1]) * a;
      v = (v + (s.low[c][1] * 0.6f - v) * s.hush) * duck;
      if (c < 2) v += add + deep;
      if (c == 3) v += deep * 0.7f;
      REX_STORE_U32(at, std::bit_cast<uint32_t>(std::clamp(v, -1.0f, 1.0f)));
    }
  }
}

}  // namespace

void Hush(uint32_t milliseconds) { g_hush_until = NowMs() + milliseconds; }

void Blow(float strength) {
  g_hush_until = 0;
  g_blow_strength = strength;
  g_blows.fetch_add(1, std::memory_order_release);
}

}  // namespace realsteel::move_sound

extern "C" REX_FUNC(__imp__sub_822D9688);
extern "C" REX_FUNC(sub_822D9688) {
  const uint32_t buffer = ctx.r4.u32;
  __imp__sub_822D9688(ctx, base);
  if (buffer != 0) realsteel::move_sound::Mix(base, buffer);
}
