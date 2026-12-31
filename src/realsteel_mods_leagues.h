// realsteel - leagues of the mods: "league.txt" in a mod's folder
// (docs/leagues.md). They take the places the game keeps for downloaded
// stages: 1 to 3 are the add-ons', 4 to 9 are free.
#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace realsteel::mods {

constexpr int kFirstLeagueStage = 4, kLastLeagueStage = 9;
// The game's stage record of downloaded stage |stage|.
constexpr int StageRecord(int stage) { return 5 + stage; }

struct Opponent {
  std::string name;
  int strength = 100;   // percent
  int robot = -1;       // its index, once it is known
};
struct League {
  std::string name, key, folder;
  std::string arena;             // a mod's arena by name, or empty
  int venue = 0;                 // the game's own: 1 Underworld, 2 WRB; 0: not said
  int prize = 60000;
  int stage = -1;
  std::vector<Opponent> opponents;   // four, the first fight first
};

// Reads the leagues and gives them their stages. |taken|: stages that other
// mods fill already, with what they are called. Saves whose progress in a
// stage belongs to another league start it again.
std::vector<League> ReadLeagues(const std::vector<std::filesystem::path>& places, const std::filesystem::path& user,
                                const std::map<int, std::string>& taken);
// The installed ones, for the questions below.
void SetLeagues(const std::vector<League>& leagues);
// How strong this robot is as an opponent in a stage record, in percent.
int OpponentStrength(int record, int robot);
// A mod's arena has this number.
void LeagueArenaIs(const std::string& name, int stage);
// Where a stage record's fights are: a mod arena's number, or 0 (as the record says).
int LeagueArena(int record);

}  // namespace realsteel::mods
