// realsteel - the list of installed mods, and which of them are switched off.
//
// One list for robots, arenas and moves: the loaders ask ModOff() before they
// read a folder, and the Mods tab of the settings page shows ModList(). What
// is off is kept by folder name in mods_off.txt in the user data folder;
// changes count from the next start, because the loaders run before the game.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace realsteel::mods {

struct ModEntry {
  std::string folder;       // its folder's name: what it is switched off by
  std::string name, kind;   // kind: Robot (a ready-made fighter), Parts, Move, Arena or "" (not a mod)
  std::string about;        // author, version
  std::string problem;      // why it was not loaded
  bool on = true;           // from the next start
  bool was_on = true;       // in this session
  int id = -1;              // its number as mod authors write it, -1: none (not loaded)
  std::string clash;        // it did not get the number it asks for
  bool parts = false;       // saved robots can wear its parts
  int fighter = -1;         // parts that are a fighter too: its number in character select
  std::string fighter_clash;
  bool moved = false;       // the player gave it another number
  bool gone = false;        // no folder any more, but saved robots wear its parts
};

// What happens to a mod at the next start (the row on the Mods page).
enum class ModPlan { kOff, kOn, kNewId, kOwnId, kRemove };
ModPlan PlanOf(const ModEntry& mod);
std::vector<ModPlan> PlansFor(const ModEntry& mod);   // those that make sense for it
void SetPlan(const std::string& folder, ModPlan plan);

// A number the player gave a mod (mods_moved.txt).
struct MovedTo {
  enum What { kNone, kNumber, kFree, kOwn } what = kNone;   // kFree: any free one, kOwn: back to the author's
  int id = -1;
};
MovedTo MovedId(const std::string& folder);
void SetMovedId(const std::string& folder, const MovedTo& to);

// The loaders tell which number a mod got: |names| = its folder or key.
void SetModNumber(const std::string& name, int id, const std::string& clash);
void SetFighterNumber(const std::string& name, int id, const std::string& clash);
// Names (upper case, as in the registries) of the mods the player removed.
std::vector<std::string> RemovedMods();
// A removed folder whose parts saved robots still wear: a row of its own.
void AddGoneMod(const std::string& name, int id, int robots);

// Reads the folders and mods_off.txt. Call before the loaders.
void ReadModList(const std::vector<std::filesystem::path>& places, const std::filesystem::path& user_folder);

// True for a mod folder that is switched off in this session.
bool ModOff(const std::filesystem::path& folder);

// Any thread.
std::vector<ModEntry> ModList();
bool ModsOn();                                        // the switch for all of them
void SwitchMods(bool on);
void SwitchMod(const std::string& folder, bool on);
bool ModChangesWait();                                // a restart is needed

}  // namespace realsteel::mods
