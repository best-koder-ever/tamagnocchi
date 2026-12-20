// Millipe: a centipede on a mushroom bed. A port of the design of Dreamer2345's
// Millipe (Arduboy, Centipede-clone; see docs/game-sources.md for why it is a
// design port and not a code port) onto the 128x160 portrait panel: the player
// walks the left edge, shoots across the field, and the centipede snakes down
// through the mushrooms and comes back on the right side costing a health pip
// when it gets through.
//
// The wave table is a content pack: /tama/levels/centipede.lvl on the card, with
// the same text in flash as the fallback.
#pragma once

#include <cstdint>

#include "core/minigame.h"

namespace tama {

constexpr const char* kMillipeLevelsPath = "/tama/levels/centipede.lvl";

// The one Millipe instance, registered in minigame.cpp like every other game.
Minigame* millipeGame();

}  // namespace tama
