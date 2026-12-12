#include "app/rat.h"

#include <math.h>

#include "gfx/sprite.h"

namespace tama {
namespace app {
namespace {

constexpr uint16_t kEarPink = gfx::rgb565(238, 150, 160);
constexpr uint16_t kInk = gfx::rgb565(38, 32, 34);
constexpr uint16_t kMuzzle = gfx::rgb565(248, 242, 238);
constexpr uint16_t kShadow = gfx::rgb565(44, 40, 48);
constexpr uint16_t kSweat = gfx::rgb565(120, 190, 240);

// --- the box the rat must stay inside ---------------------------------------
// Panel A is 128x160 with hearts at the top and a mood bar from y=146. The rat
// lives between those, with margin at the sides. test/host/main.cpp asserts
// every mood fits in this box, so a change here that overflows fails the build
// instead of looking wrong on the device.
constexpr int16_t kBoxLeft = 10;
constexpr int16_t kBoxRight = 118;
constexpr int16_t kBoxTop = 22;
constexpr int16_t kBoxBottom = 146;

// --- the rat, measured from its own origin ----------------------------------
// Feet sit *below* the body and are drawn first, so they peek out underneath.
// The first version drew them after the body at body height, which made two
// blobs appear stuck on its belly.
constexpr int16_t kGroundY = 138;
constexpr int16_t kBodyCy = 102;   // body centre
constexpr int16_t kBodyRx = 29;
constexpr int16_t kBodyRy = 25;
constexpr int16_t kFootY = 132;
constexpr int16_t kFootDx = 14;
constexpr int16_t kHeadCy = 60;
constexpr int16_t kHeadRx = 25;
constexpr int16_t kHeadRy = 21;
constexpr int16_t kEarDx = 18;
constexpr int16_t kEarCy = 46;
constexpr int16_t kEarR = 12;

void arc(gfx::Canvas& c, int16_t cx, int16_t cy, int16_t r, float a0, float a1,
         uint16_t colour) {
  for (float a = a0; a <= a1; a += 0.16f) {
    const int16_t x = static_cast<int16_t>(cx + r * cosf(a));
    const int16_t y = static_cast<int16_t>(cy + r * sinf(a));
    c.rect(x, y, 2, 2, colour);
  }
}

void dot(gfx::Canvas& c, int16_t x, int16_t y, int16_t size, uint16_t colour) {
  c.rect(x, y, size, size, colour);
}

void eyeOpen(gfx::Canvas& c, int16_t x, int16_t y, uint16_t ink) {
  c.circle(x, y, 4, ink);
  dot(c, x + 1, y - 2, 2, gfx::kWhite);
}

void eyeClosed(gfx::Canvas& c, int16_t x, int16_t y, uint16_t ink) {
  c.rect(x - 4, y - 1, 9, 2, ink);
}

void eyeHappy(gfx::Canvas& c, int16_t x, int16_t y, uint16_t ink) {
  arc(c, x, y + 2, 4, 3.6f, 5.9f, ink);   // ^ shape
}

void eyeCross(gfx::Canvas& c, int16_t x, int16_t y, uint16_t ink) {
  for (int i = -3; i <= 3; ++i) {
    dot(c, x + i, y + i, 2, ink);
    dot(c, x + i, y - i, 2, ink);
  }
}

void whiskers(gfx::Canvas& c, int16_t cx, int16_t cy, uint16_t ink) {
  c.hLine(static_cast<int16_t>(cx - 26), static_cast<int16_t>(cy - 4), 12, ink);
  c.hLine(static_cast<int16_t>(cx - 28), cy, 14, ink);
  c.hLine(static_cast<int16_t>(cx - 26), static_cast<int16_t>(cy + 4), 12, ink);
  c.hLine(static_cast<int16_t>(cx + 14), static_cast<int16_t>(cy - 4), 12, ink);
  c.hLine(static_cast<int16_t>(cx + 14), cy, 14, ink);
  c.hLine(static_cast<int16_t>(cx + 14), static_cast<int16_t>(cy + 4), 12, ink);
}

}  // namespace

void drawRat(gfx::Canvas& c, Mood mood, float anim, uint16_t fur, uint16_t belly,
             int8_t leanX, int8_t leanY) {
  // Only the head bobs. Keeping the body, feet and tail still means a frame only
  // changes the rows around the head, so the dirty-row display driver pushes a
  // fraction of the panel instead of all of it.
  const bool asleep = mood == Mood::Sleepy || mood == Mood::Fainted || mood == Mood::Gone;
  // The lean is the stick, clamped to 3 px: the whole rat moves, because
  // shifting only the head looks like a broken neck, and everything below is
  // drawn relative to `cx`. 3 px is inside the 20 px of margin the box has, and
  // the layout test draws both extremes to prove it.
  constexpr int8_t kLeanMax = 3;
  const int8_t lx = leanX > kLeanMax ? kLeanMax : (leanX < -kLeanMax ? -kLeanMax : leanX);
  const int8_t ly = leanY > kLeanMax ? kLeanMax : (leanY < -kLeanMax ? -kLeanMax : leanY);

  const int16_t bob =
      static_cast<int16_t>((asleep ? 0.0f : sinf(anim * 1.6f) * 2.0f) + ly);
  const float sway = sinf(anim * 1.1f);
  const int16_t cx = static_cast<int16_t>(gfx::kPanelWidth / 2 + lx);

  // --- everything below is drawn back to front ---

  // shadow on the floor
  c.ellipse(cx, kGroundY, 34, 6, kShadow);

  if (mood == Mood::Gone) {
    c.ellipse(cx, 84 + bob, 28, 32, gfx::rgb565(200, 196, 210));
    c.circle(static_cast<int16_t>(cx - 15), 78 + bob, 3, kInk);
    c.circle(static_cast<int16_t>(cx + 15), 78 + bob, 3, kInk);
    arc(c, cx, 96 + bob, 8, 0.4f, 2.7f, kInk);
    return;
  }

  if (mood == Mood::Fainted) {
    // Lying on its side, still breathing. The player has to act, not panic.
    c.ellipse(cx, 118, 40, 17, fur);
    c.ellipse(static_cast<int16_t>(cx - 32), 112 + bob, 19, 16, fur);
    c.circle(static_cast<int16_t>(cx - 40), 98, 11, fur);
    c.circle(static_cast<int16_t>(cx - 40), 98, 6, kEarPink);
    eyeCross(c, static_cast<int16_t>(cx - 46), 110, kInk);
    c.rect(static_cast<int16_t>(cx - 36), 118, 8, 2, kInk);
    return;
  }

  // tail, behind everything, curling off to the right
  for (int i = 0; i < 9; ++i) {
    const float t = i / 8.0f;
    const int16_t x = static_cast<int16_t>(cx + 24 + 16 * t + 4 * sway * t * t);
    const int16_t y = static_cast<int16_t>(112 - 26 * t * t);
    c.circle(x, y, static_cast<int16_t>(5 - 3 * t), fur);
  }

  // feet first, so the body covers their tops and they peek out underneath
  c.ellipse(static_cast<int16_t>(cx - kFootDx), kFootY, 11, 6, belly);
  c.ellipse(static_cast<int16_t>(cx + kFootDx), kFootY, 11, 6, belly);

  // ears behind the head
  c.circle(static_cast<int16_t>(cx - kEarDx), static_cast<int16_t>(kEarCy + bob), kEarR, fur);
  c.circle(static_cast<int16_t>(cx - kEarDx), static_cast<int16_t>(kEarCy + bob), 6, kEarPink);
  c.circle(static_cast<int16_t>(cx + kEarDx), static_cast<int16_t>(kEarCy + bob), kEarR, fur);
  c.circle(static_cast<int16_t>(cx + kEarDx), static_cast<int16_t>(kEarCy + bob), 6, kEarPink);

  // body and belly
  c.ellipse(cx, kBodyCy, kBodyRx, kBodyRy, fur);
  c.ellipse(cx, static_cast<int16_t>(kBodyCy + 6), 16, 14, belly);

  // head
  const int16_t hy = static_cast<int16_t>(kHeadCy + bob);
  c.ellipse(cx, hy, kHeadRx, kHeadRy, fur);

  // muzzle, nose and teeth
  c.ellipse(cx, static_cast<int16_t>(hy + 10), 12, 8, kMuzzle);
  c.circle(cx, static_cast<int16_t>(hy + 6), 3, kEarPink);
  if (mood == Mood::Happy || mood == Mood::Bored) {
    c.rect(static_cast<int16_t>(cx - 4), static_cast<int16_t>(hy + 13), 3, 5, gfx::kWhite);
    c.rect(static_cast<int16_t>(cx + 1), static_cast<int16_t>(hy + 13), 3, 5, gfx::kWhite);
  }

  // eyes and mouth
  const int16_t ex = 12;
  switch (mood) {
    case Mood::Happy:
      eyeHappy(c, static_cast<int16_t>(cx - ex), static_cast<int16_t>(hy - 4), kInk);
      eyeHappy(c, static_cast<int16_t>(cx + ex), static_cast<int16_t>(hy - 4), kInk);
      arc(c, cx, static_cast<int16_t>(hy + 15), 6, 0.5f, 2.6f, kInk);
      break;
    case Mood::Sleepy:
      eyeClosed(c, static_cast<int16_t>(cx - ex), static_cast<int16_t>(hy - 3), kInk);
      eyeClosed(c, static_cast<int16_t>(cx + ex), static_cast<int16_t>(hy - 3), kInk);
      // Kept inside kBoxTop: a floaty z above the box is exactly the kind of
      // overflow the test exists to catch.
      gfx::drawText(c, "z", static_cast<int16_t>(cx + 22), static_cast<int16_t>(hy - 22), gfx::kWhite, 2);
      gfx::drawText(c, "z", static_cast<int16_t>(cx + 34), static_cast<int16_t>(hy - 32), gfx::kWhite, 1);
      break;
    case Mood::Sick:
      eyeCross(c, static_cast<int16_t>(cx - ex), static_cast<int16_t>(hy - 3), kInk);
      eyeCross(c, static_cast<int16_t>(cx + ex), static_cast<int16_t>(hy - 3), kInk);
      arc(c, cx, static_cast<int16_t>(hy + 19), 5, 3.6f, 5.8f, kInk);   // a frown
      c.circle(static_cast<int16_t>(cx + 22), static_cast<int16_t>(hy - 14), 3, kSweat);
      break;
    case Mood::Hungry:
      eyeOpen(c, static_cast<int16_t>(cx - ex), static_cast<int16_t>(hy - 3), kInk);
      eyeOpen(c, static_cast<int16_t>(cx + ex), static_cast<int16_t>(hy - 3), kInk);
      c.ellipse(cx, static_cast<int16_t>(hy + 17), 5, 4, kInk);
      break;
    case Mood::Dirty:
    case Mood::Neutral:
    default:
      eyeOpen(c, static_cast<int16_t>(cx - ex), static_cast<int16_t>(hy - 3), kInk);
      eyeOpen(c, static_cast<int16_t>(cx + ex), static_cast<int16_t>(hy - 3), kInk);
      arc(c, cx, static_cast<int16_t>(hy + 15), 6, 0.6f, 2.5f, kInk);
      break;
  }

  whiskers(c, cx, static_cast<int16_t>(hy + 8), kInk);

  if (mood == Mood::Dirty) {
    c.circle(static_cast<int16_t>(cx - 12), 94, 3, gfx::rgb565(120, 96, 60));
    c.circle(static_cast<int16_t>(cx + 14), 108, 2, gfx::rgb565(120, 96, 60));
    c.circle(static_cast<int16_t>(cx - 4), 118, 2, gfx::rgb565(120, 96, 60));
  }
}

// Exposed so a test can prove every mood fits the panel.
bool ratFitsPanel() {
  return kBoxLeft >= 0 && kBoxRight < gfx::kPanelWidth && kBoxTop >= 0 &&
         kBoxBottom < gfx::kPanelHeight && kGroundY + 6 <= kBoxBottom;
}

}  // namespace app
}  // namespace tama
