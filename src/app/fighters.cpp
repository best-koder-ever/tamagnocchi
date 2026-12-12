#include "app/fighters.h"

#include <math.h>
#include <stdlib.h>

namespace tama {
namespace app {
namespace {

int16_t r16(float v) { return static_cast<int16_t>(v < 0.0f ? v - 0.5f : v + 0.5f); }

// An outlined filled ellipse: the outline is what makes one body part read
// against another of the same colour, and it is what gives the whole thing a
// drawn look instead of a blob look.
void part(gfx::Canvas& c, float cx, float cy, float rx, float ry, uint16_t fill) {
  if (rx < 0.5f) rx = 0.5f;
  if (ry < 0.5f) ry = 0.5f;
  c.ellipse(r16(cx), r16(cy), r16(rx + 1.0f), r16(ry + 1.0f), kOutline);
  c.ellipse(r16(cx), r16(cy), r16(rx), r16(ry), fill);
}

// A filled ellipse with no outline: a pupil, a highlight, the inside of an eye.
void dot(gfx::Canvas& c, float cx, float cy, float r, uint16_t colour) {
  if (r < 0.4f) r = 0.4f;
  c.ellipse(r16(cx), r16(cy), r16(r), r16(r), colour);
}

// A thick line with one outline around the whole limb. Drawing outlined discs
// along the path instead - which is what the first version did - leaves a dashed
// ink pattern, because at radius 2 the outline is nearly the entire disc.
void limb(gfx::Canvas& c, float x0, float y0, float x1, float y1, float thickness,
          uint16_t colour) {
  const float dx = x1 - x0;
  const float dy = y1 - y0;
  const float dist = sqrtf(dx * dx + dy * dy);
  const int steps = static_cast<int>(dist) + 1;
  if (steps > 96) return;   // a runaway limb is a bug, not art
  for (int pass = 0; pass < 2; ++pass) {
    const float r = pass == 0 ? thickness + 1.0f : thickness;
    const uint16_t ink = pass == 0 ? kOutline : colour;
    for (int i = 0; i <= steps; ++i) {
      const float t = static_cast<float>(i) / static_cast<float>(steps);
      c.circle(r16(x0 + dx * t), r16(y0 + dy * t), r16(r), ink);
    }
  }
}

// A dome: rows of the upper part of an ellipse, from its top down to `height`.
// Used for hair, which has to sit exactly on the skull and stop at a hairline -
// a whole ellipse of hair swallows the face.
void dome(gfx::Canvas& c, float cx, float topY, float r, float height, uint16_t colour) {
  for (float dy = 0.0f; dy <= height; dy += 1.0f) {
    const float k = 1.0f - (dy / r) * (dy / r);
    if (k <= 0.0f) break;
    const float half = r * sqrtf(k);
    c.hLine(r16(cx - half), r16(topY + dy), r16(half * 2.0f) + 1, colour);
  }
}

enum class EyeKind {
  Open,
  Wide,
  Happy,
  Angry,
  Spiral,
  Sad,
  Squint,
};

void eye(gfx::Canvas& c, float cx, float cy, float r, EyeKind kind, float look, bool left) {
  switch (kind) {
    case EyeKind::Happy:
      c.line(r16(cx - r), r16(cy + r * 0.5f), r16(cx), r16(cy - r * 0.6f), kOutline);
      c.line(r16(cx), r16(cy - r * 0.6f), r16(cx + r), r16(cy + r * 0.5f), kOutline);
      return;
    case EyeKind::Squint:
      part(c, cx, cy, r, r * 0.5f, gfx::kWhite);
      dot(c, cx + look, cy, r * 0.45f, kOutline);
      return;
    case EyeKind::Angry: {
      part(c, cx, cy, r * 1.05f, r * 0.9f, gfx::kWhite);
      dot(c, cx + look, cy + r * 0.15f, r * 0.42f, kOutline);
      const float tilt = left ? r * 0.55f : -r * 0.55f;
      c.line(r16(cx - r), r16(cy - r * 0.85f + tilt), r16(cx + r), r16(cy - r * 0.85f - tilt),
             kOutline);
      return;
    }
    case EyeKind::Spiral:
      part(c, cx, cy, r * 1.05f, r, gfx::kWhite);
      c.ellipse(r16(cx), r16(cy), r16(r * 0.9f), r16(r * 0.9f), kOutline);
      c.ellipse(r16(cx), r16(cy), r16(r * 0.45f), r16(r * 0.45f), kOutline);
      return;
    case EyeKind::Sad: {
      part(c, cx, cy, r * 1.05f, r, gfx::kWhite);
      dot(c, cx + look * 0.4f, cy + r * 0.4f, r * 0.45f, kOutline);
      const float tilt = left ? -r * 0.5f : r * 0.5f;
      c.line(r16(cx - r), r16(cy - r * 1.1f + tilt), r16(cx + r), r16(cy - r * 1.1f - tilt), kOutline);
      return;
    }
    case EyeKind::Open:
    case EyeKind::Wide:
    default: {
      const float rr = kind == EyeKind::Wide ? r * 1.25f : r;
      part(c, cx, cy, rr, rr * 1.15f, gfx::kWhite);
      // A plain pupil, not an outlined one: at this size the outline is wider
      // than the pupil and the eye reads as a black dot.
      dot(c, cx + look, cy, rr * 0.52f, kOutline);
      c.pixel(r16(cx + look - rr * 0.3f), r16(cy - rr * 0.45f), gfx::kWhite);
      return;
    }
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

void frown(gfx::Canvas& c, float cx, float cy, float w) {
  c.line(r16(cx - w * 0.5f), r16(cy + w * 0.35f), r16(cx), r16(cy), kOutline);
  c.line(r16(cx), r16(cy), r16(cx + w * 0.5f), r16(cy + w * 0.35f), kOutline);
}

void mouthO(gfx::Canvas& c, float cx, float cy, float rx, float ry) {
  part(c, cx, cy, rx, ry, gfx::rgb565(146, 46, 62));
}

// Five spikes standing on the hairline, alternating height, with a cowlick. This
// is what turns "a boy" into "a boy who has been running around".
void spikes(gfx::Canvas& c, float cx, float baseY, float halfWidth, uint16_t colour) {
  // Four narrow spikes, not five wide ones: at this size five triangles merge into
  // a rectangular slab of hair, which is exactly what "messy" must not look like.
  for (int i = 0; i < 4; ++i) {
    const float t = static_cast<float>(i) / 3.0f - 0.5f;
    const float x = cx + t * halfWidth * 1.5f;
    const float h = (i % 2 == 0 ? 4.5f : 3.0f) + (1.0f - fabsf(t)) * 1.5f;
    c.triangle(r16(x - 1.6f), r16(baseY), r16(x + 1.6f), r16(baseY), r16(x + t * 3.5f),
               r16(baseY - h), colour);
  }
}

}  // namespace

void drawCalvin(gfx::Canvas& c, const CalvinPose& pose) {
  const float S = pose.scale;
  const float hs = pose.squash;
  const float vs = 1.0f / pose.squash;
  const float feet = static_cast<float>(pose.feetY);
  const float cx = static_cast<float>(pose.cx) + pose.lean * S;
  // Every length below is multiplied by S, so one number resizes the whole boy
  // without touching his proportions.
  const auto up = [&](float h) { return feet - h * S * vs; };

  if (pose.lyingDown) {
    // Flat on his back. Legs in the air, eyes shut, one arm out: the pose says
    // "he lost" without a word.
    part(c, cx, up(4.0f), 10.0f * S, 4.5f * S, kShirt);
    part(c, cx - 12.0f * S, up(5.0f), 7.5f * S, 6.5f * S, kSkin);
    dome(c, cx - 12.0f * S, up(12.0f), 7.5f * S, 4.0f * S, kHairBrown);
    limb(c, cx + 4.0f * S, up(9.0f), cx + 9.0f * S, up(15.0f), 1.5f * S, kSkin);
    c.line(r16(cx - 15.0f * S), r16(up(6.0f)), r16(cx - 13.0f * S), r16(up(6.0f)), kOutline);
    c.line(r16(cx - 10.0f * S), r16(up(6.0f)), r16(cx - 8.0f * S), r16(up(6.0f)), kOutline);
    return;
  }

  const float stride = (pose.midAir ? 3.5f : sinf(pose.anim * 6.0f) * 2.0f) * S;

  // legs and shoes
  limb(c, cx - 2.5f * S, up(9.0f), cx - 2.5f * S - stride, up(2.5f), 1.4f * S, kSkin);
  limb(c, cx + 2.5f * S, up(9.0f), cx + 2.5f * S + stride, up(2.5f), 1.4f * S, kSkin);
  part(c, cx - 2.5f * S - stride, up(1.5f), 3.2f * hs * S, 1.6f * S, kShoe);
  part(c, cx + 2.5f * S + stride, up(1.5f), 3.2f * hs * S, 1.6f * S, kShoe);

  // shorts and tee
  part(c, cx, up(10.0f), 6.0f * hs * S, 3.2f * vs * S, kShorts);
  part(c, cx, up(17.0f), 6.6f * hs * S, 5.6f * vs * S, kShirt);
  c.hLine(r16(cx - 4.5f * hs * S), r16(up(15.0f)), r16(9.0f * hs * S), gfx::kWhite);   // the stripe

  // arms; up in the air when he is laughing at her or terrified
  const float armUp = ((pose.mood == Foe::Shocked || pose.mood == Foe::Laugh) ? 6.0f : 0.0f);
  limb(c, cx - 6.2f * S, up(19.5f), cx - 9.2f * S, up(13.0f - armUp), 1.0f * S, kSkin);
  limb(c, cx + 6.2f * S, up(19.5f), cx + 9.2f * S, up(13.0f - armUp), 1.0f * S, kSkin);

  // The head inflates on impact, and that is the whole joke: every number below
  // is multiplied by headScale, and the head is lifted a little so a big head
  // grows upward instead of into his chest.
  const float hr = 7.2f * pose.headScale * S;
  const float headY = up(25.0f) - (pose.headScale - 1.0f) * 7.0f * S;
  part(c, cx, headY, hr * hs, hr * vs, kSkin);
  // hair: a dome on the skull, then spikes on the hairline
  dome(c, cx, headY - hr * vs, hr * hs, hr * vs * 0.62f, kHairBrown);
  spikes(c, cx, headY - hr * vs * 0.32f, hr * hs, kHairBrown);

  const float ex = hr * 0.46f * hs;
  const float ey = headY + hr * 0.02f * vs;
  const float er = hr * 0.27f;
  const float my = headY + hr * 0.52f * vs;
  switch (pose.mood) {
    case Foe::Smirk:
      eye(c, cx - ex, ey, er, EyeKind::Open, 0.8f, true);
      eye(c, cx + ex, ey, er, EyeKind::Squint, 0.0f, false);
      c.line(r16(cx - hr * 0.35f), r16(my), r16(cx + hr * 0.42f), r16(my - 1.0f), kOutline);
      break;
    case Foe::Laugh:
      eye(c, cx - ex, ey, er, EyeKind::Happy, 0.0f, true);
      eye(c, cx + ex, ey, er, EyeKind::Happy, 0.0f, false);
      smile(c, cx, my, hr * 0.85f, true);
      break;
    case Foe::Surprised:
      eye(c, cx - ex, ey, er, EyeKind::Wide, 0.0f, true);
      eye(c, cx + ex, ey, er, EyeKind::Wide, 0.0f, false);
      mouthO(c, cx, my + 1.0f, hr * 0.26f, hr * 0.3f);
      break;
    case Foe::Shocked:
      eye(c, cx - ex, ey, er, EyeKind::Wide, 0.0f, true);
      eye(c, cx + ex, ey, er, EyeKind::Wide, 0.0f, false);
      mouthO(c, cx, my + 1.0f, hr * 0.34f, hr * 0.42f);
      part(c, cx + hr * 0.85f, headY - hr * 0.5f, 1.4f * S, 2.0f * S, gfx::rgb565(150, 222, 255));
      break;
    case Foe::Dizzy:
      eye(c, cx - ex, ey, er, EyeKind::Spiral, 0.0f, true);
      eye(c, cx + ex, ey, er, EyeKind::Spiral, 0.0f, false);
      c.rect(r16(cx - 3.0f), r16(my), 2, 1, kOutline);
      c.rect(r16(cx - 1.0f), r16(my - 1.0f), 2, 1, kOutline);
      c.rect(r16(cx + 1.0f), r16(my), 2, 1, kOutline);
      break;
    case Foe::Upset:
    default:
      eye(c, cx - ex, ey, er, EyeKind::Sad, 0.0f, true);
      eye(c, cx + ex, ey, er, EyeKind::Sad, 0.0f, false);
      frown(c, cx, my, hr * 0.7f);
      break;
  }
}

void drawAurora(gfx::Canvas& c, const AuroraPose& pose) {
  const float S = pose.scale;
  const float feet = static_cast<float>(pose.feetY);
  const float cx = static_cast<float>(pose.cx) + pose.lean * S;
  const float duck = pose.ducking ? 8.0f * S : 0.0f;
  // Every length below is multiplied by S, so the arena and a portrait use the
  // same drawing code at two sizes.
  const auto up = [&](float h) { return feet - (h * S - duck); };

  // The ponytail, behind everything, swinging with the animation.
  const float swish = sinf(pose.anim * 3.0f) * 2.2f * S;
  for (int i = 4; i >= 0; --i) {
    const float t = static_cast<float>(i) / 4.0f;
    part(c, cx - (10.5f + t * 5.5f) * S + swish * t, up(37.0f - t * 11.0f), (3.4f - t * 1.6f) * S,
         (3.9f - t * 1.8f) * S, kHairGold);
  }

  // legs and shoes
  const float stride = (pose.midAir ? 3.5f : sinf(pose.anim * 7.0f) * 2.2f) * S;
  limb(c, cx - 2.5f * S, up(11.0f), cx - 2.5f * S - stride, up(3.0f), 1.5f * S, kSkin);
  limb(c, cx + 2.5f * S, up(11.0f), cx + 2.5f * S + stride, up(3.0f), 1.5f * S, kSkin);
  part(c, cx - 2.5f * S - stride, up(1.5f), 3.4f * S, 1.7f * S, kShoe);
  part(c, cx + 2.5f * S + stride, up(1.5f), 3.4f * S, 1.7f * S, kShoe);

  // the dress: a trapezoid from the shoulders to the hem, drawn as rows so the
  // flare is exact instead of whatever a triangle fill does
  const float topY = up(31.0f);
  const float hemY = up(12.0f);
  const float rows = hemY - topY;
  for (float i = 0.0f; i <= rows; i += 1.0f) {
    const float t = i / rows;
    const float half = (5.0f + t * 4.6f) * S;
    c.hLine(r16(cx - half), r16(topY + i), r16(half * 2.0f) + 1, kDress);
  }
  c.hLine(r16(cx - 9.6f * S), r16(hemY - 1.0f), r16(19.2f * S), kDressTrim);
  part(c, cx, up(30.0f), 2.2f * S, 1.6f * S, kDressTrim);   // the bow

  // arms: the right one punches
  const float reach = static_cast<float>(pose.punchReach);
  limb(c, cx - 4.6f * S, up(29.0f), cx - 8.0f * S, up(20.0f), 1.0f * S, kSkin);
  if (pose.victory) {
    limb(c, cx + 4.6f * S, up(29.0f), cx + 9.0f * S, up(41.0f), 1.0f * S, kSkin);
    part(c, cx + 9.0f * S, up(42.0f), 2.0f * S, 2.0f * S, kSkin);
  } else {
    limb(c, cx + 4.6f * S, up(29.0f), cx + (7.5f + reach) * S, up(29.0f - reach * 0.2f), 1.2f * S, kSkin);
    part(c, cx + (8.5f + reach) * S, up(29.0f - reach * 0.2f), 2.5f * S, 2.4f * S, kSkin);
  }

  // head
  const float headY = up(38.0f);
  const float hr = 7.6f * S;
  part(c, cx, headY, hr, hr * 1.02f, kSkin);
  // hair: a dome on the skull, long locks down the sides, a fringe over the brow
  dome(c, cx, headY - hr, hr, hr * 0.7f, kHairGold);
  part(c, cx - hr * 0.98f, headY + 1.5f * S, 2.2f * S, 5.2f * S, kHairGold);
  part(c, cx + hr * 0.98f, headY + 1.5f * S, 2.2f * S, 5.2f * S, kHairGold);
  for (int i = -1; i <= 1; ++i) {
    const float x = cx + i * 4.6f * S;
    c.triangle(r16(x - 2.6f * S), r16(headY - hr * 0.55f), r16(x + 2.6f * S), r16(headY - hr * 0.55f),
               r16(x + i * 1.5f * S), r16(headY - hr * 0.05f), kHairGold);
  }
  c.hLine(r16(cx - 3.0f * S), r16(headY - hr * 0.72f), r16(6.0f * S), kHairGoldLit);   // a shine

  const float ex = hr * 0.50f;
  const float ey = headY + 1.0f;
  const float er = hr * 0.31f;
  switch (pose.mood) {
    case Sis::Yell:
      eye(c, cx - ex, ey, er, EyeKind::Wide, 0.0f, true);
      eye(c, cx + ex, ey, er, EyeKind::Wide, 0.0f, false);
      smile(c, cx, headY + hr * 0.62f, hr * 0.62f, true);
      break;
    case Sis::Smug:
      eye(c, cx - ex, ey, er, EyeKind::Happy, 0.0f, true);
      eye(c, cx + ex, ey, er, EyeKind::Happy, 0.0f, false);
      smile(c, cx, headY + hr * 0.55f, hr * 0.7f, false);
      break;
    case Sis::Annoyed:
      eye(c, cx - ex, ey, er, EyeKind::Angry, 0.9f, true);
      eye(c, cx + ex, ey, er, EyeKind::Angry, 0.9f, false);
      frown(c, cx, headY + hr * 0.62f, hr * 0.55f);
      break;
    case Sis::Focused:
    default:
      eye(c, cx - ex, ey, er, EyeKind::Open, 0.9f, true);
      eye(c, cx + ex, ey, er, EyeKind::Open, 0.9f, false);
      smile(c, cx, headY + hr * 0.58f, hr * 0.6f, false);
      break;
  }
  c.rect(r16(cx - ex - 1.0f * S), r16(ey + er + 2.0f * S), r16(2.0f * S) < 1 ? 1 : r16(2.0f * S), 1, kBlush);
  c.rect(r16(cx + ex), r16(ey + er + 2.0f * S), r16(2.0f * S) < 1 ? 1 : r16(2.0f * S), 1, kBlush);
}

void drawAuroraPortrait(gfx::Canvas& c, int16_t x, int16_t y, Sis mood, float anim) {
  AuroraPose pose;
  pose.cx = static_cast<int16_t>(x + 20);
  pose.feetY = static_cast<int16_t>(y + 74);
  pose.scale = 1.55f;
  pose.mood = mood;
  pose.anim = anim;
  pose.victory = mood == Sis::Smug;
  drawAurora(c, pose);
}

void drawCalvinPortrait(gfx::Canvas& c, int16_t x, int16_t y, Foe mood, float anim) {
  CalvinPose pose;
  pose.cx = static_cast<int16_t>(x + 20);
  pose.feetY = static_cast<int16_t>(y + 72);
  pose.scale = 1.75f;
  pose.mood = mood;
  pose.anim = anim;
  if (mood == Foe::Shocked) pose.headScale = 1.12f;
  drawCalvin(c, pose);
}

}  // namespace app
}  // namespace tama
