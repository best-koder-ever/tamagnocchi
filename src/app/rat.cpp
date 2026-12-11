#include "app/rat.h"
#include "gfx/sprite.h"

#include <math.h>

namespace tama {
namespace app {
namespace {

constexpr uint16_t kEarPink = gfx::rgb565(238, 150, 160);
constexpr uint16_t kInk = gfx::rgb565(38, 32, 34);
constexpr uint16_t kMuzzle = gfx::rgb565(248, 242, 238);
constexpr uint16_t kShadow = gfx::rgb565(44, 40, 48);
constexpr uint16_t kSweat = gfx::rgb565(120, 190, 240);

// A dotted arc: enough to read as an expression at 128 px without needing
// stroked paths.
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

void whiskers(gfx::Canvas& c, int16_t x, uint16_t ink) {
  c.hLine(x - 26, 70, 12, ink);
  c.hLine(x - 28, 75, 14, ink);
  c.hLine(x - 26, 80, 12, ink);
  c.hLine(x + 15, 70, 12, ink);
  c.hLine(x + 15, 75, 14, ink);
  c.hLine(x + 15, 80, 12, ink);
}

void tail(gfx::Canvas& c, float sway, uint16_t fur) {
  for (int i = 0; i < 9; ++i) {
    const float t = i / 8.0f;
    const int16_t x = static_cast<int16_t>(88 + 18 * t + 5 * sway * t * t);
    const int16_t y = static_cast<int16_t>(118 - 26 * t * t);
    c.circle(x, y, static_cast<int16_t>(5 - 3 * t), fur);
  }
}

}  // namespace

void drawRat(gfx::Canvas& c, Mood mood, float anim, uint16_t fur, uint16_t belly) {
  const bool asleep = mood == Mood::Sleepy || mood == Mood::Fainted || mood == Mood::Gone;
  const float breathe = asleep ? 0.6f : 1.0f;
  const int16_t bob = static_cast<int16_t>(sinf(anim * 1.6f) * 1.5f * breathe);
  const float sway = sinf(anim * 1.1f);

  // on the floor
  c.ellipse(64, 136, 40, 7, kShadow);

  if (mood == Mood::Gone) {
    // A wisp, eyes closed, fading upward. Not scary: the pet is recoverable.
    c.ellipse(64, 84 + bob, 30, 34, gfx::rgb565(200, 196, 210));
    c.circle(48, 78 + bob, 3, kInk);
    c.circle(80, 78 + bob, 3, kInk);
    arc(c, 64, 96 + bob, 8, 0.4f, 2.7f, kInk);
    return;
  }

  if (mood == Mood::Fainted) {
    // Lying on its side, still breathing. The player has to act, not panic.
    c.ellipse(64, 118, 42, 18, fur);
    c.ellipse(30, 112 + bob, 20, 17, fur);
    c.circle(22, 98, 12, fur);
    c.circle(22, 98, 6, kEarPink);
    eyeCross(c, 16, 110, kInk);
    c.rect(26, 118, 8, 2, kInk);
    tail(c, sway * 0.3f, fur);
    return;
  }

  tail(c, sway, fur);
  c.ellipse(64, 104 + bob, 34, 30, fur);
  c.ellipse(64, 113 + bob, 20, 16, belly);

  // feet
  c.ellipse(46, 130, 11, 6, belly);
  c.ellipse(82, 130, 11, 6, belly);

  // head
  const int16_t hx = 64;
  const int16_t hy = static_cast<int16_t>(62 + bob);
  c.circle(40, 38 + bob, 13, fur);
  c.circle(40, 38 + bob, 7, kEarPink);
  c.circle(88, 38 + bob, 13, fur);
  c.circle(88, 38 + bob, 7, kEarPink);
  c.ellipse(hx, hy, 27, 24, fur);

  // muzzle, nose, teeth
  c.ellipse(hx, hy + 12, 13, 9, kMuzzle);
  c.circle(hx, hy + 8, 3, kEarPink);
  if (mood == Mood::Happy || mood == Mood::Bored) {
    c.rect(hx - 4, hy + 14, 3, 5, gfx::kWhite);
    c.rect(hx + 1, hy + 14, 3, 5, gfx::kWhite);
  }

  // eyes and mouth per mood
  const int16_t ex = 12;
  switch (mood) {
    case Mood::Happy:
      eyeHappy(c, hx - ex, hy - 6, kInk);
      eyeHappy(c, hx + ex, hy - 6, kInk);
      arc(c, hx, hy + 16, 7, 0.5f, 2.6f, kInk);
      break;
    case Mood::Sleepy:
      eyeClosed(c, hx - ex, hy - 5, kInk);
      eyeClosed(c, hx + ex, hy - 5, kInk);
      gfx::drawText(c, "z", hx + 26, hy - 26, gfx::kWhite, 2);
      gfx::drawText(c, "z", hx + 36, hy - 40, gfx::kWhite, 1);
      break;
    case Mood::Sick:
      eyeCross(c, hx - ex, hy - 5, kInk);
      eyeCross(c, hx + ex, hy - 5, kInk);
      arc(c, hx, hy + 20, 6, 3.6f, 5.8f, kInk);   // a frown
      c.circle(hx + 24, hy - 16, 3, kSweat);      // a bead of sweat
      break;
    case Mood::Hungry:
    case Mood::Dirty:
    case Mood::Neutral:
    default:
      eyeOpen(c, hx - ex, hy - 5, kInk);
      eyeOpen(c, hx + ex, hy - 5, kInk);
      if (mood == Mood::Hungry) c.ellipse(hx, hy + 18, 5, 4, kInk);
      else arc(c, hx, hy + 16, 6, 0.6f, 2.5f, kInk);
      break;
  }

  whiskers(c, hx, kInk);

  if (mood == Mood::Dirty) {
    c.circle(52, 96, 3, gfx::rgb565(120, 96, 60));
    c.circle(78, 110, 2, gfx::rgb565(120, 96, 60));
    c.circle(60, 122, 2, gfx::rgb565(120, 96, 60));
  }
}

}  // namespace app
}  // namespace tama
