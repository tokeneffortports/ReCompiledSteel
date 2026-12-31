// realsteel - the numbers of mods. See the header.
#include "realsteel_mods_ids.h"

#include "realsteel_model.h"
#include "realsteel_mods_list.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <set>
#include <sstream>

#include <rex/logging.h>

namespace realsteel::mods {
namespace {

namespace fs = std::filesystem;
using model::Utf8;

uint32_t U16(const std::string& d, size_t at) { return uint32_t(uint8_t(d[at])) << 8 | uint8_t(d[at + 1]); }
void Put16(std::string& d, size_t at, uint32_t v) {
  d[at] = char(v >> 8);
  d[at + 1] = char(v);
}
uint32_t U32(const std::string& d, size_t at) { return U16(d, at) << 16 | U16(d, at + 2); }

// A save is a head of 32 bytes and three pieces; the head has their sizes, two
// version numbers and at 24 the sum of all bytes after it. Seven garage robots:
// their data (752 bytes, a "used" flag at 30) and how they are drawn (a block
// of 1748 bytes with a sum of its own). The game checks all of that
// (sub_8214A028, sub_823C5678).
constexpr size_t kSaveHead = 32, kSaveSum = 24, kSaveSize = 34016;
constexpr size_t kRobots = 7, kRobot = 0x21B0, kRobotSize = 752, kRobotUsed = 30, kRobotWorn = 650;
constexpr size_t kBlock = 0x3780, kBlockSize = 1748, kBlockLooks = 0x2A0;
constexpr size_t kBlockSum = 1744, kBlockSumCopies[] = {12, 1740};

bool RobotUsed(const std::string& d, size_t robot) { return d[kRobot + robot * kRobotSize + kRobotUsed] != 0; }

uint32_t BlockSum(const std::string& d, size_t robot) {
  uint32_t sum = 0;
  for (size_t i = 0; i < kBlockSumCopies[1]; ++i)
    if (i < 12 || i >= 16) sum += uint8_t(d[kBlock + robot * kBlockSize + i]);
  return sum;
}

// Where a save has part ids (2026-12-31):
//  - what the player owns: 1000 records of 8 bytes from 0x9C, "slot, part id,
//    wear, 0", or FFFF FFFF 0 0 for an empty one;
//  - what a garage robot wears: ten records of 10 bytes, "place in that list,
//    slot, part id, wear, 0", the slots 1..10 in order;
//  - the parts add-ons have handed out already: up to 1000 "slot, part id"
//    from 0x751C, each once, then FFFFFFFF;
//  - how the worn parts are drawn: ten records of 100 bytes, "part id, slot
//    (one byte), 0, 00FFFF00", at 20 the colours the player picked (FFFFFFFF:
//    none), at 24 four colours, at 60 the first 24 bytes of the menu record.
constexpr size_t kOwned = 0x9C, kOwnedCount = 1000, kOwnedEnd = kOwned + kOwnedCount * 8;
constexpr size_t kGiven = 0x751C, kGivenCount = 1000;

bool KnownLayout(const std::string& d) {
  if (d.size() != kSaveSize) return false;
  for (size_t i = 0; i < kOwnedCount; ++i) {
    const uint32_t slot = U16(d, kOwned + i * 8);
    if ((slot < 1 || slot > 10) && slot != 0xFFFF) return false;
  }
  bool ended = false;
  for (size_t i = 0; i < kGivenCount; ++i) {
    const uint32_t entry = U32(d, kGiven + i * 4), slot = entry >> 16;
    if (entry == 0xFFFFFFFFu) ended = true;
    else if (ended || slot < 1 || slot > 10) return false;
  }
  return true;
}

struct Place {
  size_t at;     // of "slot, part id"
  enum { kWorn, kWornItem, kItem, kGift } what;   // on a robot, that part in the player's list, another part there, handed out
};

std::vector<Place> PartPlaces(const std::string& d) {
  std::vector<Place> out;
  if (!KnownLayout(d)) return out;
  std::set<size_t> worn;
  for (size_t robot = 0; robot < kRobots; ++robot) {
    if (!RobotUsed(d, robot)) continue;
    for (uint32_t k = 0; k < 10; ++k) {
      const size_t r = kRobot + robot * kRobotSize + kRobotWorn + k * 10;
      const uint32_t item = U16(d, r);
      if (item >= kOwnedCount || U16(d, r + 2) != k + 1) continue;   // nothing there
      out.push_back({r + 2, Place::kWorn});
      worn.insert(kOwned + item * 8u);
    }
  }
  for (size_t i = 0; i < kOwnedCount; ++i) {
    const size_t at = kOwned + i * 8;
    if (U16(d, at) != 0xFFFF) out.push_back({at, worn.count(at) ? Place::kWornItem : Place::kItem});
  }
  for (size_t i = 0; i < kGivenCount && U16(d, kGiven + i * 4) != 0xFFFF; ++i) out.push_back({kGiven + i * 4, Place::kGift});
  return out;
}

constexpr size_t kLookSize = 100, kLookPicked = 20, kLookPaint = 24, kLookShape = 60, kLookTextures = 72;

std::vector<size_t> LookPlaces(const std::string& d) {   // of the record for slot 1
  std::vector<size_t> out;
  for (size_t robot = 0; robot < kRobots; ++robot)
    if (RobotUsed(d, robot)) out.push_back(kBlock + robot * kBlockSize + kBlockLooks);
  return out;
}

}  // namespace

IdBook ReadIds(const fs::path& file) {
  IdBook book;
  std::ifstream in(file);
  for (std::string line; std::getline(in, line);) {
    std::istringstream ss(line);
    int id;
    std::string name;
    if (!(ss >> id) || !std::getline(ss, name)) continue;
    while (!name.empty() && std::isspace(uint8_t(name.front()))) name.erase(name.begin());
    while (!name.empty() && std::isspace(uint8_t(name.back()))) name.pop_back();
    if (!name.empty()) book[name] = id;
  }
  return book;
}

void WriteIds(const fs::path& file, const IdBook& book) {
  std::error_code ec;
  fs::create_directories(file.parent_path(), ec);
  std::ofstream out(file, std::ios::binary);
  for (const auto& [name, id] : book) out << id << ' ' << name << '\n';
  if (!out) REXLOG_WARN("[mods] cannot write {}", Utf8(file));
}

void AssignIds(IdBook& book, std::vector<IdItem>& items, int first, int last) {
  const int space = last - first + 1;
  auto good = [&](int id) { return id >= first && id <= last; };
  for (auto it = book.begin(); it != book.end();) it = good(it->second) ? std::next(it) : book.erase(it);

  std::map<int, const IdItem*> held;          // by a claim of this round
  std::map<std::string, uint32_t> homeless;   // entries that lost their number to a claim
  auto take = [&](IdItem& item, int id) {
    for (auto it = book.begin(); it != book.end();) {
      if (it->second == id && it->first != item.key) {
        homeless[it->first] = uint32_t(id - first);
        it = book.erase(it);
      } else {
        ++it;
      }
    }
    book[item.key] = id;
    held[id] = &item;
  };
  std::map<const IdItem*, MovedTo> plans;
  std::set<const IdItem*> avoid;   // wants another number than the one it has
  std::map<const IdItem*, int> left;
  for (IdItem& item : items) {
    if (item.folder.empty()) continue;
    const MovedTo plan = MovedId(item.folder);
    plans[&item] = plan;
    if (plan.what == MovedTo::kOwn) {   // back to what the author or its name says
      book.erase(item.key);
      SetMovedId(item.folder, {});
    } else if (plan.what == MovedTo::kFree) {
      const auto it = book.find(item.key);
      if (it != book.end()) left[&item] = it->second;
      book.erase(item.key);
    }
  }
  for (IdItem& item : items) {
    if (item.claim < 0 || !good(item.claim)) continue;
    const MovedTo::What what = plans.count(&item) ? plans[&item].what : MovedTo::kNone;
    if (what == MovedTo::kFree || what == MovedTo::kNumber) continue;   // moved away from it
    const auto other = held.find(item.claim);
    if (other != held.end()) {
      item.clash = other->second->key + " has the same id.";
      if (const auto it = book.find(item.key); it != book.end() && it->second == item.claim) book.erase(it);
      continue;
    }
    take(item, item.claim);
  }
  for (IdItem& item : items) {
    if (!plans.count(&item) || plans[&item].what != MovedTo::kNumber || !good(plans[&item].id)) continue;
    const int id = plans[&item].id;
    if (held.count(id)) book.erase(item.key);   // an author's claim now: another free one below
    else take(item, id);
  }

  std::set<int> used;
  for (const auto& [name, id] : book) used.insert(id);
  for (const auto& [item, id] : left) used.insert(id);        // "another number" means another
  for (const IdItem& item : items)
    if (good(item.claim)) used.insert(item.claim);            // left to those who ask for them
  auto free_from = [&](uint32_t start) {
    for (int k = 0; k < space; ++k) {
      const int id = first + int((start + uint32_t(k)) % uint32_t(space));
      if (used.insert(id).second) return id;
    }
    return -1;
  };
  for (IdItem& item : items) {
    const auto it = book.find(item.key);
    if (it != book.end()) {
      item.id = it->second;
    } else {
      item.id = free_from(item.start);
      if (item.id >= 0) book[item.key] = item.id;
    }
    homeless.erase(item.key);
    if (item.id >= 0 && plans.count(&item) && (plans[&item].what == MovedTo::kFree || plans[&item].what == MovedTo::kNumber))
      SetMovedId(item.folder, {MovedTo::kNumber, item.id});
  }
  for (const auto& [name, start] : homeless)
    if (const int id = free_from(start); id >= 0) book[name] = id;
}

int ChangeParts(std::string& save, const std::vector<PartChange>& changes, bool owned) {
  int count = 0;
  const std::vector<Place> places = PartPlaces(save);
  std::set<size_t> out;   // entries of a part that is no more, which nobody wears
  for (const Place& p : places) {
    const bool worn = p.what == Place::kWorn || p.what == Place::kWornItem;
    if (!worn && !owned) continue;
    for (const PartChange& c : changes) {
      if (U16(save, p.at) != c.slot || U16(save, p.at + 2) != c.from) continue;
      if (worn || c.look.shape.empty()) Put16(save, p.at + 2, c.to);
      else out.insert(p.at);
      ++count;
      break;
    }
  }
  if (places.empty()) return count;
  if (!out.empty()) {   // both lists close up; robots know their parts by the place in the first
    std::vector<uint32_t> now(kOwnedCount, 0xFFFF);
    std::string owns, given;
    for (size_t i = 0; i < kOwnedCount; ++i) {
      const size_t at = kOwned + i * 8;
      if (U16(save, at) == 0xFFFF || out.count(at)) continue;
      now[i] = uint32_t(owns.size() / 8);
      owns += save.substr(at, 8);
    }
    while (owns.size() < kOwnedCount * 8) owns += std::string("\xFF\xFF\xFF\xFF\0\0\0\0", 8);
    for (const Place& p : places) {
      if (p.what == Place::kWorn) Put16(save, p.at - 2, now[U16(save, p.at - 2)]);
      if (p.what == Place::kGift && !out.count(p.at)) given += save.substr(p.at, 4);
    }
    given.resize(kGivenCount * 4, char(0xFF));
    save.replace(kOwned, owns.size(), owns);
    save.replace(kGiven, given.size(), given);
  }
  for (const size_t looks : LookPlaces(save)) {
    for (size_t k = 0; k < 10; ++k) {
      const size_t r = looks + k * kLookSize;
      for (const PartChange& c : changes) {
        if (c.slot != k + 1 || U16(save, r) != c.from) continue;
        Put16(save, r, c.to);
        if (c.look.shape.size() == 24 && c.look.paint.size() == 16) {
          save.replace(r + kLookPicked, 4, 4, char(0xFF));
          save.replace(r + kLookPaint, 16, c.look.paint);
          save.replace(r + kLookShape, 24, c.look.shape);
        } else {
          for (size_t t = 0; t < 3; ++t)
            if (U16(save, r + kLookTextures + t * 2) == c.from) Put16(save, r + kLookTextures + t * 2, c.to);
        }
        ++count;
        break;
      }
    }
  }
  return count;
}

int CountParts(const std::string& save, const std::vector<uint32_t>& ids, bool owned) {
  if (!KnownLayout(save)) return -1;
  int count = 0;
  for (const Place& p : PartPlaces(save)) {
    const uint32_t slot = U16(save, p.at);
    count += (owned || p.what == Place::kWorn) && slot < ids.size() && U16(save, p.at + 2) == ids[slot];
  }
  return count;
}

std::vector<std::pair<uint32_t, uint32_t>> PartsOf(const std::string& save) {
  std::set<std::pair<uint32_t, uint32_t>> parts;
  for (const Place& p : PartPlaces(save)) parts.insert({U16(save, p.at), U16(save, p.at + 2)});
  return {parts.begin(), parts.end()};
}

int PaintParts(std::string& save, const std::vector<PartPaint>& paints) {
  int count = 0;
  if (!KnownLayout(save)) return count;
  for (const size_t looks : LookPlaces(save)) {
    for (const PartPaint& p : paints) {
      if (p.slot < 1 || p.slot > 10 || p.from.size() != 16 || p.to.size() != 16 || p.from == p.to) continue;
      const size_t r = looks + (p.slot - 1) * kLookSize;
      if (U16(save, r) != p.id || U32(save, r + kLookPicked) != 0xFFFFFFFFu || save.compare(r + kLookPaint, 16, p.from) != 0) continue;
      save.replace(r + kLookPaint, 16, p.to);
      ++count;
    }
  }
  return count;
}

int ChangeMoves(std::string& save, const std::map<uint32_t, uint32_t>& changes) {
  // The moves the player owns: "which arm, move" from 0x1FF0, up to 100, then
  // FFFF. A robot has eight equipped (four an arm) in its data and again in
  // the block it is drawn from. Everybody owns the first two of the game.
  constexpr size_t kMoves = 0x1FF0, kMovesCount = 100, kRobotMoves = 474, kBlockMoves = 0x252;
  constexpr uint32_t kStarter[] = {2751, 2811};
  if (save.size() != kSaveSize) return 0;
  int count = 0;
  std::string owns;
  for (size_t i = 0; i < kMovesCount && U16(save, kMoves + i * 4) != 0xFFFF; ++i) {
    std::string entry = save.substr(kMoves + i * 4, 4);
    if (const auto it = changes.find(U16(entry, 2)); it != changes.end()) {
      ++count;
      if (it->second == kMoveGone) continue;
      Put16(entry, 2, it->second);
    }
    owns += entry;
  }
  owns.resize(kMovesCount * 4, char(0xFF));
  save.replace(kMoves, owns.size(), owns);
  for (size_t robot = 0; robot < kRobots; ++robot) {
    if (!RobotUsed(save, robot)) continue;
    for (const size_t first : {kRobot + robot * kRobotSize + kRobotMoves, kBlock + robot * kBlockSize + kBlockMoves}) {
      for (size_t k = 0; k < 8; ++k) {
        const auto it = changes.find(U16(save, first + k * 2));
        if (it == changes.end()) continue;
        Put16(save, first + k * 2, it->second == kMoveGone ? kStarter[k / 4] : it->second);
        ++count;
      }
    }
  }
  return count;
}

bool SaveIsWhole(const std::string& save) {
  if (save.size() != kSaveSize || U32(save, 0) != 26416 || U32(save, 4) != 7540 || U32(save, 8) != 28 || U32(save, 12) != 33) return false;
  uint32_t sum = 0;
  for (size_t i = kSaveHead; i < save.size(); ++i) sum += uint8_t(save[i]);
  if (sum != U32(save, kSaveSum)) return false;
  for (size_t robot = 0; robot < kRobots; ++robot)
    if (RobotUsed(save, robot) && BlockSum(save, robot) != U32(save, kBlock + robot * kBlockSize + kBlockSum)) return false;
  return true;
}

void SignSave(std::string& save) {
  auto put = [&](size_t at, uint32_t v) {
    Put16(save, at, v >> 16);
    Put16(save, at + 2, v & 0xFFFF);
  };
  for (size_t robot = 0; robot < kRobots; ++robot) {
    if (!RobotUsed(save, robot)) continue;
    const size_t block = kBlock + robot * kBlockSize;
    const uint32_t sum = BlockSum(save, robot);
    put(block + kBlockSum, sum);
    for (const size_t copy : kBlockSumCopies) put(block + copy, sum);
  }
  uint32_t sum = 0;
  for (size_t i = kSaveHead; i < save.size(); ++i) sum += uint8_t(save[i]);
  put(kSaveSum, sum);
}

int EditSaves(const fs::path& root, const std::function<int(std::string&)>& change) {
  int edited = 0;
  std::error_code ec;
  char stamp[40];
  const std::time_t now = std::time(nullptr);
  std::strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", std::localtime(&now));
  for (const auto& profile : fs::directory_iterator(root, ec)) {
    const std::string name = Utf8(profile.path().filename());
    if (!profile.is_directory(ec) || name.size() != 16 || name == "0000000000000000" ||
        name.find_first_not_of("0123456789ABCDEFabcdef") != std::string::npos)
      continue;
    std::vector<fs::path> files;
    for (auto it = fs::recursive_directory_iterator(profile.path(), ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
      std::string file = Utf8(it->path().filename());
      std::transform(file.begin(), file.end(), file.begin(), [](char c) { return char(std::tolower(uint8_t(c))); });
      if (it->is_regular_file(ec) && file == "savedata.dat") files.push_back(it->path());
    }
    for (const fs::path& file : files) {
      std::string save;
      {
        std::ifstream in(file, std::ios::binary);
        save.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
      }
      if (!SaveIsWhole(save)) {   // not a layout we know: hands off
        REXLOG_WARN("[mods] {} has an unknown layout and is left as it is", Utf8(file));
        continue;
      }
      std::string made = save;
      if (change(made) <= 0 || made.size() != save.size()) continue;
      SignSave(made);
      const fs::path copy = root / "mods_backups" / stamp / fs::relative(file, root, ec);
      fs::create_directories(copy.parent_path(), ec);
      if (!fs::exists(copy, ec) && !fs::copy_file(file, copy, ec)) {
        REXLOG_WARN("[mods] no copy of {} could be made: it is left as it is", Utf8(file));
        continue;
      }
      const fs::path fresh = fs::path(file).concat(".new");
      {
        std::ofstream out(fresh, std::ios::binary);
        out.write(made.data(), std::streamsize(made.size()));
        out.close();
        if (!out) {
          fs::remove(fresh, ec);
          continue;
        }
      }
      fs::rename(fresh, file, ec);
      if (ec) {
        REXLOG_WARN("[mods] cannot replace {}", Utf8(file));
        fs::remove(fresh, ec);
        continue;
      }
      ++edited;
    }
  }
  return edited;
}

}  // namespace realsteel::mods
