#include "core/minigame.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "core/millipe.h"
#include "core/nineteen44.h"
#include "core/story.h"
#include "gfx/hud.h"
#include "gfx/sprite.h"

namespace tama {
namespace {

// Simple deterministic RNG so a run can be reproduced from its seed.
struct Rng {
  uint32_t s;
  explicit Rng(uint32_t seed) : s(seed ? seed : 0x9E3779B9u) {}
  uint32_t next() {
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return s;
  }
  int range(int lo, int hi) {   // inclusive
    if (hi <= lo) return lo;
    return lo + static_cast<int>(next() % static_cast<uint32_t>(hi - lo + 1));
  }
};

// The games' HUD colours. These panels are TN: a mid-grey score is readable
// straight-on and gone at any angle, so every HUD string is near-white and the
// contrast guard in gfx/sprite.h fails the build otherwise. Artwork keeps its
// own palette - shading is fine in a picture, it is *text* that must stay bright.
constexpr uint16_t kHudInk = gfx::rgb565(255, 255, 255);
constexpr uint16_t kHudDim = gfx::rgb565(214, 214, 226);
constexpr uint16_t kHudAccent = gfx::rgb565(255, 216, 120);
constexpr uint16_t kHudGood = gfx::rgb565(160, 255, 180);
constexpr uint16_t kHudBad = gfx::rgb565(255, 200, 175);
constexpr uint16_t kHudShadow = gfx::rgb565(12, 10, 16);

// One convention for the whole file: 1 up, 2 right, 3 down, 4 left, 0 for
// nothing held. It was written out three times with two different orders -
// Whisker Reflex had 2 down and 3 left - which is exactly the kind of thing that
// surfaces as "it answered the wrong way".
constexpr int8_t kStickPush = 45;

int8_t stickDirection(const Input& in) {
  const int ax = in.x > 0 ? in.x : -in.x;
  const int ay = in.y > 0 ? in.y : -in.y;
  if (ax < kStickPush && ay < kStickPush) return 0;
  if (ax >= ay) return in.x > 0 ? 2 : 4;
  return in.y > 0 ? 1 : 3;
}

// =============================================================================
// Cheese Rush - move the rat, collect cheese, avoid the cat. 30 seconds.
// =============================================================================
class CheeseRush final : public Minigame {
 public:
  const char* name() const override { return "Cheese Rush"; }
  const char* hint() const override { return "collect cheese"; }
  const char* controlHint() const override { return "avoid cat; move with stick"; }

  void reset(uint32_t seed) override {
    Rng rng(seed);
    score_ = 0;
    finished_ = false;
    timeLeft_ = kSeconds;
    px_ = 64;
    py_ = 120;
    // The cat starts in the far corner, not over the middle: the rat starts at
    // (64, 120), and a cat that began at x = 64 had the rat in contact on the
    // very first frame of every run - a red flash and a charge before the
    // player had touched anything.
    catX_ = kCatMax;
    catY_ = kCatTop;
    catContact_ = false;
    bumpFlash_ = 0.0f;
    for (int i = 0; i < kCheeses; ++i) placeCheese(i, rng);
  }

  void update(const Input& in, float dt) override {
    if (finished_) return;

    timeLeft_ -= dt;
    if (bumpFlash_ > 0.0f) bumpFlash_ -= dt;
    if (timeLeft_ <= 0.0f) {
      timeLeft_ = 0.0f;
      finished_ = true;
      return;
    }

    // Joystick to velocity; 100 units of input is ~90 px/s.
    px_ += in.x * 0.9f * dt;
    py_ -= in.y * 0.9f * dt;   // screen y grows downward
    if (px_ < kFieldLeft) px_ = kFieldLeft;
    if (px_ > kFieldRight) px_ = kFieldRight;
    if (py_ < kFieldTop) py_ = kFieldTop;
    if (py_ > kFieldBottom) py_ = kFieldBottom;

    // The cat hunts the rat now, in both directions: it steers straight at
    // where the rat is heading rather than at where it is, and it gets faster as
    // the clock runs down. Its row is not a refuge any more - the only thing
    // that saves a rat is moving, and by the last five seconds that is barely
    // enough. A fixed wave, and then a cat that only slid along one row, were
    // both things a player could stand still next to and read.
    const float progress = 1.0f - timeLeft_ / kSeconds;   // 0 at the start, 1 at the end
    const float speed = kCatSpeedStart + (kCatSpeedEnd - kCatSpeedStart) * progress;
    // Lead the target: a rat at full stick covers 90 px/s, so aiming 0.16 s
    // ahead cuts the corner on a rat that is running instead of following it.
    float aimX = px_ + in.x * 0.9f * kCatLead;
    float aimY = py_ - in.y * 0.9f * kCatLead;
    if (aimX < kFieldLeft) aimX = kFieldLeft;
    if (aimX > kFieldRight) aimX = kFieldRight;
    if (aimY < kFieldTop) aimY = kFieldTop;
    if (aimY > kFieldBottom) aimY = kFieldBottom;
    const float dx = aimX - catX_;
    const float dy = aimY - catY_;
    const float dist = sqrtf(dx * dx + dy * dy);
    const float step = speed * dt;
    if (dist <= step) {
      catX_ = aimX;
      catY_ = aimY;
    } else {
      catX_ += dx / dist * step;
      catY_ += dy / dist * step;
    }
    if (catX_ < kCatMin) catX_ = kCatMin;
    if (catX_ > kCatMax) catX_ = kCatMax;
    if (catY_ < kCatTop) catY_ = kCatTop;
    if (catY_ > kCatBottom) catY_ = kCatBottom;

    for (int i = 0; i < kCheeses; ++i) {
      if (!cheese_[i].alive) continue;
      const float dx = px_ - cheese_[i].x;
      const float dy = py_ - cheese_[i].y;
      if (dx * dx + dy * dy < 9.0f * 9.0f) {
        cheese_[i].alive = false;
        score_ += 10;
        Rng rng(static_cast<uint32_t>(score_) * 2654435761u + i);
        placeCheese(i, rng);
      }
    }

    const float cdx = px_ - catX_;
    const float cdy = py_ - catY_;
    const bool touchingCat = cdx * cdx + cdy * cdy < 10.0f * 10.0f;
    if (touchingCat && !catContact_) {
      score_ = score_ > 5 ? score_ - 5 : 0;   // bumped: lose a little
      bumpFlash_ = 0.22f;
    }
    catContact_ = touchingCat;
  }

  void draw(gfx::Canvas& c) const override {
    c.fill(gfx::rgb565(26, 30, 40));
    // a cheese-coloured floor band
    c.rect(0, gfx::kPanelHeight - 14, gfx::kPanelWidth, 14, gfx::rgb565(58, 52, 40));

    for (int i = 0; i < kCheeses; ++i) {
      if (!cheese_[i].alive) continue;
      const int16_t x = static_cast<int16_t>(cheese_[i].x);
      const int16_t y = static_cast<int16_t>(cheese_[i].y);
      // 15 px wide rather than 11: 16 px is the floor for anything the player
      // has to hit on a 128 px screen (docs/minigames.md). The 18 px pickup
      // radius stays deliberately larger than the art, so it is forgiving.
      c.triangle(x, static_cast<int16_t>(y - 7), static_cast<int16_t>(x + 7),
                 static_cast<int16_t>(y + 6), static_cast<int16_t>(x - 7),
                 static_cast<int16_t>(y + 6), gfx::rgb565(240, 200, 80));
      c.pixel(static_cast<int16_t>(x + 1), y, gfx::rgb565(180, 140, 50));
    }

    // the cat
    const int16_t cx = static_cast<int16_t>(catX_);
    const int16_t cy = static_cast<int16_t>(catY_);
    c.ellipse(cx, cy, 9, 6, gfx::rgb565(90, 92, 108));
    c.circle(static_cast<int16_t>(cx - 6), static_cast<int16_t>(cy - 6), 3, gfx::rgb565(90, 92, 108));
    c.circle(static_cast<int16_t>(cx + 6), static_cast<int16_t>(cy - 6), 3, gfx::rgb565(90, 92, 108));
    c.circle(static_cast<int16_t>(cx - 3), static_cast<int16_t>(cy - 4), 1, gfx::rgb565(230, 200, 90));
    c.circle(static_cast<int16_t>(cx + 3), static_cast<int16_t>(cy - 4), 1, gfx::rgb565(230, 200, 90));

    // the player rat
    const uint16_t ratInk = bumpFlash_ > 0.0f ? gfx::rgb565(255, 120, 120)
                                               : gfx::rgb565(178, 150, 132);
    c.ellipse(static_cast<int16_t>(px_), static_cast<int16_t>(py_), 7, 5, ratInk);
    c.circle(static_cast<int16_t>(px_), static_cast<int16_t>(py_ - 6), 4,
             ratInk);
    c.pixel(static_cast<int16_t>(px_ - 1), static_cast<int16_t>(py_ - 7), gfx::rgb565(30, 26, 26));
    c.pixel(static_cast<int16_t>(px_ + 1), static_cast<int16_t>(py_ - 7), gfx::rgb565(30, 26, 26));

    // The top band, the same two pictures as every other game: a star for the
    // score and a draining hourglass for the clock.
    gfx::hud::score(c, score_);
    gfx::hud::clock(c, timeLeft_, kSeconds);
  }

  bool finished() const override { return finished_; }
  uint32_t score() const override { return score_; }

  Reaction reaction() const override {
    if (finished_) return Reaction::Neutral;
    return timeLeft_ < 6.0f ? Reaction::Worried : Reaction::Cheering;
  }

  bool demoInput(Input& out) const override {
    float best = 1e9f, bx = 0.0f, by = 0.0f;
    for (int i = 0; i < kCheeses; ++i) {
      if (!cheese_[i].alive) continue;
      const float dx = cheese_[i].x - px_;
      const float dy = cheese_[i].y - py_;
      const float d = dx * dx + dy * dy;
      if (d < best) { best = d; bx = dx; by = dy; }
    }
    // Full deflection in the dominant direction: crude, but it is what a person
    // does with a stick.
    out.x = static_cast<int8_t>(bx < -4.0f ? -100 : (bx > 4.0f ? 100 : 0));
    out.y = static_cast<int8_t>(by > 4.0f ? -100 : (by < -4.0f ? 100 : 0));
    return true;
  }


 private:
  static constexpr int kCheeses = 6;
  static constexpr float kSeconds = 30.0f;
  // The rat is 90 px/s at full deflection. The cat starts at 30 and reaches 54
  // by the last second: a rat that keeps moving is always faster, and the hunt
  // is the price of standing still to line up a cheese. The first version ran
  // 46 -> 88 and the player's verdict was "the cat is too fast, the rat gets
  // caught all the time almost"; at 30 -> 54 a run of slow square steering is
  // in contact 1.6% of the time instead of 7, and a rat that does nothing is
  // still caught inside four seconds.
  static constexpr float kCatSpeedStart = 30.0f;
  static constexpr float kCatSpeedEnd = 54.0f;
  // How far ahead of the rat's stick the cat aims, in seconds.
  static constexpr float kCatLead = 0.10f;
  // The drawn cat is 9 px either side of its centre and 9 px above it at the
  // ears, 6 px below: the hunt stops short of the field edge rather than
  // hanging off the panel.
  static constexpr float kCatMin = kFieldLeft + 9;
  static constexpr float kCatMax = kFieldRight - 9;
  static constexpr float kCatTop = kFieldTop + 9;
  static constexpr float kCatBottom = kFieldBottom - 6;

  struct Cheese { float x, y; bool alive; };

  void placeCheese(int i, Rng& rng) {
    cheese_[i].x = static_cast<float>(rng.range(10, gfx::kPanelWidth - 12));
    // The whole portrait field, not a band: see kFieldTop/kFieldBottom. The
    // previous range (20..100) left 37% of the panel with nothing ever in it.
    cheese_[i].y = static_cast<float>(rng.range(kFieldTop + 4, kFieldBottom - 8));
    cheese_[i].alive = true;
  }

  Cheese cheese_[kCheeses] = {};
  float px_ = 64, py_ = 120;
  float catX_ = kCatMax;
  float catY_ = kCatTop;
  bool catContact_ = false;
  float bumpFlash_ = 0.0f;
  float timeLeft_ = kSeconds;
  uint32_t score_ = 0;
  bool finished_ = false;
};

// =============================================================================
// Nuzzle - stroke the joystick around to comfort the rat. 20 seconds.
// =============================================================================
class Nuzzle final : public Minigame {
 public:
  const char* name() const override { return "Nuzzle"; }
  const char* hint() const override { return "stroke the rat"; }
  const char* controlHint() const override { return "sweep stick back and forth"; }

  void reset(uint32_t) override {
    score_ = 0;
    finished_ = false;
    timeLeft_ = kSeconds;
    lastX_ = lastY_ = 0;
    hasLast_ = false;
    pushing_ = false;
    leanX_ = leanY_ = 0.0f;
    flash_ = 0.0f;
  }

  void update(const Input& in, float dt) override {
    if (finished_) return;
    timeLeft_ -= dt;
    if (timeLeft_ <= 0.0f) {
      timeLeft_ = 0.0f;
      finished_ = true;
      return;
    }
    // Reward a reversal between two pushes. Keep the last direction through
    // the stick's spring-centre return: clearing it there made a real KY-023
    // sweep score only if the player somehow reversed without crossing centre.
    // Jiggling the same direction still does not score.
    // Smooth the stick into a position offset, so the rat visibly follows your
    // hand. Without this the only thing that changed on screen was the heart
    // counter, and the game looked like it had frozen.
    const float k = dt * 12.0f > 1.0f ? 1.0f : dt * 12.0f;
    leanX_ += (static_cast<float>(in.x) / 100.0f - leanX_) * k;
    leanY_ += (static_cast<float>(in.y) / 100.0f - leanY_) * k;
    if (flash_ > 0.0f) flash_ -= dt;

    const int mag = (in.x * in.x + in.y * in.y);
    pushing_ = mag > 2500;
    if (pushing_) {
      if (hasLast_) {
        const int dot = static_cast<int>(lastX_) * in.x + static_cast<int>(lastY_) * in.y;
        if (dot < 0) {                          // reversed direction: a stroke
          score_ += 8;
          flash_ = 0.22f;
        }
      }
      lastX_ = in.x;
      lastY_ = in.y;
      hasLast_ = true;
    }
  }

  void draw(gfx::Canvas& c) const override {
    c.fill(gfx::rgb565(30, 26, 34));

    // The rat sits where your stick points, so a stroke is something you can
    // see and not just a number going up.
    const int16_t cx = static_cast<int16_t>(gfx::kPanelWidth / 2 + leanX_ * 30.0f);
    const int16_t cy = static_cast<int16_t>(88 - leanY_ * 26.0f);

    // the stroke trail, showing which way you last pushed
    if (pushing_) {
      const int16_t tx = static_cast<int16_t>(cx - lastX_ * 0.42f);
      const int16_t ty = static_cast<int16_t>(cy + lastY_ * 0.42f);
      c.hLine(tx < cx ? tx : cx, ty, static_cast<int16_t>(tx < cx ? cx - tx : tx - cx),
              gfx::rgb565(90, 80, 96));
    }

    // a ring when a stroke scores
    if (flash_ > 0.0f) {
      const uint16_t col = gfx::rgb565(226, 120, 150);
      c.circle(cx, cy, static_cast<int16_t>(34 + (0.22f - flash_) * 60.0f), col);
      c.circle(cx, cy, static_cast<int16_t>(36 + (0.22f - flash_) * 60.0f), col);
    }
    // the rat, happy
    c.ellipse(cx, static_cast<int16_t>(cy + 16), 22, 15, gfx::rgb565(178, 150, 132));
    c.circle(cx, cy, 14, gfx::rgb565(178, 150, 132));
    c.circle(static_cast<int16_t>(cx - 10), static_cast<int16_t>(cy - 11), 7, gfx::rgb565(178, 150, 132));
    c.circle(static_cast<int16_t>(cx + 10), static_cast<int16_t>(cy - 11), 7, gfx::rgb565(178, 150, 132));
    c.circle(static_cast<int16_t>(cx - 10), static_cast<int16_t>(cy - 11), 3, gfx::rgb565(232, 158, 168));
    c.circle(static_cast<int16_t>(cx + 10), static_cast<int16_t>(cy - 11), 3, gfx::rgb565(232, 158, 168));
    c.hLine(static_cast<int16_t>(cx - 7), static_cast<int16_t>(cy - 2), 3, gfx::rgb565(30, 26, 26));
    c.hLine(static_cast<int16_t>(cx + 5), static_cast<int16_t>(cy - 2), 3, gfx::rgb565(30, 26, 26));
    c.circle(cx, static_cast<int16_t>(cy + 5), 2, gfx::rgb565(232, 158, 168));

    // The affection won so far is a row of hearts, not a number: the score is
    // the star in the corner, and this is the picture the player actually
    // counts. One heart per 24 points, capped at the row.
    const int hearts = static_cast<int>(score_ / 24);
    for (int i = 0; i < hearts && i < 8; ++i) {
      gfx::hud::heart(c, static_cast<int16_t>(14 + i * 14), 24, 5);
    }
    gfx::hud::score(c, score_);
    gfx::hud::clock(c, timeLeft_, kSeconds);
  }

  bool finished() const override { return finished_; }
  uint32_t score() const override { return score_; }
  Reaction reaction() const override {
    return score_ > 40 ? Reaction::Cheering : Reaction::Neutral;
  }

  bool demoInput(Input& out) const override {   // Nuzzle: swing back and forth
    ++demoPhase_;
    const bool right = (demoPhase_ / 12) % 2 == 0;
    out.x = static_cast<int8_t>(right ? 100 : -100);
    return true;
  }

 private:
  static constexpr float kSeconds = 20.0f;
  float timeLeft_ = kSeconds;
  uint32_t score_ = 0;
  bool finished_ = false;
  int8_t lastX_ = 0, lastY_ = 0;
  bool hasLast_ = false;  // last non-centred push, retained across centre
  bool pushing_ = false;  // current deflection, only used for the visible trail
  float leanX_ = 0.0f, leanY_ = 0.0f;   // smoothed stick, drawn as an offset
  float flash_ = 0.0f;                  // decays after a scored stroke
  mutable uint32_t demoPhase_ = 0;   // only the demo autopilot touches this
};


// =============================================================================
// Tail Chase - catch your own tail. 20 seconds. The tip hops away when caught,
// and always far enough away that it cannot be caught by standing still. That
// rule is what makes the score mean something: the first version paid 2 points
// per frame for proximity, so doing nothing scored 144.
// =============================================================================
class TailChase final : public Minigame {
 public:
  const char* name() const override { return "Tail Chase"; }
  const char* hint() const override { return "catch tail tip"; }
  const char* controlHint() const override { return "steer stick to the glow"; }

  void reset(uint32_t seed) override {
    rng_ = Rng(seed | 1u);
    t_ = 0.0f;
    timeLeft_ = kSeconds;
    score_ = 0;
    catches_ = 0;
    finished_ = false;
    px_ = 64.0f;
    py_ = 110.0f;
    tipX_ = 64.0f;
    tipY_ = 40.0f;
    placeTipAway();
  }

  void update(const Input& in, float dt) override {
    if (finished_) return;
    timeLeft_ -= dt;
    if (timeLeft_ <= 0.0f) {
      timeLeft_ = 0.0f;
      finished_ = true;
      return;
    }
    t_ += dt;

    // 100 units is ~90 px/s, the same contract as Cheese Rush.
    px_ += in.x * 0.9f * dt;
    py_ -= in.y * 0.9f * dt;
    px_ = px_ < kFieldLeft + 2 ? kFieldLeft + 2
                              : (px_ > kFieldRight - 2 ? kFieldRight - 2 : px_);
    py_ = py_ < kFieldTop + 2 ? kFieldTop + 2
                              : (py_ > kFieldBottom - 2 ? kFieldBottom - 2 : py_);

    // The tip twitches while it waits, so it looks alive without moving away.
    tipDrawX_ = tipX_ + 2.0f * sinf(t_ * 6.0f);
    tipDrawY_ = tipY_ + 2.0f * cosf(t_ * 5.0f);

    // Measure to where the tip is *drawn*, not where it logically is: the
    // twitch above is up to 2.8 px of pure lie, which was 20% of the catching
    // tolerance spent on something the player could see and not touch.
    const float dx = px_ - tipDrawX_;
    const float dy = py_ - tipDrawY_;
    if (dx * dx + dy * dy < 15.0f * 15.0f) {
      ++catches_;
      // Later catches are worth more, so a slow start is recoverable.
      score_ += 8 + catches_;
      placeTipAway();
    }
  }

  void draw(gfx::Canvas& c) const override {
    c.fill(gfx::rgb565(30, 34, 30));
    c.rect(0, kPanelH - 12, kPanelW, 12, gfx::rgb565(48, 54, 46));

    const int16_t tx = static_cast<int16_t>(tipDrawX_);
    const int16_t ty = static_cast<int16_t>(tipDrawY_);
    // The target is the rat's tail tip. Dotted, slightly curved tail segments
    // make that relationship visible; before this, it looked like two random
    // beads and the player had no visual clue why they should chase one.
    const float dx = tipDrawX_ - px_;
    const float dy = tipDrawY_ - py_;
    const float length = sqrtf(dx * dx + dy * dy);
    if (length > 0.0f) {
      const float bendX = -dy / length * 9.0f;
      const float bendY = dx / length * 9.0f;
      const uint16_t tailInk = gfx::rgb565(122, 102, 88);
      for (int i = 1; i < 12; i += 2) {
        const float u = static_cast<float>(i) / 12.0f;
        const float curve = 4.0f * u * (1.0f - u);
        const int16_t x = static_cast<int16_t>(px_ + dx * u + bendX * curve);
        const int16_t y = static_cast<int16_t>(py_ + dy * u + bendY * curve);
        c.circle(x, y, 1, tailInk);
      }
    }
    c.circle(tx, ty, 11, gfx::rgb565(88, 68, 58));
    c.circle(tx, ty, 5, gfx::rgb565(240, 176, 96));

    c.circle(static_cast<int16_t>(px_), static_cast<int16_t>(py_), 7, gfx::rgb565(180, 170, 162));
    c.circle(static_cast<int16_t>(px_), static_cast<int16_t>(py_) - 4, 3,
             gfx::rgb565(238, 150, 160));

    gfx::hud::score(c, score_);
    gfx::hud::clock(c, timeLeft_, kSeconds);
  }

  bool finished() const override { return finished_; }
  uint32_t score() const override { return score_; }

  Reaction reaction() const override {
    return catches_ >= 8 ? Reaction::Cheering : (catches_ >= 3 ? Reaction::Neutral : Reaction::Worried);
  }

  bool demoInput(Input& out) const override {
    const float dx = tipX_ - px_;
    const float dy = tipY_ - py_;
    out.x = static_cast<int8_t>(dx < -3.0f ? -100 : (dx > 3.0f ? 100 : 0));
    out.y = static_cast<int8_t>(dy > 3.0f ? -100 : (dy < -3.0f ? 100 : 0));
    return true;
  }

 private:
  // Somewhere at least 45 px from the rat, so a stationary player never scores.
  void placeTipAway() {
    for (int attempt = 0; attempt < 24; ++attempt) {
      const float x = static_cast<float>(rng_.range(14, static_cast<int>(kPanelW) - 14));
      const float y = static_cast<float>(rng_.range(kFieldTop + 8, kFieldBottom - 10));
      const float dx = x - px_;
      const float dy = y - py_;
      if (dx * dx + dy * dy >= 45.0f * 45.0f) {
        tipX_ = x;
        tipY_ = y;
        return;
      }
    }
    // Could not find room (a corner); put it in the opposite corner, which is
    // always far enough away on a 128x160 panel.
    tipX_ = px_ < kPanelW / 2 ? kPanelW - 16 : 16;
    tipY_ = py_ < 73 ? 116 : 28;
  }

  static constexpr float kSeconds = 20.0f;
  static constexpr float kPanelW = static_cast<float>(gfx::kPanelWidth);
  static constexpr float kPanelH = static_cast<float>(gfx::kPanelHeight);
  Rng rng_{1};
  float t_ = 0.0f;
  float timeLeft_ = kSeconds;
  float px_ = 64.0f, py_ = 110.0f;
  float tipX_ = 64.0f, tipY_ = 40.0f;
  float tipDrawX_ = 64.0f, tipDrawY_ = 40.0f;
  uint32_t score_ = 0;
  uint16_t catches_ = 0;
  bool finished_ = false;
};

// =============================================================================
// Beat Drop - a marker sweeps, hit the button when it is over the sweet spot.
// 20 seconds. Tests the button rather than the stick, and rewards rhythm.
// =============================================================================
class BeatDrop final : public Minigame {
 public:
  const char* name() const override { return "Beat Drop"; }
  const char* hint() const override { return "hit the green"; }
  const char* controlHint() const override { return "tap center with button"; }

  void reset(uint32_t seed) override {
    Rng rng(seed);
    speed_ = 0.55f + static_cast<float>(rng.range(0, 20)) * 0.02f;   // sweeps/s
    pos_ = 0.0f;
    dir_ = 1.0f;
    timeLeft_ = kSeconds;
    score_ = 0;
    hits_ = 0;
    misses_ = 0;
    combo_ = 0;
    flash_ = 0.0f;
    hitFlash_ = false;
    finished_ = false;
    lastPressed_ = false;
  }

  void update(const Input& in, float dt) override {
    if (finished_) return;
    timeLeft_ -= dt;
    if (flash_ > 0.0f) flash_ -= dt;
    if (timeLeft_ <= 0.0f) {
      timeLeft_ = 0.0f;
      finished_ = true;
      return;
    }

    pos_ += dir_ * speed_ * dt;
    if (pos_ > 1.0f) { pos_ = 2.0f - pos_; dir_ = -1.0f; }
    if (pos_ < 0.0f) { pos_ = -pos_; dir_ = 1.0f; }

    // Only an edge counts, and it is consumed, so holding the button cannot
    // farm hits.
    const bool edge = in.pressed && !lastPressed_;
    lastPressed_ = in.pressed;
    if (!edge) return;

    const float d = fabsf(pos_ - 0.5f);   // the sweet spot is the middle
    flash_ = 0.16f;
    hitFlash_ = d < 0.28f;
    if (d < 0.05f) {
      score_ += 30;
      ++hits_;
      ++combo_;
    } else if (d < 0.14f) {
      score_ += 12;
      ++hits_;
      ++combo_;
    } else if (d < 0.28f) {
      score_ += 3;
      ++combo_;
    } else {
      ++misses_;   // no penalty beyond the wasted press
      combo_ = 0;
    }
  }

  void draw(gfx::Canvas& c) const override {
    c.fill(gfx::rgb565(28, 26, 40));

    // The track, and the two scoring bands drawn exactly where they score: the
    // bright green is the 30-point band (+-0.05), the dim one the 12-point band
    // (+-0.14). It used to draw a 16 px green that matched neither, so the game
    // asked the player to "press on green" and then paid them for missing it.
    const int16_t y = 96;
    c.rect(12, y, 104, 10, gfx::rgb565(52, 48, 70));
    c.rect(static_cast<int16_t>(12 + (0.5f - 0.14f) * 104.0f), y,
           static_cast<int16_t>(0.28f * 104.0f), 10, gfx::rgb565(72, 96, 80));
    c.rect(static_cast<int16_t>(12 + (0.5f - 0.05f) * 104.0f), y,
           static_cast<int16_t>(0.10f * 104.0f), 10, gfx::rgb565(120, 210, 130));

    // the marker
    const int16_t mx = static_cast<int16_t>(12 + pos_ * 104.0f);
    c.rect(static_cast<int16_t>(mx - 2), static_cast<int16_t>(y - 8), 4, 26,
           gfx::rgb565(240, 200, 96));

    // Every press is answered on the track itself: a ring that bursts out of
    // the green, green when it scored and red when it was a whiff. The stats
    // line this replaced moved on every press; without this a single press left
    // no picture at all, which is what the review's "a push shows within six
    // frames" is there to catch.
    if (flash_ > 0.0f) {
      const uint16_t col = hitFlash_ ? gfx::rgb565(150, 255, 170) : gfx::rgb565(255, 96, 110);
      const float grow = (0.16f - flash_) * 110.0f;
      for (uint8_t i = 0; i < 8; ++i) {
        const float a = static_cast<float>(i) * 0.7853982f;
        c.circle(static_cast<int16_t>(64 + cosf(a) * (6.0f + grow)), 101,
                 static_cast<int16_t>(2.0f + grow * 0.06f), col);
      }
    }

    // The star and the hourglass, and - instead of the "N hits M miss" stats
    // line - a combo: a flame and the count of presses that have landed in a
    // row. A streak is the thing a timing game is actually about, and a number
    // under a flame reads at a glance where a sentence does not.
    gfx::hud::score(c, score_);
    gfx::hud::clock(c, timeLeft_, kSeconds);
    if (combo_ >= 2) {
      char buf[10];
      snprintf(buf, sizeof buf, "x%u", static_cast<unsigned>(combo_));
      const int16_t w = gfx::textWidth(buf, 2);
      const int16_t left = static_cast<int16_t>(64 - (w + 14) / 2);
      gfx::hud::flame(c, static_cast<int16_t>(left + 5), 54, 14,
                      combo_ >= 5 ? gfx::hud::kRed : gfx::hud::kGold);
      gfx::drawText(c, buf, static_cast<int16_t>(left + 13), 46, kHudAccent, 2);
    }
  }

  bool finished() const override { return finished_; }
  uint32_t score() const override { return score_; }

  Reaction reaction() const override {
    return hits_ >= 8 ? Reaction::Cheering : (hits_ >= 3 ? Reaction::Neutral : Reaction::Worried);
  }

  bool demoInput(Input& out) const override {
    // The game only counts an edge, so holding "pressed" in the window scores
    // once and then waits, exactly like a person tapping.
    const bool inWindow = fabsf(pos_ - 0.5f) < 0.04f;
    out.pressed = inWindow && !lastPressed_;
    out.button = inWindow;
    return true;
  }

 private:
  static constexpr float kSeconds = 20.0f;
  float speed_ = 0.6f;
  float pos_ = 0.0f;
  float dir_ = 1.0f;
  float timeLeft_ = kSeconds;
  uint32_t score_ = 0;
  uint16_t hits_ = 0;
  uint16_t misses_ = 0;
  uint16_t combo_ = 0;
  float flash_ = 0.0f;      // a press is answered for this long
  bool hitFlash_ = false;   // and the answer is green when it scored
  bool finished_ = false;
  bool lastPressed_ = false;
};

CheeseRush g_cheeseRush;
Nuzzle g_nuzzle;
TailChase g_tailChase;
BeatDrop g_beatDrop;
// =============================================================================
// Simon Squeak - four quadrants, four notes. The pet squeaks a phrase, you
// squeak it back with the stick. This is the game the audio engine was for: each
// quadrant has its own pitch, so the phrase is as much heard as seen.
// =============================================================================
class SimonSqueak final : public Minigame {
 public:
  const char* name() const override { return "Simon Squeak"; }
  const char* hint() const override { return "copy the lights"; }
  const char* controlHint() const override { return "push stick each direction"; }

  void reset(uint32_t seed) override {
    Rng rng(seed);
    length_ = 0;
    for (uint8_t i = 0; i < kMaxLength; ++i) seq_[i] = static_cast<uint8_t>(rng.range(0, 3));
    length_ = 2;
    showPos_ = 0;
    inputPos_ = 0;
    phase_ = Phase::Show;
    flash_ = 0.0f;
    since_ = 0.0f;
    t_ = 0.0f;
    timeLeft_ = kSeconds;
    score_ = 0;
    streak_ = 0;
    finished_ = false;
    wrongDir_ = 0xFF;
    mistakeLeft_ = 0.0f;
    lastDir_ = 0;
    note_ = 0;
    demoOdd_ = false;
    demoDir_ = 0;
  }

  void update(const Input& in, float dt) override {
    if (finished_) return;
    timeLeft_ -= dt;
    if (timeLeft_ <= 0.0f) {
      timeLeft_ = 0.0f;
      finished_ = true;
      note_ = 0;
      return;
    }

    // Keep a wrong answer on screen briefly before handing off to Results. The
    // old version disappeared on the same frame the player missed, so the
    // only feedback was a score that stopped increasing.
    if (mistakeLeft_ > 0.0f) {
      mistakeLeft_ -= dt;
      if (mistakeLeft_ <= 0.0f) {
        mistakeLeft_ = 0.0f;
        finished_ = true;
      }
      return;
    }

    t_ += dt;
    if (phase_ == Phase::Show) {
      since_ += dt;
      // Flash each note in turn: it lights the quadrant and holds the pitch.
      const uint8_t g = seq_[showPos_];
      if (since_ < kFlash) {
        flash_ = 1.0f;
        note_ = noteOf(g);
      } else if (since_ < kFlash + kGap) {
        flash_ = 0.0f;
        note_ = 0;
      } else {
        since_ = 0.0f;
        flash_ = 0.0f;
        if (++showPos_ >= length_) {
          showPos_ = 0;
          inputPos_ = 0;
          phase_ = Phase::Wait;
          note_ = 0;
        }
      }
      return;
    }

    // Waiting for the player. A push counts once: the direction has to return
    // near centre before the next one, so holding the stick cannot repeat a note.
    const int8_t dir = stickDirection(in);
    if (dir == 0) {
      lastDir_ = 0;
      return;
    }
    if (dir == lastDir_) return;
    lastDir_ = dir;

    if (dir == static_cast<int8_t>(seq_[inputPos_]) + 1) {
      note_ = noteOf(dir - 1);
      ++streak_;
      // 40 a note: a perfect eight-note run is 1400, in line with Cheese Rush
      // (1330) and Beat Drop (1560) rather than dwarfing them.
      score_ = static_cast<uint32_t>(streak_) * 40;
      if (++inputPos_ >= length_) {
        if (length_ >= kMaxLength) {
          finished_ = true;   // the whole phrase, no mistakes: a win
          note_ = 0;
          return;
        }
        ++length_;
        showPos_ = 0;
        inputPos_ = 0;
        since_ = 0.0f;
        phase_ = Phase::Show;
      }
    } else {
      // A wrong note ends the run, which is what makes the phrase worth holding
      // in your head. Hold the selected quadrant and a clear prompt for a beat
      // so the player sees why the run ended.
      wrongDir_ = static_cast<uint8_t>(dir - 1);
      mistakeLeft_ = kMistakeCue;
      note_ = 0;
    }
  }

  void draw(gfx::Canvas& c) const override {
    c.fill(gfx::rgb565(24, 22, 34));

    // The four quadrants fill the field. Lighting one is the whole feedback, so
    // they are large and separated rather than a small grid in the middle.
    const int16_t x0 = 6, y0 = 22, w = 56, h = 58, gap = 4;
    for (uint8_t i = 0; i < 4; ++i) {
      const int16_t qx = static_cast<int16_t>(x0 + (i % 2) * (w + gap));
      const int16_t qy = static_cast<int16_t>(y0 + (i / 2) * (h + gap));
      const bool lit = litIndex() == i;
      const bool wrong = mistakeLeft_ > 0.0f && wrongDir_ == i;
      const uint16_t base[4] = {gfx::rgb565(70, 96, 120), gfx::rgb565(120, 84, 96),
                                gfx::rgb565(96, 116, 76), gfx::rgb565(110, 96, 132)};
      const uint16_t bright[4] = {gfx::rgb565(150, 210, 240), gfx::rgb565(240, 180, 190),
                                  gfx::rgb565(190, 230, 150), gfx::rgb565(210, 190, 250)};
      c.rect(qx, qy, w, h, wrong ? kMistakeColour : (lit ? bright[i] : base[i]));
      c.frameRect(qx, qy, w, h, gfx::rgb565(20, 18, 28));
    }

    // Directions written on the quadrants, so the mapping never has to be guessed.
    // Outlined, because the quadrant behind a label changes brightness when it
    // lights: dark text is right when it is lit and wrong when it is not. A ring
    // is right both ways, and on a TN panel it is the difference between a
    // readable direction and a smudge.
    auto label = [&c](const char* text, int16_t cx, int16_t cy) {
      const int16_t w2 = gfx::textWidth(text, 1);
      gfx::drawTextOutlined(c, text, static_cast<int16_t>(cx - w2 / 2), cy, kHudInk, kHudShadow, 1);
    };
    label("up", static_cast<int16_t>(x0 + w / 2), static_cast<int16_t>(y0 + 24));
    label("right", static_cast<int16_t>(x0 + w + gap + w / 2), static_cast<int16_t>(y0 + 24));
    label("down", static_cast<int16_t>(x0 + w / 2), static_cast<int16_t>(y0 + h + gap + 24));
    label("left", static_cast<int16_t>(x0 + w + gap + w / 2),
          static_cast<int16_t>(y0 + h + gap + 24));

    // The top band: the star and the number, the phrase length as a pip for
    // each note in it, and the draining hourglass.
    gfx::hud::score(c, score_);
    gfx::hud::pips(c, 50, 9, length_, length_, gfx::hud::kGold, 6, 2);
    gfx::hud::clock(c, timeLeft_, kSeconds);

    // Whose turn it is, drawn rather than written: a speaker with sound coming
    // out of it while the phrase plays, a button light pulsing when it is the
    // player's turn, a red cross when a note was wrong. The words "listen",
    // "your turn" and "wrong!" are what this replaces - the panel has room for
    // one picture, not a sentence, and the picture is faster to read.
    const bool myTurn = phase_ == Phase::Wait;
    const float beat = 0.5f + 0.5f * sinf(t_ * 6.0f);
    const uint16_t turnColour =
        mistakeLeft_ > 0.0f
            ? kMistakeColour
            : (myTurn ? gfx::rgb565(170, static_cast<uint8_t>(235 + 20 * beat), 180) : kHudDim);
    // The bar breathes on the same beat the old word "your turn" did, so a
    // panel that is waiting on the player is never a still picture.
    const int16_t pulse = static_cast<int16_t>(4 + 10 * beat);
    c.rect(static_cast<int16_t>(64 - pulse), 142, static_cast<int16_t>(2 * pulse), 2, turnColour);
    if (mistakeLeft_ > 0.0f) {
      gfx::hud::cross(c, 64, 152, 5, kMistakeColour);
    } else if (myTurn) {
      gfx::hud::buttonLight(c, 64, 152, 3, beat, turnColour);
    } else {
      gfx::hud::speaker(c, 59, 152, 5, kHudInk);
    }
  }

  bool finished() const override { return finished_; }
  uint32_t score() const override { return score_; }

  Reaction reaction() const override {
    return streak_ >= 6 ? Reaction::Cheering
                        : (finished_ && streak_ == 0 ? Reaction::Worried : Reaction::Neutral);
  }

  // The pitch the game wants sounded this frame, or 0. The app hands this to the
  // mixer, which is how a game gets audio without knowing a pin exists.
  uint16_t toneHz() const override { return note_; }

  uint8_t lengthNow() const { return length_; }

  bool demoInput(Input& out) const override {
    // A push and a release on alternate frames: the game only counts an edge, so
    // holding a direction would answer one note and then stall.
    out.x = 0;
    out.y = 0;
    demoOdd_ = !demoOdd_;
    if (!demoOdd_) return true;   // released: no deflection
    if (phase_ != Phase::Wait) return true;
    // Answer the note it is waiting for. Doing it perfectly is the point: the
    // test asks whether the game is winnable, not whether it is hard.
    demoDir_ = static_cast<int8_t>(seq_[inputPos_] + 1);
    out.x = demoDir_ == 2 ? 100 : (demoDir_ == 4 ? -100 : 0);
    out.y = demoDir_ == 1 ? 100 : (demoDir_ == 3 ? -100 : 0);
    return true;
  }

 private:
  enum class Phase : uint8_t { Show, Wait };

  // Eight notes is a real memory challenge. At 0.8 s per note, the whole
  // growing phrase (2+3+...+8 = 35 notes) is shown in about 28 s: long enough
  // to read each light, but still short enough to finish in one sitting.
  static constexpr uint8_t kMaxLength = 8;
  static constexpr float kFlash = 0.62f;
  static constexpr float kGap = 0.18f;
  static constexpr float kSeconds = 60.0f;
  static constexpr float kMistakeCue = 0.85f;
  static constexpr uint16_t kMistakeColour = gfx::rgb565(255, 96, 96);

  static uint16_t noteOf(uint8_t quadrant) {
    static const uint16_t kNotes[4] = {523, 659, 784, 1047};   // C5 E5 G5 C6
    return kNotes[quadrant & 3];
  }

  uint8_t litIndex() const {
    if (phase_ == Phase::Show && flash_ > 0.0f) return seq_[showPos_];
    if (note_ != 0 && lastDir_ != 0) return static_cast<uint8_t>(lastDir_ - 1);
    return 0xFF;
  }

  uint8_t seq_[kMaxLength] = {0};
  uint8_t length_ = 2;
  uint8_t showPos_ = 0;
  uint8_t inputPos_ = 0;
  Phase phase_ = Phase::Show;
  float flash_ = 0.0f;
  float since_ = 0.0f;
  float t_ = 0.0f;        // run clock, for the "your turn" pulse
  float timeLeft_ = kSeconds;
  uint32_t score_ = 0;
  uint8_t streak_ = 0;
  bool finished_ = false;
  uint8_t wrongDir_ = 0xFF;
  float mistakeLeft_ = 0.0f;
  int8_t lastDir_ = 0;
  uint16_t note_ = 0;
  mutable bool demoOdd_ = false;
  mutable int8_t demoDir_ = 0;
};

SimonSqueak g_simon;

// =============================================================================
// Whisker Reflex - the rat's whiskers twitch, you answer with the stick. Twenty
// seconds, one cue at a time: a direction glows and has to be pushed before the
// window closes. Unlike Simon there is nothing to remember - it is a reaction
// game, and the score is mostly how fast the answer came.
// =============================================================================
class WhiskerReflex final : public Minigame {
 public:
  const char* name() const override { return "Whisker Reflex"; }
  const char* hint() const override { return "push the glow"; }
  const char* controlHint() const override { return "push stick before bar ends"; }

  void reset(uint32_t seed) override {
    rng_ = Rng(seed | 1u);
    timeLeft_ = kSeconds;
    score_ = 0;
    hits_ = 0;
    misses_ = 0;
    streak_ = 0;
    finished_ = false;
    target_ = 0;
    since_ = kFirstGap;
    lastDir_ = 0;
    flash_ = 0.0f;
    hit_ = false;
    t_ = 0.0f;
  }

  void update(const Input& in, float dt) override {
    if (finished_) return;
    timeLeft_ -= dt;
    if (timeLeft_ <= 0.0f) {
      timeLeft_ = 0.0f;
      finished_ = true;
      target_ = 0;
      return;
    }
    if (flash_ > 0.0f) flash_ -= dt;
    t_ += dt;

    if (target_ == 0) {   // between cues: let the hand come back to centre
      since_ -= dt;
      if (since_ <= 0.0f) nextCue();
      return;
    }

    since_ += dt;
    const int8_t dir = stickDirection(in);
    if (dir == 0) {
      lastDir_ = 0;
    } else if (dir != lastDir_) {
      lastDir_ = dir;
      if (dir == target_) {
        // 20 for the answer, plus up to 10 for how quickly it came. A fast
        // player answers about forty cues in twenty seconds, which is 1200 - the
        // same order as Simon Squeak (1400) rather than dwarfing it. The first
        // numbers here paid 60 a cue and scored 2900.
        const float speed = 1.0f - since_ / kWindow;
        score_ += 20 + static_cast<uint32_t>(10.0f * (speed < 0.0f ? 0.0f : speed));
        ++hits_;
        ++streak_;
        flash_ = 0.25f;
        hit_ = true;
      } else {
        ++misses_;
        streak_ = 0;
        flash_ = 0.25f;
        hit_ = false;
      }
      endCue();
      return;
    }
    if (since_ >= kWindow) {   // too slow: the whisker drops
      ++misses_;
      streak_ = 0;
      flash_ = 0.25f;
      hit_ = false;
      endCue();
    }
  }

  void draw(gfx::Canvas& c) const override {
    const uint16_t ink = gfx::rgb565(226, 214, 208);
    const uint16_t dim = kHudDim;
    const uint16_t lit = gfx::rgb565(250, 214, 130);
    c.fill(gfx::rgb565(34, 28, 32));

    // The face, so the whiskers belong to something - and it breathes. A reflex
    // game spends most of its time waiting for the next cue, and a completely
    // still screen between cues reads as "it has stopped working"; the review
    // tool measured 17% of frames changing and called it a dead picture.
    const int16_t breathe = static_cast<int16_t>(1.0f + 0.5f * (1.0f + sinf(t_ * 2.6f)));
    c.circle(64, 80, static_cast<int16_t>(21 + breathe), gfx::rgb565(198, 168, 148));
    c.circle(56, 74, 4, gfx::rgb565(36, 30, 30));
    c.circle(72, 74, 4, gfx::rgb565(36, 30, 30));
    c.circle(64, 84, 3, gfx::rgb565(232, 158, 168));
    c.circle(46, 68, 8, gfx::rgb565(178, 150, 132));
    c.circle(82, 68, 8, gfx::rgb565(178, 150, 132));

    // Four whiskers, one per direction, in the file's order: up, right, down,
    // left. The glowing one is the cue.
    const int16_t cx[4] = {64, 108, 64, 20};
    const int16_t cy[4] = {40, 80, 120, 80};
    for (uint8_t i = 0; i < 4; ++i) {
      const bool on = target_ == static_cast<int8_t>(i + 1);
      const uint16_t col = on ? lit : dim;
      // The waiting whiskers quiver, one pixel, out of phase: it costs nothing
      // and it is the difference between a drawing and a rat.
      const int16_t quiver = static_cast<int16_t>((i & 1) ? (sinf(t_ * 7.0f + i) > 0 ? 1 : 0)
                                                          : (sinf(t_ * 7.0f + i) > 0 ? 0 : 1));
      const int16_t bx = static_cast<int16_t>(cx[i] + ((i == 2 || i == 3) ? quiver : 0));
      const int16_t by = static_cast<int16_t>(cy[i] + ((i == 0 || i == 2) ? quiver : 0));
      c.line(64, 80, bx, by, col);
      c.circle(bx, by, on ? 8 : 5, col);
      if (on) c.circle(bx, by, 3, kHudInk);
      // A chevron pointing the way the whisker answers, just beyond the bulb
      // it belongs to. The words "up", "right", "down", "left" used to sit
      // here: they were 25 px wide on a 16 px margin and the picture already
      // says which way it points.
      const int16_t ax[4] = {64, 121, 64, 7};
      const int16_t ay[4] = {24, 80, 132, 80};
      gfx::hud::arrow(c, ax[i], ay[i], i, 4, on ? lit : dim);
    }
    (void)ink;

    gfx::hud::score(c, score_, 3, 2);
    gfx::hud::clock(c, timeLeft_, kSeconds, 125, 2, 2);
    // Instead of a "N hit M miss" tally: the streak. A flame and its count,
    // bottom centre, which is where the player is already looking after a cue.
    if (streak_ >= 2) {
      char buf[10];
      snprintf(buf, sizeof buf, "x%u", static_cast<unsigned>(streak_));
      const int16_t w = gfx::textWidth(buf, 2);
      const int16_t left = static_cast<int16_t>(64 - (w + 14) / 2);
      gfx::hud::flame(c, static_cast<int16_t>(left + 5), 156, 13,
                      streak_ >= 6 ? gfx::hud::kRed : gfx::hud::kGold);
      gfx::drawText(c, buf, static_cast<int16_t>(left + 13), 148, kHudAccent, 2);
    }

    // How long is left to answer. Without it the player has no idea whether the
    // whisker is about to drop, and a game of pure guesswork about timing is
    // not a reflex game - it is a coin toss.
    const int16_t barY = 138;
    c.rect(14, barY, 100, 4, gfx::rgb565(58, 50, 54));
    if (target_ != 0) {
      const float left = 1.0f - since_ / kWindow;
      const int16_t width = static_cast<int16_t>(100.0f * (left < 0.0f ? 0.0f : left));
      if (width > 0) {
        const uint16_t bar = left > 0.5f   ? gfx::rgb565(150, 230, 150)
                             : left > 0.2f ? gfx::rgb565(240, 214, 120)
                                           : gfx::rgb565(240, 120, 120);
        c.rect(14, barY, width, 4, bar);
      }
    }
  }

  bool finished() const override { return finished_; }
  uint32_t score() const override { return score_; }

  Reaction reaction() const override {
    return hits_ >= 10 ? Reaction::Cheering : (hits_ == 0 ? Reaction::Worried : Reaction::Neutral);
  }

  bool demoInput(Input& out) const override {
    // Push on one frame and release on the next: the game counts a push as an
    // edge, so holding a direction answers one cue and then sits there.
    out.x = 0;
    out.y = 0;
    demoOdd_ = !demoOdd_;
    if (!demoOdd_ || target_ == 0) return true;
    out.x = target_ == 2 ? 100 : (target_ == 4 ? -100 : 0);
    out.y = target_ == 1 ? 100 : (target_ == 3 ? -100 : 0);
    return true;
  }

 private:
  static constexpr float kSeconds = 20.0f;
  static constexpr float kWindow = 0.70f;   // time to answer a cue
  static constexpr float kGap = 0.30f;      // pause between cues
  static constexpr float kFirstGap = 0.20f;

  void nextCue() {
    int8_t next = static_cast<int8_t>(rng_.range(1, 4));
    if (next == target_) next = static_cast<int8_t>(next % 4 + 1);
    target_ = next;
    since_ = 0.0f;
    lastDir_ = 0;
  }

  void endCue() {
    target_ = 0;
    since_ = kGap;
    lastDir_ = 0;
  }

  Rng rng_{1};
  float timeLeft_ = kSeconds;
  uint32_t score_ = 0;
  uint16_t hits_ = 0;
  uint16_t misses_ = 0;
  uint16_t streak_ = 0;
  bool finished_ = false;
  int8_t target_ = 0;
  float t_ = 0.0f;        // run clock, for the breathing and the quiver
  float since_ = 0.0f;
  float flash_ = 0.0f;
  bool hit_ = false;
  int8_t lastDir_ = 0;
  mutable bool demoOdd_ = false;
};

WhiskerReflex g_whiskerReflex;

// =============================================================================
// Maze Runner - a real maze, a 7x8 grid of 16 px cells, and the stick moves the
// rat one cell per push. Twenty seconds, and every maze reached is worth 200:
// the score is how many you get through, so a good run restarts the maze under
// your fingers. The grid is carved by an iterative depth-first walk (no
// recursion: 56 cells is fine, but a recursive carve on a 264 KB device is a
// habit that does not scale) so every maze is connected and solvable.
// =============================================================================
class MazeRunner final : public Minigame {
 public:
  const char* name() const override { return "Maze Runner"; }
  const char* hint() const override { return "find the cheese"; }
  const char* controlHint() const override { return "hold stick through gaps"; }

  void reset(uint32_t seed) override {
    rng_ = Rng(seed | 1u);
    timeLeft_ = kSeconds;
    score_ = 0;
    mazes_ = 0;
    finished_ = false;
    lastDir_ = 0;
    newMaze();
  }

  void update(const Input& in, float dt) override {
    if (finished_) return;
    timeLeft_ -= dt;
    if (timeLeft_ <= 0.0f) {
      timeLeft_ = 0.0f;
      finished_ = true;
      return;
    }

    // A push steps at once, and holding keeps stepping - the way every maze game
    // on a d-pad has ever worked. Requiring a push and a release per cell made a
    // 25-step maze cost twenty-five deliberate taps, and the score was measuring
    // how fast a hand can click rather than how well it can navigate: a slow
    // hand scored 30% of an autopilot that could click fifteen times a second.
    if (flash_ > 0.0f) flash_ -= dt;
    const int8_t dir = stickDirection(in);
    if (dir == 0) {
      lastDir_ = 0;
      repeat_ = 0.0f;
      return;
    }
    if (dir != lastDir_) {
      lastDir_ = dir;
      repeat_ = kRepeat;
      step(dir);
      return;
    }
    repeat_ -= dt;
    if (repeat_ <= 0.0f) {
      repeat_ = kRepeat;
      step(dir);
    }
  }

  void draw(gfx::Canvas& c) const override {
    const uint16_t wall = gfx::rgb565(148, 132, 120);
    const uint16_t open = gfx::rgb565(38, 32, 34);
    c.fill(open);

    for (uint8_t cell = 0; cell < kCells; ++cell) {
      const int16_t x = cellX(cell);
      const int16_t y = cellY(cell);
      if (hasWall(cell, 1)) c.rect(x, y, kCell, kWall, wall);
      if (hasWall(cell, 4)) c.rect(x, y, kWall, kCell, wall);
      if (rowOf(cell) == kRows - 1 && hasWall(cell, 3)) c.rect(x, y + kCell - kWall, kCell, kWall, wall);
      if (colOf(cell) == kCols - 1 && hasWall(cell, 2)) c.rect(x + kCell - kWall, y, kWall, kCell, wall);
    }

    // A soft breadcrumb makes backtracking legible in a hand-carved maze. A
    // visited cell is already tracked for scoring, so this adds no new maze
    // state; keep the rat's current cell clear for a crisp silhouette.
    const uint16_t trail = gfx::rgb565(92, 130, 128);
    for (uint8_t cell = 0; cell < kCells; ++cell) {
      if (seen_[cell] && cell != at_) {
        c.circle(static_cast<int16_t>(cellX(cell) + kCell / 2),
                 static_cast<int16_t>(cellY(cell) + kCell / 2), 2, trail);
      }
    }

    // The goal: a cheese wedge, so the target is never a guess.
    const int16_t gx = cellX(kGoal);
    const int16_t gy = cellY(kGoal);
    c.triangle(static_cast<int16_t>(gx + 3), static_cast<int16_t>(gy + 4),
               static_cast<int16_t>(gx + 13), static_cast<int16_t>(gy + 7),
               static_cast<int16_t>(gx + 3), static_cast<int16_t>(gy + 13),
               gfx::rgb565(248, 206, 92));

    // The rat: body and two ears, small enough for a 16 px cell.
    const int16_t rx = static_cast<int16_t>(cellX(at_) + kCell / 2);
    const int16_t ry = static_cast<int16_t>(cellY(at_) + kCell / 2);
    const uint16_t coat = flash_ > 0.0f ? gfx::rgb565(240, 120, 120) : gfx::rgb565(214, 196, 186);
    c.circle(rx, ry, 5, coat);
    c.circle(static_cast<int16_t>(rx - 4), static_cast<int16_t>(ry - 4), 2, coat);
    c.circle(static_cast<int16_t>(rx + 4), static_cast<int16_t>(ry - 4), 2, coat);

    gfx::hud::score(c, score_, 3, 2);
    gfx::hud::clock(c, timeLeft_, kSeconds, 125, 2, 2);
    // A blocked push is a red burst between the two read-outs. It used to be
    // the word "wall!", which is a word to read in the middle of a maze.
    if (flash_ > 0.0f) gfx::hud::star(c, 64, 11, 6, kHudBad);
    // The maze count is a flag and a number on the bottom strip, the way a
    // stage counter is drawn - not the sentence "maze 2".
    char buf[8];
    snprintf(buf, sizeof buf, "%u", static_cast<unsigned>(mazes_ + 1));
    const int16_t w = static_cast<int16_t>(12 + gfx::textWidth(buf, 1));
    const int16_t fx = static_cast<int16_t>(64 - w / 2);
    gfx::hud::flag(c, fx, 147, 11);
    gfx::drawText(c, buf, static_cast<int16_t>(fx + 12), 150, kHudDim, 1);
  }

  bool finished() const override { return finished_; }
  uint32_t score() const override { return score_; }

  Reaction reaction() const override {
    return mazes_ >= 3 ? Reaction::Cheering : (mazes_ == 0 ? Reaction::Worried : Reaction::Neutral);
  }

  bool demoInput(Input& out) const override {
    // Holds the direction towards the next step, which is what a player does -
    // the game steps on the push and then repeats.
    out.x = 0;
    out.y = 0;
    if (at_ == kGoal) return true;
    const int8_t dir = firstStepToGoal();
    out.x = dir == 2 ? 100 : (dir == 4 ? -100 : 0);
    out.y = dir == 1 ? 100 : (dir == 3 ? -100 : 0);
    return true;
  }

 private:
  static constexpr float kSeconds = 20.0f;
  static constexpr uint8_t kCols = 7;
  static constexpr uint8_t kRows = 8;
  static constexpr uint8_t kCells = kCols * kRows;
  static constexpr int16_t kCell = 16;
  static constexpr int16_t kWall = 2;
  static constexpr int16_t kGridX = 8;    // 7 * 16 = 112 px, centred on 128
  static constexpr int16_t kGridY = 18;   // 8 * 16 = 128 px, down to the field line
  static constexpr uint8_t kStart = 0;
  static constexpr uint8_t kGoal = kCells - 1;
  static constexpr float kRepeat = 0.16f;   // seconds per cell while held

  static uint8_t rowOf(uint8_t cell) { return static_cast<uint8_t>(cell / kCols); }
  static uint8_t colOf(uint8_t cell) { return static_cast<uint8_t>(cell % kCols); }
  static int16_t cellX(uint8_t cell) {
    return static_cast<int16_t>(kGridX + colOf(cell) * kCell);
  }
  static int16_t cellY(uint8_t cell) {
    return static_cast<int16_t>(kGridY + rowOf(cell) * kCell);
  }
  // N 1, E 2, S 4, W 8.
  static uint8_t bitOf(int8_t dir) { return static_cast<uint8_t>(1u << (dir - 1)); }
  static int8_t opposite(int8_t dir) { return static_cast<int8_t>(((dir + 1) % 4) + 1); }

  bool hasWall(uint8_t cell, int8_t dir) const {
    return (walls_[cell] & bitOf(dir)) != 0;
  }
  // The outer walls are never carved, so "no wall" also means "not off the grid".
  bool canStep(uint8_t cell, int8_t dir) const { return !hasWall(cell, dir); }

  static uint8_t stepCell(uint8_t cell, int8_t dir) {
    switch (dir) {
      case 1: return static_cast<uint8_t>(cell - kCols);
      case 2: return static_cast<uint8_t>(cell + 1);
      case 3: return static_cast<uint8_t>(cell + kCols);
      default: return static_cast<uint8_t>(cell - 1);
    }
  }

  void open(uint8_t a, int8_t dir) {
    const uint8_t b = stepCell(a, dir);
    walls_[a] = static_cast<uint8_t>(walls_[a] & ~bitOf(dir));
    walls_[b] = static_cast<uint8_t>(walls_[b] & ~bitOf(opposite(dir)));
  }

  void step(int8_t dir) {
    if (!canStep(at_, dir)) {
      flash_ = 0.45f;   // hold the red rat and "wall!" long enough to notice
      return;
    }
    at_ = stepCell(at_, dir);
    // Two points for ground not yet covered this maze, so the number moves as
    // you go and a maze you did not finish still pays for the part you walked.
    // Paying only for completions made the score jump in blocks of two hundred,
    // and a player 15% slower than the autopilot finished a whole block fewer:
    // 70% of the score for 85% of the running.
    if (!seen_[at_]) {
      seen_[at_] = true;
      score_ += 2;
    }
    if (at_ == kGoal) {
      score_ += 120;
      ++mazes_;
      newMaze();
    }
  }

  void newMaze() {
    for (uint8_t i = 0; i < kCells; ++i) walls_[i] = 0x0F;
    bool visited[kCells] = {};
    uint8_t stack[kCells];
    uint8_t sp = 0;
    uint8_t cell = kStart;
    visited[cell] = true;
    stack[sp++] = cell;
    while (sp > 0) {
      cell = stack[sp - 1];
      uint8_t options[4];
      uint8_t n = 0;
      if (rowOf(cell) > 0 && !visited[cell - kCols]) options[n++] = 1;
      if (colOf(cell) < kCols - 1 && !visited[cell + 1]) options[n++] = 2;
      if (rowOf(cell) < kRows - 1 && !visited[cell + kCols]) options[n++] = 3;
      if (colOf(cell) > 0 && !visited[cell - 1]) options[n++] = 4;
      if (n == 0) {
        --sp;
        continue;
      }
      const int8_t pick = static_cast<int8_t>(options[rng_.range(0, n - 1)]);
      const uint8_t next = stepCell(cell, pick);
      open(cell, pick);
      visited[next] = true;
      stack[sp++] = next;
    }
    at_ = kStart;
    lastDir_ = 0;
    for (uint8_t i = 0; i < kCells; ++i) seen_[i] = false;
    seen_[kStart] = true;   // standing on it is not a point
  }

  // Breadth-first, so the autopilot walks the shortest way instead of feeling
  // its way along a wall. 56 cells of scratch on the stack is nothing.
  int8_t firstStepToGoal() const {
    uint8_t prev[kCells];
    bool seen[kCells] = {};
    uint8_t queue[kCells];
    uint8_t head = 0;
    uint8_t tail = 0;
    seen[at_] = true;
    prev[at_] = at_;
    queue[tail++] = at_;
    while (head < tail) {
      const uint8_t cell = queue[head++];
      if (cell == kGoal) break;
      for (int8_t dir = 1; dir <= 4; ++dir) {
        if (canStep(cell, dir)) {
          const uint8_t next = stepCell(cell, dir);
          if (!seen[next]) {
            seen[next] = true;
            prev[next] = cell;
            queue[tail++] = next;
          }
        }
      }
    }
    if (!seen[kGoal]) return 0;
    uint8_t from = kGoal;
    while (prev[from] != at_ && from != at_) from = prev[from];
    for (int8_t dir = 1; dir <= 4; ++dir) {
      if (canStep(at_, dir) && stepCell(at_, dir) == from) return dir;
    }
    return 0;
  }

  Rng rng_{1};
  uint8_t walls_[kCells] = {};
  bool seen_[kCells] = {};
  uint8_t at_ = kStart;
  float timeLeft_ = kSeconds;
  float flash_ = 0.0f;
  uint32_t score_ = 0;
  uint16_t mazes_ = 0;
  bool finished_ = false;
  float repeat_ = 0.0f;
  int8_t lastDir_ = 0;
};

MazeRunner g_mazeRunner;

// =============================================================================
// Cheese Snake - the oldest game there is, on a 16x18 grid of 7 px cells. Thirty
// seconds, hold the stick to keep turning, and every cheese is 50 points.
//
// It wraps at the edges and a bite of your own tail only costs you the back half,
// because this is a toy for a child and a pet: a run that ends in the first four
// seconds because a six-year-old cut a corner is not fun, it is a punishment. The
// score is how much you ate, and the snake therefore gets longer and harder to
// steer without ever telling you that you lost.
// =============================================================================
class CheeseSnake final : public Minigame {
 public:
  const char* name() const override { return "Cheese Snake"; }
  const char* hint() const override { return "eat the cheese"; }
  const char* controlHint() const override { return "turn stick; wrap around"; }

  void reset(uint32_t seed) override {
    rng_ = Rng(seed | 1u);
    timeLeft_ = kSeconds;
    score_ = 0;
    eaten_ = 0;
    finished_ = false;
    nipped_ = 0.0f;
    length_ = 4;
    head_ = 3;                       // body_[0..3] = cols 4..7 of the middle row
    still_ = 0.0f;
    for (uint8_t i = 0; i < 4; ++i) {
      body_[i] = static_cast<uint8_t>(kRows / 2 * kCols + 4 + i);
    }
    heading_ = 2;                    // right
    lastDir_ = 0;
    placeCheese();
  }

  void update(const Input& in, float dt) override {
    if (finished_) return;
    timeLeft_ -= dt;
    if (nipped_ > 0.0f) nipped_ -= dt;
    if (timeLeft_ <= 0.0f) {
      timeLeft_ = 0.0f;
      finished_ = true;
      return;
    }

    // The heading turns the moment the stick moves and stays until it moves
    // again: a snake cannot wait, so "do nothing" has to mean "keep going".
    const int8_t dir = stickDirection(in);
    if (dir != 0 && dir != lastDir_) {
      lastDir_ = dir;
      if (dir != opposite(heading_)) heading_ = dir;
    }
    if (dir == 0) lastDir_ = 0;

    still_ += dt;
    while (still_ >= kStep) {
      still_ -= kStep;
      moveOne();
      if (finished_) return;
    }
  }

  void draw(gfx::Canvas& c) const override {
    c.fill(gfx::rgb565(30, 26, 36));

    // A faint checkerboard, so movement is visible on an empty field.
    for (uint8_t row = 0; row < kRows; ++row) {
      for (uint8_t col = 0; col < kCols; ++col) {
        if (((row + col) & 1) == 0) continue;
        c.rect(xOf(col), yOf(row), kCell, kCell, gfx::rgb565(35, 30, 41));
      }
    }

    // The cheese: a wedge, in the corner of its cell.
    const uint8_t cr = static_cast<uint8_t>(cheese_ / kCols);
    const uint8_t cc = static_cast<uint8_t>(cheese_ % kCols);
    c.triangle(static_cast<int16_t>(xOf(cc) + 1), static_cast<int16_t>(yOf(cr) + 1),
               static_cast<int16_t>(xOf(cc) + kCell - 1), static_cast<int16_t>(yOf(cr) + 3),
               static_cast<int16_t>(xOf(cc) + 1), static_cast<int16_t>(yOf(cr) + kCell - 1),
               gfx::rgb565(248, 206, 92));

    // Body from the tail forward, so the head is drawn last and on top - and
    // read through the ring, because the head index moves and the tail is
    // "length cells back" from it. Drawing body_[0..length-1] instead showed the
    // first four cells the snake ever visited, for ever: the game was running
    // and the picture was not, which is the worst kind of bug to look at.
    for (int i = static_cast<int>(length_) - 1; i >= 0; --i) {
      const uint16_t at = static_cast<uint16_t>((head_ + kCells - i) % kCells);
      const uint8_t cell = body_[at];
      const uint8_t row = static_cast<uint8_t>(cell / kCols);
      const uint8_t col = static_cast<uint8_t>(cell % kCols);
      const bool head = i == static_cast<int>(length_ - 1);
      const uint16_t shade = head ? rgbHead()
                                  : (i & 1 ? gfx::rgb565(206, 190, 180)
                                           : gfx::rgb565(178, 162, 154));
      c.rect(xOf(col), yOf(row), kCell - 1, kCell - 1, shade);
      if (head) {
        c.pixel(static_cast<int16_t>(xOf(col) + 2), static_cast<int16_t>(yOf(row) + 2),
                gfx::rgb565(30, 26, 26));
        c.pixel(static_cast<int16_t>(xOf(col) + 4), static_cast<int16_t>(yOf(row) + 2),
                gfx::rgb565(30, 26, 26));
      }
    }

    gfx::hud::score(c, score_, 3, 2);
    gfx::hud::clock(c, timeLeft_, kSeconds, 125, 2, 2);
    // Pink alone was easy to miss on the moving field. A red cross between the
    // HUD and the grid is the cue that a bite cut the tail - it was the word
    // "NIP!", and a picture in the same place says it faster.
    if (nipped_ > 0.0f) {
      gfx::hud::cross(c, 64, 12, 4, kHudBad);
    }
    // The snake's length, drawn as itself: one dot per segment, the way the
    // animal is already drawn on the grid, instead of "length 7".
    const int16_t lx = static_cast<int16_t>(64 - static_cast<int16_t>(length_) * 2);
    gfx::hud::pips(c, lx, 152, length_, length_, gfx::hud::kGreen, 4, 2);
  }

  bool finished() const override { return finished_; }
  uint32_t score() const override { return score_; }

  Reaction reaction() const override {
    return eaten_ >= 10 ? Reaction::Cheering : (eaten_ == 0 ? Reaction::Worried : Reaction::Neutral);
  }

  bool demoInput(Input& out) const override {
    out.x = 0;
    out.y = 0;
    const int8_t dir = stepTowardsCheese();
    out.x = dir == 2 ? 100 : (dir == 4 ? -100 : 0);
    out.y = dir == 1 ? 100 : (dir == 3 ? -100 : 0);
    return true;
  }

 private:
  static constexpr float kSeconds = 30.0f;
  static constexpr float kStep = 0.16f;    // seconds per cell, held or not
  static constexpr uint8_t kCols = 16;
  static constexpr uint8_t kRows = 18;
  static constexpr uint16_t kCells = kCols * kRows;   // 288: does not fit a byte
  static constexpr int16_t kCell = 7;
  static constexpr int16_t kGridX = 8;
  static constexpr int16_t kGridY = 18;

  static int16_t xOf(uint8_t col) { return static_cast<int16_t>(kGridX + col * kCell); }
  static int16_t yOf(uint8_t row) { return static_cast<int16_t>(kGridY + row * kCell); }
  static int8_t opposite(int8_t dir) { return static_cast<int8_t>(((dir + 1) % 4) + 1); }

  // The field wraps, so this never leaves the grid.
  static uint8_t nextCell(uint8_t cell, int8_t dir) {
    const int row = cell / kCols;
    const int col = cell % kCols;
    switch (dir) {
      case 1: return static_cast<uint8_t>((row == 0 ? kRows - 1 : row - 1) * kCols + col);
      case 3: return static_cast<uint8_t>((row == kRows - 1 ? 0 : row + 1) * kCols + col);
      case 2: return static_cast<uint8_t>(row * kCols + (col == kCols - 1 ? 0 : col + 1));
      default: return static_cast<uint8_t>(row * kCols + (col == 0 ? kCols - 1 : col - 1));
    }
  }

  uint16_t rgbHead() const {
    return nipped_ > 0.0f ? gfx::rgb565(240, 130, 140) : gfx::rgb565(238, 214, 200);
  }

  bool occupied(uint8_t cell) const {
    for (uint16_t i = 0; i < length_; ++i) {
      if (body_[i] == cell) return true;
    }
    return false;
  }

  void moveOne() {
    const uint8_t next = nextCell(body_[head_], heading_);
    const int bite = owns(next);
    if (bite > 0) {
      // Into yourself: the body behind the bite is cut away rather than ending
      // the run. It still hurts - the snake is shorter and needs to regrow.
      length_ = static_cast<uint16_t>(bite);
      nipped_ = 0.4f;
    }

    // A ring buffer of the path: the head index advances and the tail is simply
    // "length cells back", so nothing is ever shifted - and the length must NOT
    // be bumped here. It was, so every step grew the snake by one and after two
    // seconds it filled the grid and started biting itself.
    head_ = static_cast<uint16_t>((head_ + 1) % kCells);
    body_[head_] = next;

    if (next == cheese_) {
      // 60 a cheese: a perfect run eats about eighteen in thirty seconds, which
      // is 1080 - the same order as the other games rather than well under them.
      score_ += 60;
      ++eaten_;
      if (length_ < kCells) {
        head_ = static_cast<uint16_t>((head_ + 1) % kCells);
        body_[head_] = next;     // one free segment: the tail does not move
        ++length_;
      }
      placeCheese();
    }
  }

  // Where in the body a cell is, or -1. The head is length-1.
  int owns(uint8_t cell) const {
    for (uint16_t i = 0; i < length_; ++i) {
      const uint16_t at = static_cast<uint16_t>((head_ + kCells - i) % kCells);
      if (body_[at] == cell) return static_cast<int>(i);
    }
    return -1;
  }

  void placeCheese() {
    uint8_t free[kCells];
    uint16_t n = 0;
    for (uint16_t cell = 0; cell < kCells; ++cell) {
      if (!occupied(static_cast<uint8_t>(cell))) free[n++] = static_cast<uint8_t>(cell);
    }
    if (n == 0) return;
    cheese_ = free[rng_.range(0, n - 1)];
  }

  // Breadth-first over the free cells, which is how the autopilot finds the
  // cheese instead of bumping into its own tail.
  int8_t stepTowardsCheese() const {
    bool seen[kCells] = {};
    uint8_t from[kCells];
    uint8_t queue[kCells];
    uint16_t head = 0;
    uint16_t tail = 0;
    const uint8_t start = body_[head_];
    seen[start] = true;
    from[start] = start;
    queue[tail++] = start;
    while (head < tail) {
      const uint8_t cell = queue[head++];
      if (cell == cheese_) break;
      for (int8_t dir = 1; dir <= 4; ++dir) {
        const uint8_t next = nextCell(cell, dir);
        if (seen[next]) continue;
        // The tail cell is about to be vacated, so it is allowed to be entered.
        const int bite = owns(next);
        if (bite >= 0 && bite != static_cast<int>(length_) - 1) continue;
        if (next == cheese_) {
          // Allowed: the head moves onto it.
        }
        seen[next] = true;
        from[next] = cell;
        queue[tail++] = next;
      }
    }
    if (!seen[cheese_]) return heading_;
    uint8_t step = cheese_;
    while (from[step] != start && step != start) step = from[step];
    for (int8_t dir = 1; dir <= 4; ++dir) {
      if (nextCell(start, dir) == step) return dir;
    }
    return heading_;
  }

  Rng rng_{1};
  uint8_t body_[kCells] = {};
  uint16_t head_ = 0;     // an index up to 287, so not a byte
  uint16_t length_ = 0;
  uint8_t cheese_ = 0;
  int8_t heading_ = 2;
  int8_t lastDir_ = 0;
  float timeLeft_ = kSeconds;
  float still_ = 0.0f;
  float nipped_ = 0.0f;
  uint32_t score_ = 0;
  uint16_t eaten_ = 0;
  bool finished_ = false;
};

CheeseSnake g_cheeseSnake;

// Little Book lives in story.cpp with the parser and the pictures it needs;
// littleBookGame() is the one instance, the same way the others are one each.
Minigame* const kGames[] = {&g_cheeseRush, &g_nuzzle,   &g_tailChase,     &g_beatDrop, &g_simon,
                            &g_whiskerReflex, &g_mazeRunner, &g_cheeseSnake, littleBookGame(),
                            millipeGame(), nineteen44Game()};
constexpr uint8_t kGameCount = sizeof(kGames) / sizeof(kGames[0]);

}  // namespace

uint8_t minigameCount() { return kGameCount; }

const char* minigameName(uint8_t index) {
  return index < kGameCount ? kGames[index]->name() : "";
}

Minigame* makeMinigame(uint8_t index) {
  return index < kGameCount ? kGames[index] : nullptr;
}

uint8_t minigameIndexOf(const char* name) {
  for (uint8_t i = 0; i < kGameCount; ++i) {
    if (std::strcmp(kGames[i]->name(), name) == 0) return i;
  }
  return 0xFF;
}

}  // namespace tama
