// Aurora and Calvin, drawn from primitives.
//
// No sprite sheets. The whole joke of this game is squash-and-stretch - a head
// that inflates on impact, a body that folds, hair that explodes - and a drawn
// ellipse does that with one number where a sprite sheet needs a frame per stage.
// It also costs no RAM.
//
// Both characters are laid out from their feet up, so the caller decides where
// they stand and how high they are off the floor, and everything else follows.
#pragma once

#include <stdint.h>

#include "app/fight.h"     // Foe, Sis
#include "gfx/canvas.h"

namespace tama {
namespace app {

// How tall each of them stands, feet to hair, so the layout and the hit test
// agree on one number.
constexpr int16_t kAuroraHeight = 48;
constexpr int16_t kCalvinHeight = 39;

// Where the middle of each head sits above their feet. The portrait function
// needs it to put the face in the middle of its box whatever the scale, and the
// test that keeps a portrait inside its box needs the same number.
constexpr float kAuroraHead = 40.0f;
constexpr float kCalvinHead = 27.0f;
constexpr int16_t kFighterWidth = 26;

struct AuroraPose {
  int16_t cx = 64;
  int16_t feetY = 132;
  Sis mood = Sis::Focused;
  float anim = 0.0f;
  int8_t punchReach = 0;    // 0..12: how far the attacking arm is thrown out
  bool ducking = false;
  bool midAir = false;
  bool victory = false;
  int8_t lean = 0;          // -2..2, leaning into a punch
  float scale = 1.0f;       // 1 = 44 px tall; the arena uses 1.3, a portrait 1.7
  int8_t facing = 1;        // +1 looks right, -1 looks left: she turns to face him
};

struct CalvinPose {
  int16_t cx = 64;
  int16_t feetY = 132;
  Foe mood = Foe::Smirk;
  float anim = 0.0f;
  float headScale = 1.0f;   // 1 = normal, 1.6 = a head full of surprise
  float squash = 1.0f;      // >1 = squashed flat, <1 = stretched tall
  int8_t lean = 0;
  // The punch: 0 = arm at his side, 1..14 = a rubber arm thrown out in front of
  // him with a fist on the end. `windup` is the cocked-back telegraph.
  int8_t punchReach = 0;
  bool windup = false;
  bool midAir = false;
  bool lyingDown = false;   // flat on his back, for the fly-back
  float scale = 1.0f;       // 1 = 34 px tall; the arena uses 1.3, a portrait 1.9
  int8_t facing = -1;       // he starts looking left, at his sister
};

void drawAurora(gfx::Canvas& c, const AuroraPose& pose);
void drawCalvin(gfx::Canvas& c, const CalvinPose& pose);

// The portraits for panel B: 40 px wide, cropped to the head and shoulders, with
// the expression the fighter is wearing right now. Two panels showing the same
// match has to mean the same face on both.
void drawAuroraPortrait(gfx::Canvas& c, int16_t x, int16_t y, Sis mood, float anim);
void drawCalvinPortrait(gfx::Canvas& c, int16_t x, int16_t y, Foe mood, float anim);

// The colours, exposed so the tests can insist that faces stay lighter than the
// fill behind them and that nothing is drawn in a colour that vanishes.
// Aurora from her photo: long straight brown hair with a fringe, fair rosy skin,
// a light-pink top with white trim, and the navy of the backpack straps as her
// cropped jacket. Her browns sit right next to Calvin's (kCalvinHair) - brother
// and sister, not two different families.
constexpr uint16_t kSkin = gfx::rgb565(240, 198, 176);
constexpr uint16_t kSkinShade = gfx::rgb565(214, 164, 142);
constexpr uint16_t kHairAurora = gfx::rgb565(146, 104, 78);
constexpr uint16_t kHairAuroraLit = gfx::rgb565(194, 150, 116);
constexpr uint16_t kDress = gfx::rgb565(246, 170, 214);
constexpr uint16_t kDressTrim = gfx::rgb565(255, 236, 244);
constexpr uint16_t kShoe = gfx::rgb565(230, 232, 245);
constexpr uint16_t kJacket = gfx::rgb565(72, 76, 114);   // the navy of her backpack straps
constexpr uint16_t kOutline = gfx::rgb565(38, 30, 46);   // the ink every body part is drawn with
constexpr uint16_t kBlush = gfx::rgb565(255, 150, 170);
constexpr uint16_t kAuroraEye = gfx::rgb565(74, 52, 46);

// Calvin is drawn from his photo: a dark-brown crop with a floppy fringe brushed
// across his forehead, brown eyes, and the white shorts he is wearing. Skin is
// his sister's (kSkin), not the tan in the photo - that read too dark on the
// panel. His palette shares her family of browns rather than one swatch.
// Same skin as his sister (kSkin), by request: the tan in his photo read too
// dark on the panel.
constexpr uint16_t kCalvinSkin = gfx::rgb565(240, 198, 176);
constexpr uint16_t kCalvinSkinShade = gfx::rgb565(214, 164, 142);
constexpr uint16_t kCalvinHair = gfx::rgb565(136, 88, 58);
constexpr uint16_t kCalvinHairLit = gfx::rgb565(184, 128, 80);
constexpr uint16_t kCalvinEye = gfx::rgb565(74, 44, 30);
constexpr uint16_t kCalvinShorts = gfx::rgb565(232, 230, 236);

}  // namespace app
}  // namespace tama
