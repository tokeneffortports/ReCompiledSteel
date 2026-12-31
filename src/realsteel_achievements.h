// Achievements of the mods, next to the game's: "achievements.txt" in any
// mod's folder (docs/achievements.md). Unlocks and progress are kept in the
// user folder, apart from the game's own.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

struct PPCContext;

namespace realsteel::achievements {
struct Own {
  std::string label, description;
  bool unlocked = false;
  int done = 0, wanted = 1;   // how often already, how often it takes
};
void Load(const std::filesystem::path& user_folder, const std::vector<std::filesystem::path>& places);
std::vector<Own> List();
std::vector<std::string> TakeNew();   // unlocked since the last call, for the pop-up

// What the loaders call their things, for "with", "against" and "arena".
void NameParts(int id, const std::string& name);
void NameArena(int stage, const std::string& name);

// In a fight (the game's threads). The player's own robot only.
void FightFrame(PPCContext& ctx, uint8_t* base, uint32_t fighter);
void MoveLanded(PPCContext& ctx, uint8_t* base, uint32_t fighter, const std::string& move, int in_a_row);
void PartsWorn(uint32_t fighter, uint32_t body);
}  // namespace realsteel::achievements
