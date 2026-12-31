// The sound of a move mod's impact, mixed into the game's own (any thread).
#pragma once

#include <cstdint>

namespace realsteel::move_sound {
// The fight sounds dull and far away, with a crackle, for this long from now.
void Hush(uint32_t milliseconds);
// A deep blow (0 to 1); ends the hush.
void Blow(float strength);
}  // namespace realsteel::move_sound
