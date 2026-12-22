// The arcade furniture: the icons and the two standard read-outs every game uses.
//
// The rule is one picture for one meaning, the same picture in every game:
//   * a star is the score,
//   * an hourglass that drains is the clock,
//   * a heart is a life,
//   * a flame is a streak,
//   * a flag is the level.
// The first pass of the minigames wrote their HUDs as text - "3 hit 2 miss",
// "%us", "length 7", "wave 2" - which is a stats dump, not a game. The player
// has to read a picture in a glance and never parse a word while something is
// moving underneath.
//
// Header-only and allocation-free, like the rest of gfx, so the same drawing
// runs on the Pico and in the simulator.
#pragma once

#include <math.h>

#include "gfx/canvas.h"
#include "gfx/sprite.h"

namespace tama {
namespace gfx {
namespace hud {

// --- the palette --------------------------------------------------------------
// Near-white ink and saturated accents only: these are TN panels and they lose
// the mid-tones first. Artwork keeps its own colours - this is furniture.
constexpr uint16_t kGold = rgb565(255, 214, 110);
constexpr uint16_t kInk = rgb565(255, 255, 255);
constexpr uint16_t kDim = rgb565(214, 214, 226);
constexpr uint16_t kRed = rgb565(255, 96, 110);
constexpr uint16_t kGreen = rgb565(160, 255, 180);
constexpr uint16_t kBlue = rgb565(120, 214, 255);
constexpr uint16_t kOutline = rgb565(38, 30, 46);    // the dark ring around a shape
constexpr uint16_t kGlass = rgb565(64, 62, 88);      // the empty half of the hourglass
constexpr uint16_t kOff = rgb565(72, 70, 92);        // an unlit pip

// --- the icons ----------------------------------------------------------------

// A filled five-pointed star of outer radius r: five points plus the pentagon
// in the middle, drawn as a fan from the centre so the fill is solid at r = 3
// as well as at r = 9. This is the score, everywhere.
inline void star(Canvas& c, int16_t cx, int16_t cy, int16_t r, uint16_t colour = kGold) {
  int16_t vx[10];
  int16_t vy[10];
  const float outer = static_cast<float>(r);
  const float inner = outer * 0.58f;
  for (uint8_t i = 0; i < 10; ++i) {
    const float a = -1.5707963f + static_cast<float>(i) * 0.6283185f;   // top first
    const float rad = (i & 1) ? inner : outer;
    const float x = static_cast<float>(cx) + cosf(a) * rad;
    const float y = static_cast<float>(cy) + sinf(a) * rad;
    vx[i] = static_cast<int16_t>(x < 0.0f ? x - 0.5f : x + 0.5f);
    vy[i] = static_cast<int16_t>(y < 0.0f ? y - 0.5f : y + 0.5f);
  }
  for (uint8_t i = 0; i < 10; ++i) {
    const uint8_t j = static_cast<uint8_t>((i + 1) % 10);
    c.triangle(cx, cy, vx[i], vy[i], vx[j], vy[j], colour);
  }
}

// A heart of half-width r: two lobes, a fill between them and a point, which is
// all a heart is. An unfilled one is the same shape in the dark ink, so "one of
// three left" is a picture and not a number.
inline void heart(Canvas& c, int16_t cx, int16_t cy, int16_t r, uint16_t colour = kRed,
                  bool filled = true) {
  if (!filled) colour = kOff;
  const int16_t q = static_cast<int16_t>(r / 2);
  c.circle(static_cast<int16_t>(cx - q + 1), static_cast<int16_t>(cy - q + 1),
           static_cast<int16_t>(q + 1), colour);
  c.circle(static_cast<int16_t>(cx + q - 1), static_cast<int16_t>(cy - q + 1),
           static_cast<int16_t>(q + 1), colour);
  c.circle(cx, static_cast<int16_t>(cy - q + 2), static_cast<int16_t>(q + 1), colour);
  c.triangle(static_cast<int16_t>(cx - r + 1), cy, static_cast<int16_t>(cx + r - 1), cy, cx,
             static_cast<int16_t>(cy + r + 1), colour);
  if (filled && r >= 5) {
    c.pixel(static_cast<int16_t>(cx - q), static_cast<int16_t>(cy - q), kInk);
  }
}

// An hourglass w wide and h tall standing at x,y, whose sand drains as frac
// falls from 1 (full) to 0 (empty): the top bulb empties into the pile in the
// bottom one and a stream runs between them. This is the clock, everywhere.
inline void hourglass(Canvas& c, int16_t x, int16_t y, int16_t w, int16_t h, float frac,
                      uint16_t frame = kInk, uint16_t sand = kGold) {
  if (frac < 0.0f) frac = 0.0f;
  if (frac > 1.0f) frac = 1.0f;
  const int16_t cx = static_cast<int16_t>(x + w / 2);
  const int16_t top = static_cast<int16_t>(y + 2);
  const int16_t mid = static_cast<int16_t>(y + h / 2);
  const int16_t bot = static_cast<int16_t>(y + h - 3);
  const int16_t ix = static_cast<int16_t>(x + 2);
  const int16_t ix2 = static_cast<int16_t>(x + w - 3);
  // the caps
  c.rect(x, y, w, 2, frame);
  c.rect(x, static_cast<int16_t>(y + h - 2), w, 2, frame);
  // the glass: two wedges meeting at the waist, dark so the sand has an edge
  c.triangle(ix, top, ix2, top, cx, mid, kGlass);
  c.triangle(ix, bot, ix2, bot, cx, mid, kGlass);
  // the sand still to fall: the top wedge's base rises towards the waist. The
  // sand is three quarters of the glass's width so a row of glass stays visible
  // down each side - a full-width block of gold between two white caps does not
  // read as an hourglass, it reads as a brick.
  const int16_t half = static_cast<int16_t>((ix2 - ix) / 2);
  const int16_t span = static_cast<int16_t>(mid - top);
  const int16_t lvl = static_cast<int16_t>(top + static_cast<float>(span) * (1.0f - frac) + 0.5f);
  if (span > 0 && lvl < mid) {
    const int16_t hw = static_cast<int16_t>(
        half * 3 * static_cast<int32_t>(mid - lvl) / (4 * static_cast<int32_t>(span)));
    if (hw > 0) {
      c.triangle(cx, mid, static_cast<int16_t>(cx - hw), lvl, static_cast<int16_t>(cx + hw), lvl,
                 sand);
    }
  }
  // the pile in the bottom bulb
  if (frac < 1.0f && bot > mid) {
    const int16_t ph =
        static_cast<int16_t>(static_cast<float>(bot - mid) * (1.0f - frac) + 0.5f);
    if (ph > 0) {
      c.triangle(cx, static_cast<int16_t>(bot - ph + 1), ix, bot, ix2, bot, sand);
    }
  }
  if (frac > 0.0f && frac < 1.0f) c.vLine(cx, mid, 2, sand);
}

// A cheese wedge, w wide: a right-angled wedge with two holes.
inline void cheese(Canvas& c, int16_t x, int16_t y, int16_t w, uint16_t colour = kGold) {
  const int16_t h = static_cast<int16_t>(w * 3 / 4);
  c.triangle(x, static_cast<int16_t>(y + h), static_cast<int16_t>(x + w), static_cast<int16_t>(y + h),
             static_cast<int16_t>(x + w), y, colour);
  const uint16_t hole = rgb565(176, 136, 52);
  c.circle(static_cast<int16_t>(x + w - 3), static_cast<int16_t>(y + h - 3), 1, hole);
  if (w >= 9) c.pixel(static_cast<int16_t>(x + w - 5), static_cast<int16_t>(y + h - 4), hole);
}

// A wrapped sweet: a round body with a twisted end either side and one white
// shine. `s` scales it - 1 is the 10 px icon, 2.8 the big ones the bonus stage
// puts out. The cake's own sweet, so the fight and the result screen agree.
inline void sweet(Canvas& c, int16_t x, int16_t y, uint16_t col = kGold, float s = 1.0f) {
  const int16_t r = static_cast<int16_t>(2.6f * s + 0.5f);
  const int16_t tail = static_cast<int16_t>(2.2f * s + 0.5f);
  c.triangle(static_cast<int16_t>(x - r - tail), y, static_cast<int16_t>(x - r + 1),
             static_cast<int16_t>(y - r), static_cast<int16_t>(x - r + 1),
             static_cast<int16_t>(y + r), col);
  c.triangle(static_cast<int16_t>(x + r + tail), y, static_cast<int16_t>(x + r - 1),
             static_cast<int16_t>(y - r), static_cast<int16_t>(x + r - 1),
             static_cast<int16_t>(y + r), col);
  c.ellipse(x, y, static_cast<int16_t>(r + 1), static_cast<int16_t>(r + 1), kOutline);
  c.ellipse(x, y, r, r, col);
  c.pixel(static_cast<int16_t>(x - r / 2), static_cast<int16_t>(y - r / 2), kInk);
}

// A flame `h` tall standing on cy: a streak, a multiplier or "hot".
inline void flame(Canvas& c, int16_t cx, int16_t cy, int16_t h, uint16_t colour = kGold) {
  const int16_t r = static_cast<int16_t>(h / 3);
  c.circle(cx, static_cast<int16_t>(cy - r), r, colour);
  c.triangle(cx, static_cast<int16_t>(cy - h), static_cast<int16_t>(cx - r),
             static_cast<int16_t>(cy - r), static_cast<int16_t>(cx + r),
             static_cast<int16_t>(cy - r), colour);
  if (h >= 9) {
    c.circle(cx, static_cast<int16_t>(cy - r), static_cast<int16_t>(r / 2), kInk);
  }
}

// A solid chevron for a direction: 0 up, 1 right, 2 down, 3 left. The whisker
// labels used to be the words "up", "right", "down", "left" over a picture that
// already says where it points.
inline void arrow(Canvas& c, int16_t cx, int16_t cy, uint8_t dir, int16_t r,
                  uint16_t colour = kInk) {
  const int16_t w = static_cast<int16_t>(r / 2);
  switch (dir & 3) {
    case 0:
      c.triangle(cx, static_cast<int16_t>(cy - r), static_cast<int16_t>(cx - r),
                 static_cast<int16_t>(cy + w), static_cast<int16_t>(cx + r),
                 static_cast<int16_t>(cy + w), colour);
      break;
    case 1:
      c.triangle(static_cast<int16_t>(cx + r), cy, static_cast<int16_t>(cx - w),
                 static_cast<int16_t>(cy - r), static_cast<int16_t>(cx - w),
                 static_cast<int16_t>(cy + r), colour);
      break;
    case 2:
      c.triangle(cx, static_cast<int16_t>(cy + r), static_cast<int16_t>(cx - r),
                 static_cast<int16_t>(cy - w), static_cast<int16_t>(cx + r),
                 static_cast<int16_t>(cy - w), colour);
      break;
    default:
      c.triangle(static_cast<int16_t>(cx - r), cy, static_cast<int16_t>(cx + w),
                 static_cast<int16_t>(cy - r), static_cast<int16_t>(cx + w),
                 static_cast<int16_t>(cy + r), colour);
      break;
  }
}

// A flag on a pole, h tall: a level, a maze, a wave.
inline void flag(Canvas& c, int16_t x, int16_t y, int16_t h, uint16_t colour = kGold) {
  c.vLine(x, y, h, kInk);
  const int16_t fw = static_cast<int16_t>(h - h / 3);
  const int16_t fh = static_cast<int16_t>(h / 2);
  c.triangle(static_cast<int16_t>(x + 1), y, static_cast<int16_t>(x + 1 + fw), static_cast<int16_t>(y + fh / 2),
             static_cast<int16_t>(x + 1), static_cast<int16_t>(y + fh), colour);
}

// A fuel drop: the water-drop silhouette, which needs no letter to be read.
inline void drop(Canvas& c, int16_t cx, int16_t cy, int16_t r, uint16_t colour = kBlue) {
  c.circle(cx, static_cast<int16_t>(cy + r / 2), r, colour);
  c.triangle(cx, static_cast<int16_t>(cy - r - r / 2), static_cast<int16_t>(cx - r + 1),
             static_cast<int16_t>(cy + r / 2 - r / 2), static_cast<int16_t>(cx + r - 1),
             static_cast<int16_t>(cy + r / 2 - r / 2), colour);
  if (r >= 4) c.pixel(static_cast<int16_t>(cx - 1), static_cast<int16_t>(cy), kInk);
}

// A cartridge standing on cy, h tall: ammunition.
inline void bullet(Canvas& c, int16_t cx, int16_t cy, int16_t h, uint16_t colour = kGold) {
  const int16_t w = static_cast<int16_t>(h / 3 + 2);
  const int16_t top = static_cast<int16_t>(cy - h / 2);
  const int16_t shoulder = static_cast<int16_t>(cy - h / 4);
  c.rect(static_cast<int16_t>(cx - w / 2), shoulder, w, static_cast<int16_t>(h / 2 + h / 4),
         colour);
  c.triangle(cx, top, static_cast<int16_t>(cx - w / 2), shoulder, static_cast<int16_t>(cx + w / 2),
             shoulder, colour);
  if (w >= 3) c.rect(static_cast<int16_t>(cx - w / 2 + 1), static_cast<int16_t>(cy + h / 4), w - 2, 1,
                     kInk);
}

// A musical note: a head, a stem and a flag. Simon's phrase length, in one
// glance per note.
inline void note(Canvas& c, int16_t cx, int16_t cy, uint16_t colour = kInk) {
  c.ellipse(cx, cy, 3, 2, colour);
  c.vLine(static_cast<int16_t>(cx + 2), static_cast<int16_t>(cy - 6), 7, colour);
  c.line(static_cast<int16_t>(cx + 2), static_cast<int16_t>(cy - 6), static_cast<int16_t>(cx + 5),
         static_cast<int16_t>(cy - 4), colour);
}

// A speaker with sound coming out of it: "listen". `s` is half its width.
inline void speaker(Canvas& c, int16_t cx, int16_t cy, int16_t s, uint16_t colour = kInk) {
  const int16_t x = static_cast<int16_t>(cx - s);
  // the box, then the cone opening to the right
  c.rect(x, static_cast<int16_t>(cy - s / 2), static_cast<int16_t>(s / 2), s, colour);
  c.triangle(static_cast<int16_t>(x + s / 2), static_cast<int16_t>(cy - s),
             static_cast<int16_t>(x + s / 2), static_cast<int16_t>(cy + s), static_cast<int16_t>(x + s),
             cy, colour);
  // two arcs of sound
  for (uint8_t i = 0; i < 2; ++i) {
    const int16_t rr = static_cast<int16_t>(s / 2 + 2 + i * 3);
    for (float a = -0.65f; a <= 0.6501f; a += 0.05f) {
      c.pixel(static_cast<int16_t>(x + s + cosf(a) * rr), static_cast<int16_t>(cy + sinf(a) * rr),
              colour);
    }
  }
}

// The "it is your turn" light: a big button with a ring, pulsing. The word
// "your turn" became this.
inline void buttonLight(Canvas& c, int16_t cx, int16_t cy, int16_t r, float beat,
                        uint16_t colour = kGreen) {
  c.circle(cx, cy, static_cast<int16_t>(r + 2 + beat * 2.0f), colour);
  c.circle(cx, cy, r, colour);
  c.circle(cx, cy, static_cast<int16_t>(r / 2), kInk);
}

// A fist, for the smack meter: a palm, four knuckles and a folded thumb. `s`
// is its half-width. The meter used to be labelled with the word "smack" and a
// second word, "ready!", when it filled; the fist is the label and the fist
// going gold is the ready.
inline void fist(Canvas& c, int16_t cx, int16_t cy, int16_t s, uint16_t colour = kGold) {
  c.ellipse(cx, static_cast<int16_t>(cy + 1), s, static_cast<int16_t>(s - s / 3), colour);
  for (uint8_t i = 0; i < 4; ++i) {
    const int16_t kx = static_cast<int16_t>(cx - s + s / 2 + i * (2 * s / 4));
    c.circle(kx, static_cast<int16_t>(cy - s + s / 4), static_cast<int16_t>(s / 4 + 1), colour);
  }
  c.ellipse(static_cast<int16_t>(cx - s + 2), static_cast<int16_t>(cy + 3),
            static_cast<int16_t>(s / 2), static_cast<int16_t>(s / 3), colour);
}

// A coin: a disc with a darker ring and a shine. The toy pays in coins, and the
// result screen draws them rather than the word.
inline void coin(Canvas& c, int16_t cx, int16_t cy, int16_t r, uint16_t colour = kGold) {
  c.circle(cx, cy, r, colour);
  c.circle(cx, cy, static_cast<int16_t>(r - 2), rgb565(206, 156, 44));
  c.pixel(static_cast<int16_t>(cx - r + 2), static_cast<int16_t>(cy - r + 3), kInk);
}

// A cross mark, for a miss. The two lines are thick enough to read at 11 px.
inline void cross(Canvas& c, int16_t cx, int16_t cy, int16_t r, uint16_t colour = kRed) {
  c.line(static_cast<int16_t>(cx - r), static_cast<int16_t>(cy - r),
         static_cast<int16_t>(cx + r), static_cast<int16_t>(cy + r), colour);
  c.line(static_cast<int16_t>(cx + r), static_cast<int16_t>(cy - r),
         static_cast<int16_t>(cx - r), static_cast<int16_t>(cy + r), colour);
  c.line(static_cast<int16_t>(cx - r), static_cast<int16_t>(cy - r),
         static_cast<int16_t>(cx + r), static_cast<int16_t>(cy + r), colour);
  c.line(static_cast<int16_t>(cx + r), static_cast<int16_t>(cy - r),
         static_cast<int16_t>(cx - r), static_cast<int16_t>(cy + r), colour);
}

// A row of pips: `lit` of `total` drawn in the "on" colour, the rest dark. The
// streak meter and the lives both use it, so "how many" is a shape, not a line
// of text.
inline void pips(Canvas& c, int16_t x, int16_t y, uint8_t total, uint8_t lit, uint16_t on,
                 int16_t step = 7, int16_t r = 2) {
  for (uint8_t i = 0; i < total; ++i) {
    const int16_t px = static_cast<int16_t>(x + i * step);
    c.circle(px, y, r, i < lit ? on : kOff);
  }
}

// --- the two standard read-outs ----------------------------------------------

// Writes v in decimal into out and NUL-terminates it. Returns the length.
inline uint8_t decimal(uint32_t v, char* out) {
  char tmp[10];
  uint8_t n = 0;
  do {
    tmp[n++] = static_cast<char>('0' + static_cast<char>(v % 10u));
    v /= 10u;
  } while (v != 0u && n < sizeof(tmp));
  for (uint8_t i = 0; i < n; ++i) out[i] = tmp[n - 1 - i];
  out[n] = '\0';
  return n;
}

// The score, top-left: a gold star and the number in the big font. Returns the
// x just past the number, so a game can follow it with something of its own.
inline int16_t score(Canvas& c, uint32_t value, int16_t x = 3, int16_t y = 4,
                     uint8_t scale = 2) {
  const int16_t r = scale >= 2 ? 6 : 4;
  star(c, static_cast<int16_t>(x + r), static_cast<int16_t>(y + r), r, kGold);
  char buf[12];
  decimal(value, buf);
  const int16_t tx = static_cast<int16_t>(x + 2 * r + (scale >= 2 ? 3 : 2));
  drawText(c, buf, tx, static_cast<int16_t>(y + 1), kInk, scale);
  return static_cast<int16_t>(tx + textWidth(buf, scale));
}

// The clock, top-right: the seconds left and an hourglass that drains as they
// do. Right-aligned at `right`. Two digits always, so the width never jumps.
inline void clock(Canvas& c, float left, float total, int16_t right = 125, int16_t y = 4,
                  uint8_t scale = 2) {
  const int16_t w = scale >= 2 ? 11 : 9;
  const int16_t h = scale >= 2 ? 12 : 10;
  const int16_t hx = static_cast<int16_t>(right - w);
  unsigned secs = left > 0.0f ? static_cast<unsigned>(left + 0.99f) : 0u;
  if (secs > 99u) secs = 99u;
  // The sand is tied to the number beside it rather than to the raw clock: the
  // fight skips a redraw when nothing on the panel has changed, and a sand
  // level creeping down inside the same second is a change the digits would not
  // have announced. One grain a second is also what an hourglass looks like.
  hourglass(c, hx, y, w, h, total > 0.0f ? static_cast<float>(secs) / total : 0.0f);
  char buf[4];
  buf[0] = static_cast<char>('0' + static_cast<char>((secs / 10u) % 10u));
  buf[1] = static_cast<char>('0' + static_cast<char>(secs % 10u));
  buf[2] = '\0';
  const int16_t tx = static_cast<int16_t>(hx - 2 - textWidth(buf, scale));
  drawText(c, buf, tx, static_cast<int16_t>(y + 1), kInk, scale);
}

}  // namespace hud
}  // namespace gfx
}  // namespace tama
