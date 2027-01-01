// realsteel - full robots (movie-robot style: one skinned body in a pac/ch
// character pack), 2026-10-16. Research stage.
//
// What is known so far:
// - robot index 0..6 = the player's garage robots (records in the save);
//   7..224 map through a u16 table at 0x824302E0 to slots of a table of
//   420-byte robot definitions (pointer at 0x824B0628), filled one record at
//   a time by sub_82116B90(slot, source) from stored records (sub_82407508);
// - byte 412 of a definition is the character number (100 = Atom ...);
//   sub_820CAFE0 builds the pack entry name "/EMD/%06d%02d" from it.
//
// --realsteel_dump_robots=true appends every definition the game loads to
// rs_robotdefs.bin (u32 slot, u32 caller, 420 bytes) and logs the entry
// names it asks for.

#include "generated/default_final/realsteel_init.h"
#include "realsteel_achievements.h"
#include "realsteel_mods_moves.h"
#include "realsteel_mods_leagues.h"
#include "realsteel_ui_text.h"
#include "realsteel_mods_pack.h"
#include "realsteel_robots.h"
#include "realsteel_versus.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <vector>
#include <string>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/system/kernel_state.h>

namespace realsteel::robots {
extern thread_local uint32_t t_lab_body;   // robot lab: robot being worked out on this thread
extern thread_local uint32_t t_lab_parts[8];
void NoteList(uint8_t* base, uint32_t list, int robot, uint32_t fighter);
}

REXCVAR_DEFINE_BOOL(realsteel_dump_robots, false, "Real Steel",
                    "Development: log the robot definitions the game loads (rs_robotdefs.bin)");

namespace {

uint32_t LoadBE32(const uint8_t* base, uint32_t address) {
  const uint8_t* p = base + address;
  return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
}

std::mutex g_dump_mutex;

}  // namespace

// Copies a 420-byte robot definition into its slot: r3 = slot, r4 = source.
extern "C" REX_FUNC(sub_82116B90) {
  const uint32_t slot = ctx.r3.u32, caller = static_cast<uint32_t>(ctx.lr);
  __imp__sub_82116B90(ctx, base);
  if (!REXCVAR_GET(realsteel_dump_robots)) return;
  const uint32_t table = LoadBE32(base, 0x824B0628u);
  if (table == 0) return;
  std::lock_guard<std::mutex> lock(g_dump_mutex);
  if (FILE* f = std::fopen("rs_robotdefs.bin", "ab")) {
    const uint32_t head[2] = {slot, caller};
    std::fwrite(head, sizeof(head), 1, f);
    std::fwrite(base + table + slot * 420u, 420, 1, f);
    std::fclose(f);
  }
  const uint8_t* rec = base + table + slot * 420u;
  char name[33] = {};
  for (int i = 0; i < 32 && rec[30 + i]; ++i) name[i] = static_cast<char>(rec[30 + i]);
  REXLOG_INFO("[robots] slot {} <- record index {} '{}' ch {} id {:#x}", slot, rec[28], name, rec[412], rec[398]);
  if (slot == 0) {
    std::string map;
    for (uint32_t i = 0; i < 225; ++i) {
      const uint32_t v = (uint32_t(base[0x824302E0u + 2 * i]) << 8) | base[0x824302E0u + 2 * i + 1];
      if (v != 512) map += std::to_string(i) + ":" + std::to_string(v) + " ";
    }
    REXLOG_INFO("[robots] index->slot map: {}", map);
  }
}

// Pack entry name of a robot: r3 = archive, r4 = output, r5 = robot index *
// 100 + variant.
extern "C" REX_FUNC(sub_820CAFE0) {
  const uint32_t out = ctx.r4.u32, id = ctx.r5.u32;
  __imp__sub_820CAFE0(ctx, base);
  if (!REXCVAR_GET(realsteel_dump_robots)) return;
  char name[32] = {};
  for (int i = 0; i < 31 && base[out + i]; ++i) name[i] = static_cast<char>(base[out + i]);
  REXLOG_INFO("[robots] entry for robot {} variant {}: '{}'", id / 100, id % 100, name);
}

// ---------------------------------------------------------------------------
// Fighters beyond the game's own list (2026-12-31). The database is one block
// of 175 slots (indices 50..224): 420-byte definitions, 132-byte move sets at
// +0x11F1C and 88-byte part tables at +0x17958, found through an index -> slot
// map; 225 is the index for "nobody". Indices from kFirstExtraRobot on have
// the same three records in memory of our own, handed out by the getters.
// ---------------------------------------------------------------------------
namespace {
constexpr uint32_t kDefinition = 420, kMoves = 132, kParts = 88;
uint32_t g_extra = 0;   // the definitions, then the move sets, then the part tables

// Where an extra fighter's record is (what: 0 definition, 1 moves, 2 parts); 0: not one.
uint32_t ExtraRecord(uint32_t index, int what) {
  using namespace realsteel::mods;
  if (g_extra == 0 || !IsExtraRobot(index) || ExtraRobotRecords().count(int(index)) == 0) return 0;
  const uint32_t at = index - uint32_t(kFirstExtraRobot), n = uint32_t(kExtraRobots);
  if (what == 0) return g_extra + at * kDefinition;
  return g_extra + n * kDefinition + (what == 1 ? at * kMoves : n * kMoves + at * kParts);
}

void FillExtraRobots(PPCContext& ctx, uint8_t* base) {
  using namespace realsteel::mods;
  if (ExtraRobotRecords().empty()) return;
  if (g_extra == 0) {
    const uint32_t size = uint32_t(kExtraRobots) * (kDefinition + kMoves + kParts);
    g_extra = rex::system::kernel_memory()->SystemHeapAlloc(size);
    if (g_extra == 0) return;
    std::memset(base + g_extra, 0, size);
  }
  for (const auto& [index, records] : ExtraRobotRecords()) {
    uint8_t* def = base + ExtraRecord(uint32_t(index), 0);
    std::memcpy(def, records.definition.data(), kDefinition);
    for (int at : {24, 26, 28, 398, 400}) std::swap(def[at], def[at + 1]);   // as sub_82407508 does
    const uint32_t moves = ExtraRecord(uint32_t(index), 1);
    std::memcpy(base + moves, records.moves.data(), kMoves);
    PPCContext c = ctx;
    c.r3.u64 = moves;
    sub_820E5090(c, base);   // the same for a move set
  }
}

// The tech moves a fighter's robot.txt asks for, put into its move set
// (numbers 27..30) once the game has its list of moves.
void ChooseMoves(PPCContext& ctx, uint8_t* base, uint32_t index, uint32_t set) {
  static std::map<uint32_t, std::vector<uint32_t>> known;   // (the game's thread and the loader's)
  static std::mutex m;
  const std::vector<std::string>& names = realsteel::mods::FighterMoves(int(index));
  if (names.empty()) return;
  std::lock_guard<std::mutex> lock(m);
  auto it = known.find(index);
  if (it == known.end()) {
    std::vector<uint32_t> acts;
    std::string line;
    for (const std::string& name : names) {
      acts.push_back(name.empty() ? 0 : realsteel::mods::MoveNumber(ctx, base, name));
      line += " " + name + "=" + std::to_string(acts.back());
    }
    if (REX_LOAD_U32(0x82476D54) == 0 || REX_LOAD_U32(REX_LOAD_U32(0x82476D54) + 4) == 0) return;   // too early
    it = known.emplace(index, acts).first;
    REXLOG_INFO("[robots] moves of fighter {}:{}", index, line);
  }
  for (uint32_t k = 0; k < it->second.size(); ++k)
    if (it->second[k] != 0) REX_STORE_U16(set + (27 + k) * 2, uint16_t(it->second[k]));
}
}  // namespace

extern "C" REX_FUNC(sub_821177D8) {   // index -> move set
  if (const uint32_t own = ExtraRecord(ctx.r3.u32, 1)) {
    ChooseMoves(ctx, base, ctx.r3.u32, own);
    ctx.r3.u64 = own;
    return;
  }
  __imp__sub_821177D8(ctx, base);
}
// Character select's pictures all load at start-up into pool 44 (4 MB), about
// 76 KB a fighter, and the menus' into pool 16 (34 MB), which was full with 75
// more fighters: with mod fighters both are made larger, and the block the
// pools are cut from with them. Without any nothing changes.
static uint32_t MorePictureMemory(uint32_t pool) {   // bytes, whole 64 KB pages
  const uint32_t fighters = uint32_t(realsteel::mods::FullRobotIndices().size());
  return (fighters * (pool == 16 ? 200u : 80u) * 1024u + 0xFFFFu) & ~0xFFFFu;
}
extern "C" REX_FUNC(sub_82112990) {   // (sizes by pool, KB), (pool, KB) pairs, how many
  const uint32_t sizes = ctx.r3.u32, pairs = ctx.r4.u32;
  __imp__sub_82112990(ctx, base);
  constexpr uint32_t kStartPools = 0x8245AB20;
  if (pairs != kStartPools) return;
  for (uint32_t pool : {16u, 44u}) {
    if (const uint32_t more = MorePictureMemory(pool)) {
      const uint32_t had = REX_LOAD_U32(sizes + pool * 4);
      REX_STORE_U32(sizes + pool * 4, had + more / 1024);
      REXLOG_INFO("[memory] pool {}: {} KB instead of {} KB for the mods' fighters", pool, had + more / 1024, had);
    }
  }
}
extern "C" REX_FUNC(sub_82086258) {   // reserves the memory: +20 kept from the top, +24 the pools' block
  if (const uint32_t more = MorePictureMemory(16) + MorePictureMemory(44)) {
    const uint32_t setup = ctx.r3.u32;
    REX_STORE_U32(setup + 20, REX_LOAD_U32(setup + 20) - more);
    REX_STORE_U32(setup + 24, REX_LOAD_U32(setup + 24) + more);
  }
  __imp__sub_82086258(ctx, base);
}
// The game's memory is cut into pools of a fixed size at start-up. A request
// that finds no room returns 0 and most callers then crash: say which pool.
static void PoolIsFull(PPCContext& ctx, uint8_t* base, uint32_t units) {
  static std::atomic<int> told{0};
  if (told.fetch_add(1) >= 20) return;
  PPCContext c = ctx;
  sub_821EDB88(c, base);   // the thread's current pool
  REXLOG_WARN("[memory] pool {} has no room for {} KB", c.r3.u32, units / 64);
}
extern "C" REX_FUNC(sub_821EF0B0) {   // r3 = size / 16
  const uint32_t units = ctx.r3.u32;
  __imp__sub_821EF0B0(ctx, base);
  if (ctx.r3.u32 == 0) PoolIsFull(ctx, base, units);
}
extern "C" REX_FUNC(sub_821EDF58) {   // r3 = size
  const uint32_t size = ctx.r3.u32;
  __imp__sub_821EDF58(ctx, base);
  if (ctx.r3.u32 == 0 && size != 0) PoolIsFull(ctx, base, size / 16);
}
extern "C" REX_FUNC(sub_82117900) {   // index -> part table
  if (const uint32_t own = ExtraRecord(ctx.r3.u32, 2)) { ctx.r3.u64 = own; return; }
  __imp__sub_82117900(ctx, base);
}
// Questions about an index; each compares it with 225 first. An extra fighter
// answers like one of the game's from 100 on that is no add-on (+415 = 0).
extern "C" REX_FUNC(sub_82090B60) {   // does it exist?
  if (ExtraRecord(ctx.r3.u32, 0) != 0) { ctx.r3.u64 = 1; return; }
  __imp__sub_82090B60(ctx, base);
}
extern "C" REX_FUNC(sub_82090C48) {   // its kind: 1 = a robot of the game
  if (ExtraRecord(ctx.r3.u32, 0) != 0) { ctx.r3.u64 = 1; return; }
  __imp__sub_82090C48(ctx, base);
}
extern "C" REX_FUNC(sub_82090D58) {   // made of parts?
  if (const uint32_t own = ExtraRecord(ctx.r3.u32, 0)) { ctx.r3.u64 = base[own + 414] != 0; return; }
  __imp__sub_82090D58(ctx, base);
}
extern "C" REX_FUNC(sub_82090DD0) {   // from the disc?
  if (ExtraRecord(ctx.r3.u32, 0) != 0) { ctx.r3.u64 = 1; return; }
  __imp__sub_82090DD0(ctx, base);
}
extern "C" REX_FUNC(sub_82090E20) {   // listed?
  if (const uint32_t own = ExtraRecord(ctx.r3.u32, 0)) { ctx.r3.u64 = base[own + 392] == 1; return; }
  __imp__sub_82090E20(ctx, base);
}

// "index < 225" in the select screens' own code (realsteel_overrides.toml,
// after the compare): an extra fighter is somebody too.
void RealSteelRobotKnown(PPCRegister& index, PPCCRRegister& cr) {
  if (ExtraRecord(index.u32, 0) == 0) return;
  cr.lt = 1;
  cr.gt = cr.eq = 0;
}

extern "C" REX_FUNC(sub_8212DD68) {   // the move sets are read after the definitions
  __imp__sub_8212DD68(ctx, base);
  FillExtraRobots(ctx, base);
}

// Definition by robot index (r3) -> pointer: logs each distinct (caller,
// index) pair once, to find the code that lists robots.
extern "C" REX_FUNC(sub_82117868) {
  const uint32_t index = ctx.r3.u32, caller = static_cast<uint32_t>(ctx.lr);
  if (const uint32_t own = ExtraRecord(index, 0)) ctx.r3.u64 = own;
  else __imp__sub_82117868(ctx, base);
  if (!REXCVAR_GET(realsteel_dump_robots)) return;
  static std::mutex m;
  static std::set<uint64_t> seen;
  std::lock_guard<std::mutex> lock(m);
  if (seen.insert((uint64_t(caller) << 32) | index).second) {
    const uint32_t rec = ctx.r3.u32;
    std::string tail;
    if (rec) {
      char b[48];
      std::snprintf(b, sizeof(b), " [412..419] %02x %02x %02x %02x %02x %02x %02x %02x", base[rec + 412], base[rec + 413],
                    base[rec + 414], base[rec + 415], base[rec + 416], base[rec + 417], base[rec + 418], base[rec + 419]);
      tail = b;
    }
    REXLOG_INFO("[robots] definition {} asked by {:#x}{}", index, caller, tail);
  }
}

// The robot database loader (reads chEtc /CHAR/DAT records for the robot
// indices the game knows). Indices whose byte in the validity table at
// 0x82430618 is 0 (116-119, 126-129, 203-219) are skipped; extra robots get
// theirs set first.
REXCVAR_DEFINE_STRING(realsteel_extra_robots, "", "Real Steel",
                      "Development: robot indices to enable (comma separated)");

// Character select's robot list (sub_82152C68(?, list): +0 count, robot
// index at +4 * (i + 1), flag at +4 * (i + 226), sorted by the database's
// +398 key). Full robots with select = 0 (2026-10-17: the boosted copies
// that only fight in a single-player stage) are taken out after the game
// builds it; they stay in the database so stage ladders show their names.
extern "C" REX_FUNC(sub_82152C68) {
  const uint32_t list = ctx.r4.u32;
  __imp__sub_82152C68(ctx, base);
  const int n = int(REX_LOAD_U32(list));
  if (n <= 0 || n > 225) return;
  if (REXCVAR_GET(realsteel_dump_robots)) {
    std::string raw;
    for (int i = 0; i < n; ++i) {
      raw += std::to_string(REX_LOAD_U32(list + 4 * (i + 1))) + "/" + std::to_string(REX_LOAD_U32(list + 4 * (i + 226))) +
             (realsteel::mods::FullRobotHidden(int(REX_LOAD_U32(list + 4 * (i + 1)))) ? "H " : " ");
    }
    REXLOG_INFO("[robots] select list as built ({}): {}", n, raw);
  }
  int kept = 0;
  for (int i = 0; i < n; ++i) {
    const uint32_t index = REX_LOAD_U32(list + 4 * (i + 1));
    const uint32_t flag = REX_LOAD_U32(list + 4 * (i + 226));
    if (realsteel::mods::FullRobotHidden(int(index))) continue;
    REX_STORE_U32(list + 4 * (kept + 1), index);
    REX_STORE_U32(list + 4 * (kept + 226), flag);
    ++kept;
  }
  // the fighters beyond the game's own list, each at its place by sort key
  for (const auto& [index, records] : realsteel::mods::ExtraRobotRecords()) {
    const uint32_t own = ExtraRecord(uint32_t(index), 0);
    if (own == 0 || base[own + 392] != 1 || kept >= 224 || realsteel::mods::FullRobotHidden(index)) continue;
    const int key = int16_t(REX_LOAD_U16(own + 398));
    int at = kept;
    while (at > 0) {
      PPCContext c = ctx;
      c.r3.u64 = REX_LOAD_U32(list + 4 * at);
      sub_82117868(c, base);
      if (c.r3.u32 == 0 || int16_t(REX_LOAD_U16(c.r3.u32 + 398)) <= key) break;
      REX_STORE_U32(list + 4 * (at + 1), REX_LOAD_U32(list + 4 * at));
      REX_STORE_U32(list + 4 * (at + 226), REX_LOAD_U32(list + 4 * (at + 225)));
      --at;
    }
    REX_STORE_U32(list + 4 * (at + 1), uint32_t(index));
    REX_STORE_U32(list + 4 * (at + 226), 1);
    ++kept;
  }
  REX_STORE_U32(list, uint32_t(kept));
  if (REXCVAR_GET(realsteel_dump_robots)) {
    std::string order;
    const uint32_t table = LoadBE32(base, 0x824B0628u);
    for (int i = 0; i < kept; ++i) {
      const uint32_t index = REX_LOAD_U32(list + 4 * (i + 1));
      order += std::to_string(index) + "/" + std::to_string(REX_LOAD_U32(list + 4 * (i + 226)));
      const uint32_t slot = index < 225 ? (uint32_t(base[0x824302E0u + 2 * index]) << 8) | base[0x824302E0u + 2 * index + 1] : 512;
      if (table != 0 && slot < 512) {
        const uint8_t* rec = base + table + slot * 420u;
        char b[64];
        std::snprintf(b, sizeof(b), "[s%u k%02x%02x i%02x%02x c%u]", slot, rec[398], rec[399], rec[400], rec[401], rec[412]);
        order += b;
      }
      order += " ";
    }
    REXLOG_INFO("[robots] select list (caller {:#x}, {} of {}): {}", static_cast<uint32_t>(ctx.lr), kept, n, order);
  }
}

extern "C" REX_FUNC(sub_82407508) {
  for (int index : realsteel::mods::FullRobotIndices()) {
    if (index > 0 && index < 225 && base[0x82430618u + index] != 1) {
      base[0x82430618u + index] = 1;
      REXLOG_INFO("[robots] robot index {} enabled for a full robot", index);
    }
  }
  const std::string list = REXCVAR_GET(realsteel_extra_robots);
  size_t start = 0;
  while (start < list.size()) {
    size_t end = list.find(',', start);
    if (end == std::string::npos) end = list.size();
    const int index = std::atoi(list.substr(start, end - start).c_str());
    if (index > 0 && index < 225) {
      base[0x82430618u + index] = 1;
      REXLOG_INFO("[robots] robot index {} enabled", index);
    }
    start = end + 1;
  }
  __imp__sub_82407508(ctx, base);
  FillExtraRobots(ctx, base);
}

// Part stat records: r3 = table object, r4 = group, r5 = slot, r6 = part id
// -> 196-byte record (or 0). sub_82092598 is the same with the slot taken
// from the table object (r5 = part id). Logged once per (caller, group,
// slot, part) to see which parts a robot's stats come from.
namespace {
void LogPartStats(const char* which, uint32_t caller, uint32_t group, uint32_t slot, uint32_t part, uint32_t rec, uint8_t* base) {
  static std::mutex m;
  static std::set<std::string> seen;
  char key[96];
  std::snprintf(key, sizeof(key), "%s %x %u %u %u", which, caller, group, slot, part);
  std::lock_guard<std::mutex> lock(m);
  if (!seen.insert(key).second) return;
  const uint32_t hp = rec ? ((uint32_t(base[rec]) << 8) | base[rec + 1]) : 0;
  REXLOG_INFO("[robots] part stats {} by {:#x}: group {} slot {} part {} -> {:#x} (u16[0] {})", which, caller, group, slot, part, rec, hp);
}
}  // namespace

extern "C" REX_FUNC(sub_82092678) {
  const uint32_t caller = static_cast<uint32_t>(ctx.lr), group = ctx.r4.u32, slot = ctx.r5.u32, part = ctx.r6.u32;
  __imp__sub_82092678(ctx, base);
  if (REXCVAR_GET(realsteel_dump_robots)) LogPartStats("A", caller, group, slot, part, ctx.r3.u32, base);
}


// Called from the sub_82092598 hook in realsteel_mods.cpp (slot, part id ->
// stat record of the current group).
void realsteel_robots_part_stats(uint32_t caller, uint32_t slot, uint32_t id, uint32_t rec, uint8_t* base) {
  if (REXCVAR_GET(realsteel_dump_robots)) LogPartStats("B", caller, 99, slot, id, rec, base);
}

// Robot stats from its parts: r3 = stat tables, r4 = output (11 slots x 88
// bytes of floats), r5 = part ids (u32 per slot). Logged per distinct part
// list with the caller.
extern "C" REX_FUNC(sub_820C7E40) {
  const uint32_t caller = static_cast<uint32_t>(ctx.lr), out = ctx.r4.u32, ids = ctx.r5.u32;
  // the robot the totals (sub_820C8998) that follow on this thread are for
  realsteel::robots::t_lab_body = REX_LOAD_U32(ids + 4);
  for (uint32_t slot = 1; slot <= 7; ++slot) realsteel::robots::t_lab_parts[slot] = REX_LOAD_U32(ids + 4 * slot);
  __imp__sub_820C7E40(ctx, base);
  if (!REXCVAR_GET(realsteel_dump_robots)) return;
  std::string list;
  for (int s = 0; s < 11; ++s) list += std::to_string(REX_LOAD_U32(ids + 4 * s)) + " ";
  static std::mutex m;
  static std::set<std::string> seen;
  std::lock_guard<std::mutex> lock(m);
  if (!seen.insert(std::to_string(caller) + list).second) return;
  std::string f1;
  for (int k = 0; k < 22; ++k) {
    const uint32_t bits = REX_LOAD_U32(out + 88 + 4 * k);
    float v;
    std::memcpy(&v, &bits, 4);
    char b[24];
    std::snprintf(b, sizeof(b), "%g ", v);
    f1 += b;
  }
  REXLOG_INFO("[robots] stats from parts by {:#x}: ids {}| slot1 {}", caller, list, f1);
}

// A robot's part list (r3 = tables, r4 = output u32 x 11, r5 = robot index).
// A full robot's parts are its own (its stats): slots 1..7 from the mod
// loader; the chip slots 8..10 are Atom's (0) unless the loader gave others.
extern "C" REX_FUNC(sub_820C7350) {
  const uint32_t out = ctx.r4.u32, robot = ctx.r5.u32, caller = static_cast<uint32_t>(ctx.lr);
  __imp__sub_820C7350(ctx, base);
  uint32_t ids[11];
  if (realsteel::mods::FullRobotParts(int(robot), ids)) {
    for (int slot = 1; slot <= 10; ++slot) {
      const uint32_t id = slot <= 7 ? ids[slot] : 0;
      REX_STORE_U32(out + 4 * slot, id);
    }
    ctx.r3.u64 = 1;
  }
  realsteel::robots::NoteList(base, out, int(robot), 0);
  if (!REXCVAR_GET(realsteel_dump_robots)) return;
  static std::mutex m;
  static std::set<uint32_t> seen;
  std::lock_guard<std::mutex> lock(m);
  if (!seen.insert(robot).second) return;
  std::string list;
  for (int s = 0; s < 11; ++s) list += std::to_string(int32_t(REX_LOAD_U32(out + 4 * s))) + " ";
  REXLOG_INFO("[robots] part list of robot {} (by {:#x}): {}", robot, caller, list);
}

// A fighter's part list (r3 = tables, r4 = output u32 x 11, r5 = fighter), used when a fight works the robots out
// (sub_820C94B8 -> sub_820C92E8). A full robot gets its own parts.
extern "C" REX_FUNC(sub_820C8388) {
  const uint32_t out = ctx.r4.u32, fighter = ctx.r5.u32;
  __imp__sub_820C8388(ctx, base);
  // +80: robot index * 100 + colour variant (5202), or a garage robot (0..6)
  const uint32_t id = REX_LOAD_U32(fighter + 80), robot = id >= 100 ? id / 100 : id;
  uint32_t ids[11];
  if (robot != 225 && realsteel::mods::FullRobotParts(int(robot), ids)) {
    for (int slot = 1; slot <= 10; ++slot) REX_STORE_U32(out + 4 * slot, slot <= 7 ? ids[slot] : 0);
    ctx.r3.u64 = 1;
  }
  realsteel::achievements::PartsWorn(fighter, REX_LOAD_U32(out + 4));
  realsteel::robots::NoteList(base, out, id >= 100 ? int(robot) : -1, fighter);
  if (REXCVAR_GET(realsteel_dump_robots)) {
    std::string list;
    for (int s = 0; s < 11; ++s) list += std::to_string(int32_t(REX_LOAD_U32(out + 4 * s))) + " ";
    REXLOG_INFO("[robots] fighter parts: robot {} -> {} (fighter {:#x})", robot, list, fighter);
  }
}

// The loadout with the paint by robot index (r4): what robots made of parts are
// built from. Records: u8 parts, u16 index at +2, then a pointer to 68 bytes a
// part (u16 id, u8 slot, at +20 four colours and the lights', the rest logos).
// The game loads its own only; a mod's fighter gets FUSION's (65) with its own
// parts, in white: their pictures have the colours.
extern "C" REX_FUNC(sub_820E55C8) {
  const uint32_t table = ctx.r3.u32, index = ctx.r4.u32, a = ctx.r5.u32, b = ctx.r6.u32;
  if (REXCVAR_GET(realsteel_dump_robots)) REXLOG_INFO("[robots] loadout of {} asked by {:#x}", index, uint32_t(ctx.lr));
  if (!realsteel::mods::FighterFromParts(int(index))) {
    __imp__sub_820E55C8(ctx, base);
    return;
  }
  constexpr uint32_t kHead = 8, kPart = 68, kParts = 10, kSize = kHead + kPart * kParts;
  static std::mutex m;
  static std::map<uint32_t, uint32_t> made;
  std::lock_guard<std::mutex> lock(m);
  uint32_t& own = made[index];
  if (own == 0) {
    ctx.r3.u64 = table, ctx.r4.u64 = 65, ctx.r5.u64 = a, ctx.r6.u64 = b;
    __imp__sub_820E55C8(ctx, base);
    const uint32_t like = ctx.r3.u32;
    uint32_t ids[11];
    if (like == 0 || base[like] != kParts || !realsteel::mods::FullRobotParts(int(index), ids)) {
      REXLOG_WARN("[robots] no loadout for fighter {}", index);
      ctx.r3.u64 = 0;
      return;
    }
    own = rex::system::kernel_memory()->SystemHeapAlloc(kSize);
    if (own == 0) return;
    std::memcpy(base + own, base + like, kHead);
    std::memcpy(base + own + kHead, base + REX_LOAD_U32(like + 4), kPart * kParts);
    REX_STORE_U16(own + 2, uint16_t(index));
    REX_STORE_U32(own + 4, own + kHead);
    for (uint32_t k = 0; k < kParts; ++k) {
      const uint32_t part = own + kHead + k * kPart, slot = base[part + 2];
      if (slot < 1 || slot > 7) continue;
      REX_STORE_U16(part, uint16_t(ids[slot]));
      std::memset(base + part + 20, 0xFF, 16);
      REX_STORE_U32(part + 36, 0xFF000000u | realsteel::mods::FighterLights(int(index)));
      std::memset(base + part + 40, 0xFF, 28);
    }
    REXLOG_INFO("[robots] loadout of fighter {} made", index);
  }
  ctx.r3.u64 = own;
}

// Loadouts -> the 88-byte part tables (reads *(0x824AFD34) + 2052).
// Per robot slot (index -> slot through the u16 table at 0x824302E0) 11
// entries of 8 bytes (u16 part id, u16 ...): what fights build a robot from.
// The loadout records a full robot's index has are not loaded (the title
// update's 79 only), so its entries are Atom's (robot 100) with its own part
// ids in slots 1..7.
extern "C" REX_FUNC(sub_82118AB0) {
  __imp__sub_82118AB0(ctx, base);
  if (const uint32_t table = REX_LOAD_U32(0x824B0628u)) {
    auto slot_of = [&](int index) { return uint32_t(REX_LOAD_U16(0x824302E0u + 2 * index)); };
    const uint32_t atom = table + 0x17958 + slot_of(100) * 88;
    for (int index : realsteel::mods::FullRobotIndices()) {
      uint32_t ids[11];
      const uint32_t extra = ExtraRecord(uint32_t(index), 2);
      const uint32_t slot = extra != 0 ? 0 : index < 225 ? slot_of(index) : 512;
      if (slot >= 225 || !realsteel::mods::FullRobotParts(index, ids)) continue;
      const uint32_t own = extra != 0 ? extra : table + 0x17958 + slot * 88;
      std::memmove(base + own, base + atom, 88);
      for (int k = 1; k <= 7; ++k) REX_STORE_U16(own + k * 8, uint16_t(ids[k]));
      REXLOG_INFO("[robots] fight parts of robot {} (slot {}): {} {} {} {} {} {} {}", index, slot, ids[1], ids[2], ids[3], ids[4],
                  ids[5], ids[6], ids[7]);
    }
  }
  if (!REXCVAR_GET(realsteel_dump_robots)) return;
  const uint32_t holder = REX_LOAD_U32(0x824AFD34u);
  const uint32_t obj = holder ? holder + 2052 : 0;
  const uint32_t count = obj ? REX_LOAD_U32(obj + 4) : 0;
  const uint32_t table = REX_LOAD_U32(0x824B0628u);
  std::string slot2;
  for (int k = 0; k < 11 && table; ++k) {
    char b[24];
    std::snprintf(b, sizeof(b), "%u/%u ", REX_LOAD_U16(table + 0x17958 + 2 * 88 + k * 8), REX_LOAD_U16(table + 0x17958 + 2 * 88 + k * 8 + 2));
    slot2 += b;
  }
  std::string idx;
  const uint32_t arr = obj ? REX_LOAD_U32(obj + 20) : 0;
  for (uint32_t i = 0; arr && i < count && i < 120; ++i) idx += std::to_string(REX_LOAD_U16(arr + i * 8 + 2)) + " ";
  REXLOG_INFO("[robots] loadouts loaded: {} records; robot 52's table: {}; indices: {}", count, slot2, idx);
}

// ---------------------------------------------------------------------------
// Robot lab (the overlay's Debug tab): robot-wide figures of full robots.
//
// How the game works a robot out (sub_820C9220: tables, out, part ids, record,
// robot): sub_820C7E40 fills 11 blocks of 88 bytes (slots 1..10 = parts, 22
// words each), sub_820C8468 sums words 0..4 of the parts into the totals
// block (slot 11, out + 968), and sub_820C8998 adds the weight / power ratio
// brackets and works out the values fights use from the totals (out + 1064..:
// speed levels looked up from the clamped integer words). The figure getter
// sub_820913D8 reads the totals block:
//   word 0 Core HP, 1 power charge, 2 attack (arms), 3 defense (floats);
//   4 mobility, 5 movement speed, 6 punch speed, 8 resilience, 9 damage
//   recovery, 10 power recovery (integers); 18 weight.
// The lab runs sub_820C8998 twice for a full robot with values set: once to
// see what the brackets add, then with the integer words chosen so the
// result is the set value (so the fight's speed levels follow); float words
// are scaled afterwards together with the parts' own values (an arm's attack,
// a part's defense), since fights read those per part.
//
// Values come from the robot's robot.txt [feel] section (key = value) and
// can be changed live on the Debug tab; Save config writes them as a [feel]
// section to robot_lab_<name>.txt next to the game.
// ---------------------------------------------------------------------------
REXCVAR_DEFINE_STRING(realsteel_robot_lab_set, "", "Real Steel",
                      "Development: robot lab presets, robot:key:value;... (key as in [feel])");

namespace realsteel::robots {
namespace {
std::mutex g_lab_mutex;
std::map<int, LabRobot> g_lab;            // robot index -> state
bool g_lab_loaded = false;

const LabFeel* FeelByKey(const std::string& key) {
  for (const LabFeel& f : LabFeels())
    if (key == f.key) return &f;
  return nullptr;
}

const LabFeel* FeelByStat(int stat) {
  for (const LabFeel& f : LabFeels())
    if (f.stat == stat) return &f;
  return nullptr;
}

// [feel] of a robot.txt: key = value lines.
void ReadFeel(const std::filesystem::path& folder, LabRobot& r) {
  if (folder.empty()) return;
  std::ifstream f(folder / "robot.txt");
  bool in_feel = false;
  for (std::string line; std::getline(f, line);) {
    line = line.substr(0, line.find('#'));
    while (!line.empty() && std::isspace(uint8_t(line.back()))) line.pop_back();
    while (!line.empty() && std::isspace(uint8_t(line.front()))) line.erase(line.begin());
    if (line.empty()) continue;
    if (line.front() == '[') {
      std::string section;
      for (char c : line)
        if (std::isalpha(uint8_t(c))) section.push_back(char(std::tolower(uint8_t(c))));
      in_feel = section == "feel";
      continue;
    }
    const size_t eq = line.find('=');
    if (!in_feel || eq == std::string::npos) continue;
    std::string key;
    for (char c : line.substr(0, eq))
      if (!std::isspace(uint8_t(c))) key.push_back(char(std::tolower(uint8_t(c))));
    if (const LabFeel* feel = FeelByKey(key)) {
      r.feel[feel->stat] = std::atoi(line.c_str() + eq + 1);
    } else {
      REXLOG_WARN("[robots] robot {}: [feel] {} in its robot.txt is not a figure the lab knows (ignored)", r.name, key);
    }
  }
}

void LoadLabRobots() {
  if (g_lab_loaded) return;
  g_lab_loaded = true;
  for (const auto& [index, name] : realsteel::mods::FullRobots()) {
    LabRobot r;
    r.index = index;
    r.name = name;
    realsteel::mods::FullRobotParts(index, r.ids);
    ReadFeel(realsteel::mods::FullRobotFolder(index), r);
    g_lab[index] = r;
  }
  // --realsteel_robot_lab_set="robot:key:value;...": preset values (scripted
  // tests)
  const std::string preset = REXCVAR_GET(realsteel_robot_lab_set);
  size_t start = 0;
  while (start < preset.size()) {
    size_t end = preset.find(';', start);
    if (end == std::string::npos) end = preset.size();
    int robot = 0, value = 0;
    char key[40] = {};
    if (std::sscanf(preset.substr(start, end - start).c_str(), "%d:%39[a-z_]:%d", &robot, key, &value) == 3) {
      auto it = g_lab.find(robot);
      const LabFeel* feel = FeelByKey(key);
      if (it != g_lab.end() && feel != nullptr) it->second.feel[feel->stat] = value;
    }
    start = end + 1;
  }
}

float LoadF(uint8_t* base, uint32_t address) {
  const uint32_t bits = REX_LOAD_U32(address);
  float v;
  std::memcpy(&v, &bits, 4);
  return v;
}

void StoreF(uint8_t* base, uint32_t address, float v) {
  uint32_t bits;
  std::memcpy(&bits, &v, 4);
  REX_STORE_U32(address, bits);
}

double Word(uint8_t* base, uint32_t totals, const LabFeel& f) {
  return f.is_float ? double(LoadF(base, totals + 4 * f.word)) : double(int32_t(REX_LOAD_U32(totals + 4 * f.word)));
}
}  // namespace

const std::vector<LabFeel>& LabFeels() {
  static const std::vector<LabFeel> kFeels = {
      {"core_hp", "Core HP", 0, 0, true},
      {"attack", "Attack (hits hurt)", 2, 2, true},
      {"defense", "Defense", 3, 3, true},
      {"punch_speed", "Punch speed", 7, 6, false},
      {"movement_speed", "Movement speed", 8, 5, false},
      {"mobility", "Mobility", 9, 4, false},
      {"resilience", "Resilience", 4, 8, false},
      {"damage_recovery", "Damage recovery", 5, 9, false},
      {"power_recovery", "Power recovery", 6, 10, false},
      {"power_charge", "Power charge", 1, 1, true},
  };
  return kFeels;
}

// Robot being worked out on this thread (its body part id), set by the
// sub_820C7E40 hook.
thread_local uint32_t t_lab_body = 0;
thread_local uint32_t t_lab_parts[8] = {};   // its parts by slot, 1..7
// Whose part list was asked for last on this thread, and what it was.
thread_local int t_list_robot = -1;
thread_local uint32_t t_list_fighter = 0, t_list_parts[8] = {};
thread_local int t_ladder = -1;   // the stage record whose opponents are being listed

// How strong the robot being worked out is as a league's opponent, percent.
int LeagueStrength(uint8_t* base) {
  if (t_list_robot < 0 || !std::equal(t_lab_parts + 1, t_lab_parts + 8, t_list_parts + 1)) return 100;
  int record = t_ladder;
  if (record < 0) {
    // the list to choose the opponent from, the versus screen, the fight
    constexpr uint32_t kWhat = 0x824B0268 + 688, kNet = 0x824B0260;   // the match: 12 = single player
    const uint32_t what = REX_LOAD_U32(kWhat), net = REX_LOAD_U32(kNet);
    if (net != 0 && REX_LOAD_U32(net + 29808 + 4) != 0) return 100;   // online
    if (what != 12 && (what != 0 || t_list_fighter != 0)) return 100;
    if (realsteel::versus::LocalMultiplayer()) return 100;
    if (t_list_fighter != 0 && REX_LOAD_U32(t_list_fighter + 1284) != 1) return 100;
    record = realsteel::ui_text::ChosenStage();
  }
  return record < 0 ? 100 : realsteel::mods::OpponentStrength(record, t_list_robot);
}

void NoteList(uint8_t* base, uint32_t list, int robot, uint32_t fighter) {
  t_list_robot = robot;
  t_list_fighter = fighter;
  for (uint32_t slot = 1; slot <= 7; ++slot) t_list_parts[slot] = REX_LOAD_U32(list + 4 * slot);
}

// sub_820C8998 (r3 = tables, r4 = out) with the lab's values for a full robot.
void LabTotals(PPCContext& ctx, uint8_t* base) {
  const uint32_t out = ctx.r4.u32, totals = out + 968;
  int index = -1;
  std::map<int, int> feel;
  {
    std::lock_guard<std::mutex> lock(g_lab_mutex);
    LoadLabRobots();
    for (const auto& [i, r] : g_lab)
      // all of them: a garage robot may wear just the body of a mod
      if (t_lab_body != 0 && std::equal(r.ids + 1, r.ids + 8, t_lab_parts + 1)) {
        index = i;
        feel = r.feel;
      }
  }
  const bool equalise = realsteel::versus::Equalising();
  const int strength = LeagueStrength(base);
  if (index < 0 && !equalise && strength == 100) {
    __imp__sub_820C8998(ctx, base);
    return;
  }
  constexpr uint32_t kSize = 1100;   // the stat blocks and what sub_820C8998 derives
  std::vector<uint8_t> before(base + out, base + out + kSize);
  std::map<int, int32_t> pre;   // integer words before the brackets
  for (const LabFeel& f : LabFeels())
    if (!f.is_float) pre[f.word] = int32_t(REX_LOAD_U32(totals + 4 * f.word));
  const PPCContext saved = ctx;
  __imp__sub_820C8998(ctx, base);
  std::map<int, double> game;
  for (const LabFeel& f : LabFeels()) game[f.stat] = Word(base, totals, f);
  // works the robot out again so that it ends up with |values| (by stat)
  auto apply = [&](const std::map<int, double>& values) {
    // integer words: what the brackets add, taken off the set value
    std::map<int, int32_t> want;
    for (const auto& [stat, value] : values) {
      const LabFeel* f = FeelByStat(stat);
      if (f == nullptr || f->is_float) continue;
      want[f->word] = int32_t(value) - (int32_t(game[stat]) - pre[f->word]);
    }
    std::memcpy(base + out, before.data(), kSize);
    for (const auto& [word, value] : want) REX_STORE_U32(totals + 4 * word, uint32_t(value));
    ctx = saved;
    __imp__sub_820C8998(ctx, base);
    // float words: scale the total and every part's value
    for (const auto& [stat, value] : values) {
      const LabFeel* f = FeelByStat(stat);
      if (f == nullptr || !f->is_float) continue;
      const float now = LoadF(base, totals + 4 * f->word);
      if (now <= 0.0f) continue;
      const float scale = float(value) / now;
      for (int slot = 1; slot <= 11; ++slot) {
        const uint32_t a = out + slot * 88 + 4 * f->word;
        StoreF(base, a, LoadF(base, a) * scale);
      }
    }
  };
  std::map<int, double> values(feel.begin(), feel.end());
  if (strength < 100)
    for (int stat : {0, 1, 2, 3}) values[stat] = (values.count(stat) ? values[stat] : game[stat]) * strength / 100;
  if (!values.empty()) apply(values);
  if (equalise || strength > 100) {
    auto rating = [&] {
      PPCContext c = saved;
      c.r3.u64 = out;
      __imp__sub_820C8F10(c, base);
      return double(c.r3.s32);
    };
    std::map<int, double> v;
    for (const LabFeel& f : LabFeels()) v[f.stat] = Word(base, totals, f);
    const double old = rating();
    const realsteel::versus::Figures had{v[0], v[1], v[2], v[3], int(v[9]), int(v[8]), int(v[7]), int(v[4]), int(v[5]), int(v[6])};
    const realsteel::versus::Figures e = equalise ? realsteel::versus::EqualFigures(had, old, base)
                                                  : realsteel::versus::StrongFigures(had, old, strength, base);
    apply({{0, e.hp}, {1, e.power}, {2, e.attack}, {3, e.defense}, {9, e.mobility}, {8, e.movement}, {7, e.punch},
           {4, e.resilience}, {5, e.damage_recovery}, {6, e.power_recovery}});
    if (REXCVAR_GET(realsteel_dump_robots))
      REXLOG_INFO("[versus] body {}: rating {:.0f} -> {:.0f}", t_lab_body, old, rating());
  }
  std::lock_guard<std::mutex> lock(g_lab_mutex);
  auto it = g_lab.find(index);
  if (it != g_lab.end()) it->second.game = game;
}

std::vector<LabRobot> LabRobots() {
  std::lock_guard<std::mutex> lock(g_lab_mutex);
  LoadLabRobots();
  std::vector<LabRobot> out;
  for (const auto& [index, r] : g_lab) out.push_back(r);
  return out;
}

void LabSet(int index, int stat, int value) {
  std::lock_guard<std::mutex> lock(g_lab_mutex);
  LoadLabRobots();
  auto it = g_lab.find(index);
  if (it != g_lab.end()) it->second.feel[stat] = value;
}

void LabClear(int index, int stat) {
  std::lock_guard<std::mutex> lock(g_lab_mutex);
  auto it = g_lab.find(index);
  if (it != g_lab.end()) it->second.feel.erase(stat);
}

void LabReset(int index) {
  std::lock_guard<std::mutex> lock(g_lab_mutex);
  auto it = g_lab.find(index);
  if (it != g_lab.end()) it->second.feel.clear();
}

void LabTotal(int robot, int stat, double value) {
  std::lock_guard<std::mutex> lock(g_lab_mutex);
  LoadLabRobots();
  auto it = g_lab.find(robot);
  if (it != g_lab.end()) it->second.totals[stat] = value;
}

const char* LabFigureName(int stat) {
  static const char* kNames[] = {"Core HP", "Power charge", "Total attack", "Total defense", "Resilience",
                                 "Damage recovery", "Power recovery", "Punch speed", "Movement speed", "Mobility",
                                 "Battle rating", "Size", "Weight"};
  return stat >= 0 && stat < 13 ? kNames[stat] : "?";
}

// The set values as a robot.txt [feel] section, written to
// robot_lab_<name>.txt next to the game.
std::string LabSave(int index) {
  std::lock_guard<std::mutex> lock(g_lab_mutex);
  auto it = g_lab.find(index);
  if (it == g_lab.end()) return std::string();
  const LabRobot& r = it->second;
  std::string text = "# Robot lab values for " + r.name + " (robot " + std::to_string(r.index) +
                     "): the [feel] section of its robot.txt\n[feel]\n";
  for (const LabFeel& f : LabFeels()) {
    const auto v = r.feel.find(f.stat);
    if (v != r.feel.end()) text += std::string(f.key) + " = " + std::to_string(v->second) + "\n";
  }
  text += "\n# the game's own figures (without the lab):\n";
  for (const LabFeel& f : LabFeels()) {
    const auto g = r.game.find(f.stat);
    if (g != r.game.end()) text += "#   " + std::string(f.key) + " " + std::to_string(int(g->second + 0.5)) + "\n";
  }
  std::string file = "robot_lab_";
  for (char c : r.name) file.push_back(std::isalnum(uint8_t(c)) ? char(std::tolower(uint8_t(c))) : '_');
  file += ".txt";
  if (FILE* f = std::fopen(file.c_str(), "w")) {
    std::fputs(text.c_str(), f);
    std::fclose(f);
  }
  REXLOG_INFO("[robots] lab: {} saved to {}", r.name, file);
  return file;
}
}  // namespace realsteel::robots

// A robot worked out from its part ids (r5, u32 per slot; the body's at +4).
extern "C" REX_FUNC(sub_820C9220) {
  if (REXCVAR_GET(realsteel_dump_robots)) {
    static std::mutex m;
    static std::set<std::string> seen;
    std::string list;
    for (int s = 0; s < 11; ++s) list += std::to_string(int32_t(REX_LOAD_U32(ctx.r5.u32 + 4 * s))) + " ";
    const std::string key = std::to_string(uint32_t(ctx.lr)) + " " + list + std::to_string(ctx.r7.u32);
    std::lock_guard<std::mutex> lock(m);
    if (seen.insert(key).second)
      REXLOG_INFO("[robots] stats by {:#x}: ids {}| record {:#x} robot {}", uint32_t(ctx.lr), list, ctx.r6.u32, ctx.r7.u32);
  }
  __imp__sub_820C9220(ctx, base);
}

// The totals with the brackets (r3 = tables, r4 = out).
extern "C" REX_FUNC(sub_820C8998) {
  realsteel::robots::LabTotals(ctx, base);
}

// A robot-wide figure: r3 = robot index, r4 = stat id -> f1.
extern "C" REX_FUNC(sub_820913D8) {
  const uint32_t robot = ctx.r3.u32, stat = ctx.r4.u32;
  realsteel::versus::FigureShown();
  __imp__sub_820913D8(ctx, base);
  realsteel::robots::LabTotal(int(robot), int(stat), ctx.f1.f64);
  if (REXCVAR_GET(realsteel_dump_robots)) {
    static std::mutex m;
    static std::set<uint64_t> seen;
    std::lock_guard<std::mutex> lock(m);
    const int64_t v = int64_t(ctx.f1.f64 * 100.0);
    if (seen.insert((uint64_t(robot) << 48) | (uint64_t(stat) << 40) | (uint64_t(v) & 0xFFFFFFFFFFull)).second)
      REXLOG_INFO("[robots] figure robot {} stat {} = {}", robot, stat, ctx.f1.f64);
  }
}

// Motion banks: sub_820A9ED8(manager, data, slot) installs a bank (/MOT/<x>
// items 0..3) and sub_820A9F38 the event bank of a slot; sub_820A9FA0(slots,
// act, sub, track, ...) finds a motion (0 = not found). When the game
// installs its own bank (slot 0), the full robots' merged bank (the mod
// loader's FullRobotMotions: free act ids in the stock categories) goes into slot 2 -
// slot 1 is the title update's / an add-on's.
namespace {
uint32_t GuestCopy(uint8_t* base, const std::vector<uint8_t>& bytes, uint32_t& cache) {
  if (bytes.empty()) return 0;
  if (cache == 0) {
    cache = rex::system::kernel_memory()->SystemHeapAlloc(uint32_t(bytes.size()));
    if (cache != 0) std::memcpy(base + cache, bytes.data(), bytes.size());
  }
  return cache;
}
uint32_t g_robot_bank = 0, g_robot_events = 0;
constexpr uint32_t kRobotSlot = 2;
}  // namespace

extern "C" REX_FUNC(sub_820A9ED8) {
  const uint32_t manager = ctx.r3.u32, data = ctx.r4.u32, slot = ctx.r5.u32;
  const PPCContext saved = ctx;
  __imp__sub_820A9ED8(ctx, base);
  if (data != 0) {
    const uint32_t dir = data + 0x1000 + REX_LOAD_U16(data + 0x1000);
    REXLOG_INFO("[robots] motion bank slot {}: {} motions", slot, REX_LOAD_U32(dir));
  }
  if (data != 0 && slot <= 1) {
    PPCContext c = saved;
    realsteel::mods::MotionBankInstalled(c, base, manager, data, slot);
  }
  if (slot != 0 || data == 0) return;
  const uint32_t ours = GuestCopy(base, realsteel::mods::FullRobotMotions(), g_robot_bank);
  if (ours == 0) return;
  PPCContext c = saved;
  c.r3.u64 = manager;
  c.r4.u64 = ours;
  c.r5.u64 = kRobotSlot;
  __imp__sub_820A9ED8(c, base);
  REXLOG_INFO("[robots] robots' motion bank in slot {} ({} motions)", kRobotSlot,
              REX_LOAD_U32(ours + 0x1000 + REX_LOAD_U16(ours + 0x1000)));
}

extern "C" REX_FUNC(sub_820A9F38) {
  const uint32_t manager = ctx.r3.u32, data = ctx.r4.u32, slot = ctx.r5.u32;
  const PPCContext saved = ctx;
  __imp__sub_820A9F38(ctx, base);
  if (data != 0 && slot <= 1) {
    PPCContext c = saved;
    realsteel::mods::EventBankInstalled(c, base, manager, data, slot);
  }
  if (slot != 0 || data == 0) return;
  const uint32_t ours = GuestCopy(base, realsteel::mods::FullRobotMotionEvents(), g_robot_events);
  if (ours == 0) return;
  PPCContext c = saved;
  c.r3.u64 = manager;
  c.r4.u64 = ours;
  c.r5.u64 = kRobotSlot;
  __imp__sub_820A9F38(c, base);
  REXLOG_INFO("[robots] robots' motion events in slot {}", kRobotSlot);
}

// Robot whose motion object is running on this thread (sub_8209FFD0 hook),
// -1 outside.
thread_local int t_motion_robot = -1;

extern "C" REX_FUNC(sub_820A9FA0) {
  realsteel::mods::TryMovesNow(base);
  const uint32_t act = ctx.r4.u32, sub = ctx.r5.u32 & 0xFF, track = ctx.r6.u32 & 0xFF, caller = uint32_t(ctx.lr);
  // a full robot's own motion for this move (its motion_map.txt), if it has one
  uint32_t own = 0;
  if (t_motion_robot >= 0 && realsteel::mods::FullRobotMotionAct(t_motion_robot, act, &own)) {
    const PPCContext saved = ctx;
    ctx.r4.u64 = own;
    __imp__sub_820A9FA0(ctx, base);
    if (ctx.r3.u32 != 0) {
      if (REXCVAR_GET(realsteel_dump_robots)) {
        static std::mutex m;
        static std::set<uint32_t> seen;
        std::lock_guard<std::mutex> lock(m);
        if (seen.insert((act << 16) | (sub << 8) | track).second)
          REXLOG_INFO("[robots] robot {} plays its own motion {} for act {} sub {}", t_motion_robot, own, act, sub);
      }
      return;
    }
    ctx = saved;
  }
  __imp__sub_820A9FA0(ctx, base);
  if (!REXCVAR_GET(realsteel_dump_robots)) return;
  static std::mutex m;
  static std::set<uint32_t> seen;
  std::lock_guard<std::mutex> lock(m);
  if (seen.insert((act << 16) | (sub << 8) | track).second)
    REXLOG_INFO("[robots] motion {} sub {} track {}: {} (by {:#x})", act, sub, track, ctx.r3.u32 ? "found" : "NOT FOUND", caller);
}

// Event bank lookup (act | 0x8000, sub, track), logged like the motions.
extern "C" REX_FUNC(sub_820AA0C8) {
  const uint32_t act = ctx.r4.u32, sub = ctx.r5.u32 & 0xFF, track = ctx.r6.u32 & 0xFF;
  __imp__sub_820AA0C8(ctx, base);
  if (!REXCVAR_GET(realsteel_dump_robots)) return;
  static std::mutex m;
  static std::set<uint32_t> seen;
  std::lock_guard<std::mutex> lock(m);
  if (seen.insert((act << 16) | (sub << 8) | track).second)
    REXLOG_INFO("[robots] events {} sub {} track {}: {}", act & 0x7FFF, sub, track, ctx.r3.u32 ? "found" : "NOT FOUND");
}

// A fighter's motion object M (class pointer 0x820028A4 at +0, itself at
// +24, the fighter at +32; fighter+80 = robot index * 100 + colour variant,
// or a garage robot 0..6) runs its current motion's event script
// (sub_8209FFD0(M); the pose is evaluated from there). Its motion state is
// at M+864 (act +68, sub +70, track +71).
namespace {
int RobotOfMotionObject(uint8_t* base, uint32_t m) {
  if (m < 0x10000 || REX_LOAD_U32(m) != 0x820028A4u || REX_LOAD_U32(m + 24) != m) return -1;
  const uint32_t fighter = REX_LOAD_U32(m + 32);
  if (fighter < 0x10000) return -1;
  const uint32_t id = REX_LOAD_U32(fighter + 80);
  return int(id >= 100 ? id / 100 : id);
}
}  // namespace

extern "C" REX_FUNC(sub_8209FFD0) {
  const int previous = t_motion_robot;
  t_motion_robot = RobotOfMotionObject(base, ctx.r3.u32);
  __imp__sub_8209FFD0(ctx, base);
  t_motion_robot = previous;
}

// A motion state S starts (looks its motion up): its motion object is
// S - 864 (the current state), else found by its markers just before S.
extern "C" REX_FUNC(sub_820A98A0) {
  const uint32_t state = ctx.r3.u32;
  int robot = RobotOfMotionObject(base, state - 864);
  for (uint32_t off = 4; robot < 0 && off <= 4096 && off < state; off += 4) robot = RobotOfMotionObject(base, state - off);
  const int previous = t_motion_robot;
  t_motion_robot = robot;
  // It then goes on by its rate (+12); a move that stacks plays faster.
  const uint32_t rate = REX_LOAD_U32(state + 12);
  const float speed = realsteel::mods::MoveSpeed(base, ctx.r4.u32);
  if (speed != 1) REX_STORE_U32(state + 12, std::bit_cast<uint32_t>(std::bit_cast<float>(rate) * speed));
  __imp__sub_820A98A0(ctx, base);
  if (speed != 1) REX_STORE_U32(state + 12, rate);
  t_motion_robot = previous;
}

// The list of a stage's opponents, with their ratings (r3 = the list).
extern "C" REX_FUNC(__imp__sub_82166D80);
extern "C" REX_FUNC(sub_82166D80) {
  realsteel::robots::t_ladder = realsteel::ui_text::ChosenStage();
  __imp__sub_82166D80(ctx, base);
  realsteel::robots::t_ladder = -1;
}
