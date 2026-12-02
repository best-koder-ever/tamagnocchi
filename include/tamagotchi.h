// Platform-independent virtual-pet rules. No Arduino dependencies, so this
// can be compiled and unit-tested on a normal PC (see test/host/main.cpp).
#pragma once

#include <cstdint>

namespace tama {

enum class Mood : uint8_t {
  Happy,
  Neutral,
  Hungry,
  Bored,
  Sleepy,
  Sick,
  Dead,
};

const char* moodName(Mood mood);

struct Config {
  float hungerPerMinute = 4.0f;          // hunger grows while awake
  float hungerWhileAsleep = 0.5f;        // fraction of the above while sleeping
  float happinessPerMinute = 3.0f;       // happiness slowly drains
  float energyPerMinute = 2.5f;          // energy drains while awake
  float energyRecoveryPerMinute = 8.0f;  // energy gained while sleeping
  float healthLossPerMinute = 1.5f;      // health lost while starving/unhappy
  float healthGainPerMinute = 0.5f;      // health regained while well cared for
  float sickAboveHunger = 90.0f;
  float sickBelowHappiness = 15.0f;
  float recoveredBelowHunger = 50.0f;
  float recoveredAboveHappiness = 50.0f;
};

class Pet {
 public:
  explicit Pet(const Config& config = Config{});

  // Advance the simulation by dt seconds.
  void update(float dtSeconds);

  // Actions. Each returns false when it has no effect (e.g. pet is asleep).
  bool feed();
  bool play();
  bool toggleSleep();

  // 0 = full / miserable / exhausted, 100 = the opposite.
  float hunger() const { return hunger_; }
  float happiness() const { return happiness_; }
  float energy() const { return energy_; }
  float health() const { return health_; }

  float ageSeconds() const { return ageSeconds_; }
  bool isAlive() const { return alive_; }
  bool isSleeping() const { return sleeping_; }
  Mood mood() const;

  void reset();

 private:
  void applyMoodHealth(float minutes);

  Config config_;
  float hunger_ = 30.0f;
  float happiness_ = 80.0f;
  float energy_ = 90.0f;
  float health_ = 100.0f;
  float ageSeconds_ = 0.0f;
  bool alive_ = true;
  bool sleeping_ = false;
};

}  // namespace tama
