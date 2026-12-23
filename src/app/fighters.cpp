#include "app/fighters.h"

#include <math.h>
#include <stdlib.h>

namespace tama {
namespace app {
namespace {

int16_t r16(float v) { return static_cast<int16_t>(v < 0.0f ? v - 0.5f : v + 0.5f); }

// An outlined filled ellipse: the outline is what makes one body part read
// against another of the same colour.
void part(gfx::Canvas& c, float cx, float cy, float rx, float ry, uint16_t fill) {
  if (rx < 0.5f) rx = 0.5f;
  if (ry < 0.5f) ry = 0.5f;
  c.ellipse(r16(cx), r16(cy), r16(rx + 1.0f), r16(ry + 1.0f), kOutline);
  c.ellipse(r16(cx), r16(cy), r16(rx), r16(ry), fill);
}

void dot(gfx::Canvas& c, float cx, float cy, float r, uint16_t colour) {
  if (r < 0.4f) r = 0.4f;
  c.ellipse(r16(cx), r16(cy), r16(r), r16(r), colour);
}

// A thick line with one outline around the whole limb. Drawing outlined discs
// along the path instead leaves a dashed ink pattern.
void limb(gfx::Canvas& c, float x0, float y0, float x1, float y1, float thickness,
          uint16_t colour) {
  const float dx = x1 - x0;
  const float dy = y1 - y0;
  const float len = sqrtf(dx * dx + dy * dy);
  if (len > 120.0f) return;

  // One disc per pixel of length is far more than the shape needs: a capsule is
  // the union of discs of radius r, so discs spaced r apart still join up, and
  // the scallop left between two of them is r - sqrt(r^2 - (r/2)^2) = 0.13 r,
  // which is a quarter of a pixel at r = 2 and less above it. Measured on the
  // host: the portrait draw 20.7 -> 15.8 us, her arena sprite 10.3 -> 9.2 us.
  const int span = static_cast<int>(len);
  const int step = thickness >= 2.0f ? static_cast<int>(thickness * 0.9f) : 1;

  for (int pass = 0; pass < 2; ++pass) {
    const float r = pass == 0 ? thickness + 1.0f : thickness;
    const uint16_t ink = pass == 0 ? kOutline : colour;
    const int16_t rr = r16(r);
    if (span <= 0) {
      c.circle(r16(x0), r16(y0), rr, ink);
      continue;
    }
    for (int i = 0; i < span; i += step) {
      const float t = static_cast<float>(i) / static_cast<float>(span);
      c.circle(r16(x0 + dx * t), r16(y0 + dy * t), rr, ink);
    }
    // The far cap always, so a limb's end is where the caller asked for it
    // whether or not the stride happened to land there.
    c.circle(r16(x1), r16(y1), rr, ink);
  }
}

// A dome: rows of the upper part of an ellipse, from its top down to `height`.
// Hair has to sit on the skull and stop at a hairline.
void dome(gfx::Canvas& c, float cx, float topY, float r, float height, uint16_t colour) {
  for (float dy = 0.0f; dy <= height; dy += 1.0f) {
    const float k = 1.0f - (dy / r) * (dy / r);
    if (k <= 0.0f) break;
    const float half = r * sqrtf(k);
    c.hLine(r16(cx - half), r16(topY + dy), r16(half * 2.0f) + 1, colour);
  }
}

void smile(gfx::Canvas& c, float cx, float cy, float w, bool open) {
  if (open) {
    part(c, cx, cy + 1.0f, w * 0.55f, w * 0.45f, gfx::rgb565(146, 46, 62));
    c.hLine(r16(cx - w * 0.3f), r16(cy + w * 0.05f), r16(w * 0.6f), gfx::kWhite);
    return;
  }
  c.line(r16(cx - w * 0.5f), r16(cy), r16(cx), r16(cy + w * 0.4f), kOutline);
  c.line(r16(cx), r16(cy + w * 0.4f), r16(cx + w * 0.5f), r16(cy), kOutline);
}

// A smirk: level on one side, curving up on the other. The whole of Aurora's
// attitude is in this shape.
void smirk(gfx::Canvas& c, float cx, float cy, float w, int8_t upRight) {
  const float lift = upRight >= 0 ? -w * 0.45f : 0.0f;
  c.line(r16(cx - w * 0.5f), r16(cy + (upRight >= 0 ? 0.0f : -w * 0.45f)), r16(cx),
         r16(cy + w * 0.2f), kOutline);
  c.line(r16(cx), r16(cy + w * 0.2f), r16(cx + w * 0.5f), r16(cy + lift), kOutline);
}

void frown(gfx::Canvas& c, float cx, float cy, float w) {
  c.line(r16(cx - w * 0.5f), r16(cy + w * 0.35f), r16(cx), r16(cy), kOutline);
  c.line(r16(cx), r16(cy), r16(cx + w * 0.5f), r16(cy + w * 0.35f), kOutline);
}

void mouthO(gfx::Canvas& c, float cx, float cy, float rx, float ry) {
  part(c, cx, cy, rx, ry, gfx::rgb565(146, 46, 62));
}

// --- Aurora's eye: a manga eye, which is a shape before it is an eyeball. -----
// Slanted upper lid, lashes at the outer corner, a big pupil and one highlight.
// `outward` is the direction of the outer corner: +1 or -1.
void mangaEye(gfx::Canvas& c, float cx, float cy, float r, float look, float outward,
              bool narrow) {
  const float ry = narrow ? r * 0.72f : r * 0.95f;
  part(c, cx, cy, r, ry, gfx::kWhite);
  dot(c, cx + look, cy + ry * 0.1f, r * 0.46f, kAuroraEye);
  c.pixel(r16(cx + look - r * 0.2f), r16(cy - ry * 0.35f), gfx::kWhite);
  // upper lid, thicker at the outer corner, and a lash that flicks up and out
  c.line(r16(cx - r * outward), r16(cy - ry * 0.75f), r16(cx + r * outward),
         r16(cy - ry * 1.05f), kOutline);
  c.line(r16(cx + r * outward), r16(cy - ry * 1.05f),
         r16(cx + r * 1.45f * outward), r16(cy - ry * 1.7f), kOutline);
  c.line(r16(cx - r * outward), r16(cy - ry * 0.8f), r16(cx - r * 0.5f * outward),
         r16(cy - ry * 0.55f), kOutline);
}

// Aurora's hair, from her photo: long and straight. The fall down her back is
// drawn behind everything (legs, dress, arms); the fringe and the two long locks
// that come over her shoulders are drawn on top of the head. In head radii, so
// the arena (S 1.3) and the portrait (S 2.0) get the same haircut.
void auroraHairFall(gfx::Canvas& c, float cx, float headY, float hr, float anim) {
  const float sway = sinf(anim * 2.5f) * 1.1f * hr * 0.1f;   // the tips drift a little
  const float y0 = headY - hr * 0.30f;   // starts up inside the head, which hides it
  const float y1 = headY + hr * 2.55f;   // tips down at the waist
  for (float y = y0; y <= y1; y += 1.0f) {
    const float t = (y - y0) / (y1 - y0);
    // A little wider than her face, so a rim of hair frames it at the sides,
    // closing to a soft point at the tips.
    const float half = hr * (1.16f - 0.14f * t - 0.38f * t * t * t);
    c.hLine(r16(cx - half + sway * t * t), r16(y), r16(half * 2.0f) + 1, kHairAurora);
  }
}

// One long straight lock of hair, from the temple down over the shoulder to a
// soft point. Drawn row by row so it tapers; `sway` moves the tip with the walk.
void hairLock(gfx::Canvas& c, float x, float y0, float y1, float w, float sway,
              uint16_t colour) {
  for (float y = y0; y <= y1; y += 1.0f) {
    const float t = (y - y0) / (y1 - y0);
    const float half = w * (1.0f - 0.62f * t * t);
    c.hLine(r16(x + sway * t * t - half), r16(y), r16(half * 2.0f) + 1, colour);
  }
}

// Calvin's hair, from his photo: a short dark crop with a floppy fringe brushed
// across his forehead. The front of his head (u*f > 0) carries the hair lower
// than the back - that sweep is what the old three tufts and the cowlick did not
// have - and a band of the lighter brown on the crown is the light on top of it.
// Measured in head radii so the arena (S 1.3) and the portrait (S 2.0) get the
// same haircut, and per column so the highlight cannot spill outside the cap.
void calvinHair(gfx::Canvas& c, float cx, float headY, float hw, float hh, float f) {
  for (float dx = -hw; dx <= hw; dx += 1.0f) {
    const float u = dx / hw;   // -1..1 across the head, his one side to the other
    const float k = 1.0f - u * u;
    if (k <= 0.0f) continue;
    // Slightly fuller than the skull at the crown: his hair is not combed flat.
    const float top = headY - hh * sqrtf(k) * (1.0f + 0.16f * k);
    // The hairline: high at the back of his head, down across the brow at the
    // front - the fringe is brushed forward and to one side.
    float bottom = headY - hh * (0.40f - 0.22f * u * f);
    // ...and the short sides hang down to the temples, at the ear end of the head.
    const float side = fabsf(u);
    if (side > 0.70f) {
      const float t = (side - 0.70f) / 0.30f;
      bottom += (headY - hh * 0.05f - bottom) * t;
    }
    if (bottom <= top) continue;
    c.line(r16(cx + dx), r16(top), r16(cx + dx), r16(bottom), kCalvinHair);
    // the crown catches the light: tall in the middle, gone at the sides
    const float lit = (bottom - top) * 0.42f * k;
    if (lit >= 1.0f) {
      c.line(r16(cx + dx), r16(top), r16(cx + dx), r16(top + lit), kCalvinHairLit);
    }
  }
}

}  // namespace

void drawCalvin(gfx::Canvas& c, const CalvinPose& pose) {
  const float S = pose.scale;
  const float hs = pose.squash;
  const float vs = 1.0f / pose.squash;
  const float feet = static_cast<float>(pose.feetY);
  const float cx = static_cast<float>(pose.cx) + pose.lean * S;
  const float f = pose.facing >= 0 ? 1.0f : -1.0f;
  const auto X = [&](float off) { return cx + f * off; };
  const auto up = [&](float h) { return feet - h * S * vs; };

  if (pose.lyingDown) {
    // Flat on his back: legs in the air, eyes shut, an arm flung out.
    part(c, cx, up(4.0f), 10.0f * S, 4.5f * S, kCalvinShorts);
    part(c, X(-f * 12.0f), up(5.0f), 8.0f * S, 7.0f * S, kCalvinSkin);
    dome(c, X(-f * 12.0f), up(12.0f), 8.0f * S, 4.5f * S, kCalvinHair);
    limb(c, X(f * 4.0f), up(9.0f), X(f * 9.0f), up(15.0f), 1.5f * S, kCalvinSkin);
    c.line(r16(X(-f * 14.0f)), r16(up(6.0f)), r16(X(-f * 11.0f)), r16(up(6.0f)), kOutline);
    c.line(r16(X(-f * 8.0f)), r16(up(6.0f)), r16(X(-f * 5.0f)), r16(up(6.0f)), kOutline);
    return;
  }

  const float stride = pose.midAir ? 3.5f : sinf(pose.anim * 6.0f) * 2.0f;

  // Legs and shoes. Short and stubby: a six-year-old is mostly head.
  limb(c, X(-2.6f * S), up(8.0f), X((-2.6f - stride) * S), up(2.5f), 1.5f * S, kCalvinSkin);
  limb(c, X(2.6f * S), up(8.0f), X((2.6f + stride) * S), up(2.5f), 1.5f * S, kCalvinSkin);
  part(c, X((-2.6f - stride) * S), up(1.5f), 3.3f * hs * S, 1.7f * S, kShoe);
  part(c, X((2.6f + stride) * S), up(1.5f), 3.3f * hs * S, 1.7f * S, kShoe);

  // A bare chest and white shorts, as in his photo. The head still takes the top
  // third of him. The chest goes down first so the shorts sit on top of it and
  // the waistband is where they meet.
  part(c, cx, up(15.5f), 6.4f * hs * S, 5.0f * vs * S, kCalvinSkin);
  part(c, cx, up(9.5f), 6.0f * hs * S, 3.0f * vs * S, kCalvinShorts);
  // one navel and a soft line under the ribs: a bare middle needs something to
  // read as a body rather than a flat blob
  c.pixel(r16(cx), r16(up(13.4f)), kCalvinSkinShade);
  c.hLine(r16(cx - 2.6f * hs * S), r16(up(16.4f)), r16(5.2f * hs * S), kCalvinSkinShade);

  // The back arm: down, or flailing when he is laughing at her or terrified.
  const float armUp = (pose.mood == Foe::Shocked || pose.mood == Foe::Laugh) ? 6.0f : 0.0f;
  limb(c, X(-4.8f * S), up(18.0f), X(-6.2f * S), up(11.5f - armUp), 1.1f * S, kCalvinSkin);

  // The leading arm is the punch, and it has three shapes because for a long
  // while his attack only moved a health bar on the other panel: cocked up and
  // out during the wind-up (the HM! is over it), then a rubber arm thrown
  // straight out with a fist on the end, then back to his side.
  if (pose.punchReach > 0) {
    const float reach = static_cast<float>(pose.punchReach);
    const float hx = X((6.0f + reach) * S);
    const float hy = up(17.5f - reach * 0.12f);
    limb(c, X(4.8f * S), up(18.0f), hx, hy, 1.1f * S, kCalvinSkin);
    const float fist = (1.7f + reach * 0.09f) * S;
    part(c, hx, hy, fist, fist, kCalvinSkin);
  } else if (pose.windup) {
    // Up and out, clear of the head so it reads at a glance: this is the only
    // warning the swing gets, and a wind-up nobody can see is a tax.
    limb(c, X(4.8f * S), up(18.0f), X(10.5f * S), up(29.0f), 1.1f * S, kCalvinSkin);
    part(c, X(11.0f * S), up(30.0f), 2.0f * S, 2.0f * S, kCalvinSkin);
  } else {
    limb(c, X(4.8f * S), up(18.0f), X(6.2f * S), up(11.5f - armUp), 1.1f * S, kCalvinSkin);
  }

  // Head. Bigger than a grown-up's, which is the single thing that makes a figure
  // read as a child rather than as a small adult.
  // Head 14 px across on a 39 px figure: about 2.8 heads, which is where a
  // six-year-old sits. The first version had a 17 px head on a 34 px figure -
  // 1.1 heads, a baby - and no amount of face work fixes that.
  const float hr = 7.0f * pose.headScale * S;
  const float headY = up(27.0f) - (pose.headScale - 1.0f) * 6.5f * S;
  part(c, cx, headY, hr * hs * 0.94f, hr * vs, kCalvinSkin);

  // Hair, from his photo: a short dark crop with the fringe brushed across his
  // forehead - longer at the front, ending just above his eyebrows - and the
  // light catching the crown. No spikes and no cowlick: the three tufts that
  // were here read as a different child.
  calvinHair(c, cx, headY, hr * hs * 0.94f, hr * vs, f);

  // Face. Big round eyes, high and wide apart, a tiny mouth and round cheeks:
  // that is the whole recipe for "six years old".
  const float ex = hr * 0.52f * hs;
  const float ey = headY + hr * 0.06f * vs;
  const float er = hr * 0.36f;
  const float my = headY + hr * 0.70f * vs;
  switch (pose.mood) {
    case Foe::Smirk:
      // one eyebrow up, one eye squinted: pleased with himself
      part(c, X(-ex), ey, er, er * 1.05f, gfx::kWhite);
      dot(c, X(-ex + f * 0.7f), ey, er * 0.5f, kCalvinEye);
      part(c, X(ex), ey, er, er * 0.55f, gfx::kWhite);
      dot(c, X(ex + f * 0.7f), ey, er * 0.45f, kCalvinEye);
      smirk(c, cx + f * hr * 0.1f, my, hr * 0.62f, pose.facing);
      break;
    case Foe::Laugh:
      c.line(r16(X(-ex - er)), r16(ey + er * 0.4f), r16(X(-ex)), r16(ey - er * 0.6f), kOutline);
      c.line(r16(X(-ex)), r16(ey - er * 0.6f), r16(X(-ex + er)), r16(ey + er * 0.4f), kOutline);
      c.line(r16(X(ex - er)), r16(ey + er * 0.4f), r16(X(ex)), r16(ey - er * 0.6f), kOutline);
      c.line(r16(X(ex)), r16(ey - er * 0.6f), r16(X(ex + er)), r16(ey + er * 0.4f), kOutline);
      smile(c, cx, my, hr * 0.8f, true);
      break;
    case Foe::Surprised:
      part(c, X(-ex), ey, er, er * 1.1f, gfx::kWhite);
      part(c, X(ex), ey, er, er * 1.1f, gfx::kWhite);
      dot(c, X(-ex), ey, er * 0.42f, kCalvinEye);
      dot(c, X(ex), ey, er * 0.42f, kCalvinEye);
      mouthO(c, cx, my + 1.0f, hr * 0.22f, hr * 0.26f);
      break;
    case Foe::Shocked:
      part(c, X(-ex), ey, er * 1.15f, er * 1.2f, gfx::kWhite);
      part(c, X(ex), ey, er * 1.15f, er * 1.2f, gfx::kWhite);
      dot(c, X(-ex), ey, er * 0.36f, kCalvinEye);
      dot(c, X(ex), ey, er * 0.36f, kCalvinEye);
      mouthO(c, cx, my + 1.0f, hr * 0.3f, hr * 0.38f);
      part(c, X(f * hr * 0.85f), headY - hr * 0.5f, 1.4f * S, 2.0f * S,
           gfx::rgb565(150, 222, 255));
      break;
    case Foe::Dizzy:
      part(c, X(-ex), ey, er, er, gfx::kWhite);
      c.ellipse(r16(X(-ex)), r16(ey), r16(er * 0.8f), r16(er * 0.8f), kOutline);
      c.ellipse(r16(X(-ex)), r16(ey), r16(er * 0.35f), r16(er * 0.35f), kOutline);
      part(c, X(ex), ey, er, er, gfx::kWhite);
      c.ellipse(r16(X(ex)), r16(ey), r16(er * 0.8f), r16(er * 0.8f), kOutline);
      c.ellipse(r16(X(ex)), r16(ey), r16(er * 0.35f), r16(er * 0.35f), kOutline);
      c.rect(r16(X(-2.0f)), r16(my), 2, 1, kOutline);
      c.rect(r16(X(1.0f)), r16(my - 1.0f), 2, 1, kOutline);
      break;
    case Foe::Upset:
    default:
      part(c, X(-ex), ey, er, er * 1.05f, gfx::kWhite);
      part(c, X(ex), ey, er, er * 1.05f, gfx::kWhite);
      dot(c, X(-ex), ey + er * 0.3f, er * 0.42f, kCalvinEye);
      dot(c, X(ex), ey + er * 0.3f, er * 0.42f, kCalvinEye);
      frown(c, cx, my, hr * 0.55f);
      break;
  }
  // cheeks: two blush dots, low and wide. Children have them; adults do not.
  c.rect(r16(X(-hr * 0.78f)), r16(headY + hr * 0.42f * vs), r16(2.0f * S), 1, kBlush);
  c.rect(r16(X(hr * 0.55f)), r16(headY + hr * 0.42f * vs), r16(2.0f * S), 1, kBlush);
}

void drawAurora(gfx::Canvas& c, const AuroraPose& pose) {
  const float S = pose.scale;
  const float feet = static_cast<float>(pose.feetY);
  const float cx = static_cast<float>(pose.cx) + pose.lean * S;
  const float f = pose.facing >= 0 ? 1.0f : -1.0f;
  const auto X = [&](float off) { return cx + f * off; };
  const float duck = pose.ducking ? 8.0f * S : 0.0f;
  const auto up = [&](float h) { return feet - (h * S - duck); };

  const float stride = (pose.midAir ? 3.5f : sinf(pose.anim * 7.0f) * 2.2f) * S;
  const float headY = up(40.0f);
  const float hr = 7.8f * S;

  // Her hair, from the photo: the long straight fall goes behind everything.
  auroraHairFall(c, cx, headY, hr, pose.anim);

  // Legs and shoes
  // Long legs. The dress used to hang to her knees, which left her with a long
  // body and stubby legs - squat, and not a bit cool.
  limb(c, X(-2.5f * S), up(18.0f), X(-2.5f * S) - stride, up(4.0f), 1.5f * S, kSkin);
  limb(c, X(2.5f * S), up(18.0f), X(2.5f * S) + stride, up(4.0f), 1.5f * S, kSkin);
  part(c, X(-2.5f * S) - stride, up(1.5f), 3.4f * S, 1.7f * S, kShoe);
  part(c, X(2.5f * S) + stride, up(1.5f), 3.4f * S, 1.7f * S, kShoe);

  // The dress: rows, so the flare is exact.
  const float topY = up(37.0f);
  const float hemY = up(17.0f);
  const float rows = hemY - topY;
  for (float i = 0.0f; i <= rows; i += 1.0f) {
    const float t = i / rows;
    const float half = (5.0f + t * 4.6f) * S;
    c.hLine(r16(cx - half), r16(topY + i), r16(half * 2.0f) + 1, kDress);
  }
  c.hLine(r16(cx - 9.6f * S), r16(hemY - 1.0f), r16(19.2f * S), kDressTrim);

  // A cropped jacket over the dress: two open front panels and a popped collar.
  // It is the cheapest way to turn "a girl in a dress" into "a girl with attitude".
  c.rect(r16(X(-6.4f * S)), r16(up(33.0f)), r16(2.6f * S), r16(9.0f * S), kJacket);
  c.rect(r16(X(3.8f * S)), r16(up(33.0f)), r16(2.6f * S), r16(9.0f * S), kJacket);
  c.triangle(r16(X(-6.6f * S)), r16(up(33.0f)), r16(X(-1.0f * S)), r16(up(37.0f)),
             r16(X(-5.4f * S)), r16(up(37.0f)), kJacket);
  c.triangle(r16(X(6.6f * S)), r16(up(33.0f)), r16(X(1.0f * S)), r16(up(37.0f)),
             r16(X(5.4f * S)), r16(up(37.0f)), kJacket);

  // Arms: the leading one punches.
  const float reach = static_cast<float>(pose.punchReach);
  limb(c, X(-4.6f * S), up(32.0f), X(-8.0f * S), up(20.0f), 1.0f * S, kSkin);
  if (pose.victory) {
    limb(c, X(4.6f * S), up(32.0f), X(9.0f * S), up(44.0f), 1.0f * S, kSkin);
    part(c, X(9.0f * S), up(42.0f), 2.0f * S, 2.0f * S, kSkin);
  } else {
    limb(c, X(4.6f * S), up(32.0f), X((7.5f + reach) * S), up(29.0f - reach * 0.2f), 1.2f * S,
         kSkin);
    part(c, X((8.5f + reach) * S), up(29.0f - reach * 0.2f), 2.5f * S, 2.4f * S, kSkin);
  }

  // Head
  part(c, cx, headY, hr, hr * 1.02f, kSkin);

  // Hair on top of it, from her photo: a straight fringe across the forehead to
  // just above the eyes, the light catching the crown - per column, so the
  // highlight cannot spill outside the cap - and the two long locks in front of
  // her shoulders. (The old spiky ponytail was the "cool" version of her; this
  // is the girl in the picture.)
  for (float dx = -hr; dx <= hr; dx += 1.0f) {
    const float u = dx / hr;
    const float k = 1.0f - u * u;
    if (k <= 0.0f) continue;
    const float top = headY - hr * 1.02f * sqrtf(k) * 1.05f;
    // Straight across the brow in the middle, and the outer columns carry on
    // down the side of her face to the jaw: the hair frames the face, the way it
    // does in the photo.
    float bottom = headY - hr * 0.36f;
    const float side = fabsf(u);
    if (side > 0.72f) {
      const float t = (side - 0.72f) / 0.28f;
      bottom += (headY + hr * 0.95f - bottom) * t;
    }
    if (bottom <= top) continue;
    c.line(r16(cx + dx), r16(top), r16(cx + dx), r16(bottom), kHairAurora);
    const float lit = (bottom - top) * 0.34f * k;
    if (lit >= 1.0f) {
      c.line(r16(cx + dx), r16(top), r16(cx + dx), r16(top + lit), kHairAuroraLit);
    }
  }
  const float lockSway = sinf(pose.anim * 7.0f) * 1.2f * S;
  hairLock(c, X(-hr * 0.92f), headY + hr * 0.10f, headY + hr * 2.35f, 1.5f * S, -lockSway,
           kHairAurora);
  hairLock(c, X(hr * 0.92f), headY + hr * 0.10f, headY + hr * 2.35f, 1.5f * S, lockSway,
           kHairAurora);

  const float ex = hr * 0.50f;
  const float ey = headY + 1.0f * S;
  const float er = hr * 0.36f;
  const float outward = f;
  switch (pose.mood) {
    case Sis::Yell:
      mangaEye(c, X(-ex), ey, er * 1.05f, f * 0.6f, outward, false);
      mangaEye(c, X(ex), ey, er * 1.05f, f * 0.6f, outward, false);
      smile(c, cx + f * hr * 0.05f, headY + hr * 0.66f, hr * 0.62f, true);
      break;
    case Sis::Smug:
      // eyes shut, one brow up: the look she gives him after landing one
      c.line(r16(X(-ex - er)), r16(ey + er * 0.3f), r16(X(-ex)), r16(ey - er * 0.5f), kOutline);
      c.line(r16(X(-ex)), r16(ey - er * 0.5f), r16(X(-ex + er)), r16(ey + er * 0.3f), kOutline);
      c.line(r16(X(ex - er)), r16(ey + er * 0.3f), r16(X(ex)), r16(ey - er * 0.5f), kOutline);
      c.line(r16(X(ex)), r16(ey - er * 0.5f), r16(X(ex + er)), r16(ey + er * 0.3f), kOutline);
      smirk(c, cx + f * hr * 0.08f, headY + hr * 0.6f, hr * 0.7f, pose.facing);
      break;
    case Sis::Annoyed:
      mangaEye(c, X(-ex), ey, er, f * 0.4f, outward, true);
      mangaEye(c, X(ex), ey, er, f * 0.4f, outward, true);
      c.line(r16(X(-ex - er)), r16(ey - er * 1.6f), r16(X(-ex + er)), r16(ey - er * 1.1f), kOutline);
      c.line(r16(X(ex - er)), r16(ey - er * 1.1f), r16(X(ex + er)), r16(ey - er * 1.6f), kOutline);
      frown(c, cx, headY + hr * 0.62f, hr * 0.5f);
      break;
    case Sis::Furious: {
      // He has hit her twice. Eyes squeezed narrow, brows in a hard V, teeth
      // bared, two puffs of steam off the top of her head - the face a big sister
      // makes when her little brother gets lucky.
      //
      // This used to carry a red cross on her temple. Nobody read it: a plus
      // sign is a plus sign, not an emotion, and it was half off the edge of the
      // portrait. A red flush on the cheeks was tried next and was worse: the
      // ellipses sat over the bottom of her eyes, so her eyes went red, which read
      // as a broken palette rather than as a temper. What is left is the face
      // itself - the V brows, the narrowed eyes, the teeth - plus the two puffs of
      // steam, which are white and cannot be mistaken for anything else.
      mangaEye(c, X(-ex), ey, er, f * 0.5f, outward, true);
      mangaEye(c, X(ex), ey, er, f * 0.5f, outward, true);
      c.line(r16(X(-ex - er * 1.1f)), r16(ey - er * 1.9f), r16(X(-ex + er * 0.5f)),
             r16(ey - er * 1.0f), kOutline);
      c.line(r16(X(ex + er * 1.1f)), r16(ey - er * 1.9f), r16(X(ex - er * 0.5f)),
             r16(ey - er * 1.0f), kOutline);
      part(c, cx + f * hr * 0.05f, headY + hr * 0.74f, hr * 0.5f, hr * 0.3f,
           gfx::rgb565(146, 46, 62));
      c.hLine(r16(cx + f * hr * 0.05f - hr * 0.36f), r16(headY + hr * 0.62f), r16(hr * 0.72f),
              gfx::kWhite);
      // The steam: outlined puffs rather than white dots, so they are clouds on
      // the pale wall of the alley as well as on the dark arena. They bob on the
      // animation clock; in the portrait, which does not animate, they sit still.
      const float rise = sinf(pose.anim * 8.0f) * 1.1f * S;
      const float sx1 = X(-hr * 0.80f);
      const float sy1 = headY - hr * 1.30f - rise;
      const float sx2 = X(hr * 0.62f);
      const float sy2 = headY - hr * 1.48f + rise;
      part(c, sx1, sy1, 1.9f * S, 1.5f * S, gfx::kWhite);
      part(c, sx2, sy2, 1.3f * S, 1.0f * S, gfx::kWhite);
      break;
    }
    case Sis::Hurt: {
      // The hit itself, for three tenths of a second, before she has decided how
      // she feels about it: eyes screwed shut as two chevrons, brows up, mouth
      // open in a yelp. Annoyed and Furious are opinions; this is the thing that
      // happened.
      const float cr = er;
      c.line(r16(X(-ex) - cr), r16(ey - cr), r16(X(-ex) + cr), r16(ey), kOutline);
      c.line(r16(X(-ex) - cr), r16(ey + cr), r16(X(-ex) + cr), r16(ey), kOutline);
      c.line(r16(X(ex) + cr), r16(ey - cr), r16(X(ex) - cr), r16(ey), kOutline);
      c.line(r16(X(ex) + cr), r16(ey + cr), r16(X(ex) - cr), r16(ey), kOutline);
      // Brows up at the inner end: the one brow shape that is pain rather than
      // temper, so the face cannot be mistaken for the scowl.
      c.line(r16(X(-ex + cr * 0.9f)), r16(ey - cr * 1.75f), r16(X(-ex - cr * 0.9f)),
             r16(ey - cr * 1.25f), kOutline);
      c.line(r16(X(ex - cr * 0.9f)), r16(ey - cr * 1.75f), r16(X(ex + cr * 0.9f)),
             r16(ey - cr * 1.25f), kOutline);
      mouthO(c, cx + f * hr * 0.05f, headY + hr * 0.70f, hr * 0.28f, hr * 0.32f);
      c.hLine(r16(cx + f * hr * 0.05f - hr * 0.18f), r16(headY + hr * 0.56f), r16(hr * 0.36f),
              gfx::kWhite);
      break;
    }
    case Sis::Focused:
    default:
      mangaEye(c, X(-ex), ey, er, f * 0.7f, outward, false);
      mangaEye(c, X(ex), ey, er, f * 0.7f, outward, false);
      smirk(c, cx + f * hr * 0.06f, headY + hr * 0.6f, hr * 0.62f, pose.facing);
      break;
  }
  c.rect(r16(X(-ex - 2.0f)), r16(ey + er + 2.0f * S), r16(2.0f * S), 1, kBlush);
  c.rect(r16(X(ex + 0.5f)), r16(ey + er + 2.0f * S), r16(2.0f * S), 1, kBlush);
}

void drawAuroraPortrait(gfx::Canvas& c, int16_t x, int16_t y, Sis mood, float anim) {
  AuroraPose pose;
  pose.cx = static_cast<int16_t>(x + 25);
  // Head at the middle of the portrait box and big enough to carry an expression:
  // at this scale the head alone is 31 px in a 52 px box. The body below the
  // shoulders falls out of the bottom of the box and is cropped by the caller.
  pose.feetY = static_cast<int16_t>(y + 26 + kAuroraHead * 2.0f);
  pose.mood = mood;
  pose.anim = anim;
  pose.scale = 2.0f;
  pose.facing = 1;
  pose.victory = mood == Sis::Smug;
  drawAurora(c, pose);
}

void drawCalvinPortrait(gfx::Canvas& c, int16_t x, int16_t y, Foe mood, float anim) {
  CalvinPose pose;
  pose.cx = static_cast<int16_t>(x + 25);
  pose.feetY = static_cast<int16_t>(y + 26 + kCalvinHead * 2.0f);
  pose.mood = mood;
  pose.anim = anim;
  pose.scale = 2.0f;
  pose.facing = -1;
  if (mood == Foe::Shocked) pose.headScale = 1.12f;
  drawCalvin(c, pose);
}

}  // namespace app
}  // namespace tama
