// realsteel - leagues of the mods. See the header.
#include "realsteel_mods_leagues.h"

#include <algorithm>
#include <fstream>
#include <set>

#include <rex/logging.h>

#include "realsteel_mods_ids.h"
#include "realsteel_mods_list.h"
#include "realsteel_mods_pack.h"

namespace realsteel::mods {
namespace {
namespace fs = std::filesystem;

constexpr int kPlaces = kLastLeagueStage - kFirstLeagueStage + 1;
std::vector<League> g_leagues;   // written at start-up, before the game runs

std::map<std::string, int> g_arenas;

struct LeagueError {
  std::string text;
};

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
// What the game's font can show.
std::string Upper(const std::string& s, size_t most) {
  std::string out;
  for (char c : s)
    if (c >= 32 && c < 127 && out.size() < most) out.push_back(c >= 'a' && c <= 'z' ? char(c - 32) : c);
  return Trim(out);
}
std::string Utf8(const fs::path& p) {
  const auto s = p.u8string();
  return std::string(s.begin(), s.end());
}
int Number(const std::string& key, const std::string& value, int low, int high) {
  int n = 0;
  for (char c : value) {
    if (c < '0' || c > '9' || n > 10000000) throw LeagueError{key + " needs a number, not \"" + Upper(value, 30) + "\""};
    n = n * 10 + (c - '0');
  }
  if (value.empty() || n < low || n > high) throw LeagueError{key + " must be " + std::to_string(low) + " to " + std::to_string(high)};
  return n;
}

League ReadLeague(const fs::path& folder, int* id) {
  League l;
  l.folder = Utf8(folder.filename());
  std::ifstream in(folder / "league.txt");
  for (std::string line; std::getline(in, line);) {
    if (line.rfind("\xEF\xBB\xBF", 0) == 0) line = line.substr(3);
    line = Trim(line.substr(0, line.find('#')));
    if (line.empty()) continue;
    const size_t eq = line.find('=');
    if (eq == std::string::npos) throw LeagueError{"\"" + Upper(line, 40) + "\" is not a \"name = value\" line"};
    const std::string key = Lower(Trim(line.substr(0, eq))), value = Trim(line.substr(eq + 1));
    if (key == "name") l.name = Upper(value, 31);
    else if (key == "author" || key == "version") continue;   // for the Mods page
    else if (key == "id") *id = Number(key, value, 1, kPlaces);
    else if (key == "prize") l.prize = Number(key, value, 0, 1000000);
    else if (key == "arena") {
      const std::string v = Lower(value);
      if (v == "underworld") l.venue = 1;
      else if (v == "wrb") l.venue = 2;
      else l.arena = v;
    } else if (key == "opponent") {
      const size_t comma = value.rfind(',');
      Opponent o;
      o.name = Upper(value.substr(0, comma), 40);
      if (comma != std::string::npos) {
        std::string percent = Trim(value.substr(comma + 1));
        if (!percent.empty() && percent.back() == '%') percent.pop_back();
        o.strength = Number("the strength of " + o.name, Trim(percent), 25, 400);
      }
      if (o.name.empty()) throw LeagueError{"an opponent needs a name"};
      l.opponents.push_back(o);
    } else {
      throw LeagueError{"\"" + Upper(key, 30) + "\" is not something a league can say"};
    }
  }
  if (l.name.empty()) throw LeagueError{"league.txt has no name"};
  if (l.opponents.size() != 4) throw LeagueError{"a league has four opponents, this one names " + std::to_string(l.opponents.size())};
  l.key = l.name;
  return l;
}

// A stage's progress: how many are left to beat, 4 at the start. The word
// before all of them is the stage the player is in.
constexpr size_t kCurrent = 0x38, kProgress = 0x3C;
constexpr uint32_t kFromTheStart = 4;

uint32_t Get(const std::string& save, size_t at) {
  return uint32_t(uint8_t(save[at])) << 24 | uint32_t(uint8_t(save[at + 1])) << 16 | uint32_t(uint8_t(save[at + 2])) << 8 | uint8_t(save[at + 3]);
}
void Put(std::string& save, size_t at, uint32_t v) {
  for (int i = 0; i < 4; ++i) save[at + size_t(i)] = char(v >> (24 - 8 * i));
}
}  // namespace

std::vector<League> ReadLeagues(const std::vector<fs::path>& places, const fs::path& user, const std::map<int, std::string>& taken) {
  std::vector<League> leagues;
  std::vector<fs::path> folders;
  std::error_code ec;
  for (const fs::path& place : places) {
    if (!fs::is_directory(place, ec)) continue;
    for (auto& e : fs::directory_iterator(place, ec))
      if (e.is_directory(ec) && Utf8(e.path().filename())[0] != '.' && fs::is_regular_file(e.path() / "league.txt", ec)) folders.push_back(e.path());
  }
  std::sort(folders.begin(), folders.end(), [](const fs::path& a, const fs::path& b) { return a.filename() < b.filename(); });
  std::vector<IdItem> items;
  // stages the imported fighters fill: they keep theirs
  for (const auto& [stage, name] : taken) {
    IdItem item;
    item.key = "*" + name;
    item.claim = stage;
    items.push_back(item);
  }
  const size_t first = items.size();
  for (const fs::path& folder : folders) {
    if (ModOff(folder)) continue;
    int id = -1;
    try {
      League l = ReadLeague(folder, &id);
      for (const League& other : leagues)
        if (other.key == l.key) throw LeagueError{"another league is called " + l.name + " too (" + other.folder + ")"};
      IdItem item;
      item.key = l.key;
      item.folder = l.folder;
      if (id > 0) item.claim = kFirstLeagueStage + id - 1;
      uint32_t hash = 2166136261u;
      for (char c : l.key) hash = (hash ^ uint8_t(c)) * 16777619u;
      item.start = hash % uint32_t(kPlaces);
      items.push_back(item);
      leagues.push_back(std::move(l));
    } catch (const LeagueError& e) {
      AddNotice(Utf8(folder.filename()) + " not loaded: " + e.text);
    }
  }
  const fs::path file = user / "leagues_registry.txt";
  IdBook book = ReadIds(file);
  if (items.empty() && book.empty()) return {};
  const IdBook before = book;
  for (const std::string& name : RemovedMods()) std::erase_if(book, [&](const auto& b) { return b.first.substr(0, 14) == name; });
  // with six places only, a league that is off or gone makes room when it has to
  auto installed = [&](const std::string& key) {
    return std::any_of(items.begin(), items.end(), [&](const IdItem& i) { return i.key == key; });
  };
  size_t fresh = 0;
  for (const IdItem& item : items) fresh += book.count(item.key) == 0;
  for (auto it = book.begin(); it != book.end() && book.size() + fresh > size_t(kPlaces);) it = installed(it->first) ? std::next(it) : book.erase(it);
  AssignIds(book, items, kFirstLeagueStage, kLastLeagueStage);
  for (const auto& [stage, name] : taken) book["*" + name] = stage;
  if (book != before) WriteIds(file, book);
  std::vector<League> out;
  for (size_t i = 0; i < leagues.size(); ++i) {
    const IdItem& item = items[first + i];
    leagues[i].stage = item.id;
    SetModNumber(leagues[i].folder, item.id < 0 ? -1 : item.id - kFirstLeagueStage + 1, item.clash);
    if (item.id < 0) AddNotice(leagues[i].folder + " not loaded: there is room for " + std::to_string(kPlaces) + " leagues, all are taken");
    else out.push_back(leagues[i]);
  }
  // Whose progress is it? A place with another league now starts again; one
  // that only was switched off for a while goes on.
  std::map<int, std::string> had, has;
  for (const auto& [key, stage] : before) had[stage] = key;
  for (const auto& [key, stage] : book) has[stage] = key;
  std::set<int> again, empty;
  for (int stage = kFirstLeagueStage; stage <= kLastLeagueStage; ++stage) {
    const bool now = has.count(stage) != 0, then = had.count(stage) != 0;
    if (then ? (now && had[stage] != has[stage]) : (now && has[stage][0] != '*')) again.insert(stage);
    const bool open = taken.count(stage) != 0 || std::any_of(out.begin(), out.end(), [&](const League& l) { return l.stage == stage; });
    if (!open) empty.insert(stage);
  }
  const int saves = EditSaves(user, [&](std::string& save) {
    int n = 0;
    for (int stage : again) {
      const size_t at = kProgress + size_t(StageRecord(stage)) * 4;
      if (Get(save, at) != kFromTheStart) Put(save, at, kFromTheStart), ++n;
    }
    for (int stage : empty)
      if (Get(save, kCurrent) == uint32_t(StageRecord(stage))) Put(save, kCurrent, 0), ++n;   // a stage that is not there any more
    return n;
  });
  if (saves > 0) REXLOG_INFO("[leagues] progress of leagues that changed set back in {} save(s)", saves);
  return out;
}

void SetLeagues(const std::vector<League>& leagues) { g_leagues = leagues; }

int OpponentStrength(int record, int robot) {
  for (const League& l : g_leagues)
    if (StageRecord(l.stage) == record)
      for (const Opponent& o : l.opponents)
        if (o.robot == robot) return o.strength;
  return 100;
}

void LeagueArenaIs(const std::string& name, int stage) { g_arenas[Lower(name)] = stage; }

int LeagueArena(int record) {
  for (const League& l : g_leagues) {
    if (StageRecord(l.stage) != record || l.arena.empty()) continue;
    const auto at = g_arenas.find(l.arena);
    return at == g_arenas.end() ? 0 : at->second;
  }
  return 0;
}

}  // namespace realsteel::mods
