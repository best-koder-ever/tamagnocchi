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
void drawRat(gfx::Canvas& c, Mood mood, float anim, uint16_t fur, uint16_t belly);

}  // namespace app
}  // namespace tama
