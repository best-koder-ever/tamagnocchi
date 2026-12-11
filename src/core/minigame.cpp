#include "core/minigame.h"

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
    if (px_ < 6) px_ = 6;
    if (px_ > gfx::kPanelWidth - 6) px_ = gfx::kPanelWidth - 6;
    if (py_ < 18) py_ = 18;
    if (py_ > gfx::kPanelHeight - 6) py_ = gfx::kPanelHeight - 6;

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
      c.triangle(x, static_cast<int16_t>(y - 5), static_cast<int16_t>(x + 5),
                 static_cast<int16_t>(y + 4), static_cast<int16_t>(x - 5),
                 static_cast<int16_t>(y + 4), gfx::rgb565(240, 200, 80));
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

 private:
  static constexpr int kCheeses = 6;
  static constexpr float kSeconds = 30.0f;

  struct Cheese { float x, y; bool alive; };

  void placeCheese(int i, Rng& rng) {
    cheese_[i].x = static_cast<float>(rng.range(10, gfx::kPanelWidth - 12));
    cheese_[i].y = static_cast<float>(rng.range(20, 100));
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
    const int mag = (in.x * in.x + in.y * in.y);
    if (mag > 2500) {
      if (hasLast_) {
        const int dot = static_cast<int>(lastX_) * in.x + static_cast<int>(lastY_) * in.y;
        if (dot < 0) score_ += 8;              // reversed direction: a stroke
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
    const int16_t cx = gfx::kPanelWidth / 2;
    const int16_t cy = 70;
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
    gfx::drawTextCentred(c, "STROKE THE STICK", 64, 140, gfx::rgb565(170, 176, 190));
  }

  bool finished() const override { return finished_; }
  uint32_t score() const override { return score_; }
  Reaction reaction() const override {
    return score_ > 40 ? Reaction::Cheering : Reaction::Neutral;
  }

 private:
  static constexpr float kSeconds = 20.0f;
  float timeLeft_ = kSeconds;
  uint32_t score_ = 0;
  bool finished_ = false;
  int8_t lastX_ = 0, lastY_ = 0;
  bool hasLast_ = false;
};

CheeseRush g_cheeseRush;
Nuzzle g_nuzzle;
Minigame* const kGames[] = {&g_cheeseRush, &g_nuzzle};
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
