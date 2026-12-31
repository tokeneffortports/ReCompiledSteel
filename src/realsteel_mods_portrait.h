// realsteel - character-select pictures of mod fighters: the author's
// icon.png, or a picture drawn from the robot's own parts, in the game's
// frames.
#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace realsteel::mods {

// A robot's finished part files: slot (1..7) -> the model, its colour and
// its glow picture as the game reads them (the last may be empty).
struct PartFiles {
  std::vector<uint8_t> model, colour, glow;
};

// The three select pictures ("0000" player 1, "0001" player 2, "0002" large).
// icon: a PNG to use, or an empty path for a picture of the parts.
// lights: the colour of the glow, 0xRRGGBB.
// Throws std::runtime_error with a message for the log.
std::map<std::string, std::vector<uint8_t>> MakePortrait(const std::filesystem::path& game_icons, const std::filesystem::path& icon,
                                                         const std::map<int, PartFiles>& parts, uint32_t lights);

}  // namespace realsteel::mods
