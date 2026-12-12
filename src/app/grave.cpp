#include "app/grave.h"

#include <math.h>

#include "gfx/sprite.h"

namespace tama {
namespace app {
namespace {

constexpr uint16_t kSky = gfx::rgb565(16, 14, 20);
constexpr uint16_t kEarth = gfx::rgb565(74, 60, 52);
constexpr uint16_t kStoneBack = gfx::rgb565(132, 130, 152);

constexpr int16_t kGroundY = 138;       // where the funeral stone stands
constexpr int16_t kYardGroundY = 150;

// A five-petal flower on a stem. `baseY` is where the stem meets the ground, so
// a caller can stand a flower in front of something and have the stem end there
// instead of floating in the sky - which is what the first version did.
void flower(gfx::Canvas& c, int16_t x, int16_t baseY, int16_t height, uint16_t petal,
            uint16_t pollen) {
  const int16_t topY = static_cast<int16_t>(baseY - height);
  c.vLine(x, topY, height, kGrass);
  // a single-pixel leaf each side, low down, so it is a plant and not a lollipop
  c.rect(static_cast<int16_t>(x - 3), static_cast<int16_t>(baseY - height / 3), 3, 1, kGrassDim);
  c.rect(static_cast<int16_t>(x + 1), static_cast<int16_t>(baseY - height / 3 - 2), 3, 1,
         kGrassDim);

  c.circle(static_cast<int16_t>(x - 3), topY, 2, petal);
  c.circle(static_cast<int16_t>(x + 3), topY, 2, petal);
  c.circle(x, static_cast<int16_t>(topY - 3), 2, petal);
  c.circle(x, static_cast<int16_t>(topY + 3), 2, petal);
  c.circle(x, topY, 2, pollen);
}

// A sparkle: a plus sign that grows, then goes out for part of the cycle, which
// is enough to read as a twinkle without an animation system.
void sparkle(gfx::Canvas& c, int16_t x, int16_t y, float phase) {
  const float s = sinf(phase);
  if (s < 0.25f) return;
  const int16_t arm = s > 0.8f ? 2 : 1;
  c.rect(x, static_cast<int16_t>(y - arm), 1, static_cast<int16_t>(arm * 2 + 1), kSparkle);
  c.rect(static_cast<int16_t>(x - arm), y, static_cast<int16_t>(arm * 2 + 1), 1, kSparkle);
}

// A headstone: a body with a disc on top, which is rounder than anything plotted
// by hand and costs two calls. `height` is the straight part below the cap.
void headstone(gfx::Canvas& c, int16_t cx, int16_t top, int16_t halfWidth, int16_t height,
               uint16_t fill, uint16_t edge) {
  const int16_t left = static_cast<int16_t>(cx - halfWidth);
  const int16_t capY = static_cast<int16_t>(top + halfWidth);
  c.circle(cx, capY, halfWidth, fill);
  c.rect(left, capY, static_cast<int16_t>(halfWidth * 2), height, fill);
  // an edge on the two long sides only: a full outline reads as a sticker
  c.vLine(left, capY, height, edge);
  c.vLine(static_cast<int16_t>(left + halfWidth * 2 - 1), capY, height, edge);
}

// A line of grass with tufts standing on it.
void grassLine(gfx::Canvas& c, int16_t y) {
  c.hLine(0, y, gfx::kPanelWidth, kGrassDim);
  for (int16_t x = 5; x < gfx::kPanelWidth; x += 13) {
    c.vLine(x, static_cast<int16_t>(y - 3), 3, kGrass);
    c.vLine(static_cast<int16_t>(x + 5), static_cast<int16_t>(y - 2), 2, kGrassDim);
  }
}

// The rat's ghost: a small body with a wavy hem, two eyes, a mouth and a halo.
// Drawn around `cy`, which the caller bobs.
void ghostShape(gfx::Canvas& c, int16_t cx, int16_t cy) {
  c.ellipse(cx, cy, 13, 15, kGhost);
  // the hem: overlapping tabs along the bottom edge, so it reads as a sheet and
  // not as a balloon
  for (int16_t i = -8; i <= 8; i += 8) {
    c.ellipse(static_cast<int16_t>(cx + i), static_cast<int16_t>(cy + 14), 4, 2, kGhost);
  }
  c.circle(static_cast<int16_t>(cx - 5), static_cast<int16_t>(cy - 3), 2, kStoneCarve);
  c.circle(static_cast<int16_t>(cx + 5), static_cast<int16_t>(cy - 3), 2, kStoneCarve);
  c.rect(static_cast<int16_t>(cx - 2), static_cast<int16_t>(cy + 3), 5, 1, kStoneCarve);
  c.ellipse(cx, static_cast<int16_t>(cy - 18), 7, 2, kHalo);
}

}  // namespace

void drawFlower(gfx::Canvas& c, int16_t x, int16_t baseY, int16_t height) {
  flower(c, x, baseY, height, kPetal, kPollen);
}

void drawStoneIcon(gfx::Canvas& c, int16_t x, int16_t y, uint16_t colour) {
  c.rect(x, static_cast<int16_t>(y + 4), kStoneIconWidth, static_cast<int16_t>(kStoneIconHeight - 4),
         colour);
  c.rect(static_cast<int16_t>(x + 2), y, static_cast<int16_t>(kStoneIconWidth - 4), 4, colour);
  c.rect(static_cast<int16_t>(x + 2), static_cast<int16_t>(y + 5), 1, 3, kStoneCarve);
  c.rect(static_cast<int16_t>(x + 5), static_cast<int16_t>(y + 5), 1, 3, kStoneCarve);
}

void drawFuneralScene(gfx::Canvas& c, float anim, char initial) {
  c.fill(kSky);

  // The ghost first, so the stone overlaps its hem if the two ever grow into
  // each other: the living world in front, which is the right way round.
  const int16_t bob = static_cast<int16_t>(sinf(anim * 1.6f) * 2.0f);
  ghostShape(c, 64, static_cast<int16_t>(38 + bob));
  sparkle(c, 34, static_cast<int16_t>(28 + bob), anim * 2.1f);
  sparkle(c, 94, static_cast<int16_t>(44 + bob), anim * 2.1f + 2.4f);

  grassLine(c, kGroundY);

  // The stone: a little left of centre, with flowers leaning in from the right.
  // Dead centre looked like a diagram.
  constexpr int16_t kCx = 58;
  constexpr int16_t kTop = 82;
  constexpr int16_t kHalf = 23;

  // A low mound of earth, so the stone is standing on something. Narrow, or it
  // reads as a band across the panel rather than as a grave.
  c.ellipse(kCx, kGroundY, 30, 4, kEarth);
  headstone(c, kCx, kTop, kHalf, static_cast<int16_t>(kGroundY - kTop - kHalf), kStoneLit,
            kStoneEdge);

  // An inset line, the way real headstones have one. Without it the stone is a
  // blank grey slab and the whole picture looks unbuilt. It starts below the cap,
  // because a chord across the round top reads as a mistake.
  constexpr int16_t kPanelTop = kTop + kHalf + 2;
  c.frameRect(static_cast<int16_t>(kCx - kHalf + 4), kPanelTop,
              static_cast<int16_t>(kHalf * 2 - 8),
              static_cast<int16_t>(kGroundY - kPanelTop - 3), kStoneEdge);

  // A carved letter instead of a name: a full name at this size is three
  // unreadable rows, and one letter reads as someone.
  char letter[2] = {initial == '\0' ? '?' : initial, '\0'};
  gfx::drawTextCentred(c, letter, kCx, static_cast<int16_t>(kPanelTop + 5), kStoneCarve, 3);

  // Flowers at the foot, bases on the ground line so they stand rather than
  // float. The nearest one is lower, which gives depth without a second ground.
  flower(c, 20, kGroundY, 20, kPetal, kPollen);
  flower(c, 34, kGroundY, 13, kPetal, kPollen);
  flower(c, 92, kGroundY, 17, kPetal, kPollen);
  flower(c, 108, kGroundY, 11, kPetal, kPollen);
  flower(c, 74, static_cast<int16_t>(kGroundY + 12), 15, kPetal, kPollen);
}

void drawYardScene(gfx::Canvas& c, float anim, uint8_t stones) {
  c.fill(kSky);
  grassLine(c, kYardGroundY);

  constexpr uint8_t kCols = 6;
  constexpr uint8_t kFront = 6;   // how many the front row holds

  // The front row fills first. Filling the back row first left three graves
  // looking like three distant dots with an empty field in front of them.
  const uint8_t frontCount = stones < kFront ? stones : kFront;
  const uint8_t backCount = stones > kFront ? static_cast<uint8_t>(stones - kFront) : 0;

  for (uint8_t col = 0; col < kCols && col < backCount; ++col) {
    const int16_t x = static_cast<int16_t>(15 + col * 21);
    headstone(c, x, 64, 6, 20, kStoneBack, kStoneEdge);
  }

  for (uint8_t col = 0; col < kCols && col < frontCount; ++col) {
    const int16_t x = static_cast<int16_t>(11 + col * 21);
    headstone(c, x, 110, 9, static_cast<int16_t>(kYardGroundY - 110 - 9), kStoneLit, kStoneEdge);
    // a small carved mark, so the near stones are not blank slabs
    c.rect(static_cast<int16_t>(x - 1), 124, 3, 1, kStoneCarve);
    c.rect(x, 122, 1, 5, kStoneCarve);
  }

  // Flowers in front of the stones, and one that sways: a graveyard where
  // nothing moves is a screenshot.
  flower(c, 30, kYardGroundY, 12, kPetal, kPollen);
  flower(c, 70, kYardGroundY, 9, kPetal, kPollen);
  const int16_t sway = static_cast<int16_t>(sinf(anim * 1.4f) * 2.0f);
  flower(c, static_cast<int16_t>(104 + sway), kYardGroundY, 14, kPetal, kPollen);

  if (stones == 0) {
    // An empty field with grass and flowers still looks like somewhere. Say it
    // anyway, because "nothing here yet" is different from "broken".
    gfx::drawTextCentred(c, "no stones", 64, 40, gfx::rgb565(206, 206, 220), 2);
    flower(c, 64, kYardGroundY, 16, kPetal, kPollen);
  }
}

}  // namespace app
}  // namespace tama
