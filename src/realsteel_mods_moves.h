// realsteel - new tech moves from mod folders (2026-12-31).
//
// A move folder holds only its creator's own files: move.txt and, unless the
// move reuses one of the game's animations, animation.txt (written by the
// Blender kit), see docs/moves.md. Nothing is written to disk for the game:
// the move is added to the game's tables in memory while they load, so no
// add-on package is involved, saves only remember the moves a robot has
// equipped, and a save made with a move still loads without it (the game puts
// one of its own moves in its place).
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include <rex/rex_app.h>

struct PPCContext;

namespace realsteel::mods {

// Reads the moves found in |places| (folders of mod folders). Never throws;
// problems end in Notices().
void InstallMoves(const rex::PathConfig& paths, const std::vector<std::filesystem::path>& places);

// The game installed a motion bank / an event bank (realsteel_robots.cpp):
// ours follows in a slot of its own.
void MotionBankInstalled(PPCContext& ctx, uint8_t* base, uint32_t manager, uint32_t data, uint32_t slot);
void EventBankInstalled(PPCContext& ctx, uint8_t* base, uint32_t manager, uint32_t data, uint32_t slot);

// How fast the move plays that a robot is in; |owner| runs its scripts.
float MoveSpeed(uint8_t* base, uint32_t owner);

// What a player on this device holds down, whichever pad (the game's thread).
void MovesListed(uint32_t count);   // how many tech moves the game has now
void PadSeen(uint16_t buttons);

// The number of a tech move, a mod's or the game's own, by name (upper case)
// or number; 0: there is none like that now.
uint32_t MoveNumber(PPCContext& ctx, uint8_t* base, const std::string& name);

// --realsteel_try_moves; called often, does nothing without it.
void TryMovesNow(uint8_t* base);

}  // namespace realsteel::mods
