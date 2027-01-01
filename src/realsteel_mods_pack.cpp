// realsteel - mod robots loaded by the game itself. See the header.
//
// Port of tools/mods/build_part_package.py and the parts of tools/pac/paclib.py
// it needs (Yuke's EPAC archives, PACH containers, BPE blocks, the archive
// index files). The Python stays the reference: the package written here is
// byte for byte what the Python writes (checked), apart from the catalog's
// time stamp.

#include "realsteel_achievements.h"
#include "realsteel_mods_pack.h"

#include "realsteel_archive.h"
#include "realsteel_mods_arena.h"
#include "realsteel_mods_leagues.h"
#include "realsteel_mods_list.h"
#include "realsteel_mods_moves.h"
#include "realsteel_mods_build.h"
#include "realsteel_mods_portrait.h"
#include "realsteel_model.h"
#include "realsteel_netplay.h"
#include "realsteel_mods_ids.h"
#include "realsteel_ui_text.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include <rex/cvar.h>
#include <rex/logging.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <unistd.h>
#endif

REXCVAR_DEFINE_STRING(realsteel_mods_dir, "", "Real Steel",
                      "Folder with robot mods (default: mods next to the executable)");

namespace realsteel::mods {
namespace {

using model::Utf8;

using namespace archive;

constexpr const char* kTitle = "584111E0";
constexpr const char* kPackageName = "4D4F44000000000000000000000000000000005253";  // 42 chars
// Never change this: saves record the add-ons they need by number and the game
// refuses a save when one is missing (realsteel_mods.cpp puts the package last).
constexpr uint32_t kPackageNumber = 0x16;
constexpr const char* kGroup = "0003";          // the 3000-series part group
constexpr const char* kFilePrefix = "DLC04";
constexpr uint32_t kSourcePart = 0xBBF;
constexpr int kIndexSpace = 960;                 // robot indexes 0..959: part ids 3008..3967+          // Basenja: the set every mod robot is cloned from
const char* const kSlots[] = {"BODY", "LEG", "HEAD", "L_ARM", "R_ARM", "L_GLOVE", "R_GLOVE",
                              "GENERATOR", "OIL", "MOTHERBOARD"};

// What the player is told about robots that were not loaded (shown on screen
// after start-up by the overlay, and logged).
std::mutex g_notice_mutex;
std::vector<std::string> g_notices;

void Notice(const std::string& text) {
  REXLOG_WARN("[mods] {}", text);
  std::lock_guard<std::mutex> lock(g_notice_mutex);
  g_notices.push_back(text);
}

// --- part tables -----------------------------------------------------------

// Appends a copy of record src_index to a counted table.
template <typename Patch>
void append_record(Node* node, size_t head_size, bool count_u16, size_t count_off, size_t src_index, Patch patch) {
  Bytes d = node->data;
  const uint32_t count = count_u16 ? le16(&d[count_off]) : le32(&d[count_off]);
  if (count == 0) throw Failure("empty table " + node->name);
  const size_t size = (d.size() - head_size) / count;
  if (head_size + count * size != d.size()) throw Failure("odd table size " + node->name);
  Bytes rec(d.begin() + head_size + src_index * size, d.begin() + head_size + (src_index + 1) * size);
  patch(rec);
  if (count_u16) put_le16(&d[count_off], count + 1); else put_le32(&d[count_off], count + 1);
  app(d, rec);
  node->set_data(std::move(d));
}

size_t part_index(Node* menu, uint32_t part_id) {
  const uint32_t count = le32(&menu->data[0]);
  for (uint32_t i = 0; i < count; ++i)
    if (le16(&menu->data[8 + i * 60 + 12]) == part_id) return i;
  throw Failure("part " + hex3(part_id) + " not in table " + menu->name);
}

uint32_t next_part_id(Node* menu) {
  const uint32_t count = le32(&menu->data[0]);
  uint32_t best = 0;
  for (uint32_t i = 0; i < count; ++i) best = std::max<uint32_t>(best, le16(&menu->data[8 + i * 60 + 12]));
  return best + 1;
}

using Ids = std::map<int, uint32_t>;                      // slot -> part id
using Strings = std::map<int, std::pair<uint32_t, uint32_t>>;  // slot -> (name, description)

// The part set a robot is based on: the group (0 base game, 1..3 the DLC
// groups) and the id its parts share in every slot table.
struct Base {
  int group = 3;
  uint32_t id = kSourcePart;
};

// Appends to table dst a copy of record src_index of table src (same layout).
// Stat overrides from robot.txt: slot -> (16-bit field index of the part's
// stats record -> value); see StatField and docs/modding.md "Stats".
using StatOverrides = std::map<int, std::map<int, int>>;
constexpr int kPriceField = 18;  // the price is 32-bit (fields 18 + 19)

template <typename Patch>
void append_record_from(Node* dst, Node* src, size_t head_size, bool count_u16, size_t count_off, size_t src_index, Patch patch) {
  const Bytes& sd = src->data;
  const uint32_t src_count = count_u16 ? le16(&sd[count_off]) : le32(&sd[count_off]);
  const size_t size = (sd.size() - head_size) / src_count;
  Bytes rec(sd.begin() + head_size + src_index * size, sd.begin() + head_size + (src_index + 1) * size);
  patch(rec);
  Bytes d = dst->data;
  const uint32_t count = count_u16 ? le16(&d[count_off]) : le32(&d[count_off]);
  if (head_size + count * size != d.size()) throw Failure("odd table size " + dst->name);
  if (count_u16) put_le16(&d[count_off], count + 1); else put_le32(&d[count_off], count + 1);
  app(d, rec);
  dst->set_data(std::move(d));
}

// Menu records (60 bytes), paint records (40), stat records (196): copies
// of the base set's records (from its own group) appended to group 3.
void add_part_tables(Node* dst_group, Node* dst_stats, Node* src_group, Node* src_stats, uint32_t src_id,
                     const Ids& new_ids, const Strings* strings, const uint8_t* paint,
                     const StatOverrides* stats = nullptr) {
  for (int slot = 1; slot <= 10; ++slot) {
    Node* src_menu = src_group->child(hex4(slot));
    Node* dst_menu = dst_group->child(hex4(slot));
    if (src_menu == nullptr || dst_menu == nullptr) throw Failure("menu table for slot missing");
    const size_t index = part_index(src_menu, src_id);
    const uint32_t new_id = new_ids.at(slot);
    append_record_from(dst_menu, src_menu, 8, false, 0, index, [&](Bytes& rec) {
      for (size_t off : {12u, 14u, 16u})
        if (le16(&rec[off]) == src_id) put_le16(&rec[off], new_id);
      if (strings) {
        put_le32(&rec[52], strings->at(slot).first);
        put_le32(&rec[56], strings->at(slot).second);
      }
    });
    append_record_from(dst_group->child(hex4(0x64 + slot)), src_group->child(hex4(0x64 + slot)), 4, false, 0, index,
                       [&](Bytes& rec) {
                         if (paint)
                           for (int zone = 0; zone < 4; ++zone) std::memcpy(&rec[13 + zone * 4], paint, 4);
                       });
    if (dst_stats) {
      append_record_from(dst_stats->child(hex4(slot)), src_stats->child(hex4(slot)), 8, true, 4, index, [&](Bytes& rec) {
        // The stats record: 98 little-endian 16-bit fields (196 bytes).
        // robot.txt may replace any of them; the rest stay the base set's.
        if (stats == nullptr) return;
        const auto it = stats->find(slot);
        if (it == stats->end()) return;
        for (const auto& [field, value] : it->second) {
          if (field == kPriceField) {
            if (rec.size() >= size_t(kPriceField) * 2 + 4) put_le32(&rec[size_t(kPriceField) * 2], uint32_t(std::max(0, value)));
          } else if (field >= 0 && size_t(field) * 2 + 2 <= rec.size()) {
            put_le16(&rec[size_t(field) * 2], uint16_t(std::clamp(value, 0, 65535)));
          }
        }
      });
    }
  }
}


// The areas the Designer offers for a part (see RobotSource::PaintAreas): four
// bytes of its menu record, twice, and of its paint record.
void set_areas(Node* group, int slot, uint32_t id, const std::array<uint8_t, 4>& last) {
  Node* menu = group ? group->child(hex4(slot)) : nullptr;
  Node* paint = group ? group->child(hex4(0x64 + slot)) : nullptr;
  if (!menu || !paint) throw Failure("menu table for slot missing");
  const size_t index = part_index(menu, id);
  Bytes m = menu->data, p = paint->data;
  const size_t at = 8 + index * 60, pt = 4 + index * 40;
  if (at + 60 > m.size() || pt + 40 > p.size()) throw Failure("part tables too short");
  std::memcpy(&m[at], last.data(), 4);
  std::memcpy(&m[at + 4], last.data(), 4);
  std::memcpy(&p[pt + 2], last.data(), 4);
  p[pt + 6] = *std::max_element(last.begin(), last.end());
  menu->set_data(std::move(m));
  paint->set_data(std::move(p));
}

// String tables that hold the part names: u32 0, u32 count, count x (offset,
// length incl. NUL, id, 0) sorted by id, then the texts.
std::map<uint32_t, Bytes> read_strings(const Node& node) {
  std::map<uint32_t, Bytes> out;
  const uint32_t count = le32(&node.data[4]);
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t off = le32(&node.data[8 + i * 16]), len = le32(&node.data[12 + i * 16]), id = le32(&node.data[16 + i * 16]);
    out[id] = Bytes(node.data.begin() + off, node.data.begin() + off + len);
  }
  return out;
}

void write_strings(Node* node, const std::map<uint32_t, Bytes>& strings) {
  Bytes table, body;
  const size_t base = 8 + strings.size() * 16;
  for (auto& [id, text] : strings) {
    app_le32(table, uint32_t(base + body.size()));
    app_le32(table, uint32_t(text.size()));
    app_le32(table, id);
    app_le32(table, 0);
    app(body, text);
  }
  Bytes d;
  app_le32(d, 0);
  app_le32(d, uint32_t(strings.size()));
  app(d, table);
  app(d, body);
  node->set_data(std::move(d));
}

Strings add_strings(Archive& text, Node* menu_group, uint32_t src_id, const std::string& name) {
  Strings result;
  for (auto& g : text.groups)
    for (auto& entry : g.nodes)
      entry->walk([&](Node& node) {
        if (node.has_children || node.data.size() <= 24 || le32(&node.data[16]) != 10000) return;
        auto strings = read_strings(node);
        uint32_t next = strings.rbegin()->first + 1;
        result.clear();
        for (int slot = 1; slot <= 10; ++slot) {
          Node* menu = menu_group->child(hex4(slot));
          const uint8_t* rec = &menu->data[8 + part_index(menu, src_id) * 60];
          const uint32_t name_id = le32(rec + 52);
          std::string old(strings[name_id].begin(), strings[name_id].end());
          while (!old.empty() && old.back() == 0) old.pop_back();
          const size_t space = old.find(' ');
          std::string rest = space == std::string::npos ? "" : old.substr(space);
          // one-word parts ("CARAPACE Lv.5"): say which part it is
          static const char* const kNouns[] = {"", " BODY", " LEGS", " HEAD", " ARM", " ARM", " FIST", " FIST"};
          if (slot <= 7 && (rest.empty() || rest.rfind(" Lv", 0) == 0)) rest = kNouns[slot] + rest;
          const std::string text = name + rest;
          Bytes a(text.begin(), text.end());
          a.push_back(0);
          const std::string desc = "Mod part: " + text + " (based on " + old + ")";
          Bytes b(desc.begin(), desc.end());
          b.push_back(0);
          strings[next] = a;
          strings[next + 1] = b;
          result[slot] = {next, next + 1};
          next += 2;
        }
        write_strings(&node, strings);
      });
  if (result.empty()) throw Failure("no part-name string table found");
  return result;
}

// Finds the set whose body is called "<name> ..." in the update's tables
// (groups 0..3) and that has a part with that id in every slot.
Base resolve_base(const std::string& name, Archive& tu, Archive& text) {
  std::map<uint32_t, Bytes> strings;
  for (auto& g : text.groups)
    for (auto& entry : g.nodes)
      entry->walk([&](Node& node) {
        if (strings.empty() && !node.has_children && node.data.size() > 24 && le32(&node.data[16]) == 10000)
          strings = read_strings(node);
      });
  for (int group = 0; group <= 3; ++group) {
    Node* body = tu.find("/BATS/INIT/001D/" + hex4(group) + "/0001");
    if (body == nullptr) continue;
    const uint32_t count = le32(&body->data[0]);
    for (uint32_t i = 0; i < count; ++i) {
      const uint8_t* rec = &body->data[8 + i * 60];
      const uint32_t id = le16(rec + 12), name_id = le32(rec + 52);
      if (!strings.count(name_id)) continue;
      std::string text_name(strings[name_id].begin(), strings[name_id].end());
      std::string first = text_name.substr(0, text_name.find(' '));
      for (char& c : first) c = char(std::toupper(uint8_t(c)));
      if (first != name) continue;
      bool complete = true;
      for (int slot = 1; slot <= 10 && complete; ++slot) {
        Node* table = tu.find("/BATS/INIT/001D/" + hex4(group) + "/" + hex4(slot));
        complete = false;
        if (table == nullptr) break;
        const uint32_t n = le32(&table->data[0]);
        for (uint32_t k = 0; k < n; ++k)
          if (le16(&table->data[8 + k * 60 + 12]) == id) complete = true;
      }
      if (complete) return {group, id};
    }
  }
  throw Failure("no complete part set called " + name + " (see docs/modding.md for the choices)");
}

// A core part on its own (core.txt): a generator, a hydraulic fluid or a
// motherboard for the garage. It has no model, only records: a copy of those
// of a stock one with its own name, text and figures.
struct CoreValue {
  size_t at = 0, size = 2;   // bytes of the stats record
  int value = 0;
};
constexpr int kGeneratorSlot = 8, kFluidSlot = 9, kBoardSlot = 10;

// The stock core part of that name ("KING 10Z", spaces and case do not matter).
Base resolve_core(const std::string& name, int slot, Archive& tu, Archive& text) {
  auto plain = [](const std::string& v) {
    std::string out;
    for (char c : v)
      if (c > 32 && c < 127) out.push_back(char(std::toupper(uint8_t(c))));
    return out;
  };
  std::map<uint32_t, Bytes> strings;
  for (auto& g : text.groups)
    for (auto& entry : g.nodes)
      entry->walk([&](Node& node) {
        if (strings.empty() && !node.has_children && node.data.size() > 24 && le32(&node.data[16]) == 10000)
          strings = read_strings(node);
      });
  const std::string want = plain(name);
  for (int group = 0; group <= 3 && !want.empty(); ++group) {
    Node* table = tu.find("/BATS/INIT/001D/" + hex4(group) + "/" + hex4(slot));
    if (table == nullptr) continue;
    const uint32_t count = le32(&table->data[0]);
    for (uint32_t i = 0; i < count; ++i) {
      const uint8_t* rec = &table->data[8 + i * 60];
      const auto it = strings.find(le32(rec + 52));
      if (it != strings.end() && plain(std::string(it->second.begin(), it->second.end())) == want) return {group, le16(rec + 12)};
    }
  }
  throw Failure(std::string("the game has no ") + (slot == kGeneratorSlot ? "generator" : slot == kFluidSlot ? "hydraulic fluid" : "motherboard") +
                " called " + name + " (see docs/modding.md)");
}

// The name and the description of a core part, in every language's table.
std::pair<uint32_t, uint32_t> add_core_strings(Archive& text, const std::string& name, const std::string& description) {
  std::pair<uint32_t, uint32_t> result;
  for (auto& g : text.groups)
    for (auto& entry : g.nodes)
      entry->walk([&](Node& node) {
        if (node.has_children || node.data.size() <= 24 || le32(&node.data[16]) != 10000) return;
        auto strings = read_strings(node);
        const uint32_t next = strings.rbegin()->first + 1;
        Bytes a(name.begin(), name.end()), b(description.begin(), description.end());
        a.push_back(0);
        b.push_back(0);
        strings[next] = a;
        strings[next + 1] = b;
        result = {next, next + 1};
        write_strings(&node, strings);
      });
  if (result.first == 0) throw Failure("no part-name string table found");
  return result;
}

// Copies of a stock core part's menu, paint and stats records into group 3.
void add_core_tables(Node* dst_group, Node* dst_stats, Node* src_group, Node* src_stats, uint32_t src_id, int slot, uint32_t new_id,
                     const std::pair<uint32_t, uint32_t>& strings, const std::vector<CoreValue>& values) {
  Node* src_menu = src_group ? src_group->child(hex4(slot)) : nullptr;
  Node* dst_menu = dst_group ? dst_group->child(hex4(slot)) : nullptr;
  Node* src_paint = src_group ? src_group->child(hex4(0x64 + slot)) : nullptr;
  Node* dst_paint = dst_group ? dst_group->child(hex4(0x64 + slot)) : nullptr;
  if (!src_menu || !dst_menu || !src_paint || !dst_paint) throw Failure("menu table for slot missing");
  const size_t index = part_index(src_menu, src_id);
  append_record_from(dst_menu, src_menu, 8, false, 0, index, [&](Bytes& rec) {
    for (size_t off : {12u, 14u, 16u})
      if (le16(&rec[off]) == src_id) put_le16(&rec[off], new_id);
    put_le32(&rec[52], strings.first);
    put_le32(&rec[56], strings.second);
  });
  append_record_from(dst_paint, src_paint, 4, false, 0, index, [](Bytes&) {});
  if (dst_stats == nullptr) return;
  Node* from = src_stats ? src_stats->child(hex4(slot)) : nullptr;
  Node* to = dst_stats->child(hex4(slot));
  if (!from || !to) throw Failure("stats table for slot missing");
  append_record_from(to, from, 8, true, 4, index, [&](Bytes& rec) {
    for (const CoreValue& v : values) {
      if (v.at + v.size > rec.size()) continue;
      if (v.size == 1) rec[v.at] = uint8_t(v.value);
      else if (v.size == 2) put_le16(&rec[v.at], uint16_t(v.value));
      else put_le32(&rec[v.at], uint32_t(v.value));
    }
  });
}

// The menu says "Xbox LIVE" where this port offers plain multiplayer: the
// main-menu item, that menu's title and the session items are renamed in
// every language table (string ids are the same in all of them).
const std::map<uint32_t, const char*>& menu_names() {
  static const std::map<uint32_t, const char*> kNames = {
      {41, "MULTIPLAYER"}, {502, "MULTIPLAYER"},
      {16054, "FIND MATCHES"}, {16055, "HOST MATCH"}, {16056, "HOST PRIVATE\nMATCH"},
      {47, "QUIT GAME"}, {56, "Close Real Steel"},
      // Xbox LIVE leftovers: help pages, sign-in errors, the story ending
      {22002, "3. Multiplayer"},
      {22060, "-Online: set a lobby server in the settings (F1)."},
      {22062, " etiquette and be good to each other."},
      {22305, "-Both players need the same downloadable content "},
      {22306, " and mods to fight each other online."},
      {30200, "You have been disconnected."},
      {30541, "You have been disconnected."},
      {30315, "But this ain't the end.\nThere's even stronger opponents, all around the world.\n"
              "Search for your next rival in MULTIPLAYER, and stay sharp.\n\nGuess I'll see ya around."},
      {25115, "Party (not available)"}, {25123, "Invite party (not available)"},
      {30511, "Online play is off.\nTurn it on in the settings (F1 or L3+R3)."},
      {30512, "This profile is unable to play online.\nCheck Online play in the settings (F1 or L3+R3)."}};
  return kNames;
}

void rename_menu_strings(Archive& text) {
  for (auto& g : text.groups)
    for (auto& entry : g.nodes)
      entry->walk([&](Node& node) {
        if (node.has_children || node.data.size() <= 24) return;
        auto strings = read_strings(node);
        bool changed = false;
        for (auto& [id, name] : menu_names()) {
          auto it = strings.find(id);
          if (it == strings.end()) continue;
          Bytes value(name, name + std::strlen(name));
          value.push_back(0);
          if (it->second != value) {
            it->second = value;
            changed = true;
          }
        }
        if (changed) write_strings(&node, strings);
      });
}

// --- the package -----------------------------------------------------------


struct Robot {
  std::string name;
  fs::path models;  // built/ folder, or the robot folder itself when built from source; empty: placeholder
  int index = 0;    // stable slot from the registry (ids = stock max + 1 + index)
  std::string base = "BASENJA";   // the stock set whose skeleton and stats it takes
  StatOverrides stats;            // fields of the copied stats records to change
  int wanted_index = -1;          // robot.txt "id = N": the index to use (0..959)
  bool from_source = false;       // models are made here from the folder's OBJ / PNG files
  std::string sig;                // this robot's part of the install signature
  std::string folder;             // its folder's name (parts only: a fighter's number is dealt out in scan())
  // A full robot (kind = full): its own entry in character select, one
  // skinned body in a character pack (character.bin, made by an importer on
  // the player's machine), its own icons; its parts only carry its stats.
  bool full = false;
  // A part set that is a fighter too ("fighter = yes"): built from its parts,
  // like the opponents of the game's own leagues.
  int fighter_index = -1;
  bool from_parts = false;        // (the copy as_fighter() makes)
  uint32_t lights = 0x91EBFF;     // lights = RRGGBB: the colour of a fighter's glow
  int height = 0;                 // height = 8'2: in quarter inches (0: not given)
  std::string style;              // style = NAME: fights like this robot of the game (default: Atom)
  int robot_index = -1;           // robot = N: index in the robot database (see kFullRobotSlots)
  int character = 0;              // character = N: character pack entry /EMD/<N><variant>
  std::string full_name, title, owner;
  int sort = 0;                   // sort = N: place in character select (stock keys 0x0B..0xD2)
  // stages = <stage>:<rank> ...: places in the single-player DLC stages 4-9
  // (rank 1 = the stage's boss); stage_<n>_name = its menu name
  std::vector<std::pair<int, int>> stages;
  std::map<int, std::string> stage_names;
  bool select = true;             // select = 0: not in character select (e.g. a stage-only boosted copy)
  int core = 0;                   // the slot of a core part (8..10), 0: a robot. |base| is then a stock part's name
  std::string description;        // of a core part
  std::vector<CoreValue> core_values;
};

// In mods_standard.txt and for a placeholder: "#<slot> <stock part>".
std::string core_mark(int slot, const std::string& base) { return "#" + std::to_string(slot) + " " + base; }
bool read_core_mark(const std::string& mark, int* slot, std::string* base) {
  if (mark.size() < 4 || mark[0] != '#') return false;
  const size_t space = mark.find(' ');
  const int n = std::atoi(mark.c_str() + 1);
  if (space == std::string::npos || n < kGeneratorSlot || n > kBoardSlot) return false;
  *slot = n;
  *base = mark.substr(space + 1);
  return true;
}
const char* core_default(int slot) { return slot == kGeneratorSlot ? "MIGHTY 1350" : slot == kFluidSlot ? "ENHANCED FLUID" : "STOCK CIRCUITBOARD"; }

// "8'2", "8'2.25", "8 2" -> quarter inches; 0 when it is no height below 100 feet.
int read_height(const std::string& text) {
  int feet = 0;
  double inches = 0;
  std::string t = text;
  for (char& c : t)
    if (c == '\'' || c == '"') c = ' ';
  if (std::sscanf(t.c_str(), "%d %lf", &feet, &inches) < 1 || inches < 0 || inches >= 12) return 0;
  const int quarters = feet * 48 + int(inches * 4 + 0.5);
  return feet >= 1 && feet < 100 ? quarters : 0;
}

Robot as_fighter(const Robot& r) {
  Robot f = r;
  f.full = f.from_parts = true;
  f.robot_index = r.fighter_index;
  f.character = 0;
  if (f.height == 0) f.height = (7 * 12 + 9) * 4;
  return f;
}

// Robot indices a full robot may use: 52..59 are kept for the importers this
// port ships (Pacific Rim Jaegers 52-56, ...), the rest are free for others.
// Indices the game does not load by itself are enabled by the hook in
// realsteel_robots.cpp (FullRobotIndices).
bool full_robot_slot_ok(int index) {
  return (index >= 52 && index <= 59) || (index >= 78 && index <= 99) || (index >= 116 && index <= 119) ||
         (index >= 126 && index <= 129) || (index >= 203 && index <= 219);
}
std::vector<int> g_full_robot_indices;
// Together: with 86 character select was fine, from about 120 on it shows
// wrong pictures (2026-12-31).
constexpr int kMostFighters = 80;
std::map<int, RobotRecords> g_extra_records;
std::map<int, std::vector<std::string>> g_fighter_moves;
std::set<uint32_t> g_full_robot_sort_keys;   // sort keys given to full robots in this build
std::vector<int> g_full_robot_hidden;   // select = 0
std::map<int, uint32_t> g_fighters_from_parts;   // robot index -> its lights
std::map<int, std::vector<uint32_t>> g_full_robot_parts;   // robot index -> part ids of slots 1..10
std::map<int, std::string> g_full_robot_names;
std::map<int, fs::path> g_full_robot_folders;
std::vector<uint8_t> g_full_robot_motions, g_full_robot_motion_events;
std::map<int, std::map<uint16_t, uint16_t>> g_full_robot_motion_map;   // robot -> act -> its own act

// --- character packs (EPK8: one group of entries with 8-character names
// "%06d%02d" = character number + colour variant, each a PACH) ---------------

struct CharacterPack {
  Bytes head;                                     // the first 0x4000 bytes
  std::string group;                              // "EMD "
  std::vector<std::pair<std::string, Bytes>> entries;
  std::map<std::string, fs::path> files;           // entries that come from a file (their Bytes stay empty)
  Bytes trailer;
  std::vector<std::tuple<std::string, uint32_t, uint32_t>> placed;   // after save

  explicit CharacterPack(const fs::path& path) {
    Bytes d = read_file(path);
    if (d.size() < kDataStart || std::memcmp(d.data(), "EPK8", 4) != 0) throw Failure("not a character pack: " + Utf8(path));
    const uint32_t data_size = le32(&d[8]);
    head.assign(d.begin(), d.begin() + kDataStart);
    group.assign(reinterpret_cast<const char*>(&d[0x800]), 4);
    const uint32_t count = (le32(&d[0x804]) & 0xFFFF) / 4;
    for (uint32_t i = 0; i < count; ++i) {
      const size_t o = 0x80C + size_t(i) * 16;
      const uint32_t sector = le32(&d[o + 8]), units = le32(&d[o + 12]);
      const size_t start = kDataStart + size_t(sector) * 0x800;
      if (start + size_t(units) * 0x100 > d.size()) throw Failure("truncated character pack: " + Utf8(path));
      entries.emplace_back(std::string(reinterpret_cast<const char*>(&d[o]), 8),
                           Bytes(d.begin() + start, d.begin() + start + size_t(units) * 0x100));
    }
    trailer.assign(d.begin() + std::min(d.size(), kDataStart + size_t(data_size)), d.end());
  }

  void put_file(const std::string& name, const fs::path& file) {
    files[name] = file;
    for (auto& e : entries)
      if (e.first == name) {
        e.second.clear();
        return;
      }
    entries.emplace_back(name, Bytes());
  }

  // Bodies go from file to file, and one that several entries use (a robot's
  // colours) is stored once: with many robots they would not fit in memory.
  void save(const fs::path& path) {
    std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    placed.clear();
    std::map<fs::path, std::pair<uint32_t, uint32_t>> stored;   // file -> sector, units
    std::vector<std::pair<const Bytes*, fs::path>> order;
    uint64_t sectors = 0;
    for (auto& [name, blob] : entries) {
      const auto f = files.find(name);
      const bool from_file = f != files.end();
      if (from_file) {
        const auto known = stored.find(f->second);
        if (known != stored.end()) {
          placed.emplace_back(name, known->second.first, known->second.second);
          continue;
        }
      }
      const uint64_t size = from_file ? uint64_t(fs::file_size(f->second)) : uint64_t(blob.size());
      const uint32_t sector = uint32_t(sectors), units = uint32_t((size + 0xFF) / 0x100);
      placed.emplace_back(name, sector, units);
      if (from_file) stored[f->second] = {sector, units};
      order.emplace_back(from_file ? nullptr : &blob, from_file ? f->second : fs::path());
      sectors += (size + 0x7FF) / 0x800;
    }
    if (sectors * 0x800 > 0x7FFF0000ull) throw Failure("the fighters together are larger than 2 GB");
    Bytes directory;
    app(directory, group);
    app_le32(directory, 0x10000u | uint32_t(entries.size() * 4));
    app_le32(directory, 0);
    for (const auto& [name, sector, units] : placed) {
      app(directory, name);
      app_le32(directory, sector);
      app_le32(directory, units);
    }
    if (0x800 + directory.size() > kDataStart) throw Failure("character pack directory too large");
    Bytes out = head;
    std::fill(out.begin() + 0x800, out.end(), 0);
    std::copy(directory.begin(), directory.end(), out.begin() + 0x800);
    put_le32(&out[4], uint32_t(directory.size()));
    put_le32(&out[8], uint32_t(sectors * 0x800));
    write_file(path, out);
    std::ofstream file(path, std::ios::binary | std::ios::app);
    const std::vector<char> zeros(0x800, 0);
    std::vector<char> chunk(1 << 20);
    for (const auto& [bytes, from] : order) {
      uint64_t size = 0;
      if (bytes != nullptr) {
        size = bytes->size();
        file.write(reinterpret_cast<const char*>(bytes->data()), std::streamsize(size));
      } else {
        std::ifstream in(from, std::ios::binary);
        while (in.read(chunk.data(), std::streamsize(chunk.size())) || in.gcount() > 0) {
          file.write(chunk.data(), in.gcount());
          size += uint64_t(in.gcount());
        }
        if (size != fs::file_size(from)) throw Failure("cannot read " + Utf8(from));
      }
      file.write(zeros.data(), std::streamsize((0x800 - size % 0x800) % 0x800));
    }
    file.write(reinterpret_cast<const char*>(trailer.data()), std::streamsize(trailer.size()));
    file.close();
    if (!file) throw Failure("cannot write " + Utf8(path) + " (is the disk full?)");
  }

  // Its section of an index file (8-character names: flag 0x1000).
  Bytes index_section() const {
    Bytes out;
    app(out, group);
    app_be32(out, (uint32_t(placed.size() * 4) << 20) | 0x1000);
    app_be32(out, 0);
    for (const auto& [name, sector, units] : placed) {
      app(out, name);
      app_be32(out, sector);
      app_be32(out, units);
    }
    return out;
  }
};

// The archives a base set's models come from: the base game's, or the
// official add-on content's (by part group).
const char* const kStockPrefix[] = {"ed", "DLC01_ed", "DLC03_ed", "DLC04_ed"};

fs::path stock_archive_path(int group, int n, const fs::path& game, const fs::path& src) {
  char f[32];
  std::snprintf(f, sizeof(f), "%s%02d.pac", kStockPrefix[group], n);
  return (group == 0 ? game / "pac" / "edit" : src / "pac" / "edit") / f;
}

// The newest official add-on package (the mod package is built on top of it).
// The game mounts the installed packages in the order of their numbers
// (info/catalog.dlc: byte 8 the number, byte 9 the data version) and the last
// one supplies the robots, menus and stats. The mod package is mounted last
// (realsteel_mods.cpp), so it is made from the newest official one and holds
// everything that one has. Found by those bytes, not by the folder's name:
// packages can be installed under any file name.
struct SourcePackage {
  fs::path dir;
  uint32_t number = 0;
  uint32_t version = 0;
  int installed = 0;   // add-ons found, usable or not
};

SourcePackage source_package(const fs::path& root) {
  const fs::path packages = root / "0000000000000000" / kTitle / "00000002";
  SourcePackage best;
  std::error_code ec;
  if (!fs::is_directory(packages, ec)) return best;
  for (auto& e : fs::directory_iterator(packages, ec)) {
    if (!e.is_directory() || Utf8(e.path().filename()) == kPackageName) continue;
    std::ifstream in(e.path() / "info" / "catalog.dlc", std::ios::binary);
    char head[24] = {};
    if (!in.read(head, sizeof(head)) || std::string(head, 4) != "DLCC") continue;
    ++best.installed;
    // it must hold the part archives the mod robots are added to
    if (!fs::is_regular_file(e.path() / "pac" / "misc.pac") || !fs::is_regular_file(e.path() / "pac" / "DLC.pac") ||
        !fs::is_regular_file(e.path() / "pac" / "edit" / (std::string(kFilePrefix) + "_edit.pac")))
      continue;
    const uint32_t number = uint8_t(head[8]), version = uint8_t(head[9]);
    if (best.dir.empty() || version > best.version || (version == best.version && number > best.number))
      best = {e.path(), number, version, best.installed};
  }
  return best;
}

// REALSTEEL_MODS_DUMP=<folder>: part files made from source are also written
// there (<robot>/ed<slot>_<kind>_<item>.bin), to compare with robot_folder.py.
void dump_built(const std::string& robot, int slot, char kind, const std::string& item, const Bytes& data) {
  const char* dir = std::getenv("REALSTEEL_MODS_DUMP");
  if (dir == nullptr || *dir == 0) return;
  char f[48];
  std::snprintf(f, sizeof(f), "ed%02d_%c_%s.bin", slot, kind, item.c_str());
  write_file(fs::path(dir) / robot / f, data);
}

void copy_or_link(const fs::path& from, const fs::path& to) {
  fs::create_directories(to.parent_path());
  std::error_code ec;
  fs::create_hard_link(from, to, ec);
  if (ec) fs::copy_file(from, to, fs::copy_options::overwrite_existing);
}

// A PACH child by name, added (in id order) when missing.
Node* child_or_add(Node* parent, const std::string& name, const Bytes& data) {
  if (Node* c = parent->child(name)) {
    c->set_data(data);
    return c;
  }
  auto node = std::make_unique<Node>(name, data);
  node->parent = parent;
  node->touch();
  Node* raw = node.get();
  auto pos = parent->children.begin();
  const unsigned long id = std::strtoul(name.c_str(), nullptr, 16);
  while (pos != parent->children.end() && std::strtoul((*pos)->name.c_str(), nullptr, 16) < id) ++pos;
  parent->children.insert(pos, std::move(node));
  parent->touch();
  return raw;
}

void put_text(Bytes& rec, size_t off, size_t len, const std::string& text) {
  for (size_t i = 0; i < len; ++i) rec[off + i] = i < text.size() && i + 1 < len ? uint8_t(text[i]) : 0;
}

// The robots of the game and the add-ons by the name shown (of two with one
// name the later is the single-player one).
std::map<std::string, int> stock_robots(Archive& chetc) {
  std::map<std::string, int> names;
  Node* dat = chetc.find("/CHAR/DAT");
  if (dat == nullptr) return names;
  for (const auto& child : dat->children) {
    const int index = int(std::strtol(child->name.c_str(), nullptr, 16));
    if (child->data.size() < 424 || index < 50 || index > 224) continue;
    std::string name;
    for (size_t i = 34; i < 66 && child->data[i] != 0; ++i) name.push_back(char(std::toupper(child->data[i])));
    if (name.size() < 2 || name.find('_') != std::string::npos || name.rfind("DLC ", 0) == 0) continue;
    auto it = names.find(name);
    if (it == names.end() || it->second < index) names[name] = index;
  }
  return names;
}

// The full robot's database records (chEtc.pac /CHAR/DAT and /CHAR/PRO:
// 4-byte head + 420-byte definition, little-endian in the file; 132-byte
// move set), copied from Atom's character-select entry (robot 100).
//   +24 u16 size, +26 u16 width, +28 u16 index, +30 name, +98 title, +292 owner, +392 1 = listed,
//   +398 u16 sort key, +400 index, +412 character pack, +414 0 = one body
//   (not parts), +415 2 = add-on type without an ownership check (indices
//   below 100 are listed only as add-on robots), +416 0 = shown in select.
void add_full_robot_records(Archive& chetc, const Robot& robot) {
  constexpr uint32_t kSource = 100;
  Node* dat = chetc.find("/CHAR/DAT");
  Node* pro = chetc.find("/CHAR/PRO");
  if (dat == nullptr || pro == nullptr) throw Failure("chEtc.pac has no robot database");
  Node* src_dat = dat->child(hex4(kSource));
  Node* src_pro = pro->child(hex4(kSource));
  if (src_dat == nullptr || src_pro == nullptr || src_dat->data.size() < 424) throw Failure("robot database without Atom");
  Bytes rec = src_dat->data;
  const size_t b = 4;
  put_le16(&rec[b + 28], uint32_t(robot.robot_index));
  put_text(rec, b + 30, 32, robot.full_name);
  put_text(rec, b + 98, 48, robot.title);
  put_text(rec, b + 292, 64, robot.owner);
  rec[b + 392] = 1;
  // The sort key must be its own: character select's list builder drops
  // robots that share one (2026-12-16: five hidden league copies kept
  // Atom's key 1, so Atom vanished from local multiplayer, the Jaegers
  // were listed twice and the screen opened showing Atom's body). A taken
  // key moves to the next free one; none given (hidden copies) goes far
  // above every stock key.
  {
    // Records that full robots replace (their own, and the game's unused
    // ones they take over, e.g. 116-119) do not count.
    std::map<uint32_t, std::string> taken;   // key -> record holding it
    for (const auto& child : dat->children) {
      if (child->data.size() < b + 400) continue;
      bool replaced = false;
      for (int index : g_full_robot_indices) replaced = replaced || child->name == hex4(uint32_t(index));
      if (!replaced) taken.emplace(le16(&child->data[b + 398]), child->name);
    }
    for (uint32_t k : g_full_robot_sort_keys) taken.emplace(k, "another full robot");
    const bool asked = robot.sort > 0 && robot.sort <= 0xFFFF;   // (a u16 in the record)
    uint32_t key = asked ? uint32_t(robot.sort) : 0x1000;
    while (taken.count(key) != 0) ++key;
    if (asked && key != uint32_t(robot.sort)) {
      REXLOG_INFO("[mods] {}: sort key {} is taken (record {}), using {}", robot.full_name, robot.sort,
                  taken[uint32_t(robot.sort)], key);
    }
    put_le16(&rec[b + 398], key);
    g_full_robot_sort_keys.insert(key);
  }
  put_le16(&rec[b + 400], uint32_t(robot.robot_index));
  // (one byte: the game takes the index itself for robots beyond its own)
  rec[b + 412] = IsExtraRobot(uint32_t(robot.robot_index)) ? 0 : uint8_t(robot.character);
  rec[b + 414] = robot.from_parts ? 1 : 0;
  // The height shown: +97 feet, +291 inches, +389 quarters. The size itself is
  // the skeleton's for a robot made of parts; +24 / +26 (size and width, 4096 =
  // 1, x 0.0583496 = cm) are for whole bodies, here as the add-on robots' (NUMMSKULL).
  if (robot.height > 0) {
    rec[b + 97] = uint8_t(robot.height / 48);
    rec[b + 291] = uint8_t(robot.height % 48 / 4);
    rec[b + 389] = uint8_t(robot.height % 4);
  }
  if (robot.from_parts) put_le16(&rec[b + 24], 4044), put_le16(&rec[b + 26], 4096);
  rec[b + 415] = robot.robot_index < 100 ? 2 : 0;
  rec[b + 416] = 0;
  child_or_add(dat, hex4(uint32_t(robot.robot_index)), rec);
  // its own move list (pro.bin: 66 u16 act ids, e.g. the Pacific Rim
  // importer's) or Atom's
  const fs::path own_pro = robot.models / "pro.bin";
  Bytes moves = fs::is_regular_file(own_pro) ? read_file(own_pro) : src_pro->data;
  if (!robot.style.empty()) {   // fights like that robot of the game
    const auto names = stock_robots(chetc);
    const auto like = names.find(robot.style);
    Node* set = like == names.end() ? nullptr : pro->child(hex4(uint32_t(like->second)));
    if (set != nullptr) moves = set->data;
    else Notice(robot.full_name + " fights like ATOM: there is no robot called " + robot.style + " here (style = ...)");
  }
  if (moves.size() != src_pro->data.size()) moves = src_pro->data;
  child_or_add(pro, hex4(uint32_t(robot.robot_index)), moves);
}

// Motion banks of full robots (motions.bin / motion_events.bin, made by the
// Pacific Rim importer): Real Steel's bank layout (0x1000 bytes of bone
// names, track sets and descriptors up to the directory, a u32 count of
// 32-byte entries {u32 key, u32 data offset, ...}, the data). Banks made
// with the same header merge into one: entries sorted by key, data
// re-offset. Event banks: 256-byte command length table, u32 count of
// 32-byte entries {u32 key, u32 offset, u16 size, ...}, the streams.
struct MotionItem {
  uint32_t key;
  Bytes entry;   // 32 bytes
  Bytes data;
};

std::vector<MotionItem> motion_items(const Bytes& d, size_t dir, bool events) {
  if (d.size() < dir + 4) throw Failure("motion bank too short");
  const uint32_t n = be32(&d[dir]);
  const size_t base = dir + 4 + size_t(n) * 32;
  if (base > d.size()) throw Failure("motion bank directory past its end");
  std::vector<uint32_t> offs;
  for (uint32_t i = 0; i < n; ++i) offs.push_back(be32(&d[dir + 4 + i * 32 + 4]));
  std::vector<uint32_t> sorted = offs;
  std::sort(sorted.begin(), sorted.end());
  std::vector<MotionItem> out;
  for (uint32_t i = 0; i < n; ++i) {
    const uint8_t* e = &d[dir + 4 + i * 32];
    size_t size;
    if (events) {
      size = (size_t(e[8]) << 8) | e[9];
    } else {
      auto next = std::upper_bound(sorted.begin(), sorted.end(), offs[i]);
      size = (next == sorted.end() ? d.size() - base : *next) - offs[i];
    }
    if (base + offs[i] + size > d.size()) throw Failure("motion data past the bank's end");
    out.push_back({be32(e), Bytes(e, e + 32), Bytes(d.begin() + base + offs[i], d.begin() + base + offs[i] + size)});
  }
  return out;
}

Bytes merge_motion_banks(const std::vector<Bytes>& banks, bool events) {
  // the directory: events at 0x100; motions at 0x1000 + the u16 at 0x1000
  auto dir_of = [&](const Bytes& d) -> size_t {
    if (events) return 0x100;
    if (d.size() < 0x1004) throw Failure("motion bank too short");
    return 0x1000 + ((size_t(d[0x1000]) << 8) | d[0x1001]);
  };
  const size_t dir = dir_of(banks.front());
  std::map<uint32_t, MotionItem> items;
  for (const Bytes& b : banks) {
    if (dir_of(b) != dir || std::memcmp(b.data(), banks.front().data(), dir) != 0)
      throw Failure("motion banks with different headers");
    for (MotionItem& m : motion_items(b, dir, events))
      if (!items.count(m.key)) items.emplace(m.key, std::move(m));
  }
  Bytes out(banks.front().begin(), banks.front().begin() + dir), body;
  app_be32(out, uint32_t(items.size()));
  for (auto& [key, m] : items) {
    Bytes e = m.entry;
    const uint32_t off = uint32_t(body.size());
    e[4] = uint8_t(off >> 24), e[5] = uint8_t(off >> 16), e[6] = uint8_t(off >> 8), e[7] = uint8_t(off);
    app(out, e);
    app(body, m.data);
  }
  app(out, body);
  return out;
}

// A full robot's move data (motion_records.bin: 116-byte records, BE u32
// key = act << 16 | sub << 8 | track first, like the motions) added to the
// table the game reads per motion (misc /BATS|BATH/INIT/000D/0000: BE u32
// count, records sorted by key): hit windows, damage, power... Without a
// record the game does not use a motion as a move.
void add_motion_records(Archive& misc, const Robot& robot) {
  const fs::path file = robot.models / "motion_records.bin";
  if (!fs::is_regular_file(file)) return;
  const Bytes add = read_file(file);
  constexpr size_t kRecord = 116;
  if (add.size() % kRecord) throw Failure(Utf8(file) + ": not whole 116-byte records");
  for (const char* section : {"BATS", "BATH"}) {
    Node* node = misc.find(std::string("/") + section + "/INIT/000D/0000");
    if (node == nullptr) continue;
    const Bytes& d = node->data;
    if (d.size() < 4) continue;
    std::map<uint32_t, Bytes> recs;
    const uint32_t n = be32(&d[0]);
    if (4 + size_t(n) * kRecord > d.size()) throw Failure("move data table shorter than its count");
    for (uint32_t i = 0; i < n; ++i) recs.emplace(be32(&d[4 + i * kRecord]), Bytes(d.begin() + 4 + i * kRecord, d.begin() + 4 + (i + 1) * kRecord));
    for (size_t i = 0; i < add.size(); i += kRecord) recs.emplace(be32(&add[i]), Bytes(add.begin() + i, add.begin() + i + kRecord));
    Bytes out;
    app_be32(out, uint32_t(recs.size()));
    for (auto& [key, r] : recs) app(out, r);
    out.insert(out.end(), d.begin() + 4 + size_t(n) * kRecord, d.end());   // anything after the records
    node->set_data(out);
  }
}

// The full robots' motions merged into one bank (the robots hook installs
// it as motion slot 2 when the game loads its own) and each robot's
// motion_map.txt ("<act> <act in motions.bin>" lines: the robot plays its
// own motion for that move; the move keeps its data and event scripts).
void merge_full_robot_motions(const std::vector<const Robot*>& robots) {
  std::vector<Bytes> banks, events;
  g_full_robot_motion_map.clear();
  for (const Robot* r : robots) {
    const fs::path b = r->models / "motions.bin", e = r->models / "motion_events.bin", m = r->models / "motion_map.txt";
    if (!fs::is_regular_file(b)) continue;
    banks.push_back(read_file(b));
    if (fs::is_regular_file(e)) events.push_back(read_file(e));
    std::ifstream f(m);
    std::string line;
    while (std::getline(f, line)) {
      unsigned act = 0, own = 0;
      if (line.empty() || line[0] == '#' || std::sscanf(line.c_str(), "%u %u", &act, &own) != 2) continue;
      if (act < 0x10000 && own < 0x10000) g_full_robot_motion_map[r->robot_index][uint16_t(act)] = uint16_t(own);
    }
  }
  g_full_robot_motions.clear();
  g_full_robot_motion_events.clear();
  if (banks.empty()) return;
  g_full_robot_motions = merge_motion_banks(banks, false);
  if (!events.empty()) g_full_robot_motion_events = merge_motion_banks(events, true);
  REXLOG_INFO("[mods] motions of {} full robot(s): {} + {} bytes", banks.size(), g_full_robot_motions.size(),
              g_full_robot_motion_events.size());
}

// The robot's loadout (misc.pac /BATS|BATH/INIT/001F/0000/<n>: u16 entry
// count, u16 robot index, then 68-byte entries of u16 part id, u8 slot,
// paint...): Atom's, with the robot's own parts in slots 1..7 (the chip
// slots 8..10 stay Atom's).
void add_loadout(Archive& misc, const Robot& robot, const Ids& ids) {
  constexpr uint32_t kSource = 100;
  for (const char* section : {"BATS", "BATH"}) {
    Node* table = misc.find(std::string("/") + section + "/INIT/001F/0000");
    if (table == nullptr) continue;
    const Bytes* src = nullptr;
    unsigned long last = 0;
    for (auto& c : table->children) {
      last = std::max(last, std::strtoul(c->name.c_str(), nullptr, 16));
      if (src == nullptr && c->data.size() >= 4 && le16(&c->data[2]) == kSource) src = &c->data;
    }
    if (src == nullptr) throw Failure("no loadout for Atom in misc.pac");
    Bytes rec = *src;
    put_le16(&rec[2], uint32_t(robot.robot_index));
    const uint32_t count = le16(&rec[0]);
    for (uint32_t k = 0; k < count && 4 + (k + 1) * 68 <= rec.size(); ++k) {
      const int slot = rec[4 + k * 68 + 2];
      if (slot >= 1 && slot <= 7 && ids.count(slot)) put_le16(&rec[4 + k * 68], ids.at(slot));
    }
    // replace this robot's loadout if the table has one, else add one
    std::string name = hex4(uint32_t(last + 1));
    for (auto& c : table->children)
      if (c->data.size() >= 4 && le16(&c->data[2]) == uint32_t(robot.robot_index)) name = c->name;
    child_or_add(table, name, rec);
  }
}

// Character-select icons (DLC_HD.pac /MENU/SSFD/000N/<index>, DXT5 DDS:
// 128x128 player 1, 128x128 player 2, 128x256 large) and the menu model's
// placement / idle rows (/MMDL/BIND/0000 'MMPS' count at +44, 36-byte rows
// from +48; /MMDL/BIND/000A 'MMMN' count at +24, 12-byte rows from +28 -
// each row starting with the robot index), copied from Atom's (100).
void add_menu_rows(Node* node, size_t count_off, size_t first, size_t size, uint32_t index) {
  Bytes d = node->data;
  const uint32_t n = le32(&d[count_off]);
  std::vector<Bytes> rows;
  const Bytes* src = nullptr;
  for (uint32_t i = 0; i < n; ++i) {
    rows.emplace_back(d.begin() + first + i * size, d.begin() + first + (i + 1) * size);
    if (le32(rows.back().data()) == index) return;
  }
  for (auto& r : rows)
    if (le32(r.data()) == 100) src = &r;
  if (src == nullptr) return;
  Bytes row = *src;
  put_le32(row.data(), index);
  rows.push_back(row);
  std::sort(rows.begin(), rows.end(), [](const Bytes& a, const Bytes& c) { return le32(a.data()) < le32(c.data()); });
  Bytes out(d.begin(), d.begin() + first);
  for (auto& r : rows) app(out, r);
  out.insert(out.end(), d.begin() + first + n * size, d.end());
  put_le32(&out[count_off], uint32_t(rows.size()));
  node->set_data(std::move(out));
}

void add_full_robot_menu(Archive& dlc_hd, const Robot& robot, const std::map<std::string, Bytes>& icons = {}) {
  const uint32_t index = uint32_t(robot.robot_index);
  for (const char* size : {"0000", "0001", "0002"}) {
    Node* node = dlc_hd.find(std::string("/MENU/SSFD/") + size);
    if (node == nullptr) throw Failure("DLC_HD.pac has no select icons");
    const fs::path icon = robot.models / (std::string("icon_") + size + ".dds");
    const auto made = icons.find(size);
    Bytes data = made != icons.end() ? made->second : fs::is_regular_file(icon) ? read_file(icon) : Bytes();
    if (data.empty()) {
      Node* atom = node->child(hex4(100));
      if (atom == nullptr) throw Failure("no stock icon to stand in");
      data = atom->data;
    }
    child_or_add(node, hex4(index), data);
  }
  if (Node* mmps = dlc_hd.find("/MMDL/BIND/0000")) add_menu_rows(mmps, 44, 48, 36, index);
  if (Node* mmmn = dlc_hd.find("/MMDL/BIND/000A")) add_menu_rows(mmmn, 24, 28, 12, index);
}

uint64_t filetime_now() {
  const auto now = std::chrono::system_clock::now().time_since_epoch();
  const auto secs = std::chrono::duration_cast<std::chrono::seconds>(now).count();
  return (uint64_t(secs) + 11644473600ull) * 10000000ull;
}

// Single-player stages for full robots (2026-10-17). misc.pac
// /BATS|BATH/INIT/0004/<n> = 16 stage records (BE: u32 0, u32 4, then 4
// opponent slots of 0x70: +0 rank, +4 robot index, +8 opponent id, +0C/+10
// prize money, +14 difficulty, flags, +30 part drops); records 6-14 are
// DOWNLOADED STAGES 1-9 (9-14 placeholders in the game data). A stage shows
// when its event (HID /INIT/0006, 4 bytes per event from +8: exists, flags,
// message) has flag 0x08: DLC stage n <- event 59 + n. Names: strings
// 30238 + record, 69 / 85 / 205 + n - 1 (menu item, ladder title, ...), 158 + n - 1 (help line).
// A stage is made only when four robots fill ranks 1-4; the other fields
// come from DLC stage 3 (record 8).
std::vector<League> g_build_leagues;

void add_full_robot_stages(Archive& misc, Archive* tu, Archive& text, const std::vector<Robot>& robots) {
  std::map<uint32_t, std::string> names;
  for (int stage = 4; stage <= 9; ++stage) {
    int by_rank[5] = {0, 0, 0, 0, 0};
    std::string name;
    for (const Robot& robot : robots) {
      if (!robot.full || robot.models.empty()) continue;
      for (const auto& [st, rank] : robot.stages)
        if (st == stage) by_rank[rank] = robot.robot_index;
      auto it = robot.stage_names.find(stage);
      if (it != robot.stage_names.end() && name.empty()) name = it->second;
    }
    const League* league = nullptr;
    for (const League& l : g_build_leagues)
      if (l.stage == stage) league = &l;
    if (league != nullptr) {
      name = league->name;
      for (int i = 0; i < 4; ++i) by_rank[4 - i] = league->opponents[size_t(i)].robot;
    }
    if (!by_rank[1] || !by_rank[2] || !by_rank[3] || !by_rank[4]) continue;
    const int record = 5 + stage;
    for (Archive* a : {&misc, tu}) {
      if (a == nullptr) continue;
      for (const char* section : {"BATS", "BATH"}) {
        const std::string p = std::string("/") + section + "/INIT/";
        Node* tmpl = a->find(p + "0004/0008");
        Node* node = a->find(p + "0004/" + hex4(record));
        Node* events = a->find(p + "0006");   // the HID table (a leaf at /<section>/INIT/0006)
        if (tmpl == nullptr || node == nullptr || tmpl->data.size() < 8 + 4 * 0x70) continue;
        Bytes d = tmpl->data;
        for (int slot = 0; slot < 4; ++slot) {
          uint8_t* o = &d[8 + slot * 0x70];
          const uint32_t rank = be32(o);
          if (rank >= 1 && rank <= 4) put_be32(o + 4, uint32_t(by_rank[rank]));
          if (league != nullptr) {   // the boss pays best, a fight won before a fifth
            const uint32_t prize = uint32_t(league->prize) * (rank == 1 ? 6u : 5u) / 6u;
            put_be32(o + 12, prize);
            put_be32(o + 16, prize / 5);
            if (league->venue != 0) put_be32(o + 40, uint32_t(league->venue));
          }
        }
        node->set_data(d);
        const size_t ev = 8 + size_t(59 + stage) * 4;
        if (events != nullptr && events->data.size() > ev + 1) {
          Bytes e = events->data;
          if (e[ev] == 0) e[ev] = 1;
          e[ev + 1] |= 0x08;
          events->set_data(e);
        }
      }
    }
    if (!name.empty()) {
      names[30238 + record] = name;
      names[69 + stage - 1] = name;
      names[85 + stage - 1] = name;
      names[205 + stage - 1] = name;
      names[158 + stage - 1] = "Go to " + name;
    }
    REXLOG_INFO("[mods] stage {} ({}): {:X} {:X} {:X} {:X}", stage, name, by_rank[1], by_rank[2], by_rank[3], by_rank[4]);
  }
  if (names.empty()) return;
  for (auto& g : text.groups)
    for (auto& entry : g.nodes)
      entry->walk([&](Node& node) {
        if (node.has_children || node.data.size() <= 24) return;
        auto strings = read_strings(node);
        bool changed = false;
        for (auto& [id, value_text] : names) {
          auto it = strings.find(id);
          if (it == strings.end()) continue;
          Bytes value(value_text.begin(), value_text.end());
          value.push_back(0);
          if (it->second != value) {
            it->second = value;
            changed = true;
          }
        }
        if (changed) write_strings(&node, strings);
      });
}

// The stock part set each mod is based on (mods_standard.txt: "<part id>
// <mod>|<set>"): what its parts are swapped for when it is removed, and what
// it looks like while it is switched off or gone.
struct Standard {
  uint32_t id = 0;
  std::string base;
};
std::map<std::string, Standard> read_standards(const fs::path& root) {
  std::map<std::string, Standard> out;
  for (const auto& [key, id] : ReadIds(root / "mods_standard.txt")) {
    const size_t bar = key.rfind('|');
    if (bar != std::string::npos && id > 0) out[key.substr(0, bar)] = {uint32_t(id), key.substr(bar + 1)};
  }
  return out;
}
void write_standards(const fs::path& root, const std::map<std::string, Standard>& all) {
  IdBook book;
  for (const auto& [name, st] : all) book[name + "|" + st.base] = int(st.id);
  WriteIds(root / "mods_standard.txt", book);
}

void build_package(const fs::path& root, const fs::path& game, const fs::path& update_in, const fs::path& update_out,
                   const std::vector<Robot>& robots, const std::string& signature) {
  const fs::path base = root / "0000000000000000" / kTitle;
  const fs::path packages = base / "00000002";
  const SourcePackage source_pack = source_package(root);
  const fs::path& src = source_pack.dir;
  const uint32_t data_version = source_pack.version + 1;
  if (src.empty() && !robots.empty())
    throw Failure("the official DLC is not installed (no add-on package with the robot part archives in " + Utf8(packages) + ")");
  const fs::path out = packages / kPackageName;
  const fs::path header_path = base / "Headers" / "00000002" / (std::string(kPackageName) + ".header");
  fs::remove_all(out);
  const bool package = !robots.empty() || !g_build_leagues.empty();
  if (!package) fs::remove(header_path);

  Archive tu(update_in / "pac" / "misc.pac");
  Archive text(update_in / "pac" / "string.pac");
  rename_menu_strings(text);
  if (package) {
    Archive misc(src / "pac" / "misc.pac");
    Archive edit(src / "pac" / "edit" / (std::string(kFilePrefix) + "_edit.pac"));
    std::map<int, std::unique_ptr<Archive>> eds;
    for (int n = 1; n <= 7; ++n) {
      char f[32];
      std::snprintf(f, sizeof(f), "%s_ed%02d.pac", kFilePrefix, n);
      eds[n] = std::make_unique<Archive>(src / "pac" / "edit" / f);
    }
    Archive dlc(src / "pac" / "DLC.pac");
    Node* bind = dlc.find("/DLCS/BIND/0000");
    if (bind == nullptr) throw Failure("DLC.pac has no bind table");
    Bytes bind_data = bind->data;
    uint32_t rows = le32(&bind_data[0]);
    Bytes entries;
    const uint8_t white[4] = {255, 255, 255, 255};  // own textures show at full brightness
    Ids stock_max;   // slot -> highest part id in the untouched tables
    for (int slot = 1; slot <= 10; ++slot) {
      Node* menu = misc.find(std::string("/BATS/INIT/001D/") + kGroup + "/" + hex4(slot));
      if (menu == nullptr) throw Failure("misc.pac part tables missing");
      stock_max[slot] = next_part_id(menu) - 1;
    }

    // full robots: the robot database, the select screen's icons and menu
    // rows, and a character pack for their bodies (loaded when needed)
    std::unique_ptr<Archive> chetc, dlc_hd;
    std::unique_ptr<CharacterPack> ch_pack;
    constexpr const char* kCharacterPack = "pac/ch/ch100.pac";
    for (const Robot& robot : robots) {
      if ((!robot.full && robot.fighter_index < 0) || robot.models.empty()) continue;
      if (!chetc) chetc = std::make_unique<Archive>(src / "pac" / "ch" / "chEtc.pac");
      if (!dlc_hd) dlc_hd = std::make_unique<Archive>(src / "pac" / "DLC_HD.pac");
      if (!robot.full) continue;
      if (!ch_pack) ch_pack = std::make_unique<CharacterPack>(src / kCharacterPack);
    }

    // the stock archives the base sets' models come from, loaded when needed
    std::map<std::string, std::unique_ptr<Archive>> stock;
    auto stock_archive = [&](int group, int n) -> Archive* {
      const fs::path path = stock_archive_path(group, n, game, src);
      if (group == 3) return eds[n].get();
      if (!stock.count(Utf8(path))) stock[Utf8(path)] = std::make_unique<Archive>(path);
      return stock[Utf8(path)].get();
    };

    // Every robot's part ids by slot, for the clean-up of removed mods at the
    // next start (mods_ids.txt: "<index> <id slot 1> ... <id slot 10> <name>").
    std::string ids_text;
    std::map<std::string, Standard> standards = read_standards(root);
    auto add_entry = [&](uint32_t type, uint32_t row, uint32_t item, uint32_t x, const std::string& label) {
      app_le16(entries, 0x40);
      app_le16(entries, uint32_t(entries.size() / 0x40) + 1);
      app_le16(entries, type);
      app_le16(entries, kPackageNumber);
      app_le16(entries, 0);
      app_le16(entries, row);
      app_le16(entries, 0);
      app_le16(entries, 0);
      app_le32(entries, item);
      app_le32(entries, x);
      entries.resize(entries.size() + 8, 0);
      std::string l = label.substr(0, 31);
      l.resize(32, 0);
      app(entries, l);
    };
    for (const Robot& robot : robots) {
      const int number = robot.index + 1;
      if (robot.core != 0) {
        const int slot = robot.core;
        const Base base = resolve_core(robot.base, slot, tu, text);
        const uint32_t id = stock_max[slot] + 1 + uint32_t(robot.index);
        const std::string src_group = hex4(base.group);
        const auto strings = add_core_strings(text, robot.name, robot.description);
        for (const char* section : {"BATS", "BATH"}) {
          const std::string p = std::string("/") + section + "/INIT/";
          for (Archive* to : {&misc, &tu})
            add_core_tables(to->find(p + "001D/" + kGroup), to->find(p + "001E/" + kGroup), to->find(p + "001D/" + src_group),
                            to->find(p + "001E/" + src_group), base.id, slot, id, strings, robot.core_values);
        }
        add_core_tables(edit.find("/EDIT/MENU/0000"), nullptr, misc.find("/BATS/INIT/001D/" + src_group), nullptr, base.id, slot, id,
                        strings, {});
        if (!robot.models.empty() || !standards.count(robot.name)) standards[robot.name] = {base.id + 1, core_mark(slot, robot.base)};
        // one bind row and one catalog entry: the player owns it
        app_le32(bind_data, 0x7E000000u | (uint32_t(number) << 16) | (uint32_t(slot - 1) << 8));
        app_le16(bind_data, 0x0B + slot - 1);
        app_le16(bind_data, id);
        bind_data.resize(bind_data.size() + 22, 0);
        app_le16(bind_data, 9999);
        char label[48];
        std::snprintf(label, sizeof(label), "MOD_ASM_%03d_%s", number, kSlots[slot - 1]);
        add_entry(5, rows, 1000000 + uint32_t(slot) * 10000 + id, (uint32_t(robot.index % 19) + 1) * 100 + 0x0B + uint32_t(slot) - 1, label);
        rows += 1;
        ids_text += std::to_string(robot.index);
        for (int n = 1; n <= 10; ++n) ids_text += ' ' + std::to_string(stock_max[n] + 1 + uint32_t(robot.index));
        ids_text += ' ' + robot.name + '\n';
        REXLOG_INFO("[mods] {} {}{} (based on {}): part {:X}", kSlots[slot - 1], robot.name,
                    robot.models.empty() ? " (placeholder, folder removed)" : "", robot.base, id);
        continue;
      }
      // the catalog's set number indexes a 20-entry table in the game (any
      // larger value corrupts memory), so robots share set numbers 1..19
      const uint32_t set_no = uint32_t(robot.index % 19) + 1;
      // full robots take Atom's movie parts (group 0, id 0) for their stats
      // records unless based_on names a set
      const Base base = robot.full && (robot.base.empty() || robot.base == "ATOM/MOVIE") ? Base{0, 0}
                                                                                          : resolve_base(robot.base, tu, text);
      const std::string src_group = hex4(base.group);
      const uint8_t* paint = robot.full || !robot.models.empty() ? white : nullptr;   // the stock models need the stock paint
      if (!robot.full && (!robot.models.empty() || !standards.count(robot.name))) standards[robot.name] = {base.id, robot.base};
      Ids ids;
      for (int slot = 1; slot <= 10; ++slot) ids[slot] = stock_max[slot] + 1 + uint32_t(robot.index);
      // the parts' own names, in every table: with add-ons 23-26 the game reads
      // the package's records, not the title update's
      // (a full robot's are never shown: it keeps the base's. The text loads in
      // one piece at start-up, and with 150 robots it no longer fitted.)
      Strings named;
      if (!robot.full) named = add_strings(text, tu.find("/BATS/INIT/001D/" + src_group), base.id, robot.name);
      const Strings* strings = robot.full ? nullptr : &named;
      for (const char* section : {"BATS", "BATH"}) {
        const std::string p = std::string("/") + section + "/INIT/";
        Node* menu = misc.find(p + "001D/" + kGroup);
        Node* stats = misc.find(p + "001E/" + kGroup);
        if (menu == nullptr || stats == nullptr) throw Failure("misc.pac part tables missing");
        add_part_tables(menu, stats, misc.find(p + "001D/" + src_group), misc.find(p + "001E/" + src_group), base.id, ids, strings, paint,
                        &robot.stats);
      }
      if (!robot.full)
        add_part_tables(edit.find("/EDIT/MENU/0000"), nullptr, misc.find("/BATS/INIT/001D/" + src_group), nullptr, base.id, ids, strings, paint);
      for (const char* section : {"BATS", "BATH"}) {
        const std::string p = std::string("/") + section + "/INIT/";
        add_part_tables(tu.find(p + "001D/" + kGroup), tu.find(p + "001E/" + kGroup), tu.find(p + "001D/" + src_group),
                        tu.find(p + "001E/" + src_group), base.id, ids, strings, paint, &robot.stats);
      }

      if (robot.full) {
        // A full robot: loadout -> its parts (their stats), its database
        // records, select icons, menu rows and its body in a character pack
        // (entries /EMD/<character><variant>, variants 02 12 22 = colours).
        if (!robot.models.empty()) {
          add_loadout(misc, robot, ids);
          add_loadout(tu, robot, ids);
          add_motion_records(misc, robot);
          add_motion_records(tu, robot);
          add_full_robot_records(*chetc, robot);
          add_full_robot_menu(*dlc_hd, robot);
          for (const char* variant : {"02", "12", "22"}) {
            fs::path body = robot.models / (std::string("character_") + variant + ".bin");
            if (!fs::is_regular_file(body)) body = robot.models / "character.bin";
            char name[16];
            std::snprintf(name, sizeof(name), "%06d%s", robot.character, variant);
            ch_pack->put_file(name, body);
          }
        }
        ids_text += std::to_string(robot.index);
        for (int slot = 1; slot <= 10; ++slot) ids_text += ' ' + std::to_string(ids[slot]);
        ids_text += ' ' + robot.name + '\n';
        REXLOG_INFO("[mods] full robot {} as robot {} (character {}), stats parts body {:X}", robot.full_name, robot.robot_index,
                    robot.character, ids[1]);
        continue;
      }

      if (robot.fighter_index >= 0 && !robot.models.empty()) {
        const Robot fighter = as_fighter(robot);
        add_loadout(misc, fighter, ids);
        add_loadout(tu, fighter, ids);
        add_full_robot_records(*chetc, fighter);
        REXLOG_INFO("[mods] {} is a fighter too: robot {}", robot.name, robot.fighter_index);
      }

      // models and textures: a copy of the base set's entries (from its own
      // archives) with the robot's files dropped in - made here from its OBJ /
      // PNG sources, each from the base set's entry it replaces, or (older
      // mods) read from its built/ folder (ed<slot>_<kind>_<item>.bin)
      std::unique_ptr<RobotSource> source;
      if (robot.from_source && !robot.models.empty()) {
        source = std::make_unique<RobotSource>(robot.models);
        const std::vector<std::string> problems = source->Check();
        if (!problems.empty()) throw Failure(robot.name + ": " + problems.front());
      }
      const bool fighter_too = robot.fighter_index >= 0 && !robot.models.empty();
      std::map<int, PartFiles> finished;   // for its picture
      for (int n = 1; n <= 7; ++n) {
        char gname[8];
        std::snprintf(gname, sizeof(gname), "ED%02d", n);
        Group* g = eds[n]->group(gname);
        Group* sg = stock_archive(base.group, n)->group(gname);
        if (g == nullptr || sg == nullptr) throw Failure("part archive without its group");
        for (char kind : {'M', 'T'}) {
          const std::string src_name = kind + hex3(base.id), new_name = kind + hex3(ids[n]);
          Node* original = nullptr;
          for (auto& x : sg->nodes)
            if (x->name == src_name) original = x.get();
          if (original == nullptr) throw Failure("source part " + src_name + " missing");
          auto copy_node = std::make_unique<Node>(new_name, original->raw);
          for (auto& child : copy_node->children) {
            if (robot.models.empty()) break;             // placeholder: the stock models stay
            if (source) {
              const uint32_t item = uint32_t(std::strtoul(child->name.c_str(), nullptr, 16));
              std::optional<Bytes> made = source->Build(n, kind, item, child->data);
              if (made) {
                dump_built(robot.name, n, kind, child->name, *made);
                child->set_data(std::move(*made));
              }
              continue;
            }
            char f[48], legacy[48];
            std::snprintf(f, sizeof(f), "ed%02d_%c_%s.bin", n, kind, child->name.c_str());
            std::snprintf(legacy, sizeof(legacy), "ed%02d_%cBBF_%s.bin", n, kind, child->name.c_str());
            for (const char* candidate : {f, legacy}) {
              const fs::path file = robot.models / candidate;
              if (fs::is_regular_file(file)) {
                child->set_data(read_file(file));
                break;
              }
            }
          }
          if (fighter_too) {
            for (auto& child : copy_node->children) {
              const int item = int(std::strtoul(child->name.c_str(), nullptr, 16));
              if (kind == 'M' && item == 2000 + n) finished[n].model = child->data;
              if (kind == 'T' && item == 1000 + n - 1) finished[n].colour = child->data;
              if (kind == 'T' && item == 1600 + n - 1) finished[n].glow = child->data;
            }
          }
          if (kind == 'M' && source) {
            const std::array<uint8_t, 4> areas = source->PaintAreas(n);
            for (Archive* to : {&misc, &tu})
              for (const char* section : {"BATS", "BATH"})
                set_areas(to->find(std::string("/") + section + "/INIT/001D/" + kGroup), n, ids[n], areas);
            set_areas(edit.find("/EDIT/MENU/0000"), n, ids[n], areas);
          }
          auto pos = g->nodes.begin();
          while (pos != g->nodes.end() && (*pos)->name < new_name) ++pos;
          g->nodes.insert(pos, std::move(copy_node));
        }
      }
      if (fighter_too) {
        std::map<std::string, Bytes> icons;
        const fs::path own = g_full_robot_folders[robot.fighter_index] / "icon.png";
        try {
          icons = MakePortrait(game / "pac" / "DLC_HD.pac", fs::is_regular_file(own) ? own : fs::path(), finished, robot.lights);
        } catch (const std::exception& e) {
          REXLOG_WARN("[mods] {}: no select picture ({}), Atom's stands in", robot.name, e.what());
        }
        add_full_robot_menu(*dlc_hd, as_fighter(robot), icons);
      }

      // bind rows (one per part plus the set) and catalog entries; licence bit
      // 0 for every entry, so any number of robots works
      const uint32_t first_row = rows;
      for (int slot = 0; slot < 10; ++slot) {
        app_le32(bind_data, 0x7E000000u | (uint32_t(number) << 16) | (uint32_t(slot) << 8));
        app_le16(bind_data, 0x0B + slot);
        app_le16(bind_data, ids[slot + 1]);
        bind_data.resize(bind_data.size() + 22, 0);
        app_le16(bind_data, 9999);
      }
      app_le32(bind_data, 0x7E000A00u | (uint32_t(number) << 16));
      app_le16(bind_data, 0x15);
      for (int n = 1; n <= 10; ++n) app_le16(bind_data, ids[n]);
      bind_data.resize(bind_data.size() + 4, 0);
      app_le16(bind_data, 9999);
      rows += 11;
      for (int slot = 0; slot < 10; ++slot) {
        char label[48];
        std::snprintf(label, sizeof(label), "MOD_ASM_%03d_%s", number, kSlots[slot]);
        add_entry(5, first_row + slot, 1000000 + (slot + 1) * 10000 + ids[slot + 1], set_no * 100 + 0x0B + slot, label);
      }
      char label[48];
      std::snprintf(label, sizeof(label), "MOD_ASM_%03d_SET", number);
      add_entry(10, first_row + 10, set_no, 0x15, label);
      ids_text += std::to_string(robot.index);
      for (int slot = 1; slot <= 10; ++slot) ids_text += ' ' + std::to_string(ids[slot]);
      ids_text += ' ' + robot.name + '\n';
      REXLOG_INFO("[mods] robot {}{} (based on {}): body {:X} head {:X}", robot.name,
                  robot.models.empty() ? " (placeholder, folder removed)" : "", robot.base, ids[1], ids[3]);
    }
    add_full_robot_stages(misc, &tu, text, robots);
    {
      std::ofstream ids_file(root / "mods_ids.txt", std::ios::binary);
      ids_file << ids_text;
    }
    write_standards(root, standards);
    put_le32(&bind_data[0], rows);
    put_le16(&bind_data[4], kPackageNumber);
    put_le16(&bind_data[6], data_version);
    bind->set_data(bind_data);

    // files: changed archives rebuilt, the rest linked or copied
    std::map<std::string, Archive*> changed = {{"pac/misc.pac", &misc},
                                               {std::string("pac/edit/") + kFilePrefix + "_edit.pac", &edit},
                                               {"pac/DLC.pac", &dlc}};
    // Add-ons 23-26 have the title update's generation of the text table
    // (SDB3) and the game then reads the add-on's: ours, with the robots'
    // names, goes in there too. Older add-ons (SDB2) lose to the update's.
    if (fs::is_regular_file(src / "pac" / "string.pac")) {
      Archive source_text(src / "pac" / "string.pac");
      if (!source_text.groups.empty() && !text.groups.empty() && source_text.groups[0].name == text.groups[0].name)
        changed["pac/string.pac"] = &text;
    }
    for (int n = 1; n <= 7; ++n) {
      char f[32];
      std::snprintf(f, sizeof(f), "pac/edit/%s_ed%02d.pac", kFilePrefix, n);
      changed[f] = eds[n].get();
    }
    if (chetc) changed["pac/ch/chEtc.pac"] = chetc.get();
    if (dlc_hd) changed["pac/DLC_HD.pac"] = dlc_hd.get();
    for (auto& e : fs::recursive_directory_iterator(src)) {
      if (!e.is_regular_file()) continue;
      std::string rel = fs::relative(e.path(), src).generic_string();
      const fs::path target = out / rel;
      if (changed.count(rel)) {
        changed[rel]->save(target);
      } else if (ch_pack && rel == kCharacterPack) {
        ch_pack->save(target);
      } else if (rel != "info/catalog.dlc" && rel != "info/catalog_hd.arc" && rel != "info/catalog_sd.arc") {
        copy_or_link(e.path(), target);
      }
    }

    // catalog: our entries + the source package's file table
    const Bytes cat = read_file(src / "info" / "catalog.dlc");
    const uint32_t n_entries = le16(&cat[12]), n_files = le16(&cat[14]);
    const Bytes file_table(cat.begin() + 24 + n_entries * 0x40, cat.end());
    Bytes catalog;
    app(catalog, std::string("DLCC"));
    app_le16(catalog, 2);
    app_le16(catalog, 0x18);
    catalog.push_back(uint8_t(kPackageNumber));
    catalog.push_back(uint8_t(data_version));
    app_le16(catalog, 2);
    app_le16(catalog, uint32_t(entries.size() / 0x40));
    app_le16(catalog, n_files);
    const uint64_t ft = filetime_now();
    app_le32(catalog, uint32_t(ft));
    app_le32(catalog, uint32_t(ft >> 32));
    app(catalog, entries);
    app(catalog, file_table);
    write_file(out / "info" / "catalog.dlc", catalog);

    // index files: the game locates archive entries through these
    std::map<std::string, std::pair<int, int>> indices;
    for (size_t pos = 0, i = 0; i < n_files; ++i) {
      const uint32_t size = le16(&file_table[pos]);
      const int hd = int16_t(le16(&file_table[pos + 2])), sd = int16_t(le16(&file_table[pos + 4]));
      const uint32_t length = file_table[pos + 6];
      std::string path(reinterpret_cast<const char*>(&file_table[pos + 7]), length);
      while (!path.empty() && path.back() == 0) path.pop_back();
      for (char& c : path) c = c == '\\' ? '/' : char(std::tolower(uint8_t(c)));
      indices[path] = {hd, sd};
      pos += size;
    }
    for (int which = 0; which < 2; ++which) {
      const char* arc_name = which == 0 ? "catalog_hd.arc" : "catalog_sd.arc";
      std::vector<Bytes> sections = arc_sections(read_file(src / "info" / arc_name));
      for (auto& [rel, archive] : changed) {
        std::string key = rel;
        for (char& c : key) c = char(std::tolower(uint8_t(c)));
        const auto it = indices.find(key);
        if (it == indices.end()) throw Failure("file table has no entry for " + rel);
        const int index = which == 0 ? it->second.first : it->second.second;
        if (index >= 0 && size_t(index) < sections.size()) sections[index] = archive->index_section();
      }
      if (ch_pack) {
        const auto it = indices.find(kCharacterPack);
        if (it == indices.end()) throw Failure(std::string("file table has no entry for ") + kCharacterPack);
        const int index = which == 0 ? it->second.first : it->second.second;
        if (index >= 0 && size_t(index) < sections.size()) sections[index] = ch_pack->index_section();
      }
      write_file(out / "info" / arc_name, arc_join(sections));
    }

    // the content manager's header file (XCONTENT_AGGREGATE_DATA + licence)
    Bytes header;
    app_be32(header, 1);
    app_be32(header, 2);
    const std::string display = "Real Steel Mods";
    Bytes utf16;
    for (char c : display) utf16.insert(utf16.end(), {0, uint8_t(c)});
    utf16.resize(256, 0);
    app(header, utf16);
    std::string pname = kPackageName;
    pname.resize(44, 0);
    app(header, pname);
    header.resize(0x138, 0);
    header.resize(0x140, 0);
    app_be32(header, uint32_t(std::strtoul(kTitle, nullptr, 16)));
    app_be32(header, 0);
    app_be32(header, 0xFFFFFFFF);
    write_file(header_path, header);

  }
  // the patched title update
  fs::remove_all(update_out);
  for (auto& e : fs::recursive_directory_iterator(update_in)) {
    if (!e.is_regular_file()) continue;
    const std::string rel = fs::relative(e.path(), update_in).generic_string();
    if (rel == "pac/misc.pac" || rel == "pac/string.pac") continue;
    copy_or_link(e.path(), update_out / rel);
  }
  tu.save(update_out / "pac" / "misc.pac");
  text.save(update_out / "pac" / "string.pac");
  if (!robots.empty()) write_file(out / "mods_signature.txt", Bytes(signature.begin(), signature.end()));
  write_file(update_out / "mods_signature.txt", Bytes(signature.begin(), signature.end()));
}

// --- the mods folder -------------------------------------------------------

fs::path exe_dir() {
#ifdef __ANDROID__
  // /proc/self/exe is the system's app_process; the app runs in its data
  // folder (RealsteelApp::AppRoot), so mods/ is found from there.
  std::error_code ec;
  const fs::path cwd = fs::current_path(ec);
  if (!ec) return cwd;
#endif
#ifdef _WIN32
  wchar_t buf[MAX_PATH * 2];
  const DWORD n = GetModuleFileNameW(nullptr, buf, DWORD(std::size(buf)));
  if (n > 0 && n < std::size(buf)) return fs::path(buf).parent_path();
#else
  char buf[4096];
  const ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
  if (n > 0) return fs::path(std::string(buf, size_t(n))).parent_path();
#endif
  return fs::current_path();
}

// Stat keys of robot.txt sections ([head], [body], [arms], [arm_l], [arm_r],
// [fists], [fist_l], [fist_r], [legs], [all]) -> 16-bit field of the part's
// stats record. Checked against the Customize screen (2026-10-10): sub_hp,
// attack, defense, durability, energy and weight are shown as given;
// power_charge and weight_capacity feed the robot totals; the rest of the
// record (punch speed, mobility, resilience... as robot-wide figures) is
// reachable as field<N>.
int StatField(const std::string& key) {
  static const std::map<std::string, int> kFields = {
      {"sub_hp", 0},          {"hp", 0},
      {"power_charge", 1},    {"attack", 2},        {"defense", 3},
      {"durability", 6},      {"energy", 9},        {"weight_capacity", 13},
      {"weight", 15},         {"price", kPriceField},
  };
  const auto it = kFields.find(key);
  if (it != kFields.end()) return it->second;
  if (key.rfind("field", 0) == 0 && key.size() > 5) {
    const int n = std::atoi(key.c_str() + 5);
    if (n >= 0 && n < 98 && std::to_string(n) == key.substr(5)) return n;
  }
  return -1;
}

// Section name -> part slots (1 body, 2 legs, 3 head, 4/5 arms, 6/7 fists).
std::vector<int> StatSlots(const std::string& section) {
  static const std::map<std::string, std::vector<int>> kSections = {
      {"body", {1}},   {"legs", {2}},   {"head", {3}},
      {"arm_l", {4}},  {"arm_r", {5}},  {"arms", {4, 5}},
      {"fist_l", {6}}, {"fist_r", {7}}, {"fists", {6, 7}},
      {"all", {1, 2, 3, 4, 5, 6, 7}},
  };
  const auto it = kSections.find(section);
  return it == kSections.end() ? std::vector<int>() : it->second;
}

std::string read_name(const fs::path& robot_txt, std::string* base = nullptr, StatOverrides* stats = nullptr,
                      int* wanted_index = nullptr, std::map<std::string, std::string>* keys = nullptr) {
  std::ifstream f(robot_txt);
  std::string line, name, section;
  while (std::getline(f, line)) {
    auto trim = [](std::string& s) {
      while (!s.empty() && std::isspace(uint8_t(s.back()))) s.pop_back();
      while (!s.empty() && std::isspace(uint8_t(s.front()))) s.erase(s.begin());
    };
    line = line.substr(0, line.find('#'));   // a note after the value
    std::string head = line;
    trim(head);
    if (head.size() >= 2 && head.front() == '[' && head.back() == ']') {
      section = head.substr(1, head.size() - 2);
      trim(section);
      for (char& c : section) c = char(std::tolower(uint8_t(c)));
      continue;
    }
    const size_t eq = line.find('=');
    if (eq == std::string::npos) continue;
    std::string key = line.substr(0, eq), value = line.substr(eq + 1);
    trim(key);
    trim(value);
    for (char& c : key) c = char(std::tolower(uint8_t(c)));
    // [feel]: robot-wide figures of a full robot, read by the robot lab
    // (realsteel_robots.cpp) at run time
    if (section == "feel") continue;
    if (!section.empty() && key != "name" && key != "based_on" && key != "id") {
      const int field = StatField(key);
      const std::vector<int> slots = StatSlots(section);
      if (field < 0 || slots.empty()) {
        REXLOG_WARN("[mods] {}: [{}] {} is not a stat the game has (ignored)", Utf8(robot_txt), section, key);
      } else if (stats != nullptr) {
        for (int slot : slots) (*stats)[slot][field] = std::atoi(value.c_str());
      }
      continue;
    }
    if (keys != nullptr && section.empty()) (*keys)[key] = value;
    if (key == "name") name = value;
    if (key == "id" && wanted_index != nullptr) {
      const int id = std::atoi(value.c_str());
      if (id >= 0 && id < kIndexSpace && std::to_string(id) == value) {
        *wanted_index = id;
      } else {
        REXLOG_WARN("[mods] {}: id must be a number from 0 to {} (ignored: {})", Utf8(robot_txt), kIndexSpace - 1, value);
      }
    }
    if (key == "based_on" && base != nullptr) {
      base->clear();
      for (char c : value)
        if (c > 32 && c < 127) base->push_back(char(std::toupper(uint8_t(c))));
    }
  }
  std::string clean;
  for (char c : name)
    if (c >= 32 && c < 127) clean.push_back(char(std::toupper(uint8_t(c))));
  return clean.substr(0, 14);
}

// Name, size and time of a file; "" when it is not there.
std::string file_stamp(const fs::path& f) {
  if (!fs::is_regular_file(f)) return "";
  return Utf8(f.filename()) + " " + std::to_string(fs::file_size(f)) + " " +
         std::to_string(static_cast<long long>(fs::last_write_time(f).time_since_epoch().count()));
}

// core.txt: name, type (generator, fluid, motherboard), based_on (a stock part
// of that type), description, id, and the figures. Throws what is wrong.
Robot read_core(const fs::path& folder) {
  // Checked against the stock parts' descriptions and the garage (2027-01-01).
  struct Figure {
    size_t at, size;
    int low, high;
  };
  static const std::map<std::string, Figure> kFigures = {
      {"hp", {0, 2, -9999, 9999}},          {"core_hp", {0, 2, -9999, 9999}},   {"power_charge", {2, 2, -9999, 9999}},
      {"attack", {4, 2, -9999, 9999}},      {"defense", {6, 2, -9999, 9999}},   {"mobility", {8, 1, -9, 9}},
      {"movement_speed", {10, 1, -9, 9}},   {"punch_speed", {11, 1, -9, 9}},    {"resilience", {14, 1, -9, 9}},
      {"damage_recovery", {15, 1, -9, 9}},  {"power_recovery", {16, 1, -9, 9}}, {"energy", {18, 2, -9999, 9999}},
      {"energy_output", {20, 2, 0, 9999}},  {"generator_power", {22, 2, 0, 999}}, {"weight_capacity", {26, 2, -999, 999}},
      {"weight", {30, 2, 0, 999}},          {"price", {36, 4, 0, 999999}},
  };
  auto trim = [](std::string v) {
    const size_t a = v.find_first_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : v.substr(a, v.find_last_not_of(" \t\r\n") - a + 1);
  };
  auto lower = [](std::string v) {
    for (char& c : v) c = char(std::tolower(uint8_t(c)));
    return v;
  };
  auto plain = [&](const std::string& v, size_t most, bool upper) {
    std::string out;
    for (char c : v)
      if (c >= 32 && c < 127 && c != '|') out.push_back(upper ? char(std::toupper(uint8_t(c))) : c);
    return trim(out.substr(0, most));
  };
  Robot r;
  r.base.clear();
  r.models = folder;
  r.folder = Utf8(folder.filename());
  std::ifstream in(folder / "core.txt", std::ios::binary);
  bool first = true;
  for (std::string line; std::getline(in, line);) {
    if (first && line.rfind("\xEF\xBB\xBF", 0) == 0) line.erase(0, 3);
    first = false;
    line = trim(line.substr(0, line.find('#')));
    const size_t eq = line.find('=');
    if (line.empty() || line.front() == '[') continue;
    if (eq == std::string::npos) throw Failure("core.txt: \"" + line + "\" is not a \"name = value\" line");
    const std::string key = lower(trim(line.substr(0, eq))), value = trim(line.substr(eq + 1));
    if (key == "name") {
      r.name = plain(value, 26, true);
    } else if (key == "type") {
      const std::string t = lower(value);
      r.core = t == "generator" ? kGeneratorSlot : t == "fluid" || t == "oil" || t == "hydraulic fluid" ? kFluidSlot : t == "motherboard" ? kBoardSlot : 0;
      if (r.core == 0) throw Failure("core.txt: type is generator, fluid or motherboard");
    } else if (key == "based_on") {
      r.base = plain(value, 40, true);
    } else if (key == "description") {
      r.description = plain(value, 120, false);
    } else if (key == "id") {
      const int id = std::atoi(value.c_str());
      if (id < 0 || id >= kIndexSpace || std::to_string(id) != value)
        throw Failure("core.txt: id is a number from 0 to " + std::to_string(kIndexSpace - 1));
      r.wanted_index = id;
    } else if (const auto it = kFigures.find(key); it != kFigures.end()) {
      const Figure& f = it->second;
      char* end = nullptr;
      const long v = std::strtol(value.c_str(), &end, 10);
      if (value.empty() || *end != 0 || v < f.low || v > f.high)
        throw Failure("core.txt: " + key + " is a number from " + std::to_string(f.low) + " to " + std::to_string(f.high));
      r.core_values.push_back({f.at, f.size, int(v)});
    } else if (key != "author" && key != "version") {
      REXLOG_WARN("[mods] {}: core.txt has no \"{}\" (ignored)", r.folder, key);
    }
  }
  if (r.name.empty()) throw Failure("its core.txt needs a name (name = ...)");
  if (r.core == 0) throw Failure("its core.txt needs a type (type = generator, fluid or motherboard)");
  if (r.base.empty()) r.base = core_default(r.core);
  if (r.description.empty()) r.description = "Mod part based on " + r.base;
  r.sig = "core " + std::to_string(r.core) + " " + r.name + " based on " + r.base + "|" + r.description;
  for (const CoreValue& v : r.core_values) r.sig += " " + std::to_string(v.at) + "=" + std::to_string(v.value);
  r.sig += "\n";
  return r;
}

// Robot folders of the given places in order (the mods folder, then the
// fighters the setup imported from another game): each folder a robot.
std::vector<Robot> scan(const std::vector<fs::path>& places, const fs::path& root, std::string& signature) {
  std::vector<Robot> robots;
  g_full_robot_indices.clear();
  g_full_robot_sort_keys.clear();
  g_full_robot_hidden.clear();
  g_full_robot_names.clear();
  g_full_robot_folders.clear();
  std::vector<fs::path> folders;
  for (const fs::path& place : places) {
    std::error_code ec;
    if (!fs::is_directory(place, ec)) continue;
    std::vector<fs::path> here;
    for (auto& e : fs::directory_iterator(place, ec))
      if (e.is_directory() && Utf8(e.path().filename())[0] != '.') here.push_back(e.path());
    std::sort(here.begin(), here.end());
    folders.insert(folders.end(), here.begin(), here.end());
  }
  // Fighters without a place of the game's own ("robot = N"): theirs are
  // numbered 1..150, "id = N" or from the name, and written down.
  std::map<fs::path, IdItem> fighters;
  {
    std::vector<IdItem> items;
    std::vector<fs::path> of;
    for (const fs::path& folder : folders) {
      std::error_code ec;
      if (ModOff(folder) || !fs::is_regular_file(folder / "robot.txt", ec)) continue;
      int id = -1;
      std::map<std::string, std::string> keys;
      const std::string name = read_name(folder / "robot.txt", nullptr, nullptr, &id, &keys);
      if (name.empty()) continue;
      IdItem item;
      if (keys["kind"] == "full") {
        if (!keys["robot"].empty()) continue;
        item.key = keys["registry"].empty() ? name : keys["registry"];
        item.folder = Utf8(folder.filename());
      } else {   // "fighter = yes" or its id; the folder's own id is the parts'
        const std::string wish = keys["fighter"];
        if (wish.empty() || wish == "no" || wish == "0") continue;
        id = std::atoi(wish.c_str());
        item.key = name;
      }
      if (id >= 1 && id <= kExtraRobots) item.claim = kFirstExtraRobot + id - 1;
      uint32_t hash = 2166136261u;
      for (char c : item.key) hash = (hash ^ uint8_t(c)) * 16777619u;
      item.start = hash % uint32_t(kExtraRobots);
      items.push_back(item);
      of.push_back(folder);
    }
    const fs::path file = root / "fighters_registry.txt";
    IdBook book = ReadIds(file);
    const IdBook before = book;
    for (const std::string& name : RemovedMods()) book.erase(name);
    AssignIds(book, items, kFirstExtraRobot, kFirstExtraRobot + kExtraRobots - 1);
    if (book != before) WriteIds(file, book);
    for (size_t i = 0; i < items.size(); ++i) {
      const int number = items[i].id < 0 ? -1 : items[i].id - kFirstExtraRobot + 1;
      if (!items[i].folder.empty()) SetModNumber(items[i].folder, number, items[i].clash);
      else SetFighterNumber(Utf8(of[i].filename()), number, items[i].clash);
      fighters[of[i]] = items[i];
    }
  }
  for (const fs::path& folder : folders) {
    if (ModOff(folder)) continue;   // the same as a folder that is gone: a placeholder while a save needs it
    const fs::path robot_txt = folder / "robot.txt";
    if (!fs::is_regular_file(robot_txt)) {
      if (fs::is_regular_file(folder / "arena.txt")) continue;   // an arena: InstallArenas
      if (fs::is_regular_file(folder / "move.txt")) continue;    // a move: InstallMoves
      if (fs::is_regular_file(folder / "league.txt")) continue;  // a league: ReadLeagues
      if (fs::is_regular_file(folder / "core.txt")) {
        try {
          Robot core = read_core(folder);
          signature += core.sig;
          robots.push_back(std::move(core));
        } catch (const std::exception& e) {
          Notice(Utf8(folder.filename()) + " not loaded: " + e.what());
        }
        continue;
      }
      REXLOG_WARN("[mods] {}: no robot.txt, skipped", Utf8(folder.filename()));
      continue;
    }
    std::string base = "BASENJA";
    StatOverrides stats;
    int wanted_index = -1;
    std::map<std::string, std::string> keys;
    const std::string name = read_name(robot_txt, &base, &stats, &wanted_index, &keys);
    if (base.empty()) base = "BASENJA";
    if (keys.count("kind") && keys["kind"] == "full") {
      // A full robot: robot.txt (name, robot, character, title, owner, sort,
      // stat sections), character.bin (or character_02/12/22.bin), icons
      // icon_0000/0001/0002.dds. Made by an importer from the player's own
      // copy of another game; never part of a download.
      Robot robot;
      robot.full = true;
      // registry = X: the robot's key in mods_registry.txt when its shown
      // name is shared (a stage-only boosted copy of another robot)
      robot.name = keys.count("registry") && !keys["registry"].empty() ? keys["registry"] : name;
      robot.base = keys.count("based_on") ? base : "ATOM/MOVIE";
      robot.stats = stats;
      robot.wanted_index = wanted_index;
      robot.robot_index = std::atoi(keys["robot"].c_str());
      robot.character = std::atoi(keys["character"].c_str());
      robot.sort = keys.count("sort") ? int(std::strtol(keys["sort"].c_str(), nullptr, 0)) : 0;
      auto upper = [](std::string v) {
        std::string out;
        for (char c : v)
          if (c >= 32 && c < 127) out.push_back(char(std::toupper(uint8_t(c))));
        return out;
      };
      robot.select = !(keys.count("select") && keys["select"] == "0");
      if (keys.count("stages")) {
        std::istringstream in(keys["stages"]);
        std::string tok;
        while (in >> tok) {
          int stage = 0, rank = 0;
          if (std::sscanf(tok.c_str(), "%d:%d", &stage, &rank) == 2 && stage >= 4 && stage <= 9 && rank >= 1 && rank <= 4)
            robot.stages.emplace_back(stage, rank);
        }
      }
      for (int stage = 4; stage <= 9; ++stage) {
        const std::string k = "stage_" + std::to_string(stage) + "_name";
        if (keys.count(k)) robot.stage_names[stage] = upper(keys[k]).substr(0, 31);
      }
      robot.full_name = upper(keys["name"]).substr(0, 31);
      robot.title = upper(keys["title"]).substr(0, 47);
      robot.owner = keys["owner"].substr(0, 63);
      robot.height = read_height(keys["height"]);
      const bool any_slot = keys["robot"].empty();
      if (any_slot && !name.empty()) {
        const auto at = fighters.find(folder);
        if (at == fighters.end() || at->second.id < 0) {
          Notice(Utf8(folder.filename()) + " not loaded: the game has room for " + std::to_string(kMostFighters) + " more fighters");
          continue;
        }
        robot.robot_index = robot.character = at->second.id;
        robot.wanted_index = -1;   // its id is the fighter's, not the parts'
      }
      const bool extra = any_slot && IsExtraRobot(uint32_t(robot.robot_index));
      if (name.empty() || (!extra && !full_robot_slot_ok(robot.robot_index)) || robot.character < 1 || robot.character > 999 ||
          (!fs::is_regular_file(folder / "character.bin") && !fs::is_regular_file(folder / "character_02.bin"))) {
        Notice(Utf8(folder.filename()) + " not loaded: a full robot needs name, robot (a free robot slot), character and character.bin");
        continue;
      }
      if (std::find(g_full_robot_indices.begin(), g_full_robot_indices.end(), robot.robot_index) != g_full_robot_indices.end()) {
        Notice(Utf8(folder) + " not loaded: robot " + std::to_string(robot.robot_index) + " is already taken by another robot folder");
        continue;
      }
      if (int(g_full_robot_indices.size()) >= kMostFighters) {
        Notice(Utf8(folder.filename()) + " not loaded: the game has room for " + std::to_string(kMostFighters) + " more fighters");
        continue;
      }
      robot.models = folder;
      std::string sig = name + " full robot " + std::to_string(robot.robot_index) + " character " + std::to_string(robot.character) +
                        " sort " + std::to_string(robot.sort) + " " + robot.full_name + "|" + robot.title + "|" + robot.owner +
                        (robot.height ? " height " + std::to_string(robot.height) : "") + "\n";
      for (const auto& [slot, fields] : stats)
        for (const auto& [field, value] : fields)
          sig += "  stat " + std::to_string(slot) + ":" + std::to_string(field) + "=" + std::to_string(value) + "\n";
      std::vector<fs::path> files;
      for (auto& e : fs::directory_iterator(folder))
        if (e.is_regular_file() && e.path().filename() != "robot.txt") files.push_back(e.path());
      std::sort(files.begin(), files.end());
      for (const fs::path& f : files) {
        const auto t = static_cast<long long>(fs::last_write_time(f).time_since_epoch().count());
        sig += Utf8(f.filename()) + " " + std::to_string(fs::file_size(f)) + " " + std::to_string(t) + "\n";
      }
      signature += sig;
      robot.sig = sig;
      g_full_robot_indices.push_back(robot.robot_index);
      if (!robot.select) g_full_robot_hidden.push_back(robot.robot_index);
      g_full_robot_names[robot.robot_index] = robot.full_name;
      g_full_robot_folders[robot.robot_index] = folder;
      robots.push_back(std::move(robot));
      continue;
    }
    // The robot's own files (OBJ / PNG, made into game files at install time),
    // or the built/ folder older mods came with.
    const fs::path built = folder / "built";
    const bool from_source = RobotSource::HasSource(folder);
    const bool has_built = fs::is_regular_file(built / "ed07_M_07D7.bin") || fs::is_regular_file(built / "ed07_MBBF_07D7.bin");
    if (name.empty()) {
      Notice(Utf8(folder.filename()) + " not loaded: its robot.txt needs a name (name = ...)");
      continue;
    }
    if (!from_source && !has_built) {
      Notice(name + " not loaded: its folder has no models (body.obj and the other parts)");
      continue;
    }
    std::string sig = name + " based on " + base + (from_source ? " from source" : "") + "\n";
    for (const auto& [slot, fields] : stats)
      for (const auto& [field, value] : fields)
        sig += "  stat " + std::to_string(slot) + ":" + std::to_string(field) + "=" + std::to_string(value) + "\n";
    std::vector<fs::path> files;
    if (from_source) {
      files = RobotSource::SourceFiles(folder);
    } else {
      for (auto& e : fs::directory_iterator(built))
        if (e.is_regular_file()) files.push_back(e.path());
    }
    std::sort(files.begin(), files.end());
    for (const fs::path& f : files) {
      // (libc++ on Android keeps file times as __int128: narrow for to_string)
      const auto t = static_cast<long long>(fs::last_write_time(f).time_since_epoch().count());
      sig += Utf8(f.filename()) + " " + std::to_string(fs::file_size(f)) + " " + std::to_string(t) + "\n";
    }
    signature += sig;
    Robot robot{name, from_source ? folder : built, 0, base, stats};
    robot.wanted_index = wanted_index;
    robot.folder = Utf8(folder.filename());
    robot.from_source = from_source;
    if (const auto at = fighters.find(folder); at != fighters.end()) {
      if (at->second.id < 0 || int(g_full_robot_indices.size()) >= kMostFighters) {
        Notice(name + " is not in character select: the game has room for " + std::to_string(kMostFighters) + " more fighters");
      } else {
        auto upper = [](std::string v) {
          for (char& c : v) c = c >= 32 && c < 127 ? char(std::toupper(uint8_t(c))) : ' ';
          return v;
        };
        robot.fighter_index = at->second.id;
        robot.full_name = upper(keys["full_name"].empty() ? name : keys["full_name"]).substr(0, 31);
        robot.title = upper(keys["title"]).substr(0, 47);
        robot.owner = keys["owner"].substr(0, 63);
        robot.sort = int(std::strtol(keys["sort"].c_str(), nullptr, 0));
        robot.height = read_height(keys["height"]);
        if (robot.height == 0 && !keys["height"].empty())
          REXLOG_WARN("[mods] {}: height = {} is not a height like 7'9", name, keys["height"]);
        if (!keys["lights"].empty()) {
          std::string hex = keys["lights"];
          if (hex.rfind("0x", 0) == 0) hex = hex.substr(2);
          char* end = nullptr;
          const unsigned long rgb = std::strtoul(hex.c_str(), &end, 16);
          if (hex.size() == 6 && *end == 0) robot.lights = uint32_t(rgb);
          else REXLOG_WARN("[mods] {}: lights = {} is not a colour like 40E080", name, keys["lights"]);
        }
        robot.style = upper(keys["style"]);
        std::vector<std::string> moves;   // moves = A, B: its tech moves
        std::istringstream list(upper(keys["moves"]));
        for (std::string move; std::getline(list, move, ',') && moves.size() < 4;) {
          move.erase(0, std::min(move.find_first_not_of(' '), move.size()));
          while (!move.empty() && move.back() == ' ') move.pop_back();
          moves.push_back(move);
        }
        g_fighter_moves[robot.fighter_index] = moves;
        const std::string own = "style " + robot.style + " moves " + upper(keys["moves"]) + " lights " + std::to_string(robot.lights) + " height " + std::to_string(robot.height) + " " + file_stamp(folder / "icon.png") + "fighter " + std::to_string(robot.fighter_index) + " sort " + std::to_string(robot.sort) + " " +
                                robot.full_name + "|" + robot.title + "|" + robot.owner + "\n";
        signature += own;
        sig += own;
        g_full_robot_indices.push_back(robot.fighter_index);
        g_full_robot_names[robot.fighter_index] = robot.full_name;
        g_full_robot_folders[robot.fighter_index] = folder;
      }
    }
    robot.sig = sig;
    robots.push_back(std::move(robot));
  }
  // The name is what a part is known by: a core part with that of another mod stays out.
  std::set<std::string> names;
  for (const Robot& r : robots)
    if (r.core == 0) names.insert(r.name);
  std::erase_if(robots, [&](const Robot& r) {
    if (r.core == 0 || names.insert(r.name).second) return false;
    Notice(r.folder + " not loaded: another mod is called " + r.name + " too");
    return true;
  });
  return robots;
}

using ModIds = std::map<std::string, std::vector<uint32_t>>;   // name -> part id by slot
void write_mod_ids(const fs::path& file, const ModIds& ids, const IdBook& book);

// Each robot name keeps the same index (mods_registry.txt in the user data
// folder), so its part ids do not change when other mods come and go. When one
// does change (a claim of another mod, or the player moved it), the saved
// robots that wear its parts are changed with it.
IdBook assign_indexes(const fs::path& root, std::vector<Robot>& robots, ModIds& mod_ids) {
  const fs::path registry = root / "mods_registry.txt";
  IdBook book = ReadIds(registry);
  const IdBook before = book;
  std::vector<IdItem> items;
  for (const Robot& robot : robots) {
    IdItem item;
    item.key = robot.name;
    item.folder = robot.folder;
    item.claim = robot.wanted_index;
    // The index comes from the name (FNV-1a), so two players who install the
    // same robot get the same part ids and see each other's robots correctly
    // online. Ids stay below 4000 (the next part group).
    uint32_t hash = 2166136261u;
    for (char c : robot.name) hash = (hash ^ uint8_t(c)) * 16777619u;
    item.start = hash % uint32_t(kIndexSpace);
    items.push_back(std::move(item));
  }
  AssignIds(book, items, 0, kIndexSpace - 1);
  for (size_t i = 0; i < robots.size(); ++i) {
    if (items[i].id < 0) throw Failure("no part numbers left (mods_registry.txt)");
    robots[i].index = items[i].id;
    achievements::NameParts(items[i].id, robots[i].name);
    if (!items[i].clash.empty()) REXLOG_WARN("[mods] {} asks for id {}: {}", robots[i].name, items[i].claim, items[i].clash);
    if (!robots[i].folder.empty()) SetModNumber(robots[i].folder, items[i].id, items[i].clash);
  }
  std::vector<PartChange> changes;
  for (const auto& [name, index] : before) {
    const auto now = book.find(name);
    const auto ids = mod_ids.find(name);
    if (now == book.end() || now->second == index || ids == mod_ids.end()) continue;
    for (uint32_t slot = 1; slot <= 10; ++slot) {
      const uint32_t to = uint32_t(int(ids->second[slot]) + now->second - index);
      changes.push_back({slot, ids->second[slot], to});
      ids->second[slot] = to;
    }
    REXLOG_INFO("[mods] {} moved from id {} to {}", name, index, now->second);
  }
  if (!changes.empty()) {
    const int saves = EditSaves(root, [&](std::string& save) { return ChangeParts(save, changes, true); });
    REXLOG_INFO("[mods] {} save(s) follow the new ids", saves);
    write_mod_ids(root / "mods_ids.txt", mod_ids, book);
  }
  if (book != before) WriteIds(registry, book);
  return book;
}

std::string read_text(const fs::path& p);

// Removed mods nobody uses any more (2026-10-12). A removed robot stays as a
// placeholder so saves wearing its parts keep loading (plan section 27); once
// no saved robot wears any of its parts the placeholder goes too. The saves
// are read in realsteel_mods_ids.cpp.
std::map<std::string, std::vector<uint32_t>> read_mod_ids(const fs::path& file) {
  std::map<std::string, std::vector<uint32_t>> out;
  std::ifstream in(file);
  std::string line;
  while (std::getline(in, line)) {
    std::istringstream ss(line);
    int index;
    std::vector<uint32_t> ids(11, 0);
    if (!(ss >> index)) continue;
    bool ok = true;
    for (int slot = 1; slot <= 10 && ok; ++slot) ok = bool(ss >> ids[slot]);
    std::string name;
    if (!ok || !std::getline(ss, name)) continue;
    while (!name.empty() && std::isspace(uint8_t(name.front()))) name.erase(name.begin());
    while (!name.empty() && std::isspace(uint8_t(name.back()))) name.pop_back();
    if (!name.empty()) out[name] = ids;
  }
  return out;
}

void write_mod_ids(const fs::path& file, const ModIds& ids, const IdBook& book) {
  std::ofstream out(file, std::ios::binary);
  for (const auto& [name, slots] : ids) {
    const auto index = book.find(name);
    if (index == book.end()) continue;
    out << index->second;
    for (int slot = 1; slot <= 10; ++slot) out << ' ' << slots[size_t(slot)];
    out << ' ' << name << '\n';
  }
}

std::vector<std::string> read_saves(const fs::path& root) {
  std::vector<std::string> saves;
  std::error_code ec;
  for (const auto& profile : fs::directory_iterator(root, ec)) {
    const std::string name = Utf8(profile.path().filename());
    if (!profile.is_directory() || name.size() != 16 || name == "0000000000000000") continue;
    const fs::path title = profile.path() / kTitle;
    if (!fs::is_directory(title, ec)) continue;
    for (const auto& f : fs::recursive_directory_iterator(title, ec)) {
      std::string file = Utf8(f.path().filename());
      std::transform(file.begin(), file.end(), file.begin(), [](char c) { return char(std::tolower(uint8_t(c))); });
      if (f.is_regular_file() && file == "savedata.dat") saves.push_back(read_text(f.path()));
    }
  }
  return saves;
}

// True when a save mentions a part of the set |ids| (slot -> part id): worn, or
// only owned - the game never finishes loading a save with a part it lacks.
// A layout we do not know counts as "in use", which keeps the placeholder.
bool parts_in_use(const std::vector<std::string>& saves, const std::vector<uint32_t>& ids) {
  return std::any_of(saves.begin(), saves.end(), [&](const std::string& d) { return CountParts(d, ids, true) != 0; });
}

std::string read_text(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  return f ? std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()) : std::string();
}

// Keeps out the robots that cannot be installed, telling the player why: an
// unknown base set, a base set whose add-on files are missing, models with
// problems. Results are remembered per robot (mods_checks.txt in the user
// data folder) until its files, the add-ons or the update change, so a
// normal start does not read every model again.
void check_robots(std::vector<Robot>& robots, const fs::path& root, const fs::path& game, const fs::path& update_in,
                  const fs::path& src) {
  const fs::path checks_file = root / "mods_checks.txt";
  std::map<std::string, std::string> cached;
  {
    std::ifstream in(checks_file);
    std::string line;
    while (std::getline(in, line)) {
      const size_t space = line.find(' ');
      if (space != std::string::npos) cached[line.substr(0, space)] = line.substr(space + 1);
    }
  }
  std::string stamp = Utf8(src.filename());
  for (const fs::path& p : {update_in / "pac" / "misc.pac", update_in / "pac" / "string.pac"}) {
    std::error_code ec;
    stamp += " " + std::to_string(static_cast<long long>(fs::last_write_time(p, ec).time_since_epoch().count()));
  }
  std::unique_ptr<Archive> tu, text;
  std::map<std::string, std::string> results;
  std::vector<Robot> kept;
  for (Robot& robot : robots) {
    uint64_t hash = 1469598103934665603ull;
    for (char c : robot.sig + stamp + " checks 2") hash = (hash ^ uint8_t(c)) * 1099511628211ull;
    char key[24];
    std::snprintf(key, sizeof(key), "%016llx", static_cast<unsigned long long>(hash));
    std::string result;
    const auto found = cached.find(key);
    if (found != cached.end()) {
      result = found->second;
    } else {
      try {
        if (!tu) {
          tu = std::make_unique<Archive>(update_in / "pac" / "misc.pac");
          text = std::make_unique<Archive>(update_in / "pac" / "string.pac");
        }
        if (robot.core != 0) {
          resolve_core(robot.base, robot.core, *tu, *text);
        } else if (robot.full) {
          // a full robot needs the robot database, the select icons and a
          // character pack in the newest official add-on package
          for (const char* f : {"pac/ch/chEtc.pac", "pac/DLC_HD.pac", "pac/ch/ch100.pac"})
            if (!fs::is_regular_file(src / f)) throw Failure(std::string("the official add-on content lacks ") + f);
          if (robot.base != "ATOM/MOVIE") resolve_base(robot.base, *tu, *text);
        } else {
          const Base base = resolve_base(robot.base, *tu, *text);
          for (int n = 1; n <= 7; ++n) {
            if (!fs::is_regular_file(stock_archive_path(base.group, n, game, src)))
              throw Failure("its base set " + robot.base + " needs add-on content (DLC) that is not installed");
          }
        }
        if (robot.from_source) {
          RobotSource source(robot.models);
          const std::vector<std::string> problems = source.Check();
          if (!problems.empty()) {
            result = problems.front();
            if (problems.size() > 1) result += " (and " + std::to_string(problems.size() - 1) + " more problems, see the log)";
            for (const std::string& p : problems) REXLOG_WARN("[mods] {}: {}", robot.name, p);
          }
        }
        if (result.empty()) result = "ok";
      } catch (const std::exception& e) {
        result = e.what();
      }
    }
    for (char& c : result)
      if (c == '\n' || c == '\r') c = ' ';
    results[key] = result;
    if (result == "ok") {
      kept.push_back(std::move(robot));
    } else {
      Notice(robot.name + " not loaded: " + result);
    }
  }
  robots = std::move(kept);
  std::ofstream out(checks_file, std::ios::binary);
  for (const auto& [key, result] : results) out << key << ' ' << result << '\n';
}

}  // namespace

std::vector<std::string> Notices() {
  std::lock_guard<std::mutex> lock(g_notice_mutex);
  return g_notices;
}

void AddNotice(const std::string& text) { Notice(text); }

fs::path AddonFolder(const fs::path& user_data_root) { return source_package(user_data_root).dir; }

std::vector<int> FullRobotIndices() { return g_full_robot_indices; }

bool FighterFromParts(int robot_index) { return g_fighters_from_parts.count(robot_index) != 0; }

const std::vector<std::string>& FighterMoves(int robot_index) {
  static const std::vector<std::string> none;
  const auto it = g_fighter_moves.find(robot_index);
  return it == g_fighter_moves.end() ? none : it->second;
}

uint32_t FighterLights(int robot_index) {
  const auto it = g_fighters_from_parts.find(robot_index);
  return it == g_fighters_from_parts.end() ? 0xFFFFFF : it->second;
}

bool FullRobotHidden(int robot_index) {
  return std::find(g_full_robot_hidden.begin(), g_full_robot_hidden.end(), robot_index) != g_full_robot_hidden.end();
}

std::vector<std::pair<int, std::string>> FullRobots() {
  std::vector<std::pair<int, std::string>> out;
  for (const auto& [index, name] : g_full_robot_names) out.emplace_back(index, name);
  return out;
}

const std::map<int, RobotRecords>& ExtraRobotRecords() { return g_extra_records; }

const std::vector<uint8_t>& FullRobotMotions() { return g_full_robot_motions; }

bool FullRobotMotionAct(int robot_index, uint32_t act, uint32_t* own) {
  const auto r = g_full_robot_motion_map.find(robot_index);
  if (r == g_full_robot_motion_map.end() || act > 0xFFFF) return false;
  const auto a = r->second.find(uint16_t(act));
  if (a == r->second.end()) return false;
  *own = a->second;
  return true;
}
const std::vector<uint8_t>& FullRobotMotionEvents() { return g_full_robot_motion_events; }

fs::path FullRobotFolder(int robot_index) {
  const auto it = g_full_robot_folders.find(robot_index);
  return it == g_full_robot_folders.end() ? fs::path() : it->second;
}

bool FullRobotParts(int robot_index, uint32_t ids[11]) {
  const auto it = g_full_robot_parts.find(robot_index);
  if (it == g_full_robot_parts.end()) return false;
  for (int slot = 0; slot < 11; ++slot) ids[slot] = slot < int(it->second.size()) ? it->second[slot] : 0;
  return true;
}

void InstallOnce(rex::PathConfig& paths);

// Where mod folders are looked for.
std::vector<fs::path> ModPlaces(const rex::PathConfig& paths) {
  const std::string dir = REXCVAR_GET(realsteel_mods_dir);
  return {dir.empty() ? exe_dir() / "mods" : fs::path(dir), fs::path(paths.user_data_root) / "imported"};
}

// The runtime only sees an add-on that has its small header file beside the
// folder. Setup writes them; add-ons copied here by hand (from an emulator's
// content folder, say) may have none, and then the game goes on as if they
// were not installed. Writes the missing ones and logs which add-ons there are.
void CompleteAddons(const fs::path& root) {
  try {
    const fs::path base = root / "0000000000000000" / kTitle;
    std::vector<int> numbers;
    std::error_code ec;
    for (fs::directory_iterator it(base / "00000002", ec), end; !ec && it != end; it.increment(ec)) {
      const std::string folder = Utf8(it->path().filename());
      if (folder == kPackageName || folder.size() > 42) continue;
      std::ifstream in(it->path() / "info" / "catalog.dlc", std::ios::binary);
      char head[24] = {};
      if (!in.read(head, sizeof(head)) || std::string(head, 4) != "DLCC") continue;
      const int number = uint8_t(head[8]);
      numbers.push_back(number);
      const fs::path file = base / "Headers" / "00000002" / (folder + ".header");
      std::error_code missing;
      const uintmax_t size = fs::file_size(file, missing);
      if (!missing && size >= 0x148) continue;
      char name[48];
      std::snprintf(name, sizeof(name), "REAL STEEL Add-on %02d", number);
      Bytes header;
      app_be32(header, 1);
      app_be32(header, 2);
      for (size_t i = 0; i < 128; ++i) {   // the name, UTF-16
        header.push_back(0);
        header.push_back(i < std::strlen(name) ? uint8_t(name[i]) : 0);
      }
      app(header, folder);
      header.resize(0x140, 0);
      app_be32(header, uint32_t(std::stoul(kTitle, nullptr, 16)));
      app_be32(header, 0);
      app_be32(header, 0xFFFFFFFFu);   // licence mask
      fs::create_directories(file.parent_path());
      write_file(file, header);
      REXLOG_INFO("[mods] add-on {:02d} had no header file: written", number);
    }
    std::sort(numbers.begin(), numbers.end());
    std::string list;
    for (const int n : numbers) list += (list.empty() ? "" : ", ") + std::to_string(n);
    REXLOG_INFO("[mods] official add-ons installed: {}", list.empty() ? std::string("none") : list);
  } catch (const std::exception& e) {
    REXLOG_WARN("[mods] add-on check: {}", e.what());
  }
}

void Install(rex::PathConfig& paths) {
  CompleteAddons(paths.user_data_root);
  // Our menu wording, whichever text table the game ends up reading (an
  // installed add-on can replace the title update's, with or without mods).
  for (const auto& [id, name] : menu_names()) realsteel::ui_text::Set(id, name);
  // The first build after an update to this loader writes mods_ids.txt; with
  // it the clean-up of unused removed mods can run, so the install is done
  // once more (the second pass usually finds nothing to change).
  const fs::path ids_file = fs::path(paths.user_data_root) / "mods_ids.txt";
  const bool had_ids = fs::is_regular_file(ids_file);
  const fs::path update_in = paths.update_data_root;
  std::vector<fs::path> all_places = ModPlaces(paths);
#ifdef __ANDROID__
  // the arena that comes with the game, unpacked by the launcher (desktop: in mods/)
  if (const char* bundled = std::getenv("REALSTEEL_BUNDLED")) all_places.emplace_back(bundled);
#endif
  ReadModList(all_places, paths.user_data_root);
  InstallOnce(paths);
  if (!had_ids && fs::is_regular_file(ids_file)) {
    paths.update_data_root = update_in;
    InstallOnce(paths);
  }
  InstallArenas(paths, all_places);
  InstallMoves(paths, all_places);
  achievements::Load(paths.user_data_root, all_places);
}

// Can a set stand in for a mod that is off or gone? Its files must be there.
bool standard_ok(const std::string& name, const rex::PathConfig& paths, const fs::path& root) {
  try {
    const fs::path pac = paths.update_data_root / "pac", src = source_package(root).dir;
    Archive tu(pac / "misc.pac"), text(pac / "string.pac");
    const Base base = resolve_base(name, tu, text);
    std::error_code ec;
    for (int n = 1; n <= 7; ++n)
      if (!fs::is_regular_file(stock_archive_path(base.group, n, paths.game_data_root, src), ec)) return false;
    return true;
  } catch (const std::exception&) {
    return false;
  }
}

// The stock looks of a set's ten parts (slot 1 first), for saves.
struct StockSet {
  uint32_t id = 0;
  std::string name;
  std::vector<PartLook> looks;
};
StockSet stock_set(const std::string& name, const rex::PathConfig& paths, const fs::path& root) {
  const std::string use = !name.empty() && standard_ok(name, paths, root) ? name : "BASENJA";   // every add-on we build on has that one
  const fs::path pac = paths.update_data_root / "pac";
  Archive tu(pac / "misc.pac"), text(pac / "string.pac");
  const Base base = resolve_base(use, tu, text);
  StockSet set{base.id, use, {}};
  Node* group = tu.find("/BATS/INIT/001D/" + hex4(base.group));
  if (group == nullptr) throw Failure("part tables missing");
  for (int slot = 1; slot <= 10; ++slot) {
    Node* menu = group->child(hex4(slot));
    Node* paint = group->child(hex4(0x64 + slot));
    if (menu == nullptr || paint == nullptr) throw Failure("part tables missing");
    const size_t index = part_index(menu, base.id), m = 8 + index * 60, c = 4 + index * 40;
    if (m + 60 > menu->data.size() || c + 40 > paint->data.size()) throw Failure("part tables too short");
    PartLook look;
    look.shape.assign(menu->data.begin() + m, menu->data.begin() + m + 24);
    for (size_t i = 12; i < 24; i += 2) std::swap(look.shape[i], look.shape[i + 1]);
    for (size_t zone = 0; zone < 4; ++zone) {   // the table has R G B A, a save A R G B
      look.paint += char(paint->data[c + 13 + zone * 4 + 3]);
      look.paint.append(paint->data.begin() + c + 13 + zone * 4, paint->data.begin() + c + 13 + zone * 4 + 3);
    }
    set.looks.push_back(std::move(look));
  }
  return set;
}

// Saves mention parts of mods nobody knows here any more (a save from another
// device, a lost registry): the game would load for ever.
void replace_stray_parts(const fs::path& root, const rex::PathConfig& paths, const IdBook& known, const ModIds& mod_ids) {
  std::vector<uint32_t> first(11, 0);   // slot -> the part id of number 0
  std::set<std::pair<uint32_t, uint32_t>> good;
  for (const auto& [name, index] : known) {
    const auto ids = mod_ids.find(name);
    if (ids == mod_ids.end()) continue;
    for (uint32_t slot = 1; slot <= 10; ++slot) first[slot] = ids->second[slot] - uint32_t(index);
  }
  if (first[1] == 0) return;
  for (const auto& [name, index] : known)
    for (uint32_t slot = 1; slot <= 10; ++slot) good.insert({slot, first[slot] + uint32_t(index)});
  std::optional<StockSet> stock;
  int parts = 0;
  const int saves = EditSaves(root, [&](std::string& save) {
    std::vector<PartChange> swap;
    for (const auto& [slot, id] : PartsOf(save)) {
      if (id < first[slot] || id >= first[slot] + uint32_t(kIndexSpace) || good.count({slot, id})) continue;
      if (!stock) stock = stock_set("", paths, root);
      swap.push_back({slot, id, stock->id, stock->looks[slot - 1]});
    }
    if (swap.empty()) return 0;
    const int n = ChangeParts(save, swap, true);
    parts += n;
    return n;
  });
  if (saves > 0) REXLOG_WARN("[mods] {} mention(s) of parts no mod here has, in {} save(s), changed to {}", parts, saves, stock->name);
}

// The stages that imported fighters fill, with their names.
std::map<int, std::string> robot_stages(const std::vector<Robot>& robots) {
  std::map<int, std::string> out;
  for (int stage = kFirstLeagueStage; stage <= kLastLeagueStage; ++stage) {
    std::set<int> ranks;
    std::string name;
    for (const Robot& r : robots) {
      if (!r.full || r.models.empty()) continue;
      for (const auto& [st, rank] : r.stages)
        if (st == stage) ranks.insert(rank);
      if (const auto it = r.stage_names.find(stage); it != r.stage_names.end() && name.empty()) name = it->second;
    }
    if (ranks.size() == 4) out[stage] = name.empty() ? "STAGE " + std::to_string(stage) : name;
  }
  return out;
}

// Turns the opponents' names into robots: the mods' first, then the game's own
// and the add-ons' (of two with one name the later is the single-player one).
void find_opponents(std::vector<League>& leagues, const std::vector<Robot>& robots, const fs::path& src) {
  if (leagues.empty()) return;
  Archive chetc(src / "pac" / "ch" / "chEtc.pac");
  std::map<std::string, int> names = stock_robots(chetc);
  for (const Robot& r : robots) {
    const int index = r.full ? r.robot_index : r.fighter_index;
    if (index < 0 || r.models.empty()) continue;
    if (!r.full_name.empty()) names[r.full_name] = index;
  }
  for (const Robot& r : robots) {
    const int index = r.full ? r.robot_index : r.fighter_index;
    if (index >= 0 && !r.models.empty()) names[r.name] = index;
  }
  std::erase_if(leagues, [&](League& l) {
    for (Opponent& o : l.opponents) {
      const auto it = names.find(o.name);
      if (it == names.end()) {
        Notice(l.folder + " not loaded: there is no fighter called " + o.name + " here");
        return true;
      }
      o.robot = it->second;
    }
    return false;
  });
}

void InstallOnce(rex::PathConfig& paths) {
  try {
    const std::vector<fs::path> places = ModPlaces(paths);
    const fs::path& mods = places[0];
    std::string signature = "loader 35 ";   // bump when the package layout changes (11: DLC stages 4-9, 15: unique sort keys, 18: newest add-on)
    {
      std::lock_guard<std::mutex> lock(g_notice_mutex);
      g_notices.clear();
    }
    std::vector<Robot> robots = scan(places, paths.user_data_root, signature);
    const fs::path root = paths.user_data_root;
    std::vector<League> leagues = ReadLeagues(places, root, robot_stages(robots));
    if (!robots.empty() || !leagues.empty()) {
      // The mod package is made from the newest official add-on package: no
      // add-ons, no mods (said once for all of them).
      const SourcePackage source_pack = source_package(root);
      const fs::path& src = source_pack.dir;
      if (!src.empty()) {
        // adding or removing add-ons can change the source: rebuild then
        signature += "source " + Utf8(src.filename()) + " v" + std::to_string(source_pack.version) + "\n";
        REXLOG_INFO("[mods] built on add-on {} (data version {})", source_pack.number, source_pack.version);
      }
      if (src.empty()) {
        std::string names;
        for (const Robot& r : robots) names += (names.empty() ? "" : ", ") + r.name;
        for (const League& l : leagues) names += (names.empty() ? "" : ", ") + l.name;
        Notice("Mods not loaded (" + names + "): " +
               (source_pack.installed == 0
                    ? std::string("they need the game's official add-ons (DLC), and none are installed")
                    : "they need one of the game's later official add-ons (REAL STEEL Add-on 19 or newer); the " +
                          std::to_string(source_pack.installed) + " installed are older"));
        return;
      }
      if (!paths.update_data_root.empty() && fs::is_regular_file(paths.update_data_root / "pac" / "misc.pac"))
        check_robots(robots, root, paths.game_data_root, paths.update_data_root, src);
      find_opponents(leagues, robots, src);
    }
    for (const League& l : leagues) {
      signature += "league " + l.name + " " + std::to_string(l.stage) + " " + std::to_string(l.venue) + " " + std::to_string(l.prize);
      for (const Opponent& o : l.opponents) signature += " " + std::to_string(o.robot);
      signature += "\n";
    }
    g_build_leagues = leagues;
    SetLeagues(leagues);
    const fs::path update_out = root / "update_mods";
    // A robot that was installed once stays in the registry: when its folder
    // is gone it is built as a placeholder (same ids and names, the stock
    // Basenja models), so a saved robot wearing its parts still loads.
    if (!robots.empty() || fs::is_regular_file(root / "mods_registry.txt")) {
      auto mod_ids = read_mod_ids(root / "mods_ids.txt");
      const auto standards = read_standards(root);
      // Mods the player removed on the Mods page: robots wearing their parts
      // get the stock ones, then nothing holds the mod and its id any more.
      const std::vector<std::string> removed = RemovedMods();
      for (const std::string& name : removed) {
        const auto ids = mod_ids.find(name);
        if (ids == mod_ids.end()) continue;
        if (std::any_of(robots.begin(), robots.end(), [&](const Robot& r) { return r.name == name; })) continue;   // there is another one
        const auto st = standards.find(name);
        const StockSet stock = stock_set(st == standards.end() ? "" : st->second.base, paths, root);
        std::vector<PartChange> swap;
        for (uint32_t slot = 1; slot <= 10; ++slot) swap.push_back({slot, ids->second[slot], stock.id, stock.looks[slot - 1]});
        int worn = 0;
        const int saves = EditSaves(root, [&](std::string& save) {
          worn += std::max(0, CountParts(save, ids->second));
          return ChangeParts(save, swap, true);
        });
        REXLOG_INFO("[mods] {} removed: {} save(s) changed to {} parts, {} of them worn", name, saves, stock.name, worn);
      }
      auto known = assign_indexes(root, robots, mod_ids);
      // Placeholders for removed robots - unless no saved robot wears their
      // parts: then the robot leaves the registry and the game for good.
      const std::vector<std::string> saves = read_saves(root);
      if (!mod_ids.empty()) {
        REXLOG_INFO("[mods] clean-up: {} save(s) found in {}, part ids known for {} robot(s)",
                    saves.size(), Utf8(root), mod_ids.size());
      }
      // Which removed robots no save uses. A save that has seen the mod
      // package refuses to load once the package is gone altogether ("your
      // current game data cannot be used", 2026-10-12), while dropping some
      // of its robots is fine - so the last one always stays.
      std::vector<std::string> drop;
      size_t staying = 0;
      for (const auto& [name, index] : known) {
        bool present = false;
        for (const Robot& r : robots) present = present || r.name == name;
        const auto ids = mod_ids.find(name);
        const bool taken_out = std::find(removed.begin(), removed.end(), name) != removed.end();
        if (!present && (taken_out || !saves.empty()) && ids != mod_ids.end() && !parts_in_use(saves, ids->second)) {
          drop.push_back(name);
        } else {
          ++staying;
        }
      }
      if (staying == 0 && !drop.empty()) {
        std::string keep = drop.front();
        for (const std::string& n : drop)
          if (known[n] < known[keep]) keep = n;
        drop.erase(std::find(drop.begin(), drop.end(), keep));
        REXLOG_INFO("[mods] {} stays as a placeholder: saves need the mod package to exist", keep);
      }
      const bool pruned = !drop.empty();
      for (const std::string& name : drop) {
        REXLOG_INFO("[mods] {} was removed and no saved robot uses its parts: dropped", name);
        known.erase(name);
      }
      for (const auto& [name, index] : known) {
        bool present = false;
        for (const Robot& r : robots) present = present || r.name == name;
        if (present) continue;
        // looks like the set it is based on, if that can be had
        std::string base = "BASENJA";
        const auto st = standards.find(name);
        Robot core;
        if (st != standards.end() && read_core_mark(st->second.base, &core.core, &core.base)) {
          core.name = name;
          core.index = index;
          core.description = "Its mod is not installed any more";
          robots.push_back(std::move(core));
          if (const auto ids = mod_ids.find(name); ids != mod_ids.end()) {
            int used = 0;
            for (const std::string& save : saves) used += std::max(0, CountParts(save, ids->second));
            AddGoneMod(name, index, used);
          }
          continue;
        }
        if (st != standards.end() && !st->second.base.empty() && standard_ok(st->second.base, paths, root)) base = st->second.base;
        robots.push_back({name, fs::path(), index, base});
        if (const auto ids = mod_ids.find(name); ids != mod_ids.end()) {
          int used = 0;
          for (const std::string& save : saves) used += std::max(0, CountParts(save, ids->second));
          AddGoneMod(name, index, used);
        }
      }
      if (pruned) {
        std::ofstream out(root / "mods_registry.txt");
        for (auto& [name, index] : known) out << index << ' ' << name << '\n';
      }
      replace_stray_parts(root, paths, known, mod_ids);
      // The saved robot is drawn with the colours in its save: white for a
      // mod's own textures, the stock ones while a stock set stands in for it.
      std::vector<PartPaint> paints;
      const std::string white(16, char(0xFF));
      for (const Robot& r : robots) {
        const auto ids = mod_ids.find(r.name);
        if (r.full || r.core != 0 || ids == mod_ids.end()) continue;
        const bool worn = std::any_of(saves.begin(), saves.end(), [&](const std::string& d) { return CountParts(d, ids->second) > 0; });
        if (!worn) continue;
        const StockSet stock = stock_set(r.base, paths, root);
        for (uint32_t slot = 1; slot <= 10; ++slot) {
          const std::string& own = stock.looks[slot - 1].paint;
          paints.push_back(r.models.empty() ? PartPaint{slot, ids->second[slot], white, own} : PartPaint{slot, ids->second[slot], own, white});
        }
      }
      if (!paints.empty())
        if (const int n = EditSaves(root, [&](std::string& save) { return PaintParts(save, paints); }); n > 0)
          REXLOG_INFO("[mods] worn parts repainted in {} save(s)", n);
      std::sort(robots.begin(), robots.end(), [](const Robot& x, const Robot& y) { return x.index < y.index; });
      for (const Robot& robot : robots)
        signature += robot.name + " #" + std::to_string(robot.index) + (robot.models.empty() ? " placeholder " + robot.base : "") + "\n";
    }
    {
      std::string names;
      for (const Robot& robot : robots)
        if (!robot.models.empty()) {
          // with its numbers: a robot with another one shows wrong on the other side
          names += robot.name + " " + std::to_string(robot.index);
          const int fighter = robot.full ? robot.robot_index : robot.fighter_index;
          if (fighter >= 0) names += " FIGHTER " + std::to_string(fighter);
          names += "\n";
        }
      realsteel::netplay::SetModsSignature(names);
    }
    const fs::path package = root / "0000000000000000" / kTitle / "00000002" / kPackageName;
    if (paths.update_data_root.empty() || !fs::is_regular_file(paths.update_data_root / "pac" / "misc.pac")) {
      REXLOG_ERROR("[mods] the title update folder is missing, mods not installed");
      return;
    }
    // the source data is part of the signature so a changed DLC or update
    // rebuilds too
    for (const fs::path& p : {paths.update_data_root / "pac" / "misc.pac", paths.update_data_root / "pac" / "string.pac"})
      signature += Utf8(p.filename()) + " " + std::to_string(static_cast<long long>(fs::last_write_time(p).time_since_epoch().count())) + "\n";
    const bool package_stale = (!robots.empty() || !leagues.empty()) && read_text(package / "mods_signature.txt") != signature;
    if (robots.empty() && leagues.empty() && fs::is_directory(package)) {
      REXLOG_INFO("[mods] no robots in {}: removing the mod package", Utf8(mods));
      fs::remove_all(package);
    }
    if (package_stale || read_text(update_out / "mods_signature.txt") != signature) {
      const auto t0 = std::chrono::steady_clock::now();
      build_package(root, paths.game_data_root, paths.update_data_root, update_out, robots, signature);
      const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
      REXLOG_INFO("[mods] {} robot(s) installed from {} in {} ms", robots.size(), Utf8(mods), ms);
    } else {
      REXLOG_INFO("[mods] {} robot(s) from {} already installed", robots.size(), Utf8(mods));
    }
    paths.update_data_root = update_out;
    // full robots' own parts (their stats), for the part-list hook
    g_full_robot_parts.clear();
    g_fighters_from_parts.clear();
    const auto installed_ids = read_mod_ids(root / "mods_ids.txt");
    for (const Robot& r : robots) {
      if ((!r.full && r.fighter_index < 0) || r.models.empty()) continue;
      const auto it = installed_ids.find(r.name);
      if (it != installed_ids.end()) g_full_robot_parts[r.full ? r.robot_index : r.fighter_index] = it->second;
      if (!r.full) g_fighters_from_parts[r.fighter_index] = r.lights;
    }
    std::vector<Robot> from_parts;
    for (const Robot& r : robots)
      if (r.fighter_index >= 0 && !r.models.empty()) from_parts.push_back(as_fighter(r));
    std::vector<const Robot*> full;
    for (const Robot& r : robots)
      if (r.full && !r.models.empty()) full.push_back(&r);
    for (const Robot& r : from_parts) full.push_back(&r);
    g_extra_records.clear();
    if (std::any_of(full.begin(), full.end(), [](const Robot* r) { return IsExtraRobot(uint32_t(r->robot_index)); })) {
      Archive chetc(package / "pac" / "ch" / "chEtc.pac");
      for (const Robot* r : full) {
        if (!IsExtraRobot(uint32_t(r->robot_index))) continue;
        Node* def = chetc.find("/CHAR/DAT/" + hex4(uint32_t(r->robot_index)));
        Node* moves = chetc.find("/CHAR/PRO/" + hex4(uint32_t(r->robot_index)));
        if (def == nullptr || moves == nullptr || def->data.size() < 424 || moves->data.size() < 132) continue;
        g_extra_records[r->robot_index] = {Bytes(def->data.begin() + 4, def->data.begin() + 424),
                                           Bytes(moves->data.begin(), moves->data.begin() + 132)};
      }
      REXLOG_INFO("[mods] {} fighter(s) beyond the game's own list", g_extra_records.size());
    }
    merge_full_robot_motions(full);
  } catch (const std::exception& e) {
    REXLOG_ERROR("[mods] not installed: {}", e.what());
  }
}

}  // namespace realsteel::mods
