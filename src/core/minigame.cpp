#include "core/minigame.h"

#include <cmath>
#include <cstdio>
#include <cstring>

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

// =============================================================================
// Cheese Rush - move the rat, collect cheese, avoid the cat. 30 seconds.
// =============================================================================
class CheeseRush final : public Minigame {
 public:
  const char* name() const override { return "Cheese Rush"; }

  void reset(uint32_t seed) override {
    Rng rng(seed);
    score_ = 0;
    finished_ = false;
    timeLeft_ = kSeconds;
    px_ = 64;
    py_ = 120;
    catX_ = 20;
    catT_ = 0.0f;
    for (int i = 0; i < kCheeses; ++i) placeCheese(i, rng);
  }

  void update(const Input& in, float dt) override {
    if (finished_) return;

    timeLeft_ -= dt;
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

    // The cat patrols horizontally and drifts toward the player slowly.
    catT_ += dt;
    catX_ = 64.0f + 50.0f * (catT_ * 0.9f);
    if (catX_ > gfx::kPanelWidth - 10) catX_ = gfx::kPanelWidth - 10;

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
    const float cdy = py_ - 118.0f;
    if (cdx * cdx + cdy * cdy < 10.0f * 10.0f) {
      score_ = score_ > 5 ? score_ - 5 : 0;   // bumped: lose a little
    }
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
    c.ellipse(static_cast<int16_t>(catX_), 118, 9, 6, gfx::rgb565(90, 92, 108));
    c.circle(static_cast<int16_t>(catX_ - 6), 112, 3, gfx::rgb565(90, 92, 108));
    c.circle(static_cast<int16_t>(catX_ + 6), 112, 3, gfx::rgb565(90, 92, 108));
    c.circle(static_cast<int16_t>(catX_ - 3), 114, 1, gfx::rgb565(230, 200, 90));
    c.circle(static_cast<int16_t>(catX_ + 3), 114, 1, gfx::rgb565(230, 200, 90));

    // the player rat
    c.ellipse(static_cast<int16_t>(px_), static_cast<int16_t>(py_), 7, 5,
              gfx::rgb565(178, 150, 132));
    c.circle(static_cast<int16_t>(px_), static_cast<int16_t>(py_ - 6), 4,
             gfx::rgb565(178, 150, 132));
    c.pixel(static_cast<int16_t>(px_ - 1), static_cast<int16_t>(py_ - 7), gfx::rgb565(30, 26, 26));
    c.pixel(static_cast<int16_t>(px_ + 1), static_cast<int16_t>(py_ - 7), gfx::rgb565(30, 26, 26));

    // hud: score and time
    char buf[16];
    snprintf(buf, sizeof buf, "%u", static_cast<unsigned>(score_));
    gfx::drawText(c, buf, 4, 4, gfx::rgb565(240, 210, 100));
    const int secs = static_cast<int>(timeLeft_ + 0.999f);
    snprintf(buf, sizeof buf, "%d", secs);
    gfx::drawText(c, buf, gfx::kPanelWidth - 12, 4, gfx::kWhite);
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
  float catX_ = 20, catT_ = 0.0f;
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

  void reset(uint32_t) override {
    score_ = 0;
    finished_ = false;
    timeLeft_ = kSeconds;
    lastX_ = lastY_ = 0;
    hasLast_ = false;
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
    // Reward a direction change while the stick is pushed out: that is a
    // stroke. Jiggling the same direction does not score.
    // Smooth the stick into a position offset, so the rat visibly follows your
    // hand. Without this the only thing that changed on screen was the heart
    // counter, and the game looked like it had frozen.
    const float k = dt * 12.0f > 1.0f ? 1.0f : dt * 12.0f;
    leanX_ += (static_cast<float>(in.x) / 100.0f - leanX_) * k;
    leanY_ += (static_cast<float>(in.y) / 100.0f - leanY_) * k;
    if (flash_ > 0.0f) flash_ -= dt;

    const int mag = (in.x * in.x + in.y * in.y);
    if (mag > 2500) {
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
    } else {
      hasLast_ = false;
    }
  }

  void draw(gfx::Canvas& c) const override {
    c.fill(gfx::rgb565(30, 26, 34));

    // The rat sits where your stick points, so a stroke is something you can
    // see and not just a number going up.
    const int16_t cx = static_cast<int16_t>(gfx::kPanelWidth / 2 + leanX_ * 30.0f);
    const int16_t cy = static_cast<int16_t>(88 - leanY_ * 26.0f);

    // the stroke trail, showing which way you last pushed
    if (hasLast_) {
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

    // hearts earned so far
    const int hearts = static_cast<int>(score_ / 24);
    for (int i = 0; i < hearts && i < 8; ++i) {
      c.circle(static_cast<int16_t>(12 + i * 14), 20, 3, gfx::rgb565(226, 74, 96));
      c.circle(static_cast<int16_t>(17 + i * 14), 20, 3, gfx::rgb565(226, 74, 96));
      c.triangle(static_cast<int16_t>(9 + i * 14), 22, static_cast<int16_t>(20 + i * 14), 22,
                 static_cast<int16_t>(14 + i * 14), 29, gfx::rgb565(226, 74, 96));
    }

    const int secs = static_cast<int>(timeLeft_ + 0.999f);
    char buf[8];
    snprintf(buf, sizeof buf, "%d", secs);
    gfx::drawText(c, buf, gfx::kPanelWidth - 12, 4, gfx::kWhite);
    gfx::drawTextCentred(c, "STROKE THE STICK", 64, gfx::kPanelHeight - 12,
                         gfx::rgb565(170, 176, 190));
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
  bool hasLast_ = false;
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

    const float dx = px_ - tipX_;
    const float dy = py_ - tipY_;
    if (dx * dx + dy * dy < 13.0f * 13.0f) {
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
    c.circle(tx, ty, 11, gfx::rgb565(88, 68, 58));
    c.circle(tx, ty, 5, gfx::rgb565(240, 176, 96));

    c.circle(static_cast<int16_t>(px_), static_cast<int16_t>(py_), 7, gfx::rgb565(180, 170, 162));
    c.circle(static_cast<int16_t>(px_), static_cast<int16_t>(py_) - 4, 3,
             gfx::rgb565(238, 150, 160));

    char buf[16];
    snprintf(buf, sizeof buf, "%u", static_cast<unsigned>(score_));
    gfx::drawText(c, buf, 4, 4, gfx::rgb565(240, 236, 220), 1);
    snprintf(buf, sizeof buf, "%us", static_cast<unsigned>(timeLeft_ + 0.5f));
    gfx::drawText(c, buf, 104, 4, gfx::rgb565(180, 176, 166), 1);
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

  void reset(uint32_t seed) override {
    Rng rng(seed);
    speed_ = 0.55f + static_cast<float>(rng.range(0, 20)) * 0.02f;   // sweeps/s
    pos_ = 0.0f;
    dir_ = 1.0f;
    timeLeft_ = kSeconds;
    score_ = 0;
    hits_ = 0;
    misses_ = 0;
    finished_ = false;
    lastPressed_ = false;
  }

  void update(const Input& in, float dt) override {
    if (finished_) return;
    timeLeft_ -= dt;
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
    if (d < 0.05f) {
      score_ += 30;
      ++hits_;
    } else if (d < 0.14f) {
      score_ += 12;
      ++hits_;
    } else if (d < 0.28f) {
      score_ += 3;
    } else {
      ++misses_;   // no penalty beyond the wasted press
    }
  }

  void draw(gfx::Canvas& c) const override {
    c.fill(gfx::rgb565(28, 26, 40));

    // the track and the sweet spot
    const int16_t y = 96;
    c.rect(12, y, 104, 10, gfx::rgb565(52, 48, 70));
    c.rect(56, y, 16, 10, gfx::rgb565(120, 210, 130));

    // the marker
    const int16_t mx = static_cast<int16_t>(12 + pos_ * 104.0f);
    c.rect(static_cast<int16_t>(mx - 2), static_cast<int16_t>(y - 8), 4, 26,
           gfx::rgb565(240, 200, 96));

    char buf[24];
    snprintf(buf, sizeof buf, "%u", static_cast<unsigned>(score_));
    gfx::drawTextCentred(c, buf, 64, 16, gfx::rgb565(240, 236, 220), 2);
    snprintf(buf, sizeof buf, "%u hits %u miss", static_cast<unsigned>(hits_),
             static_cast<unsigned>(misses_));
    gfx::drawTextCentred(c, buf, 64, 44, gfx::rgb565(160, 156, 176), 1);
    snprintf(buf, sizeof buf, "%us", static_cast<unsigned>(timeLeft_ + 0.5f));
    gfx::drawTextCentred(c, buf, 64, 122, gfx::rgb565(160, 156, 176), 1);
    gfx::drawTextCentred(c, "press on the green", 64, 140, gfx::rgb565(120, 210, 130), 1);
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
  bool finished_ = false;
  bool lastPressed_ = false;
};

CheeseRush g_cheeseRush;
Nuzzle g_nuzzle;
TailChase g_tailChase;
BeatDrop g_beatDrop;
Minigame* const kGames[] = {&g_cheeseRush, &g_nuzzle, &g_tailChase, &g_beatDrop};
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
