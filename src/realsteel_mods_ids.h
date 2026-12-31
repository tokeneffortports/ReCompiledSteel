// realsteel - the numbers (ids) of mods, and what happens to saves when one changes.
//
// Every kind of mod has a row of numbers of its own. A mod may name its number
// ("id = N"); without one it comes from its name. Either way it is written down
// and stays. The Mods page can move a mod to another number or remove it: the
// saved robots that use it are changed with it (a copy of the save is kept).
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace realsteel::mods {

struct IdItem {
  std::string key;      // what it is written down as
  std::string folder;   // its folder's name; empty: not installed
  int claim = -1;       // the number its author gave it (absolute), -1: none
  uint32_t start = 0;   // else the search for a free one begins here (from its name)
  int id = -1;          // the answer; -1: no number left
  std::string clash;    // why it did not get the number it asked for
};

using IdBook = std::map<std::string, int>;   // key -> number

IdBook ReadIds(const std::filesystem::path& file);
void WriteIds(const std::filesystem::path& file, const IdBook& book);

// Gives every item its number between |first| and |last|: the authors' claims
// first, then the numbers the player moved a mod to, then what is written
// down, then a free one. An entry that is not installed and loses its number
// to a claim gets a free one too. |book| is read and changed.
void AssignIds(IdBook& book, std::vector<IdItem>& items, int first, int last);

// --- saves (SaveData.Dat, big-endian) ---
// How a part is drawn: a save keeps this for the parts its robot wears, and the
// game draws the robot from it alone.
struct PartLook {
  std::string shape;   // paint masks and textures: the first 24 bytes of the part's menu record, big-endian
  std::string paint;   // four colours of 4 bytes
};
struct PartChange {
  uint32_t slot, from, to;
  PartLook look;       // of |to|; empty: the same part under another number
};
// Parts that robots wear (and those very parts in the list of what the player
// owns); with |owned| every other mention too: a save that mentions a part the
// game does not have never finishes loading. A change to another part (one with
// a look) then takes the ones nobody wears out of the save.
// Returns how many places were changed. All changes at once: a swap works.
int ChangeParts(std::string& save, const std::vector<PartChange>& changes, bool owned);
// slot -> id: how many are worn (with |owned|: mentioned at all), -1: unknown layout
int CountParts(const std::string& save, const std::vector<uint32_t>& ids, bool owned = false);
// Every "slot, part id" a save mentions.
std::vector<std::pair<uint32_t, uint32_t>> PartsOf(const std::string& save);
// Worn parts that still have the colours |from| (the player did not paint
// them) get |to|.
struct PartPaint {
  uint32_t slot, id;
  std::string from, to;
};
int PaintParts(std::string& save, const std::vector<PartPaint>& paints);
// The tech moves robots have equipped: old number -> new, or kMoveGone: they
// get one every player has.
constexpr uint32_t kMoveGone = 0;
int ChangeMoves(std::string& save, const std::map<uint32_t, uint32_t>& changes);
bool SaveIsWhole(const std::string& save);   // a version we know, and its own check sums are right
void SignSave(std::string& save);

// Lets |change| edit every save below |root|; those it returns more than 0 for
// are written back, after a copy to mods_backups/<time>. Returns how many.
int EditSaves(const std::filesystem::path& root, const std::function<int(std::string&)>& change);

}  // namespace realsteel::mods
