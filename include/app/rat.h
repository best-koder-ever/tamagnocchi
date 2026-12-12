// The rat, drawn from primitives rather than baked sprites so expressions and
// moods can change without new art. Panel A is 128x160 portrait, Z down.
#pragma once

#include <stdint.h>

#include "core/pet.h"
#include "gfx/canvas.h"

namespace tama {
namespace app {

// `anim` is a free-running seconds counter; the rat idles, blinks and sways
// from it. `tint` recolours the fur for shop items and themes. Draws centred on
// x=64 with its feet near y=134.
// `lean` is the stick, roughly -2..2 pixels: during a game the rat leans the way
// you steer, which is the difference between a pet watching you play and a pet
// you are playing with. It is bounded so its ink stays inside the box the layout
// test enforces.
void drawRat(gfx::Canvas& c, Mood mood, float anim, uint16_t fur, uint16_t belly,
             int8_t leanX = 0, int8_t leanY = 0);

// The box the rat is designed to fit inside, for the tests.
constexpr int16_t kRatBoxLeft = 10;
constexpr int16_t kRatBoxRight = 118;
constexpr int16_t kRatBoxTop = 22;
constexpr int16_t kRatBoxBottom = 146;

// True when the design constants above are internally consistent. A test also
// checks the drawn result, which is what actually matters.
bool ratFitsPanel();

}  // namespace app
}  // namespace tama
