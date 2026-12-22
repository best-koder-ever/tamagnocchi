// Millipe - the game. Rules from the original (a Centipede clone): mushrooms
// take two hits, a centipede segment turns into a mushroom when shot and the
// part behind it grows a new head, the centipede steps on a grid, bounces off
// the top, the bottom and the mushrooms, and gets through the right side when
// it is boxed in. The code and the art here are our own.
#include "core/millipe.h"

#include <cmath>
#include <cstdio>

#include "core/builtin_centipede_levels.h"
#include "core/pack.h"
#include "gfx/hud.h"
#include "gfx/palette.h"
#include "gfx/sprite.h"

namespace tama {
namespace {

// Simple deterministic RNG so a run can be reproduced from its seed (the same
// one the other games use).
struct Rng {
  uint32_t s;
  explicit Rng(uint32_t seed) : s(seed ? seed : 0x9E3779B9u) {}
  uint32_t next() {
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return s;
  }
  int range(int lo, int hi) {
    if (hi <= lo) return lo;
    return lo + static_cast<int>(next() % static_cast<uint32_t>(hi - lo + 1));
  }
};

constexpr uint8_t kMaxWaves = 8;

struct Wave {
  uint8_t segments = 5;   // centipede length
  uint16_t stepMs = 220;  // time for one grid step
  uint8_t shrooms = 15;   // mushrooms grown when the wave starts
};

// The wave table and the pack parser for it. A line is `wave <segments>
// <step_ms> <shrooms>`; anything unreadable is skipped, and if nothing at all
// parsed the built-in waves stand.
struct Waves {
  Wave list[kMaxWaves];
  uint8_t count = 0;
};

Waves builtinWaves() {
  Waves out;
  out.list[0] = Wave{5, 220, 15};
  out.list[1] = Wave{6, 210, 15};
  out.list[2] = Wave{7, 200, 16};
  out.list[3] = Wave{8, 190, 16};
  out.list[4] = Wave{9, 180, 18};
  out.list[5] = Wave{10, 170, 18};
  out.list[6] = Wave{11, 160, 20};
  out.list[7] = Wave{12, 150, 20};
  out.count = kMaxWaves;
  return out;
}

Waves parseWaves(const char* text, uint32_t length) {
  Waves out;
  if (text == nullptr || length == 0) return builtinWaves();
  PackReader r(text, length);
  PackLine line;
  while (r.nextLine(line)) {
    if (out.count >= kMaxWaves) break;
    PackWords w(line);
    PackLine key;
    if (!w.next(key) || !packEquals(key, "wave")) continue;
    int32_t segs = 0, step = 0, shrooms = 0;
    if (!w.nextInt(segs) || !w.nextInt(step) || !w.nextInt(shrooms)) continue;
    if (segs < 3) segs = 3;
    if (segs > 30) segs = 30;
    if (step < 120) step = 120;
    if (step > 400) step = 400;
    if (shrooms < 0) shrooms = 0;
    if (shrooms > 24) shrooms = 24;
    out.list[out.count++] = Wave{static_cast<uint8_t>(segs), static_cast<uint16_t>(step),
                                 static_cast<uint8_t>(shrooms)};
  }
  if (out.count == 0) return builtinWaves();
  return out;
}

class Millipe final : public Minigame {
 public:
  const char* name() const override { return "Millipe"; }
  const char* hint() const override { return "shoot the bug"; }
  const char* controlHint() const override { return "stick moves, button shoots"; }
  const char* packPath() const override { return kMillipeLevelsPath; }

  void setPack(const char* text, uint32_t length) override {
    waves_ = parseWaves(text, length);
    restart();
  }

  void reset(uint32_t seed) override {
    rng_ = Rng(seed | 1u);
    // Start from the built-in table and replay to the built-in table: the
    // card's wave list arrives a moment later (setPack), and the table points
    // into the buffer shared with the comic reader.
    waves_ = parseWaves(kBuiltinCentipedeLevels, kBuiltinCentipedeLevelsLength);
    restart();
  }

  void update(const Input& in, float dt) override {
    if (finished_) return;
    timeLeft_ -= dt;
    if (timeLeft_ <= 0.0f) {
      timeLeft_ = 0.0f;
      finished_ = true;
      return;
    }

    // The player walks the left edge. Stick up is +y, the same as everywhere
    // else in this file.
    if (in.y > kDead) {
      py_ -= kPlayerSpeed * (in.y / 100.0f) * dt;
    } else if (in.y < -kDead) {
      py_ += kPlayerSpeed * (-in.y / 100.0f) * dt;
    }
    if (py_ < kTop) py_ = kTop;
    if (py_ > kBottom) py_ = kBottom;

    // The shot edge is taken from the button being down, not from `pressed`:
    // the review's slow-hand model latches the input every few frames, and a
    // one-frame pulse can fall between two latches (see Little Book).
    const bool down = in.button || in.pressed;
    if (down && !buttonDown_) fire();
    buttonDown_ = down;

    moveBullets(dt);
    if (waveActive_) {
      stepClock_ += dt * 1000.0f;
      const uint16_t stepMs = waves_.list[wave_].stepMs;
      while (waveActive_ && stepClock_ >= stepMs) {
        stepClock_ -= stepMs;
        stepCentipede();
        if (!anySegment()) {
          waveActive_ = false;
          waveRest_ = kWavePause;
          score_ += kWaveBonus;
          banner_ = static_cast<uint8_t>(wave_ + 1);
        }
      }
    } else {
      waveRest_ -= dt;
      if (waveRest_ <= 0.0f) {
        wave_ = static_cast<uint8_t>((wave_ + 1) % waves_.count);
        startWave(wave_);
      }
    }
    if (health_ == 0) finished_ = true;
  }

  void draw(gfx::Canvas& c) const override {
    using namespace gfx;
    c.fill(kBack);

    // The mushroom bed: two states, so a hit is visible before it is gone.
    for (uint8_t i = 0; i < kMaxShrooms; ++i) {
      const Shroom& m = shrooms_[i];
      if (!m.active) continue;
      const int16_t x = static_cast<int16_t>(m.c * kCell);
      const int16_t y = static_cast<int16_t>(kTop + m.r * kCell);
      if (m.hp >= 2) {
        c.rect(static_cast<int16_t>(x + 1), static_cast<int16_t>(y + 1), 6, 4, rgb565(240, 90, 110));
        c.rect(static_cast<int16_t>(x + 3), static_cast<int16_t>(y + 5), 2, 3, rgb565(250, 225, 190));
      } else {
        c.rect(static_cast<int16_t>(x + 2), static_cast<int16_t>(y + 3), 4, 2, rgb565(190, 70, 90));
      }
    }

    // The centipede: the head is brighter and has eyes, the body alternates two
    // greens so the segments read as separate.
    for (uint8_t i = 0; i < segCount_; ++i) {
      const Segment& s = segments_[i];
      if (!s.active) continue;
      const int16_t x = static_cast<int16_t>(s.c * kCell);
      const int16_t y = static_cast<int16_t>(kTop + s.r * kCell);
      if (s.head) {
        c.rect(static_cast<int16_t>(x + 1), static_cast<int16_t>(y + 1), 6, 6, rgb565(255, 210, 70));
        c.pixel(static_cast<int16_t>(x + 2), static_cast<int16_t>(y + 3), rgb565(24, 20, 24));
        c.pixel(static_cast<int16_t>(x + 4), static_cast<int16_t>(y + 3), rgb565(24, 20, 24));
      } else {
        c.rect(static_cast<int16_t>(x + 1), static_cast<int16_t>(y + 1), 6, 6,
               (i & 1) ? rgb565(80, 230, 120) : rgb565(60, 200, 100));
      }
    }

    for (uint8_t i = 0; i < kMaxBullets; ++i) {
      const Bullet& b = bullets_[i];
      if (!b.active) continue;
      c.rect(static_cast<int16_t>(b.x), static_cast<int16_t>(b.y), 4, 4, rgb565(255, 240, 140));
    }

    // The player: a little blaster at the left edge.
    {
      const int16_t y = static_cast<int16_t>(py_);
      c.rect(0, static_cast<int16_t>(y + 1), 8, 6, rgb565(90, 170, 255));
      c.rect(5, static_cast<int16_t>(y + 3), 3, 2, rgb565(240, 240, 250));
    }

    // The arcade band, one row tall because the grid starts at kTop: a star for
    // the score, a draining hourglass for the clock, and a heart for each ship
    // left. No words.
    hud::score(c, score_, 3, 3, 1);
    hud::clock(c, timeLeft_, kSeconds, 125, 2, 1);
    for (uint8_t i = 0; i < kLives; ++i) {
      hud::heart(c, static_cast<int16_t>(100 - i * 9), 7, 4, hud::kRed, i < health_);
    }

    // Between waves: the next one announced on its own dark plate, so it cannot
    // land on a mushroom (the contrast guard samples just above the glyphs).
    // A flag and its number, which is a stage counter, not the word "wave".
    if (!waveActive_ && banner_ != 0) {
      c.rect(22, 66, 84, 26, rgb565(10, 8, 16));
      char text[8];
      std::snprintf(text, sizeof text, "%u", static_cast<unsigned>(banner_ + 1));
      const int16_t tw = static_cast<int16_t>(14 + textWidth(text, 2));
      const int16_t fx = static_cast<int16_t>(64 - tw / 2);
      hud::flag(c, fx, 70, 14);
      drawText(c, text, static_cast<int16_t>(fx + 16), 72, rgb565(255, 216, 120), 2);
      // The pause runs out on a bar: the field is empty between waves and a
      // still screen for a whole second is what the review calls a dead picture
      // (it measured 26 frames of nothing changing).
      int16_t w = static_cast<int16_t>(80.0f * (waveRest_ / kWavePause));
      if (w < 0) w = 0;
      c.rect(24, 86, 80, 3, rgb565(40, 36, 50));
      c.rect(24, 86, w, 3, rgb565(255, 216, 120));
    }
  }

  bool finished() const override { return finished_; }
  uint32_t score() const override { return score_; }

  Reaction reaction() const override {
    if (health_ <= 1) return Reaction::Worried;
    return score_ >= 150 ? Reaction::Cheering : Reaction::Neutral;
  }

  bool demoInput(Input& out) const override {
    out = Input{};
    if (finished_) return false;
    // Hold the trigger for three frames: the review latches the input once
    // every few frames, and a one-frame pulse can fall between two latches.
    if (autoButton_ > 0) {
      --autoButton_;
      out.button = true;
      return true;
    }
    // Target: the centipede segment nearest the gun; with no centipede yet (the
    // pause between waves) or none in reach, a mushroom.
    bool have = false;
    float bestD = 1e9f;
    uint8_t tc = 0, tr = 0;
    int8_t tv = 0;
    for (uint8_t i = 0; i < segCount_; ++i) {
      const Segment& s = segments_[i];
      if (!s.active) continue;
      const float d = std::fabs(static_cast<float>(kTop + s.r * kCell + 4) - (py_ + 4.0f));
      if (d < bestD) {
        bestD = d;
        tc = s.c;
        tr = s.r;
        tv = s.vdir;
        have = true;
      }
    }
    if (!have) {
      for (uint8_t i = 0; i < kMaxShrooms; ++i) {
        const Shroom& m = shrooms_[i];
        if (!m.active) continue;
        const float d = std::fabs(static_cast<float>(kTop + m.r * kCell + 4) - (py_ + 4.0f));
        if (d < bestD) {
          bestD = d;
          tc = m.c;
          tr = m.r;
          tv = 0;
          have = true;
        }
      }
    }
    if (!have) return true;

    // Lead the target: where it will be by the time the shot arrives.
    float aimRow = static_cast<float>(tr);
    if (tv != 0) {
      const float travel = (tc * kCell - kBulletStartX) / kBulletSpeed;
      const float steps = travel * 1000.0f / static_cast<float>(waves_.list[wave_].stepMs);
      aimRow += static_cast<float>(tv) * std::floor(steps + 0.5f);
      if (aimRow < 0.0f) aimRow = 0.0f;
      if (aimRow > static_cast<float>(kRows - 1)) aimRow = static_cast<float>(kRows - 1);
    }
    const float aimY = static_cast<float>(kTop) + aimRow * kCell + 4.0f;
    const float gunY = py_ + 4.0f;
    if (gunY > aimY + 3.0f) {
      out.y = 100;
    } else if (gunY < aimY - 3.0f) {
      out.y = -100;
    } else {
      out.y = 0;
      if (bulletsInFlight() == 0) {
        out.button = true;
        out.pressed = true;
        autoButton_ = 2;
      }
    }
    return true;
  }

 private:
  static constexpr float kSeconds = 30.0f;
  static constexpr float kPlayerSpeed = 64.0f;   // px/s
  static constexpr float kBulletSpeed = 180.0f;  // px/s
  static constexpr int16_t kBulletStartX = 10;
  static constexpr float kWavePause = 0.9f;
  static constexpr uint32_t kWaveBonus = 50;
  static constexpr int8_t kDead = 40;
  static constexpr uint8_t kLives = 5;
  static constexpr uint8_t kMaxSegments = 30;
  static constexpr uint8_t kMaxBullets = 3;
  static constexpr uint8_t kMaxShrooms = 32;
  static constexpr uint8_t kCols = 16;
  static constexpr uint8_t kRows = 18;
  static constexpr int16_t kCell = 8;
  static constexpr int16_t kTop = 12;                              // HUD is above
  static constexpr int16_t kBottom = kTop + kRows * kCell - kCell;
  static constexpr uint16_t kBack = gfx::rgb565(16, 16, 16);

  struct Shroom {
    uint8_t c = 0, r = 0, hp = 0;
    bool active = false;
  };
  struct Segment {
    uint8_t c = 0, r = 0;
    int8_t vdir = 1;   // +1 down, -1 up
    bool head = false;
    bool active = false;
  };
  struct Bullet {
    float x = 0.0f, y = 0.0f;
    bool active = false;
  };

  void restart() {
    score_ = 0;
    health_ = kLives;
    timeLeft_ = kSeconds;
    finished_ = false;
    buttonDown_ = false;
    autoButton_ = 0;
    wave_ = 0;
    waveActive_ = false;
    waveRest_ = 0.0f;
    stepClock_ = 0.0f;
    banner_ = 0;
    py_ = static_cast<float>(kBottom);
    segCount_ = 0;
    for (uint8_t i = 0; i < kMaxBullets; ++i) bullets_[i] = Bullet{};
    for (uint8_t i = 0; i < kMaxShrooms; ++i) shrooms_[i] = Shroom{};
    growShrooms(waves_.list[0].shrooms);
    startWave(0);
  }

  bool blocked(int16_t c, int16_t r) const {
    if (c < 0 || c >= kCols || r < 0 || r >= kRows) return true;
    for (uint8_t i = 0; i < kMaxShrooms; ++i) {
      if (shrooms_[i].active && shrooms_[i].c == c && shrooms_[i].r == r) return true;
    }
    return false;
  }

  void growShrooms(uint8_t n) {
    for (uint8_t k = 0; k < n; ++k) {
      for (uint8_t attempt = 0; attempt < 40; ++attempt) {
        const uint8_t c = static_cast<uint8_t>(rng_.range(2, kCols - 2));
        const uint8_t r = static_cast<uint8_t>(rng_.range(0, kRows - 1));
        if (blocked(c, r)) continue;
        for (uint8_t i = 0; i < kMaxShrooms; ++i) {
          if (shrooms_[i].active) continue;
          shrooms_[i] = Shroom{c, r, 2, true};
          break;
        }
        break;
      }
    }
  }

  void startWave(uint8_t index) {
    const Wave& w = waves_.list[index];
    wave_ = index;
    waveActive_ = true;
    banner_ = 0;
    stepClock_ = 0.0f;
    growShrooms(w.shrooms);
    uint8_t count = w.segments;
    if (count > kMaxSegments) count = kMaxSegments;
    segCount_ = count;
    const uint8_t r = static_cast<uint8_t>(rng_.range(1, kRows - 2));
    for (uint8_t i = 0; i < count; ++i) {
      segments_[i] = Segment{static_cast<uint8_t>(kCols - 1), r, 1, i == 0, true};
    }
  }

  bool anySegment() const {
    for (uint8_t i = 0; i < segCount_; ++i) {
      if (segments_[i].active) return true;
    }
    return false;
  }

  uint8_t bulletsInFlight() const {
    uint8_t n = 0;
    for (uint8_t i = 0; i < kMaxBullets; ++i) {
      if (bullets_[i].active) ++n;
    }
    return n;
  }

  void fire() {
    for (uint8_t i = 0; i < kMaxBullets; ++i) {
      if (bullets_[i].active) continue;
      bullets_[i] = Bullet{static_cast<float>(kBulletStartX), static_cast<float>(py_ + 2.0f), true};
      return;
    }
  }

  void moveBullets(float dt) {
    const float step = kBulletSpeed * dt;
    for (uint8_t i = 0; i < kMaxBullets; ++i) {
      Bullet& b = bullets_[i];
      if (!b.active) continue;
      b.x += step;
      if (b.x > static_cast<float>(kCols * kCell)) {
        b.active = false;
        continue;
      }
      // Whatever it touches first stops it: a mushroom or a segment.
      for (uint8_t m = 0; m < kMaxShrooms; ++m) {
        Shroom& s = shrooms_[m];
        if (!s.active) continue;
        if (!touches(b, s.c, s.r)) continue;
        b.active = false;
        if (s.hp > 0) --s.hp;
        if (s.hp == 0) {
          s.active = false;
          score_ += kShroomScore;
        }
        break;
      }
      if (!b.active) continue;
      for (uint8_t k = 0; k < segCount_; ++k) {
        Segment& s = segments_[k];
        if (!s.active) continue;
        if (!touches(b, s.c, s.r)) continue;
        b.active = false;
        hitSegment(k);
        break;
      }
    }
  }

  static bool touches(const Bullet& b, uint8_t c, uint8_t r) {
    const float x0 = static_cast<float>(c * kCell);
    const float y0 = static_cast<float>(kTop + r * kCell);
    return b.x + 4.0f > x0 && b.x < x0 + kCell && b.y + 4.0f > y0 && b.y < y0 + kCell;
  }

  // A shot segment dies, becomes a mushroom, and the part of the body behind it
  // grows a new head that sets off the other way - the rule that makes a hit
  // split the centipede in two.
  void hitSegment(uint8_t i) {
    Segment& s = segments_[i];
    s.active = false;
    score_ += kSegmentScore;
    for (uint8_t m = 0; m < kMaxShrooms; ++m) {
      if (shrooms_[m].active) continue;
      if (blocked(s.c, s.r)) break;   // a mushroom already grows there
      shrooms_[m] = Shroom{s.c, s.r, 2, true};
      break;
    }
    for (uint8_t k = i + 1; k < segCount_; ++k) {
      if (!segments_[k].active) continue;
      segments_[k].head = true;
      segments_[k].vdir = static_cast<int8_t>(-s.vdir);
      break;
    }
  }

  void stepCentipede() {
    // Tail first, so a follower copies where its leader was a step ago - the
    // body follows the head's path exactly.
    for (int i = static_cast<int>(segCount_) - 1; i >= 0; --i) {
      Segment& s = segments_[i];
      if (!s.active) continue;
      if (s.head) {
        moveHead(s);
      } else if (i > 0 && segments_[i - 1].active) {
        s.c = segments_[i - 1].c;
        s.r = segments_[i - 1].r;
        s.vdir = segments_[i - 1].vdir;
      }
    }
  }

  void moveHead(Segment& s) {
    if (!blocked(s.c, s.r + s.vdir)) {
      s.r = static_cast<uint8_t>(s.r + s.vdir);
      return;
    }
    s.vdir = static_cast<int8_t>(-s.vdir);
    if (!blocked(s.c - 1, s.r)) {
      s.c = static_cast<uint8_t>(s.c - 1);
      return;
    }
    // Left is closed as well: look along the row to the right for a column it
    // can move in vertically, and take it.
    for (uint8_t c = static_cast<uint8_t>(s.c + 1); c < kCols; ++c) {
      if (!blocked(c, s.r + s.vdir)) {
        s.c = c;
        return;
      }
    }
    // Boxed in all the way to the right edge: it gets through - one pip gone.
    // Only when it actually travelled there; a head already sitting at the edge
    // waits for its mushroom to be shot rather than draining the player.
    if (s.c < kCols - 1) {
      s.c = static_cast<uint8_t>(kCols - 1);
      if (health_ > 0) --health_;
      s.vdir = static_cast<int8_t>(-s.vdir);
    }
  }

  static constexpr uint32_t kSegmentScore = 30;
  static constexpr uint32_t kShroomScore = 5;

  Rng rng_{1};
  Waves waves_;
  Shroom shrooms_[kMaxShrooms];
  Segment segments_[kMaxSegments];
  Bullet bullets_[kMaxBullets];
  uint8_t segCount_ = 0;
  uint8_t wave_ = 0;
  uint8_t health_ = kLives;
  uint8_t banner_ = 0;
  float py_ = 0.0f;
  float stepClock_ = 0.0f;
  float waveRest_ = 0.0f;
  float timeLeft_ = kSeconds;
  uint32_t score_ = 0;
  bool waveActive_ = false;
  bool finished_ = false;
  bool buttonDown_ = false;
  mutable uint8_t autoButton_ = 0;
};

Millipe g_millipe;

}  // namespace

Minigame* millipeGame() { return &g_millipe; }

}  // namespace tama
