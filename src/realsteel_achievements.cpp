// Achievements of the mods. They are kept apart from the game's: no G, nothing
// in the save. achievements.txt in the user folder has one unlocked "MOD/Label"
// a line, achievements_progress.txt a count in front of it.
#include "realsteel_achievements.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <utility>

#include <rex/logging.h>

#include "generated/default_final/realsteel_init.h"
#include "realsteel_arenas.h"
#include "realsteel_mods_list.h"
#include "realsteel_mods_pack.h"

namespace realsteel::achievements {
namespace {
namespace fs = std::filesystem;

enum class Kind { kWin, kLand, kStack };
enum class Finish { kAny, kKnockout, kPoints };
enum class Mode { kAny, kLeague, kLocal, kOnline, kOther };

struct Goal {
  Own own;
  std::string key;                    // MOD/Label
  std::string description, hidden_text;
  Kind kind = Kind::kWin;
  int in_a_row = 0;                   // kStack
  bool one_fight = false;
  std::string with, against, arena, move;   // lower case, empty: any
  Finish finish = Finish::kAny;
  Mode mode = Mode::kAny;
  int within = 0, health = 0;
};

struct GoalError {
  std::string text;
};

constexpr size_t kMostPerMod = 50, kMost = 500;
constexpr int kMostTimes = 9999;

std::mutex g_mutex;
fs::path g_folder;
std::vector<std::string> g_new;
std::vector<Goal> g_goals;
std::vector<std::pair<int, std::string>> g_parts, g_arenas;
std::array<std::pair<uint32_t, uint32_t>, 4> g_worn{};   // fighter -> its body part

std::string Trim(std::string s) {
  while (!s.empty() && uint8_t(s.back()) <= 32) s.pop_back();
  size_t n = 0;
  while (n < s.size() && uint8_t(s[n]) <= 32) ++n;
  return s.substr(n);
}
std::string Lower(std::string s) {
  for (char& c : s)
    if (c >= 'A' && c <= 'Z') c = char(c + 32);
  return s;
}
std::string Plain(const std::string& s, size_t most) {
  std::string out;
  for (char c : s)
    if (c >= 32 && c < 127 && out.size() < most) out.push_back(c);
  return Trim(out);
}
std::string Utf8(const fs::path& p) {
  const auto s = p.u8string();
  return std::string(s.begin(), s.end());
}

int Number(const std::string& key, const std::string& value, int low, int high) {
  int n = 0;
  for (char c : value) {
    if (c < '0' || c > '9' || n > 100000) throw GoalError{key + " needs a number, not \"" + Plain(value, 30) + "\""};
    n = n * 10 + (c - '0');
  }
  if (value.empty() || n < low || n > high)
    throw GoalError{key + " must be " + std::to_string(low) + " to " + std::to_string(high)};
  return n;
}
bool YesNo(const std::string& key, const std::string& value) {
  const std::string v = Lower(value);
  if (v != "yes" && v != "no") throw GoalError{key + " must be yes or no"};
  return v == "yes";
}

// The name of the mod itself, for "this" and for the key.
std::string NameOf(const fs::path& folder) {
  std::error_code ec;
  for (const char* f : {"robot.txt", "core.txt", "arena.txt", "move.txt", "league.txt"}) {
    if (!fs::is_regular_file(folder / f, ec)) continue;
    std::ifstream in(folder / f);
    for (std::string line; std::getline(in, line);) {
      line = Trim(line.substr(0, line.find('#')));
      if (!line.empty() && line.front() == '[') break;
      const size_t eq = line.find('=');
      if (eq != std::string::npos && Lower(Trim(line.substr(0, eq))) == "name") return Plain(line.substr(eq + 1), 40);
    }
  }
  return Plain(Utf8(folder.filename()), 40);
}

std::vector<Goal> ReadGoals(const fs::path& folder) {
  std::string mod = NameOf(folder);
  std::string upper = mod;
  for (char& c : upper)
    if (c >= 'a' && c <= 'z') c = char(c - 32);
  std::vector<Goal> out;
  std::set<std::string> seen;
  bool has_kind = false;
  auto finish = [&] {
    if (out.empty()) return;
    Goal& g = out.back();
    const std::string who = "[" + g.own.label + "]: ";
    if (g.description.empty()) throw GoalError{who + "a description is missing"};
    if (!has_kind) throw GoalError{who + "it needs a win, land or stack line"};
    if (g.kind != Kind::kWin && (g.finish != Finish::kAny || g.within > 0 || g.health > 0))
      throw GoalError{who + "finish, within and health go with win"};
    if (g.kind == Kind::kWin && (!g.move.empty() || g.one_fight)) throw GoalError{who + "move and one_fight go with land and stack"};
    if (g.kind != Kind::kWin && g.move.empty()) g.move = Lower(mod);
  };
  std::ifstream in(folder / "achievements.txt");
  for (std::string line; std::getline(in, line);) {
    line = Trim(line.substr(0, line.find('#')));
    if (line.rfind("\xEF\xBB\xBF", 0) == 0) line = Trim(line.substr(3));
    if (line.empty()) continue;
    if (line.front() == '[') {
      finish();
      if (out.size() == kMostPerMod) throw GoalError{"a mod can have " + std::to_string(kMostPerMod) + " achievements at most"};
      const std::string label = line.back() == ']' ? Plain(line.substr(1, line.size() - 2), 32) : "";
      if (label.empty() || label.find('/') != std::string::npos) throw GoalError{"\"" + Plain(line, 40) + "\" is not a [Title]"};
      if (!seen.insert(Lower(label)).second) throw GoalError{"two achievements are called " + label};
      Goal g;
      g.own.label = label;
      g.key = upper + "/" + label;
      out.push_back(g);
      has_kind = false;
      continue;
    }
    const size_t eq = line.find('=');
    if (eq == std::string::npos) throw GoalError{"\"" + Plain(line, 40) + "\" is not a \"name = value\" line"};
    if (out.empty()) throw GoalError{"the first line must be a [Title]"};
    Goal& g = out.back();
    const std::string key = Lower(Trim(line.substr(0, eq))), value = Trim(line.substr(eq + 1));
    auto name = [&] {
      const std::string v = Lower(Plain(value, 40));
      if (v.empty()) throw GoalError{key + " needs a name"};
      return v == "this" ? Lower(mod) : v;
    };
    auto kind = [&](Kind k) {
      if (has_kind) throw GoalError{"[" + g.own.label + "]: only one of win, land and stack"};
      has_kind = true;
      g.kind = k;
    };
    if (key == "description") g.description = Plain(value, 96);
    else if (key == "win") kind(Kind::kWin), g.own.wanted = Number(key, value, 1, kMostTimes);
    else if (key == "land") kind(Kind::kLand), g.own.wanted = Number(key, value, 1, kMostTimes);
    else if (key == "stack") kind(Kind::kStack), g.in_a_row = Number(key, value, 2, 10);
    else if (key == "move") g.move = name();
    else if (key == "with") g.with = name();
    else if (key == "against") g.against = name();
    else if (key == "arena") g.arena = name();
    else if (key == "one_fight") g.one_fight = YesNo(key, value);
    else if (key == "within") g.within = Number(key, value, 1, 3600);
    else if (key == "health") g.health = Number(key, value, 1, 100);
    else if (key == "hidden") g.hidden_text = YesNo(key, value) ? "Hidden until you unlock it." : "";
    else if (key == "finish") {
      const std::string v = Lower(value);
      if (v != "knockout" && v != "points") throw GoalError{"finish must be knockout or points"};
      g.finish = v == "points" ? Finish::kPoints : Finish::kKnockout;
    } else if (key == "mode") {
      const std::string v = Lower(value);
      if (v == "league") g.mode = Mode::kLeague;
      else if (v == "local") g.mode = Mode::kLocal;
      else if (v == "online") g.mode = Mode::kOnline;
      else throw GoalError{"mode must be league, local or online"};
    } else {
      throw GoalError{"\"" + Plain(key, 30) + "\" is not something an achievement can say"};
    }
  }
  finish();
  if (out.empty()) throw GoalError{"it is empty"};
  return out;
}

// g_mutex is held.
void SaveProgress() {
  if (g_folder.empty()) return;
  // counts of mods that are off now stay
  const fs::path file = g_folder / "achievements_progress.txt";
  std::map<std::string, int> counts;
  {
    std::ifstream in(file);
    for (std::string line; std::getline(in, line);) {
      const size_t space = line.find(' ');
      if (space != std::string::npos) counts[Trim(line.substr(space + 1))] = std::atoi(line.c_str());
    }
  }
  for (const Goal& g : g_goals) {
    if (g.own.wanted < 2 || g.one_fight) continue;
    if (g.own.unlocked) counts.erase(g.key);
    else if (g.own.done > 0) counts[g.key] = g.own.done;
  }
  const fs::path part = g_folder / "achievements_progress.tmp";
  bool good = false;
  {
    std::ofstream out(part);
    for (const auto& [key, n] : counts) out << n << ' ' << key << '\n';
    out.close();
    good = !out.fail();
  }
  std::error_code ec;
  if (good) fs::rename(part, file, ec);
  if (!good || ec) REXLOG_WARN("[achievements] the progress could not be saved");
}

// g_mutex is held. One more towards it: is the progress to be saved?
bool Count(Goal& g) {
  if (g.own.unlocked) return false;
  if (++g.own.done < g.own.wanted) return !g.one_fight;
  g.own.unlocked = true;
  g_new.push_back(g.own.label);
  REXLOG_INFO("[achievements] unlocked: {}", g.key);
  if (g_folder.empty()) return false;
  std::ofstream out(g_folder / "achievements.txt", std::ios::app);
  out << g.key << "\n";
  if (!out) REXLOG_WARN("[achievements] could not be saved");
  return g.own.wanted > 1;
}

// ---- the fight ---------------------------------------------------------------
constexpr uint32_t kFighters = 0x8247C7E4;    // the two robots
constexpr uint32_t kMatch = 0x824B0268;
constexpr uint32_t kState = kMatch + 100;     // 0 fighting, 1 to 3 a knockout, 4 the judges, 5 a break, 7 a round won, 9 left
constexpr uint32_t kFrames = kMatch + 104;    // how long it took, 60 a second
constexpr uint32_t kWinner = kMatch + 108;    // side, 0xFF nobody yet
constexpr uint32_t kWhat = kMatch + 688;      // 12 single player, 13 local multiplayer
constexpr uint32_t kClock = 0x8247C83C;       // the match so far, 60 a second
constexpr uint32_t kRobot = 80, kBars = 1924;
constexpr int kFirstPart = 3008;

// Functions of the game used below: sub_82117868 robot index -> its definition,
// sub_82112608 (+4: an online match), sub_82189618 (+24: this player's side in it).
uint32_t Call(PPCContext& ctx, uint8_t* base, void (*what)(PPCContext&, uint8_t*), uint32_t a) {
  PPCContext call = ctx;
  call.r1.u32 = ctx.r1.u32 - 256;
  call.r3.u64 = a;
  what(call, base);
  return call.r3.u32;
}

bool Online(PPCContext& ctx, uint8_t* base) {
  const uint32_t online = Call(ctx, base, sub_82112608, 0);
  return online != 0 && REX_LOAD_U32(online + 4) != 0;
}

// The robot of the player of this device, as the game's own count of wins has it.
int MySide(PPCContext& ctx, uint8_t* base) {
  if (!Online(ctx, base)) return 0;
  const uint32_t match = Call(ctx, base, sub_82189618, 0);
  return match == 0 ? 0 : int(REX_LOAD_U32(match + 24) & 1);
}

std::vector<std::string> NamesOf(PPCContext& ctx, uint8_t* base, uint32_t fighter) {
  std::vector<std::string> out;
  if (fighter == 0) return out;
  const uint32_t id = REX_LOAD_U32(fighter + kRobot);
  if (id < 100) {   // from the garage: it goes by the mod its body is from
    for (const auto& [f, body] : g_worn)
      if (f == fighter)
        for (const auto& [part, name] : g_parts)
          if (uint32_t(kFirstPart + part) == body) out.push_back(name);
    return out;
  }
  if (const uint32_t definition = Call(ctx, base, sub_82117868, id / 100)) {
    std::string name;
    for (uint32_t i = 0; i < 32; ++i) {
      const char c = char(REX_LOAD_U8(definition + 30 + i));
      if (c == 0) break;
      name.push_back(c);
    }
    out.push_back(Lower(Plain(name, 32)));
  }
  for (const auto& [index, name] : realsteel::mods::FullRobots())
    if (index == int(id / 100)) out.push_back(Lower(name));
  return out;
}

struct Scene {
  std::vector<std::string> mine, other;
  std::string arena;
  Mode mode = Mode::kLeague;
};

// g_mutex is held.
Scene SceneNow(PPCContext& ctx, uint8_t* base, int side) {
  Scene s;
  s.mine = NamesOf(ctx, base, REX_LOAD_U32(kFighters + 4 * side));
  s.other = NamesOf(ctx, base, REX_LOAD_U32(kFighters + 4 * (1 - side)));
  const int stage = realsteel::arenas::CurrentStage(ctx, base);
  s.arena = std::to_string(stage);
  for (const auto& [id, name] : g_arenas)
    if (id == stage) s.arena = name;
  const uint32_t what = REX_LOAD_U32(kWhat);
  s.mode = Online(ctx, base) ? Mode::kOnline : what == 12 ? Mode::kLeague : what == 13 ? Mode::kLocal : Mode::kOther;
  return s;
}

bool Fits(const Goal& g, const Scene& s) {
  auto has = [](const std::vector<std::string>& names, const std::string& want) {
    return want.empty() || std::find(names.begin(), names.end(), want) != names.end();
  };
  return has(s.mine, g.with) && has(s.other, g.against) && (g.arena.empty() || g.arena == s.arena) &&
         (g.mode == Mode::kAny || g.mode == s.mode);
}
}  // namespace

void Load(const fs::path& user_folder, const std::vector<fs::path>& places) {
  std::vector<fs::path> folders;
  for (const fs::path& place : places) {
    std::error_code ec;
    if (!fs::is_directory(place, ec)) continue;
    for (auto& e : fs::directory_iterator(place, ec))
      if (e.is_directory(ec) && Utf8(e.path().filename())[0] != '.' && fs::is_regular_file(e.path() / "achievements.txt", ec))
        folders.push_back(e.path());
  }
  std::sort(folders.begin(), folders.end(), [](const fs::path& a, const fs::path& b) { return a.filename() < b.filename(); });
  std::vector<Goal> goals;
  std::set<std::string> keys;
  for (const fs::path& folder : folders) {
    if (realsteel::mods::ModOff(folder)) continue;
    try {
      for (Goal& g : ReadGoals(folder)) {
        if (!keys.insert(Lower(g.key)).second) continue;   // the same mod twice
        if (goals.size() == kMost) throw GoalError{"there are " + std::to_string(kMost) + " already"};
        goals.push_back(std::move(g));
      }
    } catch (const GoalError& e) {
      realsteel::mods::AddNotice(Utf8(folder.filename()) + ": achievements not loaded: " + e.text);
    } catch (const std::exception& e) {
      realsteel::mods::AddNotice(Utf8(folder.filename()) + ": achievements not loaded: " + e.what());
    }
  }
  std::lock_guard<std::mutex> lock(g_mutex);
  g_folder = user_folder;
  g_goals = std::move(goals);
  std::ifstream in(g_folder / "achievements.txt");
  for (std::string line; std::getline(in, line);) {
    line = Trim(line);
    if (line == "Overtime" || line == "Awakened") line = "BLACK FLASH/" + line;   // before mods could have them
    for (Goal& g : g_goals)
      if (Lower(g.key) == Lower(line)) g.own.unlocked = true;
  }
  std::ifstream counts(g_folder / "achievements_progress.txt");
  for (std::string line; std::getline(counts, line);) {
    const size_t space = line.find(' ');
    if (space == std::string::npos) continue;
    for (Goal& g : g_goals)
      if (Lower(g.key) == Lower(Trim(line.substr(space + 1)))) g.own.done = std::clamp(std::atoi(line.c_str()), 0, g.own.wanted - 1);
  }
  if (!g_goals.empty()) REXLOG_INFO("[achievements] {} from mods", g_goals.size());
}

std::vector<Own> List() {
  std::lock_guard<std::mutex> lock(g_mutex);
  std::vector<Own> out;
  for (const Goal& g : g_goals) {
    out.push_back(g.own);
    out.back().description = g.own.unlocked || g.hidden_text.empty() ? g.description : g.hidden_text;
    if (g.one_fight) out.back().wanted = 1;   // nothing to show in between
  }
  return out;
}

std::vector<std::string> TakeNew() {
  std::lock_guard<std::mutex> lock(g_mutex);
  return std::exchange(g_new, {});
}

void NameParts(int id, const std::string& name) {
  std::lock_guard<std::mutex> lock(g_mutex);
  std::erase_if(g_parts, [&](const auto& p) { return p.second == Lower(name); });   // installed twice in a start
  g_parts.emplace_back(id, Lower(name));
}

void NameArena(int stage, const std::string& name) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_arenas.emplace_back(stage, Lower(name));
}

void PartsWorn(uint32_t fighter, uint32_t body) {
  std::lock_guard<std::mutex> lock(g_mutex);
  static size_t next = 0;
  for (auto& [f, b] : g_worn)
    if (f == fighter) {
      b = body;
      return;
    }
  g_worn[next++ % g_worn.size()] = {fighter, body};
}

// Once a frame for each robot: has somebody won?
void FightFrame(PPCContext& ctx, uint8_t* base, uint32_t fighter) {
  // the clock runs through a match's rounds and starts again with the next match
  static std::atomic<uint32_t> last{0};
  const uint32_t now = REX_LOAD_U32(kClock);
  if (now < last.exchange(now)) {
    std::lock_guard<std::mutex> lock(g_mutex);
    for (Goal& g : g_goals)
      if (g.one_fight && !g.own.unlocked) g.own.done = 0;
  }
  static std::atomic<bool> counted{true};
  const uint8_t winner = REX_LOAD_U8(kWinner);
  if (winner > 1) {
    counted = false;
    return;
  }
  if (counted.load() || fighter != REX_LOAD_U32(kFighters)) return;
  const uint32_t state = REX_LOAD_U32(kState);
  if (state < 1 || state > 4) return;   // the referee is still counting, or it was only a round
  counted = true;
  const int side = MySide(ctx, base);
  if (int(winner) != side) return;
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_goals.empty()) return;
  const Scene scene = SceneNow(ctx, base, side);
  const uint32_t bars = REX_LOAD_U32(REX_LOAD_U32(kFighters + 4 * side) + kBars);
  const float full = bars == 0 ? 0 : std::bit_cast<float>(REX_LOAD_U32(bars + 44));
  const float left = bars == 0 || !(full > 0) ? 0 : std::bit_cast<float>(REX_LOAD_U32(bars + 36)) / full * 100;
  const float seconds = float(REX_LOAD_U32(kFrames)) / 60;
  REXLOG_INFO("[achievements] won ({} against {}, arena {}, mode {}, state {}, {:.0f} s, {:.0f}% health)", scene.mine.empty() ? "?" : scene.mine[0],
              scene.other.empty() ? "?" : scene.other[0], scene.arena, int(scene.mode), state, seconds, left);
  bool save = false;
  for (Goal& g : g_goals) {
    if (g.kind != Kind::kWin || !Fits(g, scene)) continue;
    if (g.finish != Finish::kAny && (g.finish == Finish::kPoints) != (state == 4)) continue;
    if ((g.within > 0 && seconds > float(g.within)) || (g.health > 0 && left < float(g.health))) continue;
    save |= Count(g);
  }
  if (save) SaveProgress();
}

void MoveLanded(PPCContext& ctx, uint8_t* base, uint32_t fighter, const std::string& move, int in_a_row) {
  const std::string name = Lower(move);
  std::lock_guard<std::mutex> lock(g_mutex);
  if (std::none_of(g_goals.begin(), g_goals.end(), [&](const Goal& g) { return !g.own.unlocked && g.kind != Kind::kWin && g.move == name; })) return;
  const int side = MySide(ctx, base);
  if (fighter != REX_LOAD_U32(kFighters + 4 * side)) return;
  const Scene scene = SceneNow(ctx, base, side);
  bool save = false;
  for (Goal& g : g_goals) {
    if (g.kind == Kind::kWin || g.move != name || !Fits(g, scene)) continue;
    if (g.kind == Kind::kStack && in_a_row < g.in_a_row) continue;
    save |= Count(g);
  }
  if (save) SaveProgress();
}

}  // namespace realsteel::achievements
