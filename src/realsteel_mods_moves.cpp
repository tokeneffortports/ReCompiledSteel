// realsteel - new tech moves from mod folders. See the header.
//
// What the game has for a tech move, and where ours goes:
//  - a record of 116 bytes in one table (guest object *0x82476D54: count,
//    records; every reader scans it from the start): copied from the move
//    named by "base", changed as move.txt says, appended when the table loads;
//  - a motion and an event script (sounds, strike effects, when the robot may
//    act again) under the move's number, in motion / event banks: ours are
//    made in memory from the game's own headers and go into bank slot 3;
//  - a name and a description by string id: realsteel_ui_text;
//  - a purchase: the ownership checks answer for our numbers.
// A move with several hits is a chain, like the game's own combos: one motion,
// record and script per hit (numbers "sub" 0, 1, 2 ...), each script ending
// with a jump to the next.
#include "realsteel_mods_moves.h"
#include "realsteel_mods_ids.h"
#include "realsteel_mods_list.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <string>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/system/kernel_state.h>

#include "generated/default_final/realsteel_init.h"
#include "realsteel_achievements.h"
#include "realsteel_archive.h"
#include "realsteel_model.h"
#include "realsteel_mods_pack.h"
#include "realsteel_move_sound.h"
#include "realsteel_native_present.h"
#include "realsteel_netplay.h"
#include "realsteel_ui_text.h"

REXCVAR_DEFINE_STRING(realsteel_try_moves, "", "Real Steel",
                      "For move makers: every robot of the game fights with these tech moves (up to four names or "
                      "numbers, separated by commas), without equipping them");

namespace realsteel::mods {
namespace {

namespace fs = std::filesystem;
using archive::app;
using archive::app_be16;
using archive::app_be32;
using archive::be32;
using archive::Bytes;
using archive::put_be32;
using model::Utf8;

constexpr int kFirstAct = 3027, kLastAct = 3499;   // numbers of tech moves the game leaves unused
constexpr int kDefaultBase = 2702;
constexpr size_t kListRoom = 500;      // rows: the largest of the game's lists has 512, the others are made longer (see RealSteelMoveRow)
constexpr size_t kMaxHits = 8;
constexpr int kMaxFrames = 300;        // ten seconds
constexpr size_t kRecord = 116;
constexpr uint32_t kSlot = 3;          // motion bank slot
constexpr uint32_t kFirstText = 64000; // string ids (16 bits in a record), far above every table's
constexpr uint32_t kRecords = 0x82476D54;

struct MoveError {
  std::string text;
};

struct Pose {
  std::array<double, 3> root{};                          // position: x, y (down), z (back)
  std::map<std::string, std::array<double, 4>> bones;    // local rotation x y z w
};

struct Hit {
  int frame = 0;       // 30 a second, from the start of the animation
  int length = 3;
  int damage = -1, reach = -1;
  int part_damage = -1;   // what the part it strikes loses
  char limb = 0;       // l r b, 0 = as the base move
};

struct Flash {
  int frame = 0, strength = 0, length = 0;
  uint32_t colour = 0;   // rrggbb
};

struct Effect {
  int frame = 0, number = 0, spot = 0;   // one of the game's effects, on this spot of the robot that was hit
};

struct Dark {
  int frame = 0, percent = 0, length = 0;
};

struct Impact {
  int frame = 0, strength = 0, length = 0;
  uint32_t colour = 0xFF1020;
};

struct Span {
  int from = 0, to = 0, percent = 100;
};

struct Slow {
  int frame = 0, percent = 100, length = 0;
};

struct Move {
  std::string key, name, description, folder;
  int act = 0, base = kDefaultBase;
  int id = -1;                               // the number its creator claimed (docs/moves.md)
  int energy = -1, damage = -1, part_damage = -1, reach = -1, turn = -1, recover = -1;
  int dodge_from = -1, dodge_to = -1;   // frames in which punches go past
  std::optional<bool> unblockable, knockdown;
  std::vector<Hit> hits;
  std::vector<std::pair<int, int>> sounds;   // frame, number
  std::vector<std::pair<int, int>> shakes;   // frame, strength of the picture's shaking
  std::vector<Flash> flashes;                // blur out from the fist, once the hit before it landed
  std::vector<Effect> effects;               // sparks and smoke, on the same condition
  std::vector<Dark> darks;                   // the picture goes black for a moment
  std::vector<Impact> impacts;               // black lightning, drawn frames, broken space and a deep blow
  std::vector<Span> closeups;                // the picture closes in on the striker's face
  std::vector<Span> hushes;                  // the sound goes dull and crackles
  std::vector<Slow> slows;                   // the whole fight slows down, on the same condition
  bool first_must_land = false;              // else the move breaks off after its first hit
  bool stun = false;                         // hits with a pause after them leave the other robot dazed
  int miss_cost = 0;                         // stamina lost when the first hit does not land, percent of a full bar
  int hit_stamina = -1, miss_stamina = -1;   // what the bar is set to when the first hit lands or does not, percent
  int stack = 0, stack_time = 0;             // done again within so many seconds it counts up to this many
  bool stack_standing = false;               // nobody falls before the row is full
  bool stack_risk = false;                   // from the second on a miss costs all stamina and stuns the robot itself
  int stack_speed = 100, stack_stamina = 0, stack_damage = 0;  // from the second on: how fast it plays, and what each adds to hit_stamina
  std::vector<Pose> frames;                  // empty: the base move's own motion
  std::string signature;
  bool active = true;
  // made from the game's banks
  bool motion_done = false, events_done = false;
};

struct Entry {
  uint32_t key = 0;
  Bytes head;   // the 32-byte directory entry (key and offset are filled in later)
  Bytes data;
};

std::mutex g_mutex;
std::vector<Move> g_moves;
std::map<uint32_t, Entry> g_motions, g_events;
Bytes g_motion_header, g_event_header;
uint32_t g_motion_guest = 0, g_event_guest = 0;
uint32_t g_table_guest = 0, g_table_size = 0;                        // our copy of the record table
uint32_t g_stock_count = 0, g_stock_records = 0;                     // the game's own, put back before it frees them

// --- reading move.txt ---------------------------------------------------------

std::string Trim(std::string s) {
  while (!s.empty() && std::isspace(uint8_t(s.back()))) s.pop_back();
  while (!s.empty() && std::isspace(uint8_t(s.front()))) s.erase(s.begin());
  return s;
}

std::string Lower(std::string s) {
  for (char& c : s) c = char(std::tolower(uint8_t(c)));
  return s;
}

std::string Upper(std::string s) {
  for (char& c : s) c = char(std::toupper(uint8_t(c)));
  return s;
}

std::string Plain(const std::string& s, size_t most) {
  std::string out;
  for (char c : s)
    if (c >= 32 && c < 127) out.push_back(c);
  return Trim(out).substr(0, most);
}

int Number(const std::string& key, const std::string& value, int least, int most) {
  char* end = nullptr;
  const long v = std::strtol(value.c_str(), &end, 10);
  if (value.empty() || *end != 0) throw MoveError{key + " must be a whole number, not \"" + value + "\""};
  if (v < least || v > most)
    throw MoveError{key + " must be from " + std::to_string(least) + " to " + std::to_string(most) + ", not " + value};
  return int(v);
}

uint32_t Colour(const std::string& key, const std::string& value) {
  if (value.size() != 6 || value.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos)
    throw MoveError{"the colour of " + key + " is six digits, like 3060FF"};
  return uint32_t(std::stoul(value, nullptr, 16));
}

std::vector<std::string> Words(const std::string& s) {
  std::string clean = s;
  for (char& c : clean)
    if (c == ',') c = ' ';
  std::istringstream in(clean);
  std::vector<std::string> out;
  for (std::string w; in >> w;) out.push_back(w);
  return out;
}

bool YesNo(const std::string& key, const std::string& value) {
  const std::string v = Lower(value);
  if (v == "yes" || v == "1" || v == "true") return true;
  if (v == "no" || v == "0" || v == "false") return false;
  throw MoveError{key + " must be yes or no"};
}

// animation.txt: "move animation 1", "bones <name> ...", then one line per
// frame (30 a second): the root's position (x, y, z) and one rotation
// (x y z w, the bone's own turn in its parent) per bone in that order.
std::vector<Pose> ReadAnimation(const fs::path& file) {
  std::ifstream in(file);
  if (!in) throw MoveError{"cannot read " + Utf8(file.filename())};
  std::string line;
  std::vector<std::string> bones;
  std::vector<Pose> out;
  bool title = false;
  int number = 0;
  while (std::getline(in, line)) {
    ++number;
    line = Trim(line);
    if (line.empty() || line[0] == '#') continue;
    if (!title) {
      if (line != "move animation 1") throw MoveError{Utf8(file.filename()) + " is not an animation written by the kit"};
      title = true;
      continue;
    }
    if (line.rfind("bones ", 0) == 0) {
      bones = Words(line.substr(6));
      if (bones.empty() || bones[0] != "root") throw MoveError{"the animation's first bone must be root"};
      if (std::set<std::string>(bones.begin(), bones.end()).size() != bones.size())
        throw MoveError{"the animation names a bone twice"};
      continue;
    }
    if (bones.empty()) throw MoveError{"the animation has frames before its list of bones"};
    std::vector<double> v;
    const char* p = line.c_str();
    for (;;) {
      char* end = nullptr;
      const double d = std::strtod(p, &end);
      if (end == p) break;
      if (!std::isfinite(d) || std::fabs(d) > 1e6) throw MoveError{"line " + std::to_string(number) + " of the animation has a number out of range"};
      v.push_back(d);
      p = end;
    }
    while (*p == ' ' || *p == '\t') ++p;
    if (*p != 0 || v.size() != 3 + bones.size() * 4) throw MoveError{"line " + std::to_string(number) + " of the animation is not a whole frame"};
    Pose pose;
    pose.root = {v[0], v[1], v[2]};
    for (size_t b = 0; b < bones.size(); ++b) {
      std::array<double, 4> q{v[3 + b * 4], v[4 + b * 4], v[5 + b * 4], v[6 + b * 4]};
      const double n = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
      if (n < 1e-6) throw MoveError{"line " + std::to_string(number) + " of the animation has an empty rotation"};
      for (double& c : q) c /= n;
      pose.bones[bones[b]] = q;
    }
    out.push_back(std::move(pose));
    if (out.size() > size_t(kMaxFrames)) throw MoveError{"the animation is longer than " + std::to_string(kMaxFrames) + " frames (10 seconds)"};
  }
  if (out.size() < 10) throw MoveError{"the animation needs at least 10 frames"};
  static const char* const kBody[] = {"root", "koshi", "mune", "kubi", "atama", "l_sakotsu", "l_ninoude", "l_kote", "l_te",
                                      "r_sakotsu", "r_ninoude", "r_kote", "r_te", "l_momo", "l_sune", "l_ashi", "l_tsumasaki",
                                      "r_momo", "r_sune", "r_ashi", "r_tsumasaki"};
  for (const char* bone : kBody)
    if (out[0].bones.count(bone) == 0) throw MoveError{std::string("the animation lacks the bone ") + bone};
  // Robots with more than one head: the others turn as neck and head together.
  for (Pose& p : out) {
    const auto a = p.bones["kubi"], b = p.bones["atama"];
    const std::array<double, 4> both{a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1],
                                     a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
                                     a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3],
                                     a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]};
    p.bones.emplace("atama02", both);
    p.bones.emplace("atama03", both);
  }
  return out;
}

uint64_t Mix(uint64_t h, const std::string& s) {
  for (const char c : s) h = (h ^ uint8_t(c)) * 1099511628211ull;
  return (h ^ 0xFF) * 1099511628211ull;
}

Move ReadMove(const fs::path& folder) {
  Move m;
  m.folder = Utf8(folder.filename());
  std::ifstream in(folder / "move.txt");
  std::string line, animation;
  std::vector<int> frames, lengths, damages, part_damages, reaches;
  std::vector<char> limbs;
  uint64_t hash = 1469598103934665603ull;
  while (std::getline(in, line)) {
    line = Trim(line.substr(0, line.find('#')));
    if (line.empty()) continue;
    const size_t eq = line.find('=');
    if (eq == std::string::npos) throw MoveError{"\"" + Plain(line, 40) + "\" is not a \"name = value\" line"};
    const std::string key = Lower(Trim(line.substr(0, eq))), value = Trim(line.substr(eq + 1));
    if (key == "name") m.name = Upper(Plain(value, 31));
    else if (key == "description") { m.description = Plain(value, 200); continue; }
    else if (key == "author" || key == "version") continue;   // for the Mods tab
    else if (key == "id") m.id = Number(key, value, 0, kLastAct - kFirstAct);
    else if (key == "base") m.base = Number(key, value, 2700, 3999);
    else if (key == "energy") m.energy = Number(key, value, 0, 1000);
    else if (key == "damage") for (const std::string& w : Words(value)) damages.push_back(Number(key, w, 0, 1000));
    else if (key == "part_damage") for (const std::string& w : Words(value)) part_damages.push_back(Number(key, w, 0, 500));
    else if (key == "hits" || key == "hit") for (const std::string& w : Words(value)) frames.push_back(Number(key, w, 1, kMaxFrames));
    else if (key == "length") for (const std::string& w : Words(value)) lengths.push_back(Number(key, w, 1, 30));
    else if (key == "limb") {
      for (const std::string& w : Words(Lower(value))) {
        if (w != "left" && w != "right" && w != "both") throw MoveError{"limb must be left, right or both"};
        limbs.push_back(w[0]);
      }
    }
    else if (key == "reach") for (const std::string& w : Words(value)) reaches.push_back(Number(key, w, 1, 60));
    else if (key == "turn") m.turn = Number(key, value, 0, kMaxFrames);
    else if (key == "recover") m.recover = Number(key, value, 1, kMaxFrames);
    else if (key == "dodge") {
      const std::vector<std::string> w = Words(value);
      if (w.size() != 2) throw MoveError{"dodge needs its first and its last frame"};
      m.dodge_from = Number(key, w[0], 0, kMaxFrames);
      m.dodge_to = Number(key, w[1], 0, kMaxFrames);
      if (m.dodge_to < m.dodge_from) throw MoveError{"dodge ends before it starts"};
    }
    else if (key == "first_must_land") m.first_must_land = YesNo(key, value);
    else if (key == "stun") m.stun = YesNo(key, value);
    else if (key == "miss_cost") m.miss_cost = Number(key, value, 0, 100);
    else if (key == "hit_stamina") m.hit_stamina = Number(key, value, 0, 150);
    else if (key == "miss_stamina") m.miss_stamina = Number(key, value, 0, 100);
    else if (key == "stack") {
      const std::vector<std::string> w = Words(value);
      if (w.size() != 2) throw MoveError{"stack needs how many count and the seconds between two"};
      m.stack = Number(key, w[0], 2, 10);
      m.stack_time = Number(key, w[1], 1, 30);
    }
    else if (key == "stack_risk") m.stack_risk = YesNo(key, value);
    else if (key == "stack_standing") m.stack_standing = YesNo(key, value);
    else if (key == "stack_damage") m.stack_damage = Number(key, value, 0, 100);
    else if (key == "stack_speed") m.stack_speed = Number(key, value, 100, 180);
    else if (key == "stack_stamina") m.stack_stamina = Number(key, value, 0, 50);
    else if (key == "impact") {
      const std::vector<std::string> w = Words(value);
      if (w.size() != 3 && w.size() != 4) throw MoveError{"impact needs a frame, a strength, a length and maybe a colour"};
      if (m.impacts.size() == 8) throw MoveError{"a move can have 8 impacts at most"};
      Impact i{Number(key, w[0], 0, kMaxFrames), Number(key, w[1], 1, 100), Number(key, w[2], 5, 60)};
      if (w.size() == 4) i.colour = Colour(key, w[3]);
      m.impacts.push_back(i);
    }
    else if (key == "closeup" || key == "hush") {
      const std::vector<std::string> w = Words(value);
      const bool face = key == "closeup";
      if (w.size() != (face ? 3u : 2u)) throw MoveError{face ? "closeup needs its first and last frame and a size in percent" : "hush needs its first and its last frame"};
      Span s{Number(key, w[0], 0, kMaxFrames), Number(key, w[1], 0, kMaxFrames)};
      if (face) s.percent = Number(key, w[2], 100, 400);
      if (s.to < s.from) throw MoveError{key + " ends before it starts"};
      std::vector<Span>& list = face ? m.closeups : m.hushes;
      if (list.size() == 8) throw MoveError{"a move can have 8 lines of " + key + " at most"};
      list.push_back(s);
    }
    else if (key == "flash") {
      const std::vector<std::string> w = Words(value);
      if (w.size() != 3 && w.size() != 4) throw MoveError{"flash needs a frame, a strength, a length and maybe a colour"};
      Flash f{Number(key, w[0], 0, kMaxFrames), Number(key, w[1], 1, 100), Number(key, w[2], 1, 120), 0};
      if (w.size() == 4) f.colour = Colour(key, w[3]);
      if (m.flashes.size() == 16) throw MoveError{"a move can have 16 flashes at most"};
      m.flashes.push_back(f);
    }
    else if (key == "effect") {
      const std::vector<std::string> w = Words(value);
      if (w.size() != 3) throw MoveError{"effect needs a frame, an effect number and a spot"};
      if (m.effects.size() == 32) throw MoveError{"a move can have 32 effects at most"};
      m.effects.push_back({Number(key, w[0], 0, kMaxFrames), Number(key, w[1], 10, 21), Number(key, w[2], 1, 32)});
    }
    else if (key == "dark") {
      const std::vector<std::string> w = Words(value);
      if (w.size() != 3) throw MoveError{"dark needs a frame, how dark in percent and a length"};
      if (m.darks.size() == 8) throw MoveError{"a move can go dark 8 times at most"};
      m.darks.push_back({Number(key, w[0], 0, kMaxFrames), Number(key, w[1], 1, 100), Number(key, w[2], 1, 60)});
    }
    else if (key == "slow") {
      const std::vector<std::string> w = Words(value);
      if (w.size() != 3) throw MoveError{"slow needs a frame, a speed in percent and a length"};
      if (m.slows.size() == 8) throw MoveError{"a move can slow down 8 times at most"};
      m.slows.push_back({Number(key, w[0], 0, kMaxFrames), Number(key, w[1], 5, 100), Number(key, w[2], 1, 60)});
    }
    else if (key == "unblockable") m.unblockable = YesNo(key, value);
    else if (key == "knockdown") m.knockdown = YesNo(key, value);
    else if (key == "animation") animation = value;
    else if (key == "sound") {
      const std::vector<std::string> w = Words(value);
      if (w.size() != 2) throw MoveError{"sound needs a frame and a sound number"};
      m.sounds.emplace_back(Number(key, w[0], 0, kMaxFrames), Number(key, w[1], 0, 65535));
    }
    else if (key == "shake") {
      const std::vector<std::string> w = Words(value);
      if (w.size() != 2) throw MoveError{"shake needs a frame and a strength"};
      m.shakes.emplace_back(Number(key, w[0], 0, kMaxFrames), Number(key, w[1], 1, 100));
    }
    else throw MoveError{"\"" + Plain(key, 40) + "\" is not a setting of a move"};
    hash = Mix(hash, key + "=" + Lower(value));
  }
  if (m.name.empty()) throw MoveError{"move.txt needs a name (name = ...)"};
  if (m.base >= 2800 && m.base < 3000) throw MoveError{"base must be a tech move of the game (2700 to 2799 or 3000 to 3026)"};
  if (m.base >= kFirstAct) throw MoveError{"base must be a tech move of the game, not another mod's"};
  if (m.description.empty()) m.description = "(Mod move)";
  m.key = m.name;

  fs::path file;
  if (!animation.empty()) {
    file = fs::path(std::u8string(animation.begin(), animation.end()));
    if (file.has_parent_path() || file.is_absolute()) throw MoveError{"animation must be a file in the move's own folder"};
    file = folder / file;
    if (!fs::is_regular_file(file)) throw MoveError{"there is no " + Plain(animation, 60) + " in its folder"};
  } else if (fs::is_regular_file(folder / "animation.txt")) {
    file = folder / "animation.txt";
  }
  if (!file.empty()) {
    m.frames = ReadAnimation(file);
    char f[24];
    for (const Pose& p : m.frames) {   // the poses, not the file: line ends and spaces don't matter
      std::string all;
      auto put = [&](double v) { std::snprintf(f, sizeof(f), "%.4f ", v + 0.0); all += f; };
      for (double v : p.root) put(v);
      for (const auto& [bone, q] : p.bones) { all += bone + " "; for (double v : q) put(v); }
      hash = Mix(hash, all);
    }
    const int last = int(m.frames.size()) - 1;
    if (frames.empty()) throw MoveError{"a move with its own animation needs the frame it hits at (hits = ...)"};
    if (frames.size() > kMaxHits) throw MoveError{"a move can hit " + std::to_string(kMaxHits) + " times at most"};
    auto at = [](const auto& list, size_t i) { return list[std::min(i, list.size() - 1)]; };
    if (damages.size() > frames.size() || part_damages.size() > frames.size() || lengths.size() > frames.size() || limbs.size() > frames.size() || reaches.size() > frames.size())
      throw MoveError{"it lists more values than hits"};
    for (size_t i = 0; i < frames.size(); ++i) {
      Hit h;
      h.frame = frames[i];
      if (!lengths.empty()) h.length = at(lengths, i);
      if (!damages.empty()) h.damage = at(damages, i);
      if (!part_damages.empty()) h.part_damage = at(part_damages, i);
      if (!limbs.empty()) h.limb = at(limbs, i);
      if (!reaches.empty()) h.reach = at(reaches, i);
      const int next = i + 1 < frames.size() ? frames[i + 1] : last + 1;
      if (next - h.frame < 4) throw MoveError{"hit " + std::to_string(i + 1) + " (frame " + std::to_string(h.frame) + ") is less than 4 frames before the next hit or the end"};
      h.length = std::min(h.length, next - h.frame - 2);
      m.hits.push_back(h);
    }
    if (m.first_must_land && m.hits.size() < 2) throw MoveError{"first_must_land needs a move with more than one hit"};
    if (m.stack == 0 && (m.stack_speed != 100 || m.stack_stamina != 0 || m.stack_risk)) throw MoveError{"stack_speed, stack_stamina and stack_risk need a stack line"};
    if (m.stack_risk && !m.first_must_land) throw MoveError{"stack_risk needs first_must_land"};
    if (m.recover > last) throw MoveError{"recover is past the animation's last frame (" + std::to_string(last) + ")"};
  } else {
    if (!frames.empty() || !lengths.empty() || !limbs.empty() || !m.sounds.empty() || !m.shakes.empty() || m.turn >= 0 || m.recover >= 0 || m.dodge_from >= 0 ||
        !m.flashes.empty() || !m.effects.empty() || !m.darks.empty() || !m.slows.empty() || m.first_must_land || m.stun || m.miss_cost > 0 ||
        !m.impacts.empty() || !m.closeups.empty() || !m.hushes.empty() || m.hit_stamina >= 0 || m.miss_stamina >= 0 || m.stack > 0)
      throw MoveError{"hits, length, limb, turn, recover, dodge, first_must_land, stun, miss_cost, hit_stamina, miss_stamina, stack, sound, shake, flash, impact, closeup, hush, dark, effect and slow need the move's own animation"};
    if (damages.size() > 1 || part_damages.size() > 1 || reaches.size() > 1) throw MoveError{"it lists more values than hits"};
    if (!damages.empty()) m.damage = damages[0];
    if (!part_damages.empty()) m.part_damage = part_damages[0];
    if (!reaches.empty()) m.reach = reaches[0];
  }
  char tag[16];
  std::snprintf(tag, sizeof(tag), "%04X", unsigned((hash ^ (hash >> 16) ^ (hash >> 32) ^ (hash >> 48)) & 0xFFFF));
  m.signature = tag;
  return m;
}

// --- game data ----------------------------------------------------------------

uint32_t G16(const uint8_t* p) { return (uint32_t(p[0]) << 8) | p[1]; }
void P16(uint8_t* p, uint32_t v) { p[0] = uint8_t(v >> 8); p[1] = uint8_t(v); }

// A bank in the game's memory.
struct Bank {
  const uint8_t* head = nullptr;      // directory
  const uint8_t* data = nullptr;      // where the offsets start
  uint32_t count = 0;

  const uint8_t* Find(uint32_t key) const {
    for (uint32_t i = 0; i < count; ++i)
      if (be32(head + 4 + size_t(i) * 32) == key) return head + 4 + size_t(i) * 32;
    return nullptr;
  }
};

Bank OpenBank(const uint8_t* p, bool events) {
  Bank b;
  b.head = p + (events ? 0x100 : 0x1000 + G16(p + 0x1000));
  b.count = be32(b.head);
  b.data = b.head + 4 + size_t(b.count) * 32;
  return b;
}

struct TrackInfo {
  uint32_t bone;
  int rotation, translation;   // bytes per key
};

// The tracks of a set; false when it is not a body's (one key per frame).
bool Tracks(const uint8_t* bank, uint32_t set, std::vector<TrackInfo>& out) {
  const uint8_t* s = bank + 0x1000;
  const uint32_t sets = G16(s + 2);
  if (set >= sets) return false;
  const uint32_t count = G16(s + 4 + set * 4), start = G16(s + 6 + set * 4);
  out.clear();
  for (uint32_t i = 0; i < count; ++i) {
    const uint8_t* d = s + 4 + sets * 4 + (start + i) * 4;
    static constexpr int kRot[] = {4, 5, 6, 5};
    if ((d[2] & 15) != 0 || (d[2] >> 4) > 3 || (d[3] & 15) > 2) return false;
    out.push_back({G16(d), kRot[d[2] >> 4], (d[3] & 15) == 1 ? 6 : (d[3] & 15) == 2 ? 12 : 0});
    if (d[2] == 0 && d[3] == 0) return false;   // a camera
  }
  return !out.empty();
}

// A rotation as the game packs it: the axis as two angles, and the angle.
void PackRotation(Bytes& out, std::array<double, 4> q) {
  if (q[3] < 0)
    for (double& c : q) c = -c;
  constexpr double kPi = 3.14159265358979323846;
  const double w = std::min(1.0, q[3]), s = std::sqrt(std::max(0.0, 1.0 - w * w));
  double angle = 2 * std::acos(w), x = 1, y = 0, z = 0;
  if (s < 1e-6) angle = 0;
  else { x = q[0] / s; y = q[1] / s; z = q[2] / s; }
  const double lat = std::acos(std::clamp(x, -1.0, 1.0));
  double lon = std::fabs(std::sin(lat)) > 1e-9 ? std::atan2(y, -z) : 0.0;
  if (lon < 0) lon += 2 * kPi;
  const uint32_t l = (uint32_t(std::lround(lon / (2 * kPi) * 16384)) & 0x3FFF);
  const uint32_t t = std::min<uint32_t>(uint32_t(std::lround(lat / kPi * 8192)), 8191);
  const uint32_t a = std::min<uint32_t>(uint32_t(std::lround(angle / kPi * 4096)), 4095) << 3;
  out.push_back(uint8_t(l >> 2));
  out.push_back(uint8_t(((l >> 10) & 15) | (((t >> 9) & 15) << 4)));
  out.push_back(uint8_t(t >> 1));
  out.push_back(uint8_t((a & 0xF8) | ((t & 1) << 2) | (l & 3)));
  out.push_back(uint8_t(a >> 8));
}

void PutFloat(Bytes& out, double v) {
  const float f = float(v);
  uint32_t u;
  std::memcpy(&u, &f, 4);
  app_be32(out, u);
}

uint32_t Key(int act, int sub, int track = 0) { return (uint32_t(act) << 16) | (uint32_t(sub) << 8) | uint32_t(track); }

// First and last frame of each hit's piece of the animation.
std::vector<std::pair<int, int>> Pieces(const Move& m) {
  std::vector<std::pair<int, int>> out;
  int from = 0;
  for (size_t i = 0; i < m.hits.size(); ++i) {
    int to = int(m.frames.size()) - 1;
    if (i + 1 < m.hits.size()) {
      const int next = m.hits[i + 1].frame;
      to = std::min(m.hits[i].frame + m.hits[i].length + 2, next - 2);
    }
    out.emplace_back(from, to);
    from = to;
  }
  return out;
}

// Back to the guard when the first hit did not land: from the pose it ends in
// to the animation's last one.
constexpr int kBreakOff = 22;

std::vector<Pose> BreakOff(const Move& m) {
  const Pose& a = m.frames[Pieces(m)[0].second];
  const Pose& b = m.frames.back();
  std::vector<Pose> out;
  for (int f = 0; f <= kBreakOff; ++f) {
    double t = double(f) / kBreakOff;
    t = t * t * (3 - 2 * t);
    Pose p;
    p.root = {0, a.root[1] + (b.root[1] - a.root[1]) * t, 0};
    for (const auto& [bone, from] : a.bones) {
      const auto it = b.bones.find(bone);
      const std::array<double, 4> to = it == b.bones.end() ? std::array<double, 4>{0, 0, 0, 1} : it->second;
      double dot = 0, length = 0;
      for (int i = 0; i < 4; ++i) dot += from[i] * to[i];
      std::array<double, 4> q;
      for (int i = 0; i < 4; ++i) { q[i] = from[i] * (1 - t) + (dot < 0 ? -to[i] : to[i]) * t; length += q[i] * q[i]; }
      for (double& v : q) v /= std::sqrt(std::max(length, 1e-9));
      p.bones[bone] = q;
    }
    out.push_back(std::move(p));
  }
  return out;
}

// Our own animation as motions, one per hit.
void MakeMotions(Move& m, const uint8_t* bank) {
  // the body's bones, the root with a position and nothing else with one
  const uint32_t sets = G16(bank + 0x1002);
  std::vector<TrackInfo> tracks;
  uint32_t set = sets;
  for (uint32_t s = 0; s < sets && set == sets; ++s) {
    if (!Tracks(bank, s, tracks) || tracks.size() < 20 || tracks[0].bone != 0 || tracks[0].translation != 12) continue;
    bool plain = true;
    for (size_t i = 0; i < tracks.size(); ++i) plain = plain && tracks[i].rotation == 5 && (i == 0 || tracks[i].translation == 0);
    if (plain) set = s;
  }
  if (set == sets) throw MoveError{"the game's motion data has no set of body bones"};
  Tracks(bank, set, tracks);
  std::vector<std::pair<int, int>> pieces = Pieces(m);
  const std::vector<Pose> back = m.first_must_land ? BreakOff(m) : std::vector<Pose>{};
  if (m.first_must_land) pieces.emplace_back(0, kBreakOff);
  for (size_t part = 0; part < pieces.size(); ++part) {
    const auto [from, to] = pieces[part];
    const std::vector<Pose>& frames = part < m.hits.size() ? m.frames : back;
    Bytes data;
    for (const TrackInfo& t : tracks) {
      const std::string bone(reinterpret_cast<const char*>(bank + t.bone * 16), strnlen(reinterpret_cast<const char*>(bank + t.bone * 16), 16));
      if (t.translation == 12) {
        // height as it is, the way along the ground as steps from frame to frame
        for (int f = from; f <= to; ++f) {
          const auto& p = frames[f].root;
          const auto& q = frames[std::max(from, f - 1)].root;
          PutFloat(data, p[0] - q[0]);
          PutFloat(data, p[1]);
          PutFloat(data, p[2] - q[2]);
        }
      }
      for (int f = from; f <= to; ++f) {
        const auto it = frames[f].bones.find(bone);
        PackRotation(data, it == frames[f].bones.end() ? std::array<double, 4>{0, 0, 0, 1} : it->second);
      }
    }
    while (data.size() % 4) data.push_back(0);
    Bytes head;
    app_be32(head, 0);
    app_be32(head, 0);
    app_be16(head, uint32_t(to - from + 1));
    head.push_back(uint8_t(set));
    head.push_back(1);
    app_be32(head, 0xFFFFFFFF);
    head.resize(32, 0);
    g_motions[Key(m.act, int(part))] = {0, std::move(head), std::move(data)};
  }
  m.motion_done = true;
}

// The base move's own motions under our number.
bool CopyMotions(Move& m, const uint8_t* const banks[2]) {
  bool any = false;
  for (int b = 0; b < 2; ++b) {
    if (banks[b] == nullptr || any) continue;
    const Bank bank = OpenBank(banks[b], false);
    for (uint32_t i = 0; i < bank.count; ++i) {
      const uint8_t* e = bank.head + 4 + size_t(i) * 32;
      if (G16(e) != uint32_t(m.base)) continue;
      std::vector<TrackInfo> tracks;
      size_t size = 0;
      if (Tracks(banks[b], e[10], tracks)) {
        for (const TrackInfo& t : tracks) size += size_t(t.rotation + t.translation) * G16(e + 8);
      } else {
        size = size_t(28) * G16(e + 8);   // a camera
      }
      const uint8_t* d = bank.data + be32(e + 4);
      Entry entry{0, Bytes(e, e + 32), Bytes(d, d + size)};
      while (entry.data.size() % 4) entry.data.push_back(0);
      g_motions[(uint32_t(m.act) << 16) | G16(e + 2)] = std::move(entry);
      any = any || (e[2] == 0 && e[3] == 0);
    }
  }
  m.motion_done = any;
  return any;
}

void PutCount(Bytes& out, size_t v) {
  while (v >= 255) { out.push_back(255); v -= 255; }
  out.push_back(uint8_t(v));
}

Entry MakeEntry(Bytes stream, size_t head_size) {
  Bytes head;
  app_be32(head, 0);
  app_be32(head, 0);
  app_be16(head, uint32_t(stream.size()));
  app_be16(head, uint32_t(head_size));
  app_be32(head, 0xFFFFFFFF);
  head.resize(32, 0);
  while (stream.size() % 4) stream.push_back(0);
  return {0, std::move(head), std::move(stream)};
}

// A script for each piece of our own animation, worded like the game's.
void MakeEvents(Move& m) {
  const std::vector<std::pair<int, int>> pieces = Pieces(m);
  const int last = int(m.frames.size()) - 1;
  const int recover = m.recover >= 0 ? m.recover : std::max(m.hits.back().frame + m.hits.back().length + 1, last - 5);
  const int turn = m.turn >= 0 ? m.turn : m.hits[0].frame / 2;
  for (size_t part = 0; part < pieces.size(); ++part) {
    const auto [from, to] = pieces[part];
    const Hit& hit = m.hits[part];
    std::map<int, Bytes> at;
    auto put = [&](int frame, std::initializer_list<int> bytes) {
      if (frame < from || frame > to) return;
      Bytes& b = at[frame - from];
      for (int v : bytes) b.push_back(uint8_t(v));
    };
    auto sound = [&](int frame, int number) { put(frame, {0xC1, number & 255, number >> 8}); };
    Bytes stream;
    app(stream, Bytes{0x47, uint8_t(part == 0 ? 5 : 2)});              // frames to blend in
    if (part == 0 && turn > 0) app(stream, Bytes{0x51, 0x1D});          // turns towards the other robot ...
    app(stream, Bytes{0x69, 0xFF, 0x04, 0x6F, 0x18});
    if (part == 0 && m.unblockable.value_or(false)) app(stream, Bytes{0x0D, 0x01});
    const size_t head = stream.size();
    if (part == 0 && turn > 0) put(turn, {0x50, 0x1D});                 // ... until here
    if (m.sounds.empty()) {
      if (part == 0) sound(std::min(5, hit.frame), 2000);
      sound(std::max(from, hit.frame - 1), 502);
      if (part + 1 == pieces.size()) sound(std::min(last - 1, hit.frame + 15), 2000);
    }
    for (const auto& [frame, number] : m.sounds)
      if (frame >= from && (frame < to || (frame == to && part + 1 == pieces.size()))) sound(frame, number);
    for (const auto& [frame, strength] : m.shakes)
      if (frame >= from && (frame < to || part + 1 == pieces.size())) put(frame, {0x60, 0, 0, 0x1A, 0x27, strength, 0});
    // the strike's blur; one of the move's own at that frame takes its place
    // (when one ends the game switches off whichever is on)
    bool own = false;
    for (const Impact& i : m.impacts) own = own || std::abs(i.frame - hit.frame) <= 8;
    for (const Flash& f : m.flashes) own = own || std::abs(f.frame - hit.frame) <= 8;
    if (hit.limb != 'r' && !own) put(hit.frame, {0x1A, 0x14, 0x01, 0x0F, 0x0D, 0, 0, 0});    // the strike, left elbow
    if (hit.limb != 'l' && !own) put(hit.frame, {0x1A, 0x14, 0x01, 0x0F, 0x15, 0, 0, 0});    // right
    if (part + 1 < pieces.size()) put(to, {0x32, m.act & 255, m.act >> 8, int(part) + 1});   // on to the next piece
    else put(recover, {0x58});
    int previous = 0;
    for (const auto& [frame, bytes] : at) {
      PutCount(stream, size_t(frame - previous));
      PutCount(stream, bytes.size());
      app(stream, bytes);
      previous = frame;
    }
    g_events[Key(m.act | 0x8000, int(part))] = MakeEntry(std::move(stream), head);
  }
  if (m.first_must_land) {
    Bytes stream{0x47, 2, 0x69, 0xFF, 0x04, 0x6F, 0x18};
    const size_t head = stream.size();
    PutCount(stream, size_t(kBreakOff - 3));
    PutCount(stream, 1);
    stream.push_back(0x58);
    g_events[Key(m.act | 0x8000, int(pieces.size()))] = MakeEntry(std::move(stream), head);
  }
  m.events_done = true;
}

// The base move's scripts under our number, their jumps to its next part too.
bool CopyEvents(Move& m, const uint8_t* const banks[2]) {
  bool any = false;
  for (int b = 0; b < 2; ++b) {
    if (banks[b] == nullptr || any) continue;
    const Bank bank = OpenBank(banks[b], true);
    const uint8_t* lengths = banks[b];
    for (uint32_t i = 0; i < bank.count; ++i) {
      const uint8_t* e = bank.head + 4 + size_t(i) * 32;
      if (G16(e) != (uint32_t(m.base) | 0x8000)) continue;
      const uint8_t* d = bank.data + be32(e + 4);
      const size_t size = G16(e + 8), head = G16(e + 10);
      Entry entry{0, Bytes(e, e + 32), Bytes(d, d + size)};
      Bytes& s = entry.data;
      auto commands = [&](size_t p, size_t end) {
        while (p < end) {
          const size_t n = lengths[s[p]];
          if (n == 0 || p + n > end) return;
          if ((s[p] == 0x32 || s[p] == 0x33 || s[p] == 0x31) && n == 4 && (s[p + 1] | (s[p + 2] << 8)) == m.base) {
            s[p + 1] = uint8_t(m.act);
            s[p + 2] = uint8_t(m.act >> 8);
          }
          p += n;
        }
      };
      commands(0, std::min(head, size));
      size_t p = head;
      auto count = [&]() {
        size_t v = 0;
        while (p < size && s[p] == 255) { v += 255; ++p; }
        return p < size ? v + s[p++] : v;
      };
      while (p < size) {
        count();
        const size_t n = count();
        commands(p, std::min(size, p + n));
        p += n;
      }
      while (s.size() % 4) s.push_back(0);
      g_events[(uint32_t(m.act | 0x8000) << 16) | G16(e + 2)] = std::move(entry);
      any = any || (e[2] == 0 && e[3] == 0);
    }
  }
  m.events_done = any;
  return any;
}

// Our entries as one bank behind the game's own header, in guest memory.
uint32_t PlaceBank(uint8_t* base, const Bytes& header, const std::map<uint32_t, Entry>& entries) {
  Bytes out = header, body;
  app_be32(out, uint32_t(entries.size()));
  for (const auto& [key, e] : entries) {
    Bytes head = e.head;
    put_be32(&head[0], key);
    put_be32(&head[4], uint32_t(body.size()));
    app(out, head);
    app(body, e.data);
  }
  app(out, body);
  const uint32_t at = rex::system::kernel_memory()->SystemHeapAlloc(uint32_t(out.size()));
  if (at != 0) std::memcpy(base + at, out.data(), out.size());
  return at;
}

// --- records ------------------------------------------------------------------

Bytes BaseRecord(const uint8_t* records, uint32_t count, int act, int sub) {
  for (uint32_t i = 0; i < count; ++i) {
    const uint8_t* r = records + size_t(i) * kRecord;
    if (G16(r) == uint32_t(act) && r[2] == sub && r[3] == 0) return Bytes(r, r + kRecord);
  }
  return {};
}

void SetWindow(Bytes& r, int start, int frames) {   // 60 a second, narrower for the stricter tests
  const int first = start * 2, last = (start + frames) * 2;
  for (int i = 0; i < 3; ++i) {
    const int in = std::min(i, (last - first - 1) / 2);
    P16(&r[42 + i * 4], uint32_t(first + in));
    P16(&r[44 + i * 4], uint32_t(last - in));
  }
}

void SetLimb(Bytes& r, char limb, int reach) {
  int most = 0;
  for (int i = 0; i < 6; ++i) most = std::max(most, int(G16(&r[60 + i * 2])));
  if (reach > 0) most = reach;
  if (most == 0) most = 10;
  if (limb != 0) {
    for (int i = 0; i < 18; ++i) r[54 + i] = 0;
    if (limb != 'r') { r[54] = 1; P16(&r[60], uint32_t(most)); }
    if (limb != 'l') { r[55] = 1; P16(&r[62], uint32_t(most)); }
  } else if (reach > 0) {
    for (int i = 0; i < 6; ++i)
      if (G16(&r[60 + i * 2]) != 0) P16(&r[60 + i * 2], uint32_t(reach));
  }
}

void SetDamage(Bytes& r, int damage) {
  if (damage < 0) return;
  P16(&r[10], uint32_t(damage));
  P16(&r[12], uint32_t(damage / 4));
}

// What the struck part itself loses (head, body, left and right arm: the game
// takes the one of the part that was hit).
constexpr int kPartDamage[] = {14, 16, 18, 20};
void SetPartDamage(Bytes& r, int damage) {
  if (damage < 0) return;
  for (int at : kPartDamage) P16(&r[at], uint32_t(damage));
}

// The records of one move, or none when the base move has none.
std::vector<Bytes> MakeRecords(const Move& m, size_t number, const uint8_t* records, uint32_t count) {
  std::vector<Bytes> out;
  const Bytes first = BaseRecord(records, count, m.base, 0);
  if (first.empty()) return out;
  const size_t parts = m.frames.empty() ? 64 : m.hits.size() + (m.first_must_land ? 1 : 0);
  const std::vector<std::pair<int, int>> pieces = m.frames.empty() ? std::vector<std::pair<int, int>>{} : Pieces(m);
  for (size_t part = 0; part < parts; ++part) {
    Bytes r = BaseRecord(records, count, m.base, int(part));
    if (r.empty()) {
      if (m.frames.empty()) continue;   // the base move's parts end here (or skip a number)
      r = first;
    }
    P16(&r[0], uint32_t(m.act));
    r[2] = uint8_t(part);
    r[3] = 0;
    if (m.unblockable) P16(&r[82], *m.unblockable ? 1 : 0);
    if (m.energy >= 0) P16(&r[26], part == 0 ? uint32_t(m.energy) : 0);
    if (part >= m.hits.size() && !m.frames.empty()) {   // breaking off: hits nothing
      for (int i = 0; i < 18; ++i) r[54 + i] = 0;
      SetWindow(r, 200, 1);
      SetDamage(r, 0);
      SetPartDamage(r, 0);
      r[80] = 0;
    } else if (!m.frames.empty()) {
      const Hit& hit = m.hits[part];
      SetWindow(r, hit.frame - pieces[part].first, hit.length);
      SetLimb(r, hit.limb, hit.reach);
      SetDamage(r, hit.damage);
      SetPartDamage(r, hit.part_damage);
      if (m.knockdown) r[80] = *m.knockdown && part + 1 == m.hits.size() ? 1 : 0;
      if (part + 1 < m.hits.size()) r[80] = 0;   // only the last hit may send the other robot down
    } else {
      SetLimb(r, 0, m.reach);
      if (part == 0) SetDamage(r, m.damage);
      if (part == 0) SetPartDamage(r, m.part_damage);
      if (m.knockdown) r[80] = *m.knockdown ? 1 : 0;
    }
    for (int i = 98; i < 114; ++i) r[i] = 0;   // texts, level needs, price
    if (part == 0) {
      P16(&r[98], uint32_t(kFirstText + number * 2));
      P16(&r[100], uint32_t(kFirstText + number * 2 + 1));
    }
    r[113] = 1;   // comes with an add-on: no level needs, no unlock flag in the save
    out.push_back(std::move(r));
  }
  return out;
}

void RestoreTable(uint8_t* base, uint32_t object) {
  if (object != 0 && g_table_guest != 0 && REX_LOAD_U32(object + 4) == g_table_guest) {
    REX_STORE_U32(object, g_stock_count);
    REX_STORE_U32(object + 4, g_stock_records);
  }
}

void ExtendTable(uint8_t* base, uint32_t object) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_moves.empty() || object == 0) return;
  const uint32_t count = REX_LOAD_U32(object), records = REX_LOAD_U32(object + 4);
  if (count == 0 || count > 20000 || records == 0) return;
  size_t listed = 0;
  for (uint32_t i = 0; i < count; ++i) {
    const uint8_t* r = base + records + size_t(i) * kRecord;
    if (G16(r + 94) == 1 && r[2] == 0 && r[3] == 0 && r[112] != 1) ++listed;
  }
  Bytes table(base + records, base + records + size_t(count) * kRecord);
  uint32_t total = count;
  for (size_t i = 0; i < g_moves.size(); ++i) {
    Move& m = g_moves[i];
    const std::vector<Bytes> own = MakeRecords(m, i, base + records, count);
    m.active = !own.empty() && listed < kListRoom;
    if (own.empty()) {
      AddNotice(m.name + " not loaded: the game has no tech move " + std::to_string(m.base) + " (base = ...)");
      continue;
    }
    if (!m.active) {
      AddNotice(m.name + " not loaded: the game's list of tech moves is full");
      continue;
    }
    ++listed;
    for (const Bytes& r : own) app(table, r);
    total += uint32_t(own.size());
  }
  if (total == count) return;
  if (g_table_size < table.size()) {   // the table is loaded once or twice in a session
    g_table_guest = rex::system::kernel_memory()->SystemHeapAlloc(uint32_t(table.size()));
    g_table_size = g_table_guest != 0 ? uint32_t(table.size()) : 0;
  }
  if (g_table_guest == 0) return;
  std::memcpy(base + g_table_guest, table.data(), table.size());
  g_stock_count = count;
  g_stock_records = records;
  REX_STORE_U32(object, total);
  REX_STORE_U32(object + 4, g_table_guest);
  realsteel::mods::MovesListed(uint32_t(listed));
  REXLOG_INFO("[moves] {} records of mod moves added to the game's {} ({} tech moves listed)", total - count, count, listed);
}

// 1 installed, 0 a number of ours nobody has now, -1 not ours.
int Owned(uint32_t act) {
  if (act < uint32_t(kFirstAct) || act > uint32_t(kLastAct)) return -1;
  std::lock_guard<std::mutex> lock(g_mutex);
  for (const Move& m : g_moves)
    if (uint32_t(m.act) == act) return m.active ? 1 : 0;
  return 0;
}

// Numbers are written down and come out the same for everybody: the author's
// ("id = N"), else from the name. When one changes, the saved robots that have
// the move equipped are changed with it.
void AssignNumbers(const fs::path& root, std::vector<Move>& moves) {
  const fs::path file = root / "moves_registry.txt";
  mods::IdBook book = mods::ReadIds(file);
  const mods::IdBook before = book;
  std::map<uint32_t, uint32_t> changes;
  for (std::string name : mods::RemovedMods()) {   // cut to 14 letters, as robots' names are
    for (auto it = book.begin(); it != book.end();) {
      const bool here = std::any_of(moves.begin(), moves.end(), [&](const Move& m) { return m.key == it->first; });
      if (here || Trim(it->first.substr(0, 14)) != name) {
        ++it;
        continue;
      }
      changes[uint32_t(it->second)] = mods::kMoveGone;   // before somebody else gets the number
      it = book.erase(it);
    }
  }
  std::vector<mods::IdItem> items;
  for (const Move& m : moves) {
    mods::IdItem item;
    item.key = m.key;
    item.folder = m.folder;
    if (m.id >= 0) item.claim = kFirstAct + m.id;
    item.start = uint32_t(Mix(1469598103934665603ull, m.key) % uint64_t(kLastAct - kFirstAct + 1));
    items.push_back(std::move(item));
  }
  mods::AssignIds(book, items, kFirstAct, kLastAct);
  for (size_t i = 0; i < moves.size(); ++i) {
    if (items[i].id < 0) throw MoveError{"no numbers left (moves_registry.txt)"};
    moves[i].act = items[i].id;
    if (!items[i].clash.empty()) REXLOG_WARN("[moves] {} asks for id {}: {}", moves[i].name, moves[i].id, items[i].clash);
    mods::SetModNumber(moves[i].folder, items[i].id - kFirstAct, items[i].clash);
  }
  for (const auto& [name, act] : before)
    if (const auto now = book.find(name); now != book.end() && now->second != act) changes[uint32_t(act)] = uint32_t(now->second);
  if (!changes.empty()) {
    const int saves = mods::EditSaves(root, [&](std::string& save) { return mods::ChangeMoves(save, changes); });
    REXLOG_INFO("[moves] {} number(s) changed, {} save(s) follow", changes.size(), saves);
  }
  if (book != before) mods::WriteIds(file, book);
}

// The numbers named by --realsteel_try_moves.
const std::vector<uint32_t>& TryMoves() {
  static const std::vector<uint32_t> list = [] {
    std::vector<uint32_t> out;
    std::istringstream in(REXCVAR_GET(realsteel_try_moves));
    for (std::string item; std::getline(in, item, ',') && out.size() < 4;) {
      item = Upper(Trim(item));
      uint32_t act = uint32_t(std::atoi(item.c_str()));
      std::lock_guard<std::mutex> lock(g_mutex);
      for (const Move& m : g_moves)
        if (m.name == item) act = uint32_t(m.act);
      if (act >= 2700 && act <= 3999) out.push_back(act);
      else if (!item.empty()) REXLOG_WARN("[moves] realsteel_try_moves: no move called {}", item);
    }
    return out;
  }();
  return list;
}

}  // namespace

void InstallMoves(const rex::PathConfig& paths, const std::vector<fs::path>& places) {
  try {
    std::vector<fs::path> folders;
    for (const fs::path& place : places) {
      std::error_code ec;
      if (!fs::is_directory(place, ec)) continue;
      std::vector<fs::path> here;
      for (auto& e : fs::directory_iterator(place, ec))
        if (e.is_directory() && Utf8(e.path().filename())[0] != '.' && fs::is_regular_file(e.path() / "move.txt")) here.push_back(e.path());
      std::sort(here.begin(), here.end());
      folders.insert(folders.end(), here.begin(), here.end());
    }
    std::vector<Move> moves;
    for (const fs::path& folder : folders) {
      if (ModOff(folder)) continue;
      try {
        Move m = ReadMove(folder);
        for (const Move& other : moves)
          if (other.key == m.key) throw MoveError{"another move is called " + m.name + " too (" + other.folder + ")"};
        moves.push_back(std::move(m));
      } catch (const MoveError& e) {
        AddNotice(Utf8(folder.filename()) + " not loaded: " + e.text);
      } catch (const std::exception& e) {
        AddNotice(Utf8(folder.filename()) + " not loaded: " + e.what());
      }
    }
    if (moves.empty()) return;
    // by name, so the same moves give the same list whatever the folders are called
    std::sort(moves.begin(), moves.end(), [](const Move& a, const Move& b) { return a.key < b.key; });
    AssignNumbers(paths.user_data_root, moves);
    std::string signature;
    for (size_t i = 0; i < moves.size(); ++i) {
      const Move& m = moves[i];
      ui_text::Set(uint32_t(kFirstText + i * 2), m.name);
      ui_text::Set(uint32_t(kFirstText + i * 2 + 1), m.description);
      signature += m.name + " MOVE " + std::to_string(m.act) + "-" + m.signature + "\n";
      REXLOG_INFO("[moves] {}: tech move {} (base {}, {} frames, {} hit(s))", m.name, m.act, m.base, m.frames.size(), m.hits.size());
      if (!m.impacts.empty() || !m.closeups.empty()) realsteel::native_present::PrepareImpact();
    }
    netplay::AddModsSignature(signature);
    std::lock_guard<std::mutex> lock(g_mutex);
    g_moves = std::move(moves);
  } catch (const MoveError& e) {
    AddNotice("Moves not loaded: " + e.text);
  } catch (const std::exception& e) {
    AddNotice(std::string("Moves not loaded: ") + e.what());
  }
}

uint32_t MoveNumber(PPCContext& ctx, uint8_t* base, const std::string& name) {
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    for (const Move& m : g_moves)
      if (m.name == name) return m.active ? uint32_t(m.act) : 0;
  }
  const uint32_t number = uint32_t(std::strtoul(name.c_str(), nullptr, 10));
  const uint32_t object = REX_LOAD_U32(kRecords);
  if (object == 0) return 0;
  const uint32_t count = REX_LOAD_U32(object), records = REX_LOAD_U32(object + 4);
  if (records == 0 || count > 20000) return 0;
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t at = records + i * uint32_t(kRecord);
    const uint8_t* r = base + at;
    if (G16(r + 94) != 1 || r[2] != 0 || r[3] != 0 || r[112] == 1) continue;   // as the list of tech moves
    const uint32_t act = REX_LOAD_U16(at);
    if (act == number && number != 0) return act;
    if (ui_text::Get(ctx, base, G16(r + 98)) == name) return act;
  }
  return 0;
}

// The game's own robots' move sets: 175 lists of 66 numbers (27..30 = the four
// tech moves) in the object at *0x824B0628. The garage robots' lists are part
// of the save and stay as they are.
void TryMovesNow(uint8_t* base) {
  static std::atomic<uint32_t> calls{0};
  if (REXCVAR_GET(realsteel_try_moves).empty() || (calls.fetch_add(1) & 63) != 0) return;
  const std::vector<uint32_t>& moves = TryMoves();
  const uint32_t robots = REX_LOAD_U32(0x824B0628);
  if (moves.empty() || robots == 0) return;
  uint32_t changed = 0;
  for (uint32_t i = 0; i < 175; ++i) {
    for (uint32_t k = 0; k < 4; ++k) {
      const uint32_t at = robots + 0x10000 + 7964 + i * 132 + (27 + k) * 2;
      const uint32_t act = REX_LOAD_U16(at), wanted = moves[k % moves.size()];
      if (act < 2700 || act > 3999 || act == wanted) continue;
      REX_STORE_U16(at, wanted);
      ++changed;
    }
  }
  if (changed != 0) REXLOG_INFO("[moves] {} tech moves of the game's robots replaced to try {} move(s)", changed, moves.size());
}

void MotionBankInstalled(PPCContext& ctx, uint8_t* base, uint32_t manager, uint32_t data, uint32_t slot) {
  if (data == 0 || slot > 1) return;
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_moves.empty()) return;
  bool added = false;
  {
    // everything of ours goes behind one header (bone names, track sets)
    const Bytes header(base + data, base + data + 0x1000 + G16(base + data + 0x1000));
    if (g_motion_header.empty()) g_motion_header = header;
    if (header != g_motion_header) {
      REXLOG_WARN("[moves] the motion bank in slot {} has another header", slot);
      return;
    }
  }
  // (a bank of an earlier load may be gone: only the one just installed is read)
  const uint8_t* banks[2] = {slot == 0 ? base + data : nullptr, slot == 1 ? base + data : nullptr};
  for (Move& m : g_moves) {
    if (m.motion_done) continue;
    try {
      if (m.frames.empty()) added = CopyMotions(m, banks) || added;
      else { MakeMotions(m, base + data); added = true; }
    } catch (const MoveError& e) {
      REXLOG_ERROR("[moves] {}: {}", m.name, e.text);
    }
  }
  if (added) {
    g_motion_guest = PlaceBank(base, g_motion_header, g_motions);
    REXLOG_INFO("[moves] {} motions of mod moves", g_motions.size());
  }
  if (g_motion_guest == 0) return;
  ctx.r3.u64 = manager;
  ctx.r4.u64 = g_motion_guest;
  ctx.r5.u64 = kSlot;
  __imp__sub_820A9ED8(ctx, base);
}

void EventBankInstalled(PPCContext& ctx, uint8_t* base, uint32_t manager, uint32_t data, uint32_t slot) {
  if (data == 0 || slot > 1) return;
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_moves.empty()) return;
  bool added = false;
  const uint8_t* banks[2] = {slot == 0 ? base + data : nullptr, slot == 1 ? base + data : nullptr};
  for (Move& m : g_moves) {
    if (m.events_done) continue;
    if (m.frames.empty()) added = CopyEvents(m, banks) || added;
    else { MakeEvents(m); added = true; }
  }
  // the header (each command's length) counts for every bank: always the one
  // of the bank just installed
  const Bytes header(base + data, base + data + 0x100);
  if (added || (g_event_guest != 0 && header != g_event_header)) {
    if (added || g_event_guest == 0) g_event_guest = PlaceBank(base, header, g_events);
    else std::memcpy(base + g_event_guest, header.data(), header.size());
    g_event_header = header;
    REXLOG_INFO("[moves] {} scripts of mod moves", g_events.size());
  }
  if (g_event_guest == 0) return;
  ctx.r3.u64 = manager;
  ctx.r4.u64 = g_event_guest;
  ctx.r5.u64 = kSlot;
  __imp__sub_820A9F38(ctx, base);
}

}  // namespace realsteel::mods

using namespace realsteel::mods;

// The table of move records: loaded (r3 = its object) and freed.
extern "C" REX_FUNC(sub_82084FC0) {
  const uint32_t object = REX_LOAD_U32(kRecords);
  RestoreTable(base, object);
  __imp__sub_82084FC0(ctx, base);
  ExtendTable(base, REX_LOAD_U32(kRecords));
}

extern "C" REX_FUNC(sub_82084CB0) {
  RestoreTable(base, ctx.r3.u32);
  __imp__sub_82084CB0(ctx, base);
}

// (category, number) -> comes with an add-on? Also yes for a number of ours
// that is not installed: with the next answer the game then puts one of its
// own moves in its place when a save is loaded.
extern "C" REX_FUNC(sub_8208DE98) {
  if (ctx.r3.u32 == 1 && Owned(ctx.r4.u32) >= 0) {
    ctx.r3.u64 = 1;
    return;
  }
  __imp__sub_8208DE98(ctx, base);
}

// (category, number) -> comes with an add-on the player has?
extern "C" REX_FUNC(sub_8208DF50) {
  const int owned = ctx.r3.u32 == 1 ? Owned(ctx.r4.u32) : -1;
  if (owned >= 0) {
    ctx.r3.u64 = uint32_t(owned);
    return;
  }
  __imp__sub_8208DF50(ctx, base);
}

// The add-ons' item list (item number r4): there, and to be used.
extern "C" REX_FUNC(sub_82115F40) {
  const int owned = Owned(ctx.r4.u32 - 2100000u);
  if (owned >= 0) {
    ctx.r3.u64 = uint32_t(owned);
    return;
  }
  __imp__sub_82115F40(ctx, base);
}

extern "C" REX_FUNC(sub_82115F38) {
  const int owned = Owned(ctx.r4.u32 - 2100000u);
  if (owned >= 0) {
    ctx.r3.u64 = uint32_t(owned);
    return;
  }
  __imp__sub_82115F38(ctx, base);
}

// --- several hits in one move ---------------------------------------------------
// Any hit of a tech move throws the other robot into its big stagger, and while
// that lasts nothing can touch it (its flag +604 without +836 also takes its
// body out of the collision test). The game's own combinations follow up before
// it starts. Moves of ours may take their time: a hit with more to come only
// makes the other robot flinch or stagger for a moment, and the hits after it
// still connect. A fist also keeps a list of the robots it hit (its shape +368,
// eight ids), and hits none of them again until the list is emptied. The game
// does that when the punch is over, which can be too late for the next one.

namespace {

constexpr uint32_t kSafe = 604;   // in a fighter
constexpr uint32_t kAct = 344, kPart = 348, kClock = 24;
std::atomic<uint32_t> g_struck_by{0}, g_struck{0};   // the last robot a move of ours hit with more to come, and who did
std::atomic<uint32_t> g_struck_part{0};
constexpr int kDazed = 2080;      // stands there slumped while it is stunned
constexpr uint32_t kOwnStun = 30;    // for a row that was broken: about 15 presses
constexpr uint32_t kStunTime = 1576, kStunned = 1580;   // in a fighter: how often its player still has to press or let go of something

// Calls what(move, part, frame of the whole move) if this robot is in a move of ours.
template <typename F>
bool InMove(uint8_t* base, uint32_t fighter, F what) {
  if (fighter == 0) return false;
  const uint32_t act = REX_LOAD_U32(fighter + kAct), part = REX_LOAD_U32(fighter + kPart);
  if (act < uint32_t(kFirstAct) || act > uint32_t(kLastAct)) return false;
  const float at = std::bit_cast<float>(REX_LOAD_U32(fighter + kClock)) / 2;   // the game counts 60 a second
  std::lock_guard<std::mutex> lock(g_mutex);
  for (const Move& m : g_moves) {
    if (uint32_t(m.act) != act || !m.active || m.frames.empty() || part >= m.hits.size()) continue;
    what(m, part, at + float(Pieces(m)[part].first));
    return true;
  }
  return false;
}

// Is this robot in a move of ours, at a frame where punches go past it?
bool Dodges(uint8_t* base, uint32_t fighter) {
  bool past = false;
  InMove(base, fighter, [&](const Move& m, uint32_t, float frame) {
    if (m.dodge_from < 0) return;
    past = frame >= float(m.dodge_from) && frame <= float(m.dodge_to);
    if (!REXCVAR_GET(realsteel_try_moves).empty()) REXLOG_INFO("[moves] {} is struck at frame {:.1f}: {}", m.name, frame, past ? "dodged" : "hit");
  });
  return past;
}

// What the move a robot is in has done so far. Written by the game's thread only.
struct Run {
  uint32_t fighter = 0, act = 0;
  float frame = -1;       // of the whole move, last time
  uint32_t landed = 0;    // one bit per hit that got through
  uint32_t victim = 0;    // the robot it hit
  uint64_t played = 0;    // one bit per flash, slow, dark and effect
  uint32_t impacts = 0;   // and one per impact
  uint32_t ready = 0;     // and one per hit whose fist was made ready for it
};
std::array<Run, 4> g_runs;

Run* RunOf(uint32_t fighter, uint32_t act) {
  Run* spare = nullptr;
  for (Run& r : g_runs) {
    if (r.fighter == fighter) {
      if (r.act != act) r = {fighter, act};
      return &r;
    }
    if (r.fighter == 0 && spare == nullptr) spare = &r;
  }
  if (spare == nullptr) spare = &g_runs[0];   // robots of an earlier fight
  *spare = {fighter, act};
  return spare;
}

// The POWER CHARGE bar: percent of a full one.
void TakeStamina(uint8_t* base, uint32_t fighter, int percent) {
  const uint32_t bars = REX_LOAD_U32(fighter + 1924);   // +48 what is left, +52 a full bar
  if (bars == 0 || percent <= 0) return;
  const float left = std::bit_cast<float>(REX_LOAD_U32(bars + 48)), full = std::bit_cast<float>(REX_LOAD_U32(bars + 52));
  REX_STORE_U32(bars + 48, std::bit_cast<uint32_t>(std::max(0.0f, left - full * float(percent) * 0.01f)));
}

// The same move again soon after the last one: how many in a row, and how fast
// this one plays. Counted in the game's own time, which stands still in a pause.
struct Chain {
  uint32_t fighter = 0, motion = 0;
  int count = 0, by_hand = 0;          // in a row; and those that a player on this device started
  float left = 0;                      // 60ths of a second in which the next one still counts
  float frame = 0, speed = 1, rate = 1;
  bool in = false, fast = false, landed = false, pressed = false;
};
std::array<Chain, 4> g_chains;
std::atomic<int64_t> g_pressed_at{-100000};

int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

Chain& ChainOf(uint32_t fighter) {
  for (Chain& c : g_chains) if (c.fighter == fighter) return c;
  static size_t next = 0;
  Chain& c = g_chains[next++ % g_chains.size()];
  c = {fighter};
  return c;
}

// The bones have a rate of their own (a robot's motion object, +128); the
// clock is sped up in sub_820A98A0.
void SetSpeed(uint8_t* base, Chain& c, float speed) {
  constexpr uint32_t kMotion = 36, kRate = 128;
  const uint32_t motion = REX_LOAD_U32(c.fighter + kMotion);
  if (c.motion != 0 && (speed == 1 || motion != c.motion)) {
    if (motion == c.motion) REX_STORE_U32(motion + kRate, std::bit_cast<uint32_t>(c.rate));
    c.motion = 0;
  }
  c.speed = speed;
  if (speed == 1 || motion == 0) return;
  if (c.motion == 0) {
    c.motion = motion;
    c.rate = std::bit_cast<float>(REX_LOAD_U32(motion + kRate));
  }
  REX_STORE_U32(motion + kRate, std::bit_cast<uint32_t>(c.rate * speed));
}

void SetStamina(uint8_t* base, uint32_t fighter, int percent) {
  const uint32_t bars = REX_LOAD_U32(fighter + 1924);
  if (bars == 0 || percent < 0) return;
  REX_STORE_U32(bars + 48, std::bit_cast<uint32_t>(std::bit_cast<float>(REX_LOAD_U32(bars + 52)) * float(percent) * 0.01f));
}

void RaiseStamina(uint8_t* base, uint32_t fighter, int percent) {   // never lowers it
  const uint32_t bars = REX_LOAD_U32(fighter + 1924);
  if (bars == 0) return;
  const float left = std::bit_cast<float>(REX_LOAD_U32(bars + 48)), full = std::bit_cast<float>(REX_LOAD_U32(bars + 52));
  if (left < full * float(percent) * 0.01f) SetStamina(base, fighter, percent);
}

// Where one of a robot's bones is in the picture, 0 to 1 each way (as
// sub_820CF548 finds the middle of the game's own blur).
constexpr uint32_t kLeftFist = 13, kRightFist = 21, kHead = 3;
bool OnScreen(PPCContext& ctx, uint8_t* base, uint32_t fighter, uint32_t bone, float& x, float& y) {
  const uint32_t body = REX_LOAD_U32(fighter + 1952), video = 0x824D4AC8;
  const uint32_t skeleton = body != 0 ? REX_LOAD_U32(body + 36) : 0;
  const uint32_t matrices = skeleton != 0 ? REX_LOAD_U32(skeleton + 180) : 0;
  if (matrices == 0 || REX_LOAD_U32(video) == 0) return false;
  const uint32_t number = REX_LOAD_U32(body + (bone + 147) * 4);
  if (number > 255) return false;
  PPCContext call = ctx;
  call.r1.u32 = ctx.r1.u32 - 512;
  const uint32_t out = call.r1.u32 + 256;
  sub_821A8FA0(call, base);
  if (call.r3.u32 == 0) return false;
  call.r4.u64 = out;
  call.r5.u64 = matrices + number * 64 + 48;
  call.r6.u64 = 1;
  sub_821B0018(call, base);
  const uint32_t screen = REX_LOAD_U32(video);
  x = std::bit_cast<float>(REX_LOAD_U32(out)) / float(std::max(1u, REX_LOAD_U32(screen + 300)));
  y = std::bit_cast<float>(REX_LOAD_U32(out + 4)) / float(std::max(1u, REX_LOAD_U32(screen + 304)));
  if (!std::isfinite(x) || !std::isfinite(y)) return false;
  // The game thinks in 16:9; other shapes show more above and below, or at the sides.
  const float shape = realsteel::native_present::CurrentPictureAspect() * 9.0f / 16.0f;
  if (shape > 1.0f) x = 0.5f + (x - 0.5f) / shape;
  else if (shape > 0.0f) y = 0.5f + (y - 0.5f) * shape;
  return true;
}

// Has the last hit at or before this frame landed? True before the first one.
bool LandedBefore(const Move& m, uint32_t landed, int frame) {
  int last = -1;
  for (size_t i = 0; i < m.hits.size(); ++i)
    if (m.hits[i].frame <= frame) last = int(i);
  return last < 0 || (landed >> last & 1) != 0;
}

// The blur out from the fist, as the game's own script command (0x1A) makes it.
void PlayFlash(PPCContext& ctx, uint8_t* base, uint32_t fighter, const Flash& f, char limb) {
  PPCContext call = ctx;
  call.r1.u32 = ctx.r1.u32 - 512;
  const uint32_t script = call.r1.u32 + 256, command = script + 64;
  for (uint32_t i = 0; i < 128; i += 4) REX_STORE_U32(script + i, 0);
  REX_STORE_U32(script + 36, fighter);
  const uint8_t bytes[8] = {0x1A, uint8_t(f.strength), 1, uint8_t(f.length), uint8_t(limb == 'l' ? 0x0D : 0x15),
                            uint8_t(f.colour >> 16), uint8_t(f.colour >> 8), uint8_t(f.colour)};
  for (uint32_t i = 0; i < 8; ++i) REX_STORE_U8(command + i, bytes[i]);
  call.r3.u64 = script;
  call.r4.u64 = command;
  sub_8209C8C8(call, base);
}

// The game's own slow motion: a speed for everything and how long it lasts.
void PlaySlow(uint8_t* base, const Slow& s) {
  REX_STORE_U32(0x82430998, std::bit_cast<uint32_t>(float(s.percent) * 0.01f));
  REX_STORE_U32(0x8247C84C, uint32_t(s.length) * 2);
}

// One of the game's effects, as its script command 0x6C starts it. That needs
// the object that runs the robot's scripts.
constexpr uint32_t kScripts = 0x82004C48;
std::array<uint32_t, 8> g_scripts{};   // the ones seen last

void PlayEffect(PPCContext& ctx, uint8_t* base, uint32_t fighter, const Effect& e) {
  if (fighter == 0) return;
  for (uint32_t object : g_scripts) {
    if (object == 0 || REX_LOAD_U32(object) != kScripts || REX_LOAD_U32(object + 36) != fighter) continue;
    PPCContext call = ctx;
    call.r1.u32 = ctx.r1.u32 - 256;
    call.r3.u64 = object;
    call.r4.u64 = 0;
    call.r5.u64 = uint32_t(e.number);
    call.r6.u64 = uint32_t(e.spot);
    sub_82080AE8(call, base);
    return;
  }
}

// Once a frame for every robot: is it in a move that stacks, or how long ago was that?
void FollowChain(uint8_t* base, uint32_t fighter) {
  Chain& c = ChainOf(fighter);
  bool in = false;
  auto done = [&](const Chain& was) { return was.landed ? was.count : 0; };
  InMove(base, fighter, [&](const Move& m, uint32_t part, float frame) {
    if (m.stack == 0) return;
    in = true;
    if (!c.in || (part == 0 && frame < c.frame)) {   // a new one
      if (c.in) c.count = done(c);
      c.fast = c.count > 0 && (c.in || c.left > 0);
      if (!c.fast) c.count = c.by_hand = 0;
      c.landed = false;
      c.pressed = NowMs() - g_pressed_at.load() < 700;
    }
    c.frame = frame;
    c.left = float(m.stack_time) * 60;
    SetSpeed(base, c, c.fast ? float(m.stack_speed) * 0.01f : 1.0f);
  });
  if (!in && c.in) {
    c.count = done(c);
    SetSpeed(base, c, 1);
  } else if (!in && c.count > 0) {
    c.left -= std::bit_cast<float>(REX_LOAD_U32(0x824D77A8 + 60));   // how long this frame is
    if (c.left <= 0) c.count = 0;
  }
  c.in = in;
}

// The first hit of a move that stacks landed.
void CountChain(const Move& m, uint32_t fighter) {
  Chain& c = ChainOf(fighter);
  if (m.stack == 0 || c.landed) return;
  c.landed = true;
  c.count = std::min(c.count + 1, m.stack);
  c.by_hand = c.pressed ? std::min(c.by_hand + 1, m.stack) : 0;
  if (!REXCVAR_GET(realsteel_try_moves).empty()) REXLOG_INFO("[moves] {}: {} in a row, {} by hand", m.name, c.count, c.by_hand);
}

// Once a frame for a robot in a move of ours: the effects whose frame has come.
void PlayEffects(PPCContext& ctx, uint8_t* base, uint32_t fighter) {
  std::vector<std::pair<Flash, char>> flashes;
  std::vector<Slow> slows;
  std::vector<Dark> darks;
  std::vector<Effect> effects;
  std::vector<Impact> impacts;
  float closer = 0;
  bool hush = false, follow = false;
  char limb = 'r';
  uint32_t victim = 0;
  const bool again = ChainOf(fighter).fast;   // no close-up and no slow motion then
  InMove(base, fighter, [&](const Move& m, uint32_t part, float frame) {
    const bool brief = again && m.stack > 0;
    Run* run = RunOf(fighter, uint32_t(m.act));
    if (part == 0 && frame < run->frame) *run = {fighter, uint32_t(m.act)};   // the same move again
    // a hit lands a frame or two after its window opens: its effects wait for that
    auto now = [&](int at, size_t number) {
      const uint64_t bit = uint64_t(1) << number;
      if ((run->played & bit) != 0 || frame < float(at) || frame > float(at + 8) || !LandedBefore(m, run->landed, at)) return false;
      run->played |= bit;
      return true;
    };
    for (size_t i = 0; i < m.flashes.size(); ++i) if (now(m.flashes[i].frame, i)) flashes.emplace_back(m.flashes[i], m.hits[part].limb);
    for (size_t i = 0; !brief && i < m.slows.size(); ++i) if (now(m.slows[i].frame, 16 + i)) slows.push_back(m.slows[i]);
    for (size_t i = 0; i < m.darks.size(); ++i) if (now(m.darks[i].frame, 24 + i)) darks.push_back(m.darks[i]);
    for (size_t i = 0; i < m.effects.size(); ++i) if (now(m.effects[i].frame, 32 + i)) effects.push_back(m.effects[i]);
    for (size_t i = 0; i < m.impacts.size(); ++i) {
      const Impact& p = m.impacts[i];
      follow |= (run->impacts >> i & 1) != 0 && frame < float(p.frame + p.length);
      if ((run->impacts >> i & 1) != 0 || frame < float(p.frame) || frame > float(p.frame + 8) || !LandedBefore(m, run->landed, p.frame)) continue;
      run->impacts |= 1u << i;
      impacts.push_back(p);
    }
    auto within = [&](const Span& s) { return frame >= float(s.from) && frame <= float(s.to) && LandedBefore(m, run->landed, s.from); };
    for (const Span& s : m.closeups) if (!brief && within(s)) closer = float(s.percent) * 0.01f;
    for (const Span& s : m.hushes) hush |= within(s);
    limb = m.hits[part].limb;
    victim = run->victim;
    run->frame = std::max(run->frame, frame);
  });
  for (const auto& [f, limb] : flashes) PlayFlash(ctx, base, fighter, f, limb);
  for (const Slow& s : slows) PlaySlow(base, s);
  for (const Dark& d : darks) realsteel::native_present::Darken(float(d.percent) * 0.01f, uint32_t(d.length) * 1000 / 30);
  for (const Effect& e : effects) PlayEffect(ctx, base, victim, e);
  if (hush) realsteel::move_sound::Hush(100);
  float x = 0.5f, y = 0.5f;
  if (closer > 0 && OnScreen(ctx, base, fighter, kHead, x, y)) realsteel::native_present::Closeup(x, y, closer);
  if (closer > 0 && !REXCVAR_GET(realsteel_try_moves).empty()) REXLOG_INFO("[moves] closeup {:.2f} {:.2f} {:.2f}", x, y, closer);
  if (impacts.empty() && !follow) return;
  if (!OnScreen(ctx, base, fighter, limb == 'l' ? kLeftFist : kRightFist, x, y)) x = 0.5f, y = 0.4f;
  if (follow) realsteel::native_present::ImpactAt(x, y);
  for (const Impact& p : impacts) {
    if (!REXCVAR_GET(realsteel_try_moves).empty()) REXLOG_INFO("[moves] impact at {:.2f} {:.2f}", x, y);
    realsteel::native_present::Impact(x, y, float(p.strength) * 0.01f, uint32_t(p.length) * 1000 / 30, p.colour);
    realsteel::move_sound::Blow(float(p.strength) * 0.01f);
  }
}

// Did a move of ours hit this robot that has another hit to come?
bool MoreToCome(uint8_t* base, uint32_t fighter) {
  const uint32_t by = g_struck_by.load();
  if (fighter == 0 || by == 0 || g_struck.load() != fighter) return false;
  bool more = false;
  InMove(base, by, [&](const Move& m, uint32_t, float frame) {
    for (size_t i = g_struck_part.load() + 1; i < m.hits.size(); ++i) more |= frame <= float(m.hits[i].frame + m.hits[i].length + 1);
  });
  if (!more) g_struck_by = 0;   // the move is over, or broken off
  return more;
}

}  // namespace

float realsteel::mods::MoveSpeed(uint8_t* base, uint32_t owner) {
  if (owner != 0)
    for (const Chain& c : g_chains) if (c.speed != 1 && c.fighter == REX_LOAD_U32(owner + 32)) return c.speed;
  return 1;
}

// A robot's motion moves the robot itself: step (+2648) x rate x time. r3 = its
// motion object. A move played faster has to cover the same ground in less time.
extern "C" REX_FUNC(__imp__sub_8209E728);
extern "C" REX_FUNC(sub_8209E728) {
  constexpr uint32_t kFighter = 32, kStep = 2648;
  const uint32_t motion = ctx.r3.u32, step = REX_LOAD_U32(motion + kStep);
  float speed = 1;
  for (const Chain& c : g_chains) if (c.speed != 1 && c.fighter == REX_LOAD_U32(motion + kFighter)) speed = c.speed;
  if (speed != 1) REX_STORE_U32(motion + kStep, std::bit_cast<uint32_t>(std::bit_cast<float>(step) * speed));
  __imp__sub_8209E728(ctx, base);
  if (speed != 1) REX_STORE_U32(motion + kStep, step);
}

void realsteel::mods::PadSeen(uint16_t buttons) {
  static std::atomic<uint16_t> last{0};
  if ((buttons & 0xF000) != 0 && (buttons & ~last.exchange(buttons) & 0xF000) != 0) g_pressed_at = NowMs();
  else last = buttons;
}

// Which reaction a hit causes (-1 none): r5 = the attacker's record, r6 = the
// attacker. 2100 to 2109 flinch, 2110 to 2119 stagger, 2120 to 2129 big stagger.
extern "C" REX_FUNC(__imp__sub_82101278);
extern "C" REX_FUNC(sub_82101278) {
  const uint32_t victim = REX_LOAD_U32(ctx.r3.u32 + 440), attacker = ctx.r6.u32, record = ctx.r5.u32;
  if (Dodges(base, victim)) {
    ctx.r3.s64 = -1;
    return;
  }
  __imp__sub_82101278(ctx, base);
  if (ctx.r3.s32 < 0) return;
  std::string landed;
  int in_a_row = 0;
  InMove(base, attacker, [&](const Move& m, uint32_t part, float frame) {
    const bool clean = ctx.r3.s32 >= 2100 && ctx.r3.s32 < 2200;   // below that: guarded
    Run* run = RunOf(attacker, uint32_t(m.act));
    if (clean) run->landed |= 1u << part;
    if (clean && part == 0) {
      CountChain(m, attacker);
      landed = m.name;
      in_a_row = ChainOf(attacker).by_hand;
      if (m.hit_stamina >= 0) RaiseStamina(base, attacker, m.hit_stamina + m.stack_stamina * std::max(0, ChainOf(attacker).count - 1));
    }
    // The record is the game's to read next; both robots may have this move,
    // so what it says is set again for every hit.
    if (m.stack > 0 && m.stack_damage > 0 && part < m.hits.size() && m.hits[part].damage > 0) {
      const int more = m.stack_damage * std::max(0, ChainOf(attacker).count - 1);
      const uint32_t damage = uint32_t(m.hits[part].damage * (100 + more) / 100);
      REX_STORE_U16(record + 10, uint16_t(damage));
      REX_STORE_U16(record + 12, uint16_t(damage / 4));
      if (m.hits[part].part_damage > 0)
        for (int at : kPartDamage) REX_STORE_U16(record + uint32_t(at), uint16_t(m.hits[part].part_damage * (100 + more) / 100));
    }
    run->victim = victim;
    // 2130 to 2139: a robot with little health left falls. In a row it stays
    // up for the next one, as with the game's reaction to a lighter hit.
    if (clean && m.stack > 0 && m.stack_standing && ctx.r3.s32 >= 2130 && ctx.r3.s32 <= 2139 &&
        ChainOf(attacker).count > 0 && ChainOf(attacker).count < m.stack)
      ctx.r3.s64 = ctx.r3.s32 - 10;
    if (part + 1 < m.hits.size() && !(m.first_must_land && part == 0 && !clean)) {
      g_struck = victim;
      g_struck_part = part;
      g_struck_by = attacker;
      const int next = m.hits[part + 1].frame - m.hits[part].frame;
      if (ctx.r3.s32 >= 2120 && ctx.r3.s32 <= 2129) ctx.r3.s64 = ctx.r3.s32 - (next <= 12 ? 20 : 10);
      if (m.stun && clean && next > 12) {   // the game's own stun, a little longer than it takes to hit again
        REX_STORE_U32(victim + kStunTime, uint32_t(next * 2 + 20));
        REX_STORE_U32(victim + kStunned, 1);
        ctx.r3.s64 = kDazed;
      }
    } else if (g_struck_by.load() == attacker) {
      g_struck_by = 0;
    }
    if (!REXCVAR_GET(realsteel_try_moves).empty())
      REXLOG_INFO("[moves] {}: hit {} of {} lands at frame {:.1f}, reaction {}", m.name, part + 1, m.hits.size(), frame, ctx.r3.s32);
  });
  if (!landed.empty()) realsteel::achievements::MoveLanded(ctx, base, attacker, landed, in_a_row);
}

// The POWER CHARGE bar gains or loses f1; the game never lets it be more than
// full. After a move with hit_stamina it can be: then it only goes down.
extern "C" REX_FUNC(__imp__sub_820D9D70);
extern "C" REX_FUNC(sub_820D9D70) {
  const uint32_t bars = ctx.r3.u32;
  const float before = std::bit_cast<float>(REX_LOAD_U32(bars + 48)), full = std::bit_cast<float>(REX_LOAD_U32(bars + 52));
  const float after = std::min(before, before + float(ctx.f1.f64));
  __imp__sub_820D9D70(ctx, base);
  if (before > full && after > full) REX_STORE_U32(bars + 48, std::bit_cast<uint32_t>(after));
}

// Draws a robot's POWER CHARGE bar: r3 = the display, r3 + 84 = the robot's
// bars. It makes the bar as long as what is left divided by a full one, so more
// than full ran on past its end, over to the other robot's. It gets a copy
// that says full instead (on the stack); the fight keeps the real figure.
extern "C" REX_FUNC(__imp__sub_823D9F48);
extern "C" REX_FUNC(sub_823D9F48) {
  const uint32_t at = ctx.r3.u32 + 84, bars = REX_LOAD_U32(at);
  if (bars == 0 || !(std::bit_cast<float>(REX_LOAD_U32(bars + 48)) > std::bit_cast<float>(REX_LOAD_U32(bars + 52)))) {
    __imp__sub_823D9F48(ctx, base);
    return;
  }
  constexpr uint32_t kCopied = 580, kFrame = 704;   // it reads +48, +52 and +576
  const uint32_t stack = ctx.r1.u32, frame = stack - kFrame, copy = frame + 96;
  REX_STORE_U32(frame, stack);
  for (uint32_t i = 0; i < kCopied; i += 4) REX_STORE_U32(copy + i, REX_LOAD_U32(bars + i));
  REX_STORE_U32(copy + 48, REX_LOAD_U32(copy + 52));
  REX_STORE_U32(at, copy);
  ctx.r1.u64 = frame;
  __imp__sub_823D9F48(ctx, base);
  ctx.r1.u64 = stack;
  REX_STORE_U32(at, bars);
}

// A robot's script commands: r3 = the object that runs them.
extern "C" REX_FUNC(__imp__sub_8209CD48);
extern "C" REX_FUNC(sub_8209CD48) {
  const uint32_t object = ctx.r3.u32;
  static size_t next = 0;
  if (REX_LOAD_U32(object) == kScripts && std::find(g_scripts.begin(), g_scripts.end(), object) == g_scripts.end())
    g_scripts[next++ % g_scripts.size()] = object;
  __imp__sub_8209CD48(ctx, base);
}

// A script goes on to another motion (0x32: number, part): a move that only
// goes on once its first hit landed breaks off here.
extern "C" REX_FUNC(__imp__sub_820E09C8);
extern "C" REX_FUNC(sub_820E09C8) {
  const uint32_t fighter = REX_LOAD_U32(ctx.r3.u32 + 36), command = ctx.r4.u32;
  const uint8_t part = REX_LOAD_U8(command + 3);
  uint8_t go = part;
  bool stunned = false;
  InMove(base, fighter, [&](const Move& m, uint32_t from, float) {
    if (!m.first_must_land || from != 0 || part != 1) return;
    if ((RunOf(fighter, uint32_t(m.act))->landed & 1) != 0) return;
    go = uint8_t(m.hits.size());
    TakeStamina(base, fighter, m.miss_cost);
    SetStamina(base, fighter, m.miss_stamina);
    stunned = m.stack_risk && m.stack > 0 && ChainOf(fighter).fast;
    if (!REXCVAR_GET(realsteel_try_moves).empty()) REXLOG_INFO("[moves] {}: the first hit did not land, breaks off", m.name);
  });
  if (stunned) {   // as the game's own script command does it (sub_820E0B68)
    SetStamina(base, fighter, 0);
    REX_STORE_U32(fighter + kStunTime, kOwnStun);
    REX_STORE_U32(fighter + kStunned, 1);
    if (!REXCVAR_GET(realsteel_try_moves).empty()) REXLOG_INFO("[moves] the row is broken: stunned");
    ctx.r3.u64 = fighter;
    ctx.r4.u64 = kDazed;
    sub_8209A6B8(ctx, base);
    ctx.r3.u64 = 1;
    return;
  }
  if (go != part) REX_STORE_U8(command + 3, go);
  __imp__sub_820E09C8(ctx, base);
  if (go != part) REX_STORE_U8(command + 3, part);
}

// A robot's shapes, once a frame: its body and its fists (kFists) each.
extern "C" REX_FUNC(__imp__sub_820F2408);
extern "C" REX_FUNC(sub_820F2408) {
  constexpr uint32_t kFists = 0x82005C18, kHitList = 368, kRightSize = 852;
  const uint32_t self = ctx.r3.u32, fighter = REX_LOAD_U32(self + 440);
  // The game gives both reach figures of a record to the left fist; ours count
  // for the right one too.
  const uint32_t right = REX_LOAD_U32(self + kRightSize);
  if (REX_LOAD_U32(self) == kFists && fighter != 0) {
    realsteel::achievements::FightFrame(ctx, base, fighter);
    FollowChain(base, fighter);
    PlayEffects(ctx, base, fighter);
    InMove(base, fighter, [&](const Move& m, uint32_t part, float frame) {
      const Hit& h = m.hits[part];
      const float hit = float(h.frame);
      // A move played faster passes its furthest point in fewer frames: its
      // fist counts for more, so that it hits from as far away as before.
      const float speed = ChainOf(fighter).speed;
      const float reach = std::max(float(h.reach), std::min(40.0f, float(h.reach) * speed * speed));
      if (h.reach > 0 && h.limb != 'l' && frame >= hit - 1 && frame <= hit + float(h.length) + 2)
        REX_STORE_U32(self + kRightSize, std::bit_cast<uint32_t>(std::bit_cast<float>(right) * reach * 0.1f));
      if (part == 0 || frame < hit - 0.6f) return;   // just before this one counts
      Run* run = RunOf(fighter, uint32_t(m.act));
      if (frame > hit + 0.4f && (run->ready >> part & 1) != 0) return;   // a long frame can step over that moment
      run->ready |= 1u << part;
      for (uint32_t i = 0; i < 60; i += 4) REX_STORE_U32(self + kHitList + i, 0);
    });
  }
  const bool open = MoreToCome(base, fighter);
  const uint32_t safe = open ? REX_LOAD_U32(fighter + kSafe) : 0;
  if (open) REX_STORE_U32(fighter + kSafe, 0);
  __imp__sub_820F2408(ctx, base);
  if (open) REX_STORE_U32(fighter + kSafe, safe);
  REX_STORE_U32(self + kRightSize, right);
}

// A fist reaches another robot: r3 = the attacker's shapes.
extern "C" REX_FUNC(__imp__sub_82101510);
extern "C" REX_FUNC(sub_82101510) {
  const uint32_t attacker = REX_LOAD_U32(ctx.r3.u32 + 440), fighter = g_struck.load();
  if (attacker == 0 || attacker != g_struck_by.load() || !MoreToCome(base, fighter)) {
    __imp__sub_82101510(ctx, base);
    return;
  }
  const uint32_t safe = REX_LOAD_U32(fighter + kSafe), act = REX_LOAD_U32(fighter + kAct);
  REX_STORE_U32(fighter + kSafe, 0);
  __imp__sub_82101510(ctx, base);
  // not when it hit: the new reaction says what holds
  if (REX_LOAD_U32(fighter + kAct) == act) REX_STORE_U32(fighter + kSafe, safe);
}

// ---------------------------------------------------------------------------
// More than 100 tech moves (realsteel_overrides.toml puts the calls into the
// game's code). Nothing changes while there are no more than that.
namespace {
constexpr uint32_t kRow = 12, kPageRooms = 100, kPageRows = 37356, kPageCount = 38556;
std::atomic<uint32_t> g_rows{0};   // tech moves listed now
uint32_t g_long_list = 0;          // the TECH MOVES page's whole list
}  // namespace

void realsteel::mods::MovesListed(uint32_t count) { g_rows = count; }

void RealSteelMoveListBytes(PPCRegister& bytes) {
  bytes.u64 = std::max(bytes.u32, g_rows.load() * kRow);
}

void RealSteelMoveListBlocks(PPCRegister& blocks) {
  blocks.u64 = std::max(blocks.u32, (g_rows.load() * kRow + 15) / 16);
}

// The TECH MOVES page fills its list: r4 = where (inside the page), r5 = its size.
extern "C" REX_FUNC(__imp__sub_82211C80);
extern "C" REX_FUNC(sub_82211C80) {
  if (g_rows.load() <= kPageRooms) {
    __imp__sub_82211C80(ctx, base);
    return;
  }
  if (g_long_list == 0) g_long_list = rex::system::kernel_memory()->SystemHeapAlloc(uint32_t(kListRoom) * kRow);
  if (g_long_list == 0) {
    ctx.r3.u64 = 0;
    return;
  }
  const uint32_t rows = ctx.r4.u32;
  ctx.r4.u64 = g_long_list;
  __imp__sub_82211C80(ctx, base);
  std::memcpy(base + rows, base + g_long_list, size_t(std::min(ctx.r3.u32, kPageRooms)) * kRow);
}

// The page is about to use row `row`: from the last of its own rows on, that
// one holds what it wants.
void RealSteelMoveRow(PPCRegister& row, PPCRegister& page) {
  uint8_t* base = rex::system::kernel_memory()->virtual_membase();
  const uint32_t count = REX_LOAD_U32(page.u32 + kPageCount), last = kPageRooms - 1;
  if (count <= kPageRooms || g_long_list == 0 || row.s32 < int32_t(last) || row.u32 >= count) return;
  std::memcpy(base + page.u32 + kPageRows + last * kRow, base + g_long_list + row.u32 * kRow, kRow);
  row.u64 = last;
}

// The same for a row it goes to step by step: at = its address.
void RealSteelMoveRowAt(PPCRegister& at, PPCRegister& row, PPCRegister& page) {
  PPCRegister use = row;
  RealSteelMoveRow(use, page);
  if (use.u32 != row.u32) at.u64 = page.u32 + kPageRows + use.u32 * kRow;
}
