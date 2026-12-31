#pragma once
// The game's own UI text by string id (2026-10-12): every label, value, help
// line and title the game draws comes from its string manager
// (sub_82083638: id -> text). Menus look labels and titles up once when a
// screen opens; ON/OFF values every frame. Overrides set here are returned instead, so
// our settings can appear in the game's own menus.

#include <cstdint>
#include <string>

struct PPCContext;

namespace realsteel::ui_text {

// Text for |id| from now on (any thread). Empty |text| is a valid override.
void Set(uint32_t id, const std::string& text);
// What the game shows for |id| now, in upper case (the game's thread).
std::string Get(PPCContext& ctx, uint8_t* base, uint32_t id);
// Back to the game's own text.
void Clear(uint32_t id);
// Ids [first, first + count) always come from our slots (the game's own text
// copied in when there is no override), so a screen that looked them up
// before any override existed still follows later Set calls.
void Pin(uint32_t first, uint32_t count);

// Stage record of the last choice in a stage menu (0-4 the game's, 6-14
// downloaded stages 1-9), -1: none yet.
int ChosenStage();

}  // namespace realsteel::ui_text
