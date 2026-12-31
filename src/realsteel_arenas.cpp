// Mod arenas in the local multiplayer's ARENA CHANGE list.
//
// The game asks sub_82153038 for the stages a match may use:
//   list[0] = count, list[1..225] = stage ids, list[226..450] = available.
// In local multiplayer the installed arenas are appended there. Everything
// else the game wants to know about a stage it finds by id, in a table of 32
// byte records that already has unused rows for these ids. The game's own
// table is not changed. The versus screen has room for five entries, so there
// the arenas take turns in the ones behind the game's own.
#include "realsteel_arenas.h"
#include "realsteel_mods_leagues.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cstdio>
#include <utility>
#include <vector>

#include "generated/default_final/realsteel_init.h"
#include "realsteel_versus.h"

namespace realsteel::arenas {

namespace {

// Offset of the chosen stage in the match settings sub_82112770 returns.
constexpr uint32_t kChosenStage = 64;
// Offset of the stage number in the object that loads an arena.
constexpr uint32_t kLoadedStage = 1280;

// What the loaded mod arena's ring is like: stage 1 (the ropes hang in models
// 1000-1003) or stage 2 (models 900-911 or 960-963; also right for no ring).
std::atomic<uint32_t> g_ring_stage{2};

// Set once at start-up, before the game runs.
std::vector<int> g_stages;
bool g_signs = false;

// The versus screen's list.
constexpr uint32_t kShown = 5;                          // entries it has pictures for
constexpr uint32_t kListAvailable = 904;                // list + this: available, per entry
// What the match is at: 5 = the break between rounds, 0 = fighting.
constexpr uint32_t kMatchPart = 0x824B02CC, kMatchBreak = 5;
constexpr uint32_t kCornerPlaces = 0x824B0160;          // four times x, z
constexpr float kSeatX = -31.4f, kSeatZ = 31.2f;        // the blue corner's seat; the red one is opposite
constexpr uint32_t kScreenList = 264, kScreenChoice = 2072;
size_t g_first_shown = 0;                               // arena in the first entry behind the game's own

// Return addresses inside the functions that ask for the list.
constexpr uint32_t kRandomPick = 0x82153E98, kRandomPickEnd = 0x82154290;
constexpr uint32_t kVersusScreen = 0x82408BD0, kVersusScreenEnd = 0x82408D38;

}  // namespace

void SetInstalled(std::vector<int> stages, bool signs) {
  g_stages = std::move(stages);
  g_signs = signs;
}

bool IsModStage(uint32_t id) { return id >= uint32_t(kFirstStage) && id <= uint32_t(kLastStage); }

// The ring's ropes, and the corner posts that hide in front of the camera, are
// chosen by stage number (1 and 10 against all others). While such a function
// runs, a mod arena goes by the number of the stage its ring comes from.
class RingScope {
 public:
  RingScope(uint8_t* base, uint32_t at) : base_(base) {
    if (at == 0) return;
    const uint32_t stage = REX_LOAD_U32(at);
    if (!IsModStage(stage)) return;
    at_ = at;
    stage_ = stage;
    REX_STORE_U32(at_, g_ring_stage.load());
  }
  ~RingScope() {
    uint8_t* base = base_;
    if (at_ != 0) REX_STORE_U32(at_, stage_);
  }
  RingScope(const RingScope&) = delete;
  RingScope& operator=(const RingScope&) = delete;

 private:
  uint8_t* base_;
  uint32_t at_ = 0;
  uint32_t stage_ = 0;
};

// Where the match settings keep the chosen stage.
uint32_t ChosenStageAt(const PPCContext& ctx, uint8_t* base) {
  PPCContext call = ctx;
  __imp__sub_82112770(call, base);
  return call.r3.u32 != 0 ? call.r3.u32 + kChosenStage : 0;
}

int CurrentStage(PPCContext& ctx, uint8_t* base) {
  const uint32_t at = ChosenStageAt(ctx, base);
  return at == 0 ? -1 : int(REX_LOAD_U32(at));
}

}  // namespace realsteel::arenas

// The stages of a match: r4 = the list.
extern "C" REX_FUNC(sub_82153038) {
  using namespace realsteel::arenas;
  const uint32_t list = ctx.r4.u32, caller = uint32_t(ctx.lr);
  __imp__sub_82153038(ctx, base);
  if (g_stages.empty() || !realsteel::versus::LocalMultiplayer()) return;
  // a match starts out in one of the game's own arenas; ours are chosen by hand
  if (caller >= kRandomPick && caller < kRandomPickEnd) return;
  const uint32_t own = REX_LOAD_U32(list);
  uint32_t room = 225 - own;
  size_t first = 0;
  if (caller >= kVersusScreen && caller < kVersusScreenEnd) {
    if (own >= kShown) return;
    room = kShown - own;
    // the arena of the last match is among those shown
    first = std::min(g_first_shown, g_stages.size() - std::min<size_t>(g_stages.size(), room));
    g_first_shown = first;
  }
  uint32_t count = own;
  for (size_t i = first; i < g_stages.size() && room > 0; ++i, --room, ++count) {
    REX_STORE_U32(list + 4 + 4 * count, uint32_t(g_stages[i]));
    REX_STORE_U32(list + kListAvailable + 4 * count, 1);
  }
  REX_STORE_U32(list, count);
}

// ARENA CHANGE on the versus screen (r3 = the screen + 28): goes to the next
// available entry. With more arenas than entries, those shown move along.
extern "C" REX_FUNC(sub_8240C448) {
  using namespace realsteel::arenas;
  const uint32_t screen = ctx.r3.u32 - 28, list = screen + kScreenList;
  const uint32_t count = REX_LOAD_U32(list), choice = REX_LOAD_U32(screen + kScreenChoice);
  uint32_t own = 0;
  while (own < count && own < kShown && !IsModStage(REX_LOAD_U32(list + 4 + 4 * own))) ++own;
  const size_t shown = count - own;
  if (count <= kShown && choice < count && shown > 0 && g_stages.size() > shown) {
    size_t first = g_first_shown;
    if (choice == count - 1 && first + shown < g_stages.size()) {
      ++first;                                       // the last entry again, with the next arena
      REX_STORE_U32(screen + kScreenChoice, choice - 1);
    } else if (choice < own) {
      first = 0;                                     // from the game's own on, start with the first
    }
    if (first != g_first_shown) {
      g_first_shown = first;
      for (size_t i = 0; i < shown; ++i) REX_STORE_U32(list + 4 + 4 * uint32_t(own + i), uint32_t(g_stages[first + i]));
      PPCContext pictures = ctx;
      pictures.r1.u32 = ctx.r1.u32 - 128;
      REX_STORE_U32(pictures.r1.u32, ctx.r1.u32);
      pictures.r3.u64 = screen;
      __imp__sub_8240BFB0(pictures, base);
    }
  }
  __imp__sub_8240C448(ctx, base);
}

// Loads the signs of all stages (r4 = their place in the archives): the stock
// ones and ours are together in a set of our own.
extern "C" REX_FUNC(sub_82152328) {
  static const char kStock[] = "/MENU/AREN", kOurs[] = "/MENU/MODA";
  bool same = realsteel::arenas::g_signs && ctx.r4.u32 != 0;
  for (uint32_t i = 0; same && i < sizeof(kStock); ++i) same = REX_LOAD_U8(ctx.r4.u32 + i) == uint8_t(kStock[i]);
  if (!same) {
    __imp__sub_82152328(ctx, base);
    return;
  }
  const uint32_t back = ctx.r1.u32;
  ctx.r1.u32 = back - 160;
  REX_STORE_U32(ctx.r1.u32, back);
  const uint32_t path = ctx.r1.u32 + 96;   // copied by the loader
  for (uint32_t i = 0; i < sizeof(kOurs); ++i) REX_STORE_U8(path + i, uint8_t(kOurs[i]));
  ctx.r4.u64 = path;
  __imp__sub_82152328(ctx, base);
  ctx.r1.u32 = back;
}

// A stage's sign on the versus screen (r4 = the stage).
extern "C" REX_FUNC(sub_821522C8) {
  using namespace realsteel::arenas;
  if (!g_signs && IsModStage(ctx.r4.u32)) ctx.r4.u64 = 1;
  __imp__sub_821522C8(ctx, base);
}

// Loads the ring's pieces: ropes, posts, mat (r3 = the arena's object, made
// anew for every match, r4 = its file). From here on the object's stage number only decides
// how the ropes are loaded, moved and drawn: a mod arena keeps its ring's.
extern "C" REX_FUNC(sub_820D6590) {
  using namespace realsteel::arenas;
  const uint32_t at = ctx.r3.u32 + kLoadedStage;
  const uint32_t stage = REX_LOAD_U32(at);
  if (IsModStage(stage)) {
    PPCContext find = ctx;
    find.r3.u64 = ctx.r4.u32;
    find.r4.u64 = 1000;
    __imp__sub_821F5478(find, base);  // a file's entry by number, -1 = none
    g_ring_stage = find.r3.s32 != -1 ? 1u : 2u;
    REX_STORE_U32(at, g_ring_stage.load());
  }
  __imp__sub_820D6590(ctx, base);
}

// The corner posts of the ring that hide in front of the camera.
extern "C" REX_FUNC(sub_820ECFB0) {
  const realsteel::arenas::RingScope ring(base, realsteel::arenas::ChosenStageAt(ctx, base));
  __imp__sub_820ECFB0(ctx, base);
}

// The ropes: at rest, and when a robot falls into them.
extern "C" REX_FUNC(sub_8210AC98) {
  const realsteel::arenas::RingScope ring(base, realsteel::arenas::ChosenStageAt(ctx, base));
  __imp__sub_8210AC98(ctx, base);
}

extern "C" REX_FUNC(sub_8210AD78) {
  const realsteel::arenas::RingScope ring(base, realsteel::arenas::ChosenStageAt(ctx, base));
  __imp__sub_8210AD78(ctx, base);
}

// Pieces at the ring's four corners (models 973 / 974 of an arena, shown unless
// their switch at +1280 is set). No stock arena has any: the mod arenas without a
// ring keep the robots' seats there, for the breaks between rounds only.
extern "C" REX_FUNC(sub_820EE400) {
  using namespace realsteel::arenas;
  const uint32_t at = g_stages.empty() ? 0 : ChosenStageAt(ctx, base);
  if (at == 0 || !IsModStage(REX_LOAD_U32(at))) {
    __imp__sub_820EE400(ctx, base);
    return;
  }
  if (REX_LOAD_U32(kMatchPart) != kMatchBreak) return;
  const uint32_t hide = ctx.r3.u32 + 1280;
  uint32_t places[8], hidden[4];
  for (uint32_t i = 0; i < 8; ++i) places[i] = REX_LOAD_U32(kCornerPlaces + 4 * i);
  for (uint32_t i = 0; i < 4; ++i) hidden[i] = REX_LOAD_U32(hide + 4 * i);
  for (uint32_t i = 0; i < 4; ++i) {
    const float side = i == 0 ? 1.0f : -1.0f;
    REX_STORE_U32(kCornerPlaces + 8 * i, std::bit_cast<uint32_t>(side * kSeatX));
    REX_STORE_U32(kCornerPlaces + 8 * i + 4, std::bit_cast<uint32_t>(side * kSeatZ));
    REX_STORE_U32(hide + 4 * i, i % 2);
  }
  __imp__sub_820EE400(ctx, base);
  for (uint32_t i = 0; i < 8; ++i) REX_STORE_U32(kCornerPlaces + 4 * i, places[i]);
  for (uint32_t i = 0; i < 4; ++i) REX_STORE_U32(hide + 4 * i, hidden[i]);
}

// Start-up: the game's file index and the title update's archives. The update's
// archives are registered one by one, by path and with their own directory;
// the arenas' files (bg11.pac ... and their signs) follow the same
// way. They need no add-on package, so no save ever refers to them.
extern "C" REX_FUNC(sub_8212E0B0) {
  __imp__sub_8212E0B0(ctx, base);
  if (ctx.r3.u32 == 0) return;
  std::vector<int> files = realsteel::arenas::g_stages;
  if (realsteel::arenas::g_signs) files.push_back(0);
  for (int stage : files) {
    PPCContext call = ctx;
    call.r1.u32 = ctx.r1.u32 - 512;
    REX_STORE_U32(call.r1.u32, ctx.r1.u32);
    const uint32_t name = call.r1.u32 + 256;
    char path[32];
    if (stage == 0) std::snprintf(path, sizeof(path), "UPDATE:\\PAC\\bg\\arenas.pac");
    else std::snprintf(path, sizeof(path), "UPDATE:\\PAC\\bg\\bg%02d.pac", stage);
    for (uint32_t i = 0; i < sizeof(path); ++i) REX_STORE_U8(name + i, uint8_t(path[i]));
    call.r3.u64 = name;
    call.r4.u64 = 0;
    call.r5.u64 = 0;
    __imp__sub_821FA190(call, base);  // is it there?
    if (call.r3.s32 <= 0) continue;
    call.r3.u64 = name;
    call.r4.u64 = 0;
    __imp__sub_821F3360(call, base);
  }
}

// Single player in a mod's league with a mod's arena: the versus screen only
// takes stages it knows, so the match gets its arena when it is loaded.
static void LeagueArenaNow(uint8_t* base) {
  constexpr uint32_t kMatch = 0x824B0268, kStage = kMatch + 64, kWhat = kMatch + 688, kSaves = 0x824B061C;
  if (REX_LOAD_U32(kWhat) != 12 || REX_LOAD_U32(kSaves) == 0) return;
  const int arena = realsteel::mods::LeagueArena(int(REX_LOAD_U32(REX_LOAD_U32(kSaves) + 28 + 4)));
  if (arena != 0) REX_STORE_U32(kStage, uint32_t(arena));
}
extern "C" REX_FUNC(__imp__sub_821061F0);
extern "C" REX_FUNC(sub_821061F0) {
  LeagueArenaNow(base);
  __imp__sub_821061F0(ctx, base);
}
extern "C" REX_FUNC(__imp__sub_820F6748);
extern "C" REX_FUNC(sub_820F6748) {
  LeagueArenaNow(base);
  __imp__sub_820F6748(ctx, base);
}
