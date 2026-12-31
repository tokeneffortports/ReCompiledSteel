// Arenas added by mods. Local multiplayer only: the game's own list of
// stages, its unlocks and the saves never see them.
#pragma once

#include <cstdint>
#include <vector>

struct PPCContext;

namespace realsteel::arenas {

// File slots the game knows (GAME:\PAC\BG\BG11.PAC..BG19.PAC) and never uses.
inline constexpr int kFirstStage = 11;
inline constexpr int kLastStage = 19;

bool IsModStage(uint32_t id);

// The arenas made at start-up, in the order they are offered. |signs|: their
// names are in the signs the game loads (pac/bg/arenas.pac).
void SetInstalled(std::vector<int> stages, bool signs);

// The stage of the match (a guest thread).
int CurrentStage(PPCContext& ctx, uint8_t* base);

}  // namespace realsteel::arenas
