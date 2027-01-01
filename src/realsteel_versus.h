#pragma once
// Additions to the local multiplayer robot select (2026-12-30): "Equalise"
// brings every robot to about the same battle rating while each keeps its own
// character. Off unless a player turns it on (Y on that screen, or the
// settings page). See realsteel_versus.cpp.

#include <cstdint>

struct PPCContext;

namespace realsteel::versus {

// In local multiplayer: its robot select, and the fights started there.
bool LocalMultiplayer();

// Robots are worked out equalised now: the option is on, in local multiplayer
// (its robot select and the fights started there; never career or online).
bool Equalising();

// Battle rating a robot of |rating| gets.
double EqualRating(double rating);

// The figures a rating is made of, as in the totals block (out + 968).
struct Figures {
  double hp, power, attack, defense;
  int mobility, movement, punch, resilience, damage_recovery, power_recovery;
};
// |f| (whose rating is |rating|) brought to EqualRating(rating).
Figures EqualFigures(const Figures& f, double rating, uint8_t* base);
// |f| (whose rating is |rating|) as strong as a league asks for, over 100 percent.
Figures StrongFigures(const Figures& f, double rating, int percent, uint8_t* base);

// Once per pad read of player |user| (0 or 1): the option's button.
void Pad(PPCContext& ctx, uint8_t* base, uint32_t user, uint16_t buttons);

// The game asked for a robot's figure (the robot select does, every frame).
void FigureShown();

// The game looked up UI string |id| (return address |caller|).
void TextLookup(uint32_t id, uint32_t caller);

}  // namespace realsteel::versus
