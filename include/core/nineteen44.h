// Nineteen44: a vertical 1943-style shooter. Ported design of Simon Holmes'
// Nineteen44 (Arduboy, MIT): zeros and bombers fly down the screen, you keep
// three meters alive - fuel, health and ammunition - by flying over the power
// ups they drop, and shoot the rest. See docs/game-sources.md.
//
// The playfield is 14 tiles wide (112 px) with a 16 px instrument column on the
// right; the waves come from /tama/levels/nineteen44.lvl on the card, with the
// same table in flash as the fallback.
#pragma once

#include <cstdint>

#include "core/minigame.h"

namespace tama {

constexpr const char* kNineteen44LevelsPath = "/tama/levels/nineteen44.lvl";

Minigame* nineteen44Game();

}  // namespace tama
