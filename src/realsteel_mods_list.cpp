// realsteel - the list of installed mods. See the header.
#include "realsteel_mods_list.h"

#include "realsteel_model.h"
#include "realsteel_mods_pack.h"

#include <algorithm>
#include <fstream>
#include <map>
#include <mutex>
#include <set>

#include <rex/logging.h>

namespace realsteel::mods {
namespace {

namespace fs = std::filesystem;
using model::Utf8;

constexpr const char* kFile = "mods_off.txt";
constexpr const char* kMovedFile = "mods_moved.txt";      // "<number, ? or !> <folder>"
constexpr const char* kRemoveFile = "mods_remove.txt";    // folders to take out at the next start
constexpr const char* kGone = "=";   // before the name of a mod without a folder
constexpr const char* kAll = "*";   // the line that switches everything off (no folder can be called that)

struct Listed {
  ModEntry entry;
  std::vector<std::string> names;   // what Notices() may call it, lower case
  bool core = false;                // core.txt: its whole name counts, a robot's first 14 letters
};

std::mutex g_mutex;
std::vector<Listed> g_mods;
std::set<std::string> g_off, g_off_at_start;   // folder names, lower case
std::set<std::string> g_remove;                // the same, for the next start
std::map<std::string, MovedTo> g_moved, g_moved_at_start;
std::vector<std::string> g_removed;            // names, taken out at this start
fs::path g_file, g_user;

std::string Lower(std::string s) {
  for (char& c : s)
    if (c >= 'A' && c <= 'Z') c = char(c + 32);
  return s;
}

std::string Trim(const std::string& s) {
  const size_t a = s.find_first_not_of(" \t\r\n");
  return a == std::string::npos ? std::string() : s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}

// The "name = value" lines above the first [section].
std::map<std::string, std::string> TopKeys(const fs::path& file) {
  std::map<std::string, std::string> out;
  std::ifstream in(file, std::ios::binary);
  std::string line;
  bool first = true;
  while (std::getline(in, line)) {
    if (first && line.rfind("\xEF\xBB\xBF", 0) == 0) line.erase(0, 3);
    first = false;
    line = Trim(line.substr(0, line.find('#')));
    if (!line.empty() && line.front() == '[') break;
    const size_t eq = line.find('=');
    if (eq != std::string::npos) out[Lower(Trim(line.substr(0, eq)))] = Trim(line.substr(eq + 1));
  }
  return out;
}

// What the page's font can show.
std::string Plain(const std::string& s, size_t most) {
  std::string out;
  for (char c : s)
    if (c >= 32 && c < 127 && out.size() < most) out.push_back(c);
  return Trim(out);
}

bool HasModFile(const fs::path& folder) {
  std::error_code ec;
  for (const char* f : {"robot.txt", "core.txt", "arena.txt", "move.txt", "league.txt"})
    if (fs::is_regular_file(folder / f, ec)) return true;
  return false;
}

Listed Read(const fs::path& folder) {
  Listed m;
  std::error_code ec;
  m.entry.folder = Utf8(folder.filename());
  std::map<std::string, std::string> keys;
  // robot.txt first, as the loaders do
  for (const auto& [file, kind] : {std::pair{"robot.txt", "Robot"}, std::pair{"arena.txt", "Arena"}, std::pair{"move.txt", "Move"}, std::pair{"league.txt", "League"}, std::pair{"core.txt", "Parts"}}) {
    if (!fs::is_regular_file(folder / file, ec)) continue;
    keys = TopKeys(folder / file);
    m.entry.kind = kind;
    break;
  }
  if (m.entry.kind.empty()) {
    m.entry.problem = "This folder has no robot.txt, core.txt, arena.txt, move.txt or league.txt.";
    for (auto& e : fs::directory_iterator(folder, ec))
      if (e.is_directory(ec) && HasModFile(e.path()))
        m.entry.problem = "The mod is one folder too deep: move the folder inside it (" + Utf8(e.path().filename()) + ") into mods.";
  }
  // robot.txt: a ready-made fighter, or a set of parts for the garage
  // (with "fighter = yes" it is both, and goes by the fighter)
  if (m.entry.kind == "Robot" && Lower(keys["kind"]) != "full") {
    m.entry.parts = true;
    const std::string fighter = Lower(keys["fighter"]);
    if (fighter.empty() || fighter == "no" || fighter == "0") m.entry.kind = "Parts";
  }
  const bool core = m.entry.kind == "Parts" && !m.entry.parts;   // core.txt: one generator, fluid or motherboard
  m.entry.parts = m.entry.parts || core;
  // a second copy of a robot goes by its registry name (its league version)
  m.entry.name = Plain(keys.count("registry") && !keys["registry"].empty() ? keys["registry"] : keys["name"], 40);
  if (m.entry.name.empty()) m.entry.name = Plain(m.entry.folder, 40);
  for (char& c : m.entry.name)
    if (c >= 'a' && c <= 'z') c = char(c - 32);
  const std::string author = Plain(keys["author"], 40), version = Plain(keys["version"], 16);
  if (!author.empty()) m.entry.about = "by " + author;
  if (!version.empty()) m.entry.about += (author.empty() ? "version " : ", version ") + version;
  if (core) {
    const std::string type = Lower(keys["type"]);
    m.entry.about = (type == "oil" ? std::string("fluid") : Plain(type, 16)) + (m.entry.about.empty() ? "" : " ") + m.entry.about;
  }
  m.core = core;
  for (const std::string& n : {m.entry.folder, Utf8(folder), m.entry.name, m.entry.name.substr(0, 14), keys["name"], keys["name"].substr(0, 14)})
    if (!n.empty()) m.names.push_back(Lower(n));
  return m;
}

// Why this mod was not loaded, out of what the loaders told the player.
std::string ProblemOf(const Listed& m, const std::vector<std::string>& notices) {
  static const std::string kMark = " not loaded: ";
  for (const std::string& n : notices) {
    // all robots at once, no add-ons
    if ((m.entry.kind == "Robot" || m.entry.kind == "Parts") && n.rfind("Mods not loaded (", 0) == 0) {
      const size_t why = n.find("): ");
      return why == std::string::npos ? n : n.substr(why + 3);
    }
    const size_t at = n.find(kMark);
    if (at == std::string::npos) continue;
    const std::string who = Lower(n.substr(0, at));
    const bool every = (m.entry.kind == "Arena" && who == "arenas") || (m.entry.kind == "Move" && who == "moves");
    if (every || std::find(m.names.begin(), m.names.end(), who) != m.names.end()) return n.substr(at + kMark.size());
  }
  return {};
}

// g_mutex is held.
void Write() {
  std::error_code ec;
  if (g_off.empty()) {
    fs::remove(g_file, ec);
    return;
  }
  std::ofstream out(g_file, std::ios::binary);
  for (const std::string& f : g_off) out << f << '\n';
  if (!out) REXLOG_WARN("[mods] cannot write {}", Utf8(g_file));
}

void WriteMoved() {
  std::error_code ec;
  if (g_moved.empty()) {
    fs::remove(g_user / kMovedFile, ec);
    return;
  }
  std::ofstream out(g_user / kMovedFile, std::ios::binary);
  for (const auto& [folder, to] : g_moved)
    out << (to.what == MovedTo::kFree ? "?" : to.what == MovedTo::kOwn ? "!" : std::to_string(to.id)) << ' ' << folder << '\n';
  if (!out) REXLOG_WARN("[mods] cannot write {}", Utf8(g_user / kMovedFile));
}

void WriteRemove() {
  std::error_code ec;
  if (g_remove.empty()) {
    fs::remove(g_user / kRemoveFile, ec);
    return;
  }
  std::ofstream out(g_user / kRemoveFile, std::ios::binary);
  for (const std::string& f : g_remove) out << f << '\n';
  if (!out) REXLOG_WARN("[mods] cannot write {}", Utf8(g_user / kRemoveFile));
}

// Takes the folders out that the player removed. They go to mods_removed in
// the user data folder, not into nothing. g_mutex is held.
void TakeOut(const std::vector<fs::path>& places) {
  std::vector<std::string> wanted;
  std::ifstream in(g_user / kRemoveFile, std::ios::binary);
  for (std::string line; std::getline(in, line);)
    if (!(line = Trim(line)).empty()) wanted.push_back(Lower(line));
  in.close();
  if (wanted.empty()) return;
  auto name_out = [](std::string name, bool whole) {
    name = name.substr(0, whole ? 26 : 14);
    for (char& c : name)
      if (c >= 'a' && c <= 'z') c = char(c - 32);
    g_removed.push_back(Trim(name));
  };
  for (const std::string& folder : wanted) {
    if (folder[0] == kGone[0]) {
      name_out(folder.substr(1), true);
      continue;
    }
    for (const fs::path& place : places) {
      std::error_code ec;
      std::vector<fs::path> found;
      if (fs::is_directory(place, ec))
        for (auto& e : fs::directory_iterator(place, ec))
          if (e.is_directory(ec) && Lower(Utf8(e.path().filename())) == folder) found.push_back(e.path());
      for (const fs::path& from : found) {
        const Listed mod = Read(from);
        const std::string& name = mod.entry.name;
        fs::path to = g_user / "mods_removed" / from.filename();
        fs::create_directories(to.parent_path(), ec);
        for (int n = 2; fs::exists(to, ec) && n < 1000; ++n)
          to = g_user / "mods_removed" / (Utf8(from.filename()) + " " + std::to_string(n));
        fs::rename(from, to, ec);
        if (ec) {   // another disk: copy, and take the old one away only when the copy is complete
          ec.clear();
          fs::copy(from, to, fs::copy_options::recursive, ec);
          if (!ec) fs::remove_all(from, ec);
        }
        if (ec && fs::exists(from, ec)) {   // a folder we may not change: off is the next best
          REXLOG_WARN("[mods] {} cannot be moved away: switched off instead", Utf8(from));
          g_off.insert(folder);
          Write();
        } else {
          REXLOG_INFO("[mods] {} removed (kept in {})", name, Utf8(to));
          g_off.erase(folder);
        }
        name_out(name, mod.core);
      }
    }
    g_moved.erase(folder);
  }
  g_remove.clear();
  WriteRemove();
  WriteMoved();
  Write();
}

bool OffIn(const std::set<std::string>& off, const std::string& folder) {
  return off.count(kAll) != 0 || off.count(Lower(folder)) != 0;
}

}  // namespace

void ReadModList(const std::vector<fs::path>& places, const fs::path& user_folder) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_mods.clear();
  g_off.clear();
  g_file = user_folder / kFile;
  g_user = user_folder;
  g_moved.clear();
  g_removed.clear();
  std::ifstream in(g_file, std::ios::binary);
  for (std::string line; std::getline(in, line);)
    if (!(line = Trim(line)).empty()) g_off.insert(Lower(line));
  {
    std::ifstream moved(g_user / kMovedFile, std::ios::binary);
    for (std::string line; std::getline(moved, line);) {
      line = Trim(line);
      const size_t space = line.find(' ');
      if (space == std::string::npos) continue;
      const std::string what = line.substr(0, space), folder = Lower(Trim(line.substr(space + 1)));
      if (what == "?") g_moved[folder] = {MovedTo::kFree, -1};
      else if (what == "!") g_moved[folder] = {MovedTo::kOwn, -1};
      else if (what.find_first_not_of("0123456789") == std::string::npos) g_moved[folder] = {MovedTo::kNumber, std::atoi(what.c_str())};
    }
  }
  TakeOut(places);
  g_moved_at_start = g_moved;
  g_off_at_start = g_off;
  std::set<std::string> seen;
  for (const fs::path& place : places) {
    std::error_code ec;
    if (!fs::is_directory(place, ec)) continue;
    std::vector<fs::path> here;
    for (auto& e : fs::directory_iterator(place, ec))
      if (e.is_directory(ec) && Utf8(e.path().filename())[0] != '.') here.push_back(e.path());
    std::sort(here.begin(), here.end());
    for (const fs::path& folder : here) {
      if (!seen.insert(Lower(Utf8(folder.filename()))).second) continue;   // one switch for both
      try {
        g_mods.push_back(Read(folder));
      } catch (const std::exception& e) {
        REXLOG_WARN("[mods] {}: {}", Utf8(folder), e.what());
      }
    }
  }
  std::stable_sort(g_mods.begin(), g_mods.end(), [](const Listed& a, const Listed& b) {
    auto rank = [](const std::string& k) { return k == "Robot" ? 0 : k == "Parts" ? 1 : k == "Move" ? 2 : k == "Arena" ? 3 : k == "League" ? 4 : 5; };
    const int x = rank(a.entry.kind), y = rank(b.entry.kind);
    return x != y ? x < y : a.entry.name < b.entry.name;
  });
  size_t off = 0;
  for (const Listed& m : g_mods) off += OffIn(g_off, m.entry.folder);
  if (off != 0) REXLOG_INFO("[mods] {} of {} mod(s) switched off", off, g_mods.size());
}

bool ModOff(const fs::path& folder) {
  std::lock_guard<std::mutex> lock(g_mutex);
  return OffIn(g_off_at_start, Utf8(folder.filename()));
}

std::vector<ModEntry> ModList() {
  const std::vector<std::string> notices = Notices();
  std::lock_guard<std::mutex> lock(g_mutex);
  std::vector<ModEntry> out;
  for (const Listed& m : g_mods) {
    ModEntry e = m.entry;
    e.on = g_off.count(Lower(e.folder)) == 0;
    e.was_on = !OffIn(g_off_at_start, e.folder);
    if (e.was_on && e.problem.empty()) e.problem = ProblemOf(m, notices);
    const auto moved = g_moved_at_start.find(Lower(e.folder));
    e.moved = moved != g_moved_at_start.end() && moved->second.what == MovedTo::kNumber;
    out.push_back(std::move(e));
  }
  return out;
}

bool ModsOn() {
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_off.count(kAll) == 0;
}

void SwitchMods(bool on) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (on) g_off.erase(kAll);
  else g_off.insert(kAll);
  Write();
}

void SwitchMod(const std::string& folder, bool on) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (on) g_off.erase(Lower(folder));
  else g_off.insert(Lower(folder));
  Write();
}

bool ModChangesWait() {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (const Listed& m : g_mods)
    if (!m.entry.kind.empty() && OffIn(g_off, m.entry.folder) != OffIn(g_off_at_start, m.entry.folder)) return true;
  if (!g_remove.empty()) return true;
  for (const auto& [folder, to] : g_moved)
    if (to.what == MovedTo::kFree || to.what == MovedTo::kOwn) return true;
  return false;
}

ModPlan PlanOf(const ModEntry& mod) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const std::string folder = Lower(mod.folder);
  if (g_remove.count(folder) != 0) return ModPlan::kRemove;
  if (g_off.count(folder) != 0) return ModPlan::kOff;
  const auto it = g_moved.find(folder);
  if (it != g_moved.end() && it->second.what == MovedTo::kFree) return ModPlan::kNewId;
  if (it != g_moved.end() && it->second.what == MovedTo::kOwn) return ModPlan::kOwnId;
  return ModPlan::kOn;
}

std::vector<ModPlan> PlansFor(const ModEntry& mod) {
  if (mod.kind.empty()) return {};
  if (mod.gone) return {ModPlan::kOn, ModPlan::kRemove};
  std::vector<ModPlan> out{ModPlan::kOff, ModPlan::kOn};
  if (mod.id >= 0) out.push_back(ModPlan::kNewId);
  if (mod.moved) out.push_back(ModPlan::kOwnId);
  out.push_back(ModPlan::kRemove);
  return out;
}

void SetPlan(const std::string& name, ModPlan plan) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const std::string folder = Lower(name);
  if (plan == ModPlan::kRemove) g_remove.insert(folder);
  else g_remove.erase(folder);
  if (plan == ModPlan::kOff) g_off.insert(folder);
  else if (plan != ModPlan::kRemove) g_off.erase(folder);
  // what it was at the start, unless a new number is asked for
  const auto it = g_moved_at_start.find(folder);
  if (plan == ModPlan::kNewId) g_moved[folder] = {MovedTo::kFree, -1};
  else if (plan == ModPlan::kOwnId) g_moved[folder] = {MovedTo::kOwn, -1};
  else if (it != g_moved_at_start.end()) g_moved[folder] = it->second;
  else g_moved.erase(folder);
  Write();
  WriteMoved();
  WriteRemove();
}

MovedTo MovedId(const std::string& folder) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const auto it = g_moved.find(Lower(folder));
  return it == g_moved.end() ? MovedTo() : it->second;
}

void SetMovedId(const std::string& name, const MovedTo& to) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const std::string folder = Lower(name);
  if (to.what == MovedTo::kNone) {
    g_moved.erase(folder);
    g_moved_at_start.erase(folder);
  } else {
    g_moved[folder] = to;
    g_moved_at_start[folder] = to;
  }
  WriteMoved();
}

void SetModNumber(const std::string& name, int id, const std::string& clash) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const std::string who = Lower(name);
  for (Listed& m : g_mods) {
    if (Lower(m.entry.folder) != who) continue;
    m.entry.id = id;
    m.entry.clash = clash;
  }
}

void SetFighterNumber(const std::string& name, int id, const std::string& clash) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const std::string who = Lower(name);
  for (Listed& m : g_mods)
    if (Lower(m.entry.folder) == who) m.entry.fighter = id, m.entry.fighter_clash = clash;
}

std::vector<std::string> RemovedMods() {
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_removed;
}

void AddGoneMod(const std::string& name, int id, int robots) {
  std::lock_guard<std::mutex> lock(g_mutex);
  Listed m;
  m.entry.folder = kGone + name;
  m.entry.name = name;
  m.entry.kind = "Parts";
  m.entry.id = id;
  m.entry.gone = m.entry.parts = true;
  m.entry.problem = robots > 0 ? "Its folder is gone, but " + std::to_string(robots) + (robots == 1 ? " saved part of it is" : " saved parts of it are") + " still in use."
                               : std::string("Its folder is gone, but your save still owns its parts.");
  for (const Listed& other : g_mods)
    if (other.entry.folder == m.entry.folder || std::find(other.names.begin(), other.names.end(), Lower(name)) != other.names.end())
      return;   // only switched off
  const auto at = std::find_if(g_mods.begin(), g_mods.end(), [](const Listed& o) { return o.entry.kind != "Robot" && o.entry.kind != "Parts"; });
  g_mods.insert(at, std::move(m));
}

}  // namespace realsteel::mods
