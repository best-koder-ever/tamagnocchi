// The funeral and the yard, drawn from primitives like the rat.
//
// This file exists because the funeral was a screen of text: correct, and with
// no feeling in it at all. A pet toy's saddest moment should be a picture - a
// small headstone, a few flowers at its foot, the rat's ghost still hanging
// around - and the graveyard should look like one, not like a table of rows.
//
// Everything here stays inside the panel: the tests check the drawn ink against
// the edges, because an ellipse half a pixel too wide wraps onto the other side
// of the buffer and looks like a bug in the display driver.
#pragma once

#include <stdint.h>

#include "gfx/canvas.h"

namespace tama {
namespace app {

// Panel A at a funeral. `initial` is carved into the stone: at this size a whole
// name will not fit, and a single letter reads as a person, not as an error.
void drawFuneralScene(gfx::Canvas& c, float anim, char initial);

// Panel A in the graveyard: one small stone for each grave, oldest at the back.
void drawYardScene(gfx::Canvas& c, float anim, uint8_t stones);

// One flower, for panel B: the funeral's text panel gets a pair beside the
// epitaph so the two screens read as the same moment rather than as a picture and
// a form.
void drawFlower(gfx::Canvas& c, int16_t x, int16_t baseY, int16_t height);

// A 10x12 headstone, for a list row on panel B.
constexpr int16_t kStoneIconWidth = 10;
constexpr int16_t kStoneIconHeight = 12;
void drawStoneIcon(gfx::Canvas& c, int16_t x, int16_t y, uint16_t colour);

// The colours, exposed so a test can assert that the stone is lighter than the
// sky behind it. A headstone the same shade as the background is not art.
constexpr uint16_t kStoneLit = gfx::rgb565(206, 204, 218);
constexpr uint16_t kStoneEdge = gfx::rgb565(128, 126, 148);
constexpr uint16_t kStoneCarve = gfx::rgb565(58, 56, 72);
constexpr uint16_t kGrass = gfx::rgb565(96, 196, 118);
constexpr uint16_t kGrassDim = gfx::rgb565(58, 130, 76);
constexpr uint16_t kPetal = gfx::rgb565(255, 158, 190);
constexpr uint16_t kPollen = gfx::rgb565(255, 226, 120);
constexpr uint16_t kGhost = gfx::rgb565(236, 234, 248);
constexpr uint16_t kHalo = gfx::rgb565(255, 232, 150);
constexpr uint16_t kSparkle = gfx::rgb565(214, 226, 255);

}  // namespace app
}  // namespace tama
