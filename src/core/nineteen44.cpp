// Nineteen44 - the game. Rules from Simon Holmes' Nineteen44 (MIT, Arduboy):
// waves of zeros and bombers come down the screen, the player keeps fuel,
// health and ammunition alive by flying over the power ups, and shoots the
// rest. The code and the art here are our own; the original is a landscape
// 128x64 with two buttons, this is portrait 128x160 with one, so the roll is
// gone and the button fires while it is held.
#include "core/nineteen44.h"

#include <cmath>
#include <cstdio>

#include "core/builtin_nineteen44_levels.h"
#include "core/pack.h"
#include "gfx/hud.h"
#include "gfx/sprite.h"

namespace tama {
namespace {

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
  uint8_t zeros = 3;
  uint8_t bombers = 0;
  uint8_t speed = 40;
};

struct Waves {
  Wave list[kMaxWaves];
  uint8_t count = 0;
};

Waves builtinWaves() {
  Waves out;
  out.list[0] = Wave{3, 0, 40};
  out.list[1] = Wave{4, 0, 44};
  out.list[2] = Wave{4, 1, 46};
  out.list[3] = Wave{5, 1, 50};
  out.list[4] = Wave{5, 2, 54};
  out.list[5] = Wave{6, 2, 58};
  out.list[6] = Wave{6, 3, 62};
  out.list[7] = Wave{7, 3, 66};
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
    int32_t zeros = 0, bombers = 0, speed = 0;
    if (!w.nextInt(zeros) || !w.nextInt(bombers) || !w.nextInt(speed)) continue;
    if (zeros < 1) zeros = 1;
    if (zeros > 8) zeros = 8;
    if (bombers < 0) bombers = 0;
    if (bombers > 3) bombers = 3;
    if (speed < 20) speed = 20;
    if (speed > 100) speed = 100;
    out.list[out.count++] = Wave{static_cast<uint8_t>(zeros), static_cast<uint8_t>(bombers),
                                 static_cast<uint8_t>(speed)};
  }
  if (out.count == 0) return builtinWaves();
  return out;
}

class Nineteen44 final : public Minigame {
 public:
  const char* name() const override { return "Nineteen44"; }
  const char* hint() const override { return "shoot them down"; }
  const char* controlHint() const override { return "stick flies, button fires"; }
  const char* packPath() const override { return kNineteen44LevelsPath; }

  void setPack(const char* text, uint32_t length) override {
    waves_ = parseWaves(text, length);
    restart();
  }

  void reset(uint32_t seed) override {
    rng_ = Rng(seed | 1u);
    waves_ = parseWaves(kBuiltinNineteen44Levels, kBuiltinNineteen44LevelsLength);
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
    scroll_ += dt * 26.0f;
    if (scroll_ > 100000.0f) scroll_ -= 100000.0f;

    // Fuel burns all the time; an empty tank eats the health instead, the way
    // the original's crashing plane does.
    fuel_ -= kFuelBurn * dt;
    if (fuel_ <= 0.0f) {
      fuel_ = 0.0f;
      health_ -= kEmptyTankDamage * dt;
    }
    if (health_ <= 0.0f) {
      health_ = 0.0f;
      finished_ = true;
      return;
    }

    // The stick flies the plane (stick up is +y, as everywhere else here).
    if (in.x > kDead || in.x < -kDead) px_ += kPlaneSpeed * (in.x / 100.0f) * dt;
    if (in.y > kDead || in.y < -kDead) py_ -= kPlaneSpeed * (in.y / 100.0f) * dt;
    if (px_ < 0.0f) px_ = 0.0f;
    if (px_ > kFieldW - kPlaneW) px_ = kFieldW - kPlaneW;
    if (py_ < kTopLimit) py_ = kTopLimit;
    if (py_ > kBottomLimit) py_ = kBottomLimit;

    // The button fires while it is held.
    if (in.button || in.pressed) fireShot(dt);

    spawnClock_ += dt;
    if (spawnClock_ >= kWaveEvery) {
      spawnClock_ = 0.0f;
      wave_ = static_cast<uint8_t>((wave_ + 1) % waves_.count);
      spawnWave(wave_);
    }
    updateBullets(dt);
    updateEnemies(dt);
    updatePickups(dt);
  }

  void draw(gfx::Canvas& c) const override {
    using namespace gfx;
    // The sea: two shades of dark blue and a few brighter dashes that slide
    // down, so the field is always moving under the planes.
    c.fill(rgb565(12, 28, 56));
    for (int16_t i = 0; i < kFieldW; i += 16) {
      const int y = static_cast<int>(scroll_ + i * 13) % 24;
      for (int16_t y0 = static_cast<int16_t>(y - 24); y0 < kPanelHeight; y0 = static_cast<int16_t>(y0 + 24)) {
        c.rect(static_cast<int16_t>(i + ((y0 / 24) & 1) * 6), y0, 8, 1, rgb565(24, 60, 108));
      }
    }

    for (uint8_t i = 0; i < kMaxPickups; ++i) {
      const Pickup& p = pickups_[i];
      if (!p.active) continue;
      const int16_t x = static_cast<int16_t>(p.x);
      const int16_t y = static_cast<int16_t>(p.y);
      c.rect(x, y, 8, 8, rgb565(240, 240, 250));
      const uint16_t fill = p.kind == 0 ? rgb565(60, 230, 120)
                                        : (p.kind == 1 ? rgb565(255, 120, 160) : rgb565(255, 220, 90));
      c.rect(static_cast<int16_t>(x + 2), static_cast<int16_t>(y + 2), 4, 4, fill);
    }

    for (uint8_t i = 0; i < kMaxEnemies; ++i) {
      const Enemy& e = enemies_[i];
      if (!e.active) continue;
      const int16_t x = static_cast<int16_t>(e.x);
      const int16_t y = static_cast<int16_t>(e.y);
      if (e.kind == 0) {   // a zero: small, orange
        c.rect(static_cast<int16_t>(x + 1), static_cast<int16_t>(y + 1), 6, 4, rgb565(255, 160, 40));
        c.rect(x, static_cast<int16_t>(y + 2), 8, 1, rgb565(255, 210, 120));
      } else {             // a bomber: wide, red, with a white stripe
        c.rect(static_cast<int16_t>(x + 2), static_cast<int16_t>(y + 1), 10, 8, rgb565(230, 50, 70));
        c.rect(x, static_cast<int16_t>(y + 4), 14, 2, rgb565(255, 220, 220));
        c.rect(static_cast<int16_t>(x + 5), static_cast<int16_t>(y + 2), 4, 6, rgb565(255, 120, 140));
      }
    }

    for (uint8_t i = 0; i < kMaxPBullets; ++i) {
      const PBullet& b = bullets_[i];
      if (!b.active) continue;
      c.rect(static_cast<int16_t>(b.x), static_cast<int16_t>(b.y), 2, 5, rgb565(255, 240, 150));
    }
    for (uint8_t i = 0; i < kMaxEBullets; ++i) {
      const EBullet& b = ebullets_[i];
      if (!b.active) continue;
      c.rect(static_cast<int16_t>(b.x), static_cast<int16_t>(b.y), 3, 3, rgb565(255, 90, 200));
    }

    // The player's plane: a white fuselage with blue wings.
    {
      const int16_t x = static_cast<int16_t>(px_);
      const int16_t y = static_cast<int16_t>(py_);
      c.rect(static_cast<int16_t>(x + 3), y, 3, 10, rgb565(245, 245, 255));
      c.rect(x, static_cast<int16_t>(y + 3), 9, 2, rgb565(70, 150, 255));
      c.rect(static_cast<int16_t>(x + 1), static_cast<int16_t>(y + 8), 7, 2, rgb565(70, 150, 255));
      c.pixel(static_cast<int16_t>(x + 4), static_cast<int16_t>(y + 2), rgb565(255, 120, 160));
    }

    drawInstruments(c);
  }

  bool finished() const override { return finished_; }
  uint32_t score() const override { return score_; }

  Reaction reaction() const override {
    if (health_ < 30.0f || fuel_ < 20.0f) return Reaction::Worried;
    return kills_ >= 6 ? Reaction::Cheering : Reaction::Neutral;
  }

  bool demoInput(Input& out) const override {
    out = Input{};
    if (finished_) return false;
    // A meter running low sends the autopilot for the matching pickup; then any
    // pickup on the way; otherwise it lines up under the lowest enemy and fires.
    float tx = px_ + kPlaneW * 0.5f;
    float ty = py_ + 5.0f;
    bool haveTarget = false;

    auto lowest = [&](uint8_t kind) {
      int best = -1;
      float bestY = -1e9f;
      for (uint8_t i = 0; i < kMaxPickups; ++i) {
        if (!pickups_[i].active || pickups_[i].kind != kind) continue;
        if (pickups_[i].y > bestY) {
          bestY = pickups_[i].y;
          best = i;
        }
      }
      return best;
    };
    int want = -1;
    if (fuel_ < 35.0f) want = lowest(0);
    if (want < 0 && health_ < 45.0f) want = lowest(1);
    if (want < 0 && ammo_ < 25.0f) want = lowest(2);
    if (want >= 0) {
      tx = pickups_[want].x + 4.0f;
      ty = pickups_[want].y + 4.0f;
      haveTarget = true;
    } else {
      int best = -1;
      float bestY = -1e9f;
      for (uint8_t i = 0; i < kMaxEnemies; ++i) {
        if (!enemies_[i].active) continue;
        if (enemies_[i].y > bestY) {
          bestY = enemies_[i].y;
          best = i;
        }
      }
      if (best >= 0) {
        tx = enemies_[best].x + (enemies_[best].kind == 0 ? 4.0f : 7.0f);
        ty = py_ + 5.0f;
        haveTarget = true;
      }
    }
    const float cx = px_ + kPlaneW * 0.5f;
    const float cy = py_ + 5.0f;
    // Anything about to reach the player's row gets right of way: pick the
    // side of the screen with the most room, rather than crowding a threat.
    bool dodging = false;
    {
      const float planeHalf = kPlaneW * 0.5f;
      auto clearance = [&](float nx) {
        float room = 999.0f;
        for (uint8_t i = 0; i < kMaxEBullets; ++i) {
          const EBullet& b = ebullets_[i];
          if (!b.active) continue;
          if (b.y > cy + 4.0f || b.y < cy - 80.0f) continue;
          const float d = std::fabs(b.x + 1.5f - nx) - 1.5f;
          if (d < room) room = d;
        }
        for (uint8_t i = 0; i < kMaxEnemies; ++i) {
          const Enemy& e = enemies_[i];
          if (!e.active) continue;
          if (e.y > cy + 8.0f || e.y < cy - 48.0f) continue;
          const float half = e.kind == 0 ? 4.0f : 7.0f;
          const float d = std::fabs(e.x + half - nx) - half;
          if (d < room) room = d;
        }
        return room;
      };
      const float here = clearance(cx);
      const float step = 10.0f;
      const float leftRoom = cx - step < planeHalf ? -1.0f : clearance(cx - step);
      const float rightRoom = cx + step > static_cast<float>(kFieldW) - planeHalf ? -1.0f
                                                                                 : clearance(cx + step);
      if (here < 7.0f) {
        if (rightRoom > leftRoom) {
          out.x = 100;
        } else if (leftRoom > rightRoom) {
          out.x = -100;
        } else {
          out.x = cx > static_cast<float>(kFieldW) * 0.5f ? -100 : 100;
        }
        dodging = true;
      }
    }
    if (!dodging && haveTarget) {
      // The stick is analogue, so lean it rather than slamming it: full tilt
      // from 11 px out, proportionally less when nearly lined up. A bang-bang
      // stick overshot the target on every decision and never settled.
      auto lean = [](float err) {
        if (err > 1.0f) return static_cast<int8_t>(err * 9.0f > 100.0f ? 100.0f : err * 9.0f);
        if (err < -1.0f) return static_cast<int8_t>(err * 9.0f < -100.0f ? -100.0f : err * 9.0f);
        return static_cast<int8_t>(0);
      };
      out.x = lean(tx - cx);
      out.y = lean(ty - cy);
    }
    // Fire whenever there is a plane above the gun and ammunition to burn.
    bool above = false;
    for (uint8_t i = 0; i < kMaxEnemies && !above; ++i) {
      const Enemy& e = enemies_[i];
      if (!e.active) continue;
      const float half = e.kind == 0 ? 4.0f : 7.0f;
      const float ex = e.x + half;
      if (e.y < py_ && std::fabs(ex - cx) < half + 1.0f) above = true;
    }
    if (above && ammo_ > 0.0f) out.button = true;
    return true;
  }

 private:
  static constexpr float kSeconds = 30.0f;
  static constexpr int16_t kFieldW = 112;     // 14 tiles; 16 px of HUD on the right
  static constexpr int16_t kPlaneW = 9;
  static constexpr float kPlaneSpeed = 74.0f;   // px/s
  static constexpr float kBulletSpeed = 230.0f;
  static constexpr float kEBulletSpeed = 64.0f;
  static constexpr float kShotEvery = 0.17f;
  static constexpr float kShotAmmo = 3.0f;
  static constexpr float kFuelBurn = 3.1f;      // 100 units last about 32 s
  static constexpr float kEmptyTankDamage = 22.0f;
  static constexpr float kWaveEvery = 3.0f;
  static constexpr float kZeroGap = 0.42f;      // between planes of one wave
  static constexpr uint32_t kKillsPerDrop = 2;
  static constexpr float kPickupSpeed = 44.0f;
  static constexpr float kPickupGain = 40.0f;
  static constexpr float kPickupScore = 5.0f;
  static constexpr float kZeroScore = 10.0f;
  static constexpr float kBomberScore = 30.0f;
  static constexpr float kEBulletDamage = 10.0f;
  static constexpr float kRamDamage = 12.0f;
  static constexpr int16_t kPanelHeightH = 160;
  static constexpr float kTopLimit = 26.0f;
  static constexpr float kBottomLimit = kPanelHeightH - 14.0f;
  static constexpr int8_t kDead = 40;
  static constexpr uint8_t kMaxEnemies = 24;
  static constexpr uint8_t kMaxPBullets = 6;
  static constexpr uint8_t kMaxEBullets = 12;
  static constexpr uint8_t kMaxPickups = 3;

  struct Enemy {
    float x = 0, y = 0, baseX = 0, t = 0, speed = 40.0f;
    float fireIn = 0;
    uint8_t kind = 0;   // 0 zero, 1 bomber
    uint8_t hp = 1;
    bool active = false;
  };
  struct PBullet {
    float x = 0, y = 0;
    bool active = false;
  };
  struct EBullet {
    float x = 0, y = 0, vx = 0, vy = 0;
    bool active = false;
  };
  struct Pickup {
    float x = 0, y = 0;
    uint8_t kind = 0;   // 0 fuel, 1 health, 2 ammo
    bool active = false;
  };

  void restart() {
    score_ = 0;
    kills_ = 0;
    fuel_ = 100.0f;
    health_ = 100.0f;
    ammo_ = 100.0f;
    timeLeft_ = kSeconds;
    finished_ = false;
    px_ = kFieldW * 0.5f - kPlaneW * 0.5f;
    py_ = kBottomLimit;
    shotClock_ = 0.0f;
    spawnClock_ = 0.0f;
    wave_ = 0;
    scroll_ = 0.0f;
    for (uint8_t i = 0; i < kMaxEnemies; ++i) enemies_[i] = Enemy{};
    for (uint8_t i = 0; i < kMaxPBullets; ++i) bullets_[i] = PBullet{};
    for (uint8_t i = 0; i < kMaxEBullets; ++i) ebullets_[i] = EBullet{};
    for (uint8_t i = 0; i < kMaxPickups; ++i) pickups_[i] = Pickup{};
    spawnWave(0);   // the first wave is already on its way at the start
  }

  void fireShot(float dt) {
    shotClock_ -= dt;
    if (shotClock_ > 0.0f || ammo_ <= 0.0f) return;
    for (uint8_t i = 0; i < kMaxPBullets; ++i) {
      if (bullets_[i].active) continue;
      bullets_[i] = PBullet{px_ + kPlaneW * 0.5f - 1.0f, py_ - 2.0f, true};
      shotClock_ = kShotEvery;
      ammo_ -= kShotAmmo;
      if (ammo_ < 0.0f) ammo_ = 0.0f;
      return;
    }
  }

  Enemy* freeEnemy() {
    for (uint8_t i = 0; i < kMaxEnemies; ++i) {
      if (!enemies_[i].active) return &enemies_[i];
    }
    return nullptr;
  }

  void spawnEnemy(uint8_t kind, float baseX, float speed, float y) {
    Enemy* e = freeEnemy();
    if (e == nullptr) return;
    *e = Enemy{};
    e->kind = kind;
    e->baseX = baseX;
    e->x = baseX;
    e->y = y;
    e->hp = kind == 0 ? 1 : 3;
    e->fireIn = kind == 0 ? static_cast<float>(rng_.range(200, 380)) / 100.0f
                          : static_cast<float>(rng_.range(180, 320)) / 100.0f;
    e->active = true;
    e->speed = kind == 0 ? speed : speed * 0.62f;
  }

  // A wave: zeros one after another from the top, then the bombers behind them.
  void spawnWave(uint8_t index) {
    const Wave& w = waves_.list[index];
    waveQueuedZeros_ = w.zeros;
    waveQueuedBombers_ = w.bombers;
    waveSpeed_ = static_cast<float>(w.speed);
    waveGap_ = 0.0f;
    waveStartX_ = static_cast<float>(rng_.range(4, kFieldW - 12));
  }

  void updateEnemies(float dt) {
    // The wave pours in, one plane every kZeroGap seconds.
    waveGap_ -= dt;
    if (waveGap_ <= 0.0f && (waveQueuedZeros_ > 0 || waveQueuedBombers_ > 0)) {
      waveGap_ = kZeroGap;
      if (waveQueuedZeros_ > 0) {
        --waveQueuedZeros_;
        const float offset = static_cast<float>(waveQueuedZeros_) * 14.0f;
        float baseX = waveStartX_ + offset;
        if (baseX > static_cast<float>(kFieldW) - 12.0f) baseX = static_cast<float>(kFieldW) - 12.0f;
        spawnEnemy(0, baseX, waveSpeed_, -10.0f);
      } else if (waveQueuedBombers_ > 0) {
        --waveQueuedBombers_;
        spawnEnemy(1, static_cast<float>(rng_.range(6, kFieldW - 20)), waveSpeed_, -14.0f);
      }
    }

    for (uint8_t i = 0; i < kMaxEnemies; ++i) {
      Enemy& e = enemies_[i];
      if (!e.active) continue;
      e.t += dt;
      e.y += e.speed * dt;
      if (e.kind == 0) {
        e.x = e.baseX + std::sin(e.t * 3.4f) * 10.0f;
      } else {
        e.x = e.baseX + std::sin(e.t * 1.4f) * 14.0f;
      }
      if (e.x < 0.0f) e.x = 0.0f;
      if (e.x > static_cast<float>(kFieldW) - 14.0f) e.x = static_cast<float>(kFieldW) - 14.0f;
      if (e.y > kPanelHeightH + 4.0f) {
        e.active = false;
        continue;
      }

      // Enemies shoot: a zero takes one aimed shot, a bomber a spread of three.
      e.fireIn -= dt;
      if (e.fireIn <= 0.0f && e.y > 10.0f && e.y < 130.0f) {
        // A fighter gets one shot on its way down; only the bomber reloads,
        // because its spread is slow and telegraphed.
        e.fireIn = e.kind == 0 ? 1e9f : static_cast<float>(rng_.range(200, 380)) / 100.0f;
        const float ex = e.x + (e.kind == 0 ? 4.0f : 7.0f);
        const float ey = e.y + (e.kind == 0 ? 5.0f : 9.0f);
        float dx = (px_ + kPlaneW * 0.5f) - ex;
        float dy = (py_ + 5.0f) - ey;
        const float len = std::sqrt(dx * dx + dy * dy);
        if (len > 1.0f) {
          dx /= len;
          dy /= len;
        } else {
          dx = 0.0f;
          dy = 1.0f;
        }
        if (e.kind == 0) {
          addEBullet(ex, ey, dx * kEBulletSpeed, dy * kEBulletSpeed);
        } else {
          addEBullet(ex, ey, dx * kEBulletSpeed * 0.8f - 18.0f, 62.0f);
          addEBullet(ex, ey, dx * kEBulletSpeed * 0.8f, 70.0f);
          addEBullet(ex, ey, dx * kEBulletSpeed * 0.8f + 18.0f, 62.0f);
        }
      }

      // Ramming: the plane costs health and dies.
      const float px0 = px_ + 1.0f, py0 = py_ + 1.0f;
      const float pw = kPlaneW - 2.0f, ph = 8.0f;
      const float ew = e.kind == 0 ? 8.0f : 14.0f;
      const float eh = e.kind == 0 ? 6.0f : 10.0f;
      if (px0 + pw > e.x && px0 < e.x + ew && py0 + ph > e.y && py0 < e.y + eh) {
        health_ -= kRamDamage;
        e.active = false;
        continue;
      }
    }
  }

  void addEBullet(float x, float y, float vx, float vy) {
    for (uint8_t i = 0; i < kMaxEBullets; ++i) {
      if (ebullets_[i].active) continue;
      ebullets_[i] = EBullet{x, y, vx, vy, true};
      return;
    }
  }

  void updateBullets(float dt) {
    const float px0 = px_ + 1.0f, py0 = py_ + 1.0f;
    const float pw = kPlaneW - 2.0f, ph = 8.0f;
    for (uint8_t i = 0; i < kMaxPBullets; ++i) {
      PBullet& b = bullets_[i];
      if (!b.active) continue;
      b.y -= kBulletSpeed * dt;
      if (b.y < -6.0f) {
        b.active = false;
        continue;
      }
      for (uint8_t k = 0; k < kMaxEnemies; ++k) {
        Enemy& e = enemies_[k];
        if (!e.active) continue;
        const float ew = e.kind == 0 ? 8.0f : 14.0f;
        const float eh = e.kind == 0 ? 6.0f : 10.0f;
        if (b.x + 2.0f < e.x || b.x > e.x + ew || b.y + 5.0f < e.y || b.y > e.y + eh) continue;
        b.active = false;
        if (e.hp > 0) --e.hp;
        if (e.hp == 0) {
          e.active = false;
          ++kills_;
          score_ += static_cast<uint32_t>(e.kind == 0 ? kZeroScore : kBomberScore);
          // Every few kills a power up falls out of the wreck. They come from
          // your shooting, not from a timer: a player who never fires is never
          // handed fuel, health or points.
          if (kills_ % kKillsPerDrop == 0) spawnPickup();
        }
        break;
      }
    }
    for (uint8_t i = 0; i < kMaxEBullets; ++i) {
      EBullet& b = ebullets_[i];
      if (!b.active) continue;
      b.x += b.vx * dt;
      b.y += b.vy * dt;
      if (b.y > kPanelHeightH || b.x < -4.0f || b.x > kFieldW) {
        b.active = false;
        continue;
      }
      if (b.x + 3.0f > px0 && b.x < px0 + pw && b.y + 3.0f > py0 && b.y < py0 + ph) {
        b.active = false;
        health_ -= kEBulletDamage;
      }
    }
  }

  void spawnPickup() {
    for (uint8_t i = 0; i < kMaxPickups; ++i) {
      if (pickups_[i].active) continue;
      // The drop is what the player is shortest of, so a run that keeps
      // shooting does not starve on whichever meter the rotation skipped.
      uint8_t kind = 0;
      float lowest = fuel_;
      if (health_ < lowest) {
        kind = 1;
        lowest = health_;
      }
      if (ammo_ < lowest) kind = 2;
      pickups_[i] = Pickup{static_cast<float>(rng_.range(6, kFieldW - 14)), -10.0f, kind, true};
      return;
    }
  }

  void updatePickups(float dt) {
    const float px0 = px_ + 1.0f, py0 = py_ + 1.0f;
    for (uint8_t i = 0; i < kMaxPickups; ++i) {
      Pickup& p = pickups_[i];
      if (!p.active) continue;
      p.y += kPickupSpeed * dt;
      if (p.y > kPanelHeightH) {
        p.active = false;
        continue;
      }
      if (p.x + 8.0f > px0 && p.x < px0 + kPlaneW - 1.0f && p.y + 8.0f > py0 &&
          p.y < py0 + 8.0f) {
        p.active = false;
        score_ += static_cast<uint32_t>(kPickupScore);
        if (p.kind == 0) fuel_ += kPickupGain;
        if (p.kind == 1) health_ += kPickupGain;
        if (p.kind == 2) ammo_ += kPickupGain;
        if (fuel_ > 100.0f) fuel_ = 100.0f;
        if (health_ > 100.0f) health_ = 100.0f;
        if (ammo_ > 100.0f) ammo_ = 100.0f;
      }
    }
  }

  // The instrument column. One picture per read-out instead of a letter: a star
  // for the score, an hourglass for the clock, and a fuel drop, a heart and a
  // cartridge over the three bars. F/H/A told the player nothing until they had
  // learned the letters; a drop, a heart and a shell do not need teaching.
  void drawInstruments(gfx::Canvas& c) const {
    using namespace gfx;
    c.rect(kFieldW, 0, static_cast<int16_t>(kPanelWidth - kFieldW), kPanelHeight,
           rgb565(14, 14, 22));

    hud::star(c, 120, 6, 4, hud::kGold);
    char buf[8];
    std::snprintf(buf, sizeof buf, "%u", static_cast<unsigned>(score_));
    drawTextCentred(c, buf, 120, 12, rgb565(255, 255, 255), 1);

    hud::hourglass(c, 112, 19, 9, 10, timeLeft_ / kSeconds);
    std::snprintf(buf, sizeof buf, "%02u", static_cast<unsigned>(timeLeft_ + 0.99f));
    drawText(c, buf, 121, 22, rgb565(214, 214, 226), 1);

    const int16_t bx = 116;
    const int16_t bw = 8;
    const int16_t bh = 23;
    hud::drop(c, 120, 38, 4);
    drawBar(c, bx, 46, bw, bh, fuel_, 100.0f, rgb565(60, 230, 120));
    hud::heart(c, 120, 76, 4);
    drawBar(c, bx, 83, bw, bh, health_, 100.0f, rgb565(255, 120, 160));
    hud::bullet(c, 120, 115, 12);
    drawBar(c, bx, 123, bw, bh, ammo_, 100.0f, rgb565(255, 220, 90));
  }

  static void drawBar(gfx::Canvas& c, int16_t x, int16_t y, int16_t w, int16_t h, float value,
                      float max, uint16_t colour) {
    c.rect(x, y, w, h, gfx::rgb565(40, 38, 50));
    int16_t fill = static_cast<int16_t>(h * (value / max) + 0.5f);
    if (fill < 0) fill = 0;
    if (fill > h) fill = h;
    if (fill > 0) c.rect(x, static_cast<int16_t>(y + h - fill), w, fill, colour);
  }

  Rng rng_{1};
  Waves waves_;
  Enemy enemies_[kMaxEnemies];
  PBullet bullets_[kMaxPBullets];
  EBullet ebullets_[kMaxEBullets];
  Pickup pickups_[kMaxPickups];
  float px_ = 0.0f, py_ = 0.0f;
  float fuel_ = 100.0f, health_ = 100.0f, ammo_ = 100.0f;
  float timeLeft_ = kSeconds;
  float shotClock_ = 0.0f;
  float spawnClock_ = 0.0f;
  float scroll_ = 0.0f;
  float waveGap_ = 0.0f;
  float waveSpeed_ = 40.0f;
  float waveStartX_ = 0.0f;
  uint8_t waveQueuedZeros_ = 0;
  uint8_t waveQueuedBombers_ = 0;
  uint8_t wave_ = 0;
  uint32_t score_ = 0;
  uint16_t kills_ = 0;
  bool finished_ = false;
};

Nineteen44 g_nineteen44;

}  // namespace

Minigame* nineteen44Game() { return &g_nineteen44; }

}  // namespace tama
