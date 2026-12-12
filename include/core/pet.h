// The pet's rules. No Arduino dependencies at all, so every number below can be
// proved on a PC with plain g++ (see test/host). Anything that needs a screen,
// a pin or a clock lives in hal/ instead.
//
// Design notes kept short on purpose:
//   - health is a 0-100 value but *displayed* as 5 hearts (plan 5.3).
//   - the pet never dies permanently: at 0 health it FAINTS, and can be
//     revived by care, by medicine, or by one free revive per day. Only after
//     a full day unrevived does it become Gone (plan 5.3).
//   - time is seconds, and there is no wall clock here. The caller decides how
//     much time to hand over (plan 8.3: capped catch-up).
#pragma once

#include <cstdint>

namespace tama {

// A small rat, not a Tamagotchi alien. Egg -> Pinky -> Fuzz -> Adult -> Elder.
enum class Stage : uint8_t { Egg, Pinky, Fuzz, Adult, Elder };

enum class State : uint8_t { Alive, Fainted, Gone };

// Order matters: mood() picks the first match, so the most urgent wins.
enum class Mood : uint8_t {
  Happy,
  Neutral,
  Hungry,
  Dirty,
  Bored,
  Sleepy,
  Sick,
  Fainted,
  Gone,
};

const char* stageName(Stage stage);
const char* moodName(Mood mood);
const char* stateName(State state);

struct Config {
  // --- decay, per minute ------------------------------------------------------
  // Tuned for a pet you can put down for a couple of hours and come back to.
  // With these numbers a totally ignored rat reaches "hungry" at ~80 min,
  // starving at ~2 h, and faints at ~6 h. The first draft used 4x these rates
  // and fainted in 1.4 h, which is punishing rather than charming.
  float hungerPerMinute = 0.5f;
  float hungerWhileAsleep = 0.35f;        // fraction of the above
  float happinessPerMinute = 0.6f;
  float energyPerMinute = 0.7f;
  float energyRecoveryPerMinute = 4.0f;
  float hygienePerMinute = 0.25f;
  float healthLossPerMinute = 0.4f;
  float healthGainPerMinute = 0.15f;

  // --- thresholds ------------------------------------------------------------
  float sickAboveHunger = 90.0f;
  float sickBelowHappiness = 15.0f;
  float recoveredBelowHunger = 50.0f;
  float recoveredAboveHappiness = 50.0f;

  // --- hygiene and mess -------------------------------------------------------
  float poopIntervalMinutes = 90.0f;      // awake and fed
  float hygieneLossPerPoop = 25.0f;

  // --- hearts ----------------------------------------------------------------
  uint8_t maxHearts = 5;                  // health 100 -> 5 hearts
  float reviveCareNeeded = 60.0f;         // care points to revive by care alone

  // --- evolution, minutes at each stage --------------------------------------
  float pinkyMinutes = 30.0f;             // egg hatches fast, then Pinky
  float fuzzMinutes = 360.0f;             // 6 h
  float adultMinutes = 2880.0f;           // 48 h

  // --- faint window ----------------------------------------------------------
  float faintedToGoneMinutes = 1440.0f;   // 24 h unrevived -> Gone
};

// Everything that must survive a power cycle, in a form that serialises
// without touching float layout or private members (see core/save.h).
struct Snapshot {
  float hunger, happiness, energy, hygiene, health, discipline, weight, careQuality;
  float ageSeconds, poopTimer, faintedSeconds, carePoints;
  uint16_t poops;
  uint8_t stage;      // Stage
  uint8_t state;      // State
  uint8_t flags;      // bit0 = sleeping
  uint32_t lastFreeReviveDay;
};

class Pet {
 public:
  explicit Pet(const Config& config = Config{});

  Snapshot snapshot() const;
  void restore(const Snapshot& s);

  // Advance the simulation. The caller may hand over a large dt (offline
  // catch-up); the pet clamps internally so nothing explodes.
  void update(float dtSeconds);

  // --- care actions: false when they have no effect --------------------------
  bool feed();
  bool play();
  bool clean();
  bool pet();                       // nuzzle / stroke: pure affection

  // Affection that costs no energy, for something nice the rat did not have to
  // spend itself on - winning a minigame, a treat. Refuses unless Alive, so a
  // fainted rat gains nothing. Returns the happiness actually gained, which is
  // less than `amount` when the meter is near full.
  int8_t cheer(float amount);

  // Apply a shop item's effects: food reduces hunger, treats add joy, medicine
  // restores hearts. Refuses unless Alive, and returns false with no effect if
  // nothing would change, so a use is never silently wasted.
  bool nourish(float hungerRelief, float happiness, uint8_t hearts);
  bool toggleSleep();

  // --- revival: three routes, per plan 5.3 ----------------------------------
  bool reviveByCare();              // succeeds once carePoints_ reaches the bar
  bool reviveByMedicine();          // caller must have consumed the item
  bool reviveFree(uint32_t dayNumber);  // one per calendar day

  // --- stats -----------------------------------------------------------------
  float hunger() const { return hunger_; }        // 0 full  .. 100 starving
  float happiness() const { return happiness_; }
  float energy() const { return energy_; }
  float hygiene() const { return hygiene_; }
  float health() const { return health_; }
  float discipline() const { return discipline_; }
  float weight() const { return weight_; }
  float careQuality() const { return careQuality_; }  // 0..100 rolling

  // The tuning this pet was built with. The UI needs maxHearts; keeping it
  // here means the heart row never drifts from the rule that fills it.
  const Config& config() const { return config_; }

  // health rendered the way it is shown: integer hearts, 0..maxHearts
  uint8_t hearts() const;

  // How much a well-cared-for rat lifts a run's pay, in percent: 0, 10 or 20.
  // Only ever a bonus - a hungry rat plays exactly as well as a happy one and is
  // never paid less, because a toy that punishes you for forgetting is the
  // single thing players of these devices complain about most. It also never
  // touches the score or the best score, so caring for the pet cannot buy a
  // high score the player did not earn.
  uint8_t spiritPercent() const;

  float ageSeconds() const { return ageSeconds_; }
  float ageMinutes() const { return ageSeconds_ / 60.0f; }
  uint16_t poops() const { return poops_; }

  Stage stage() const { return stage_; }
  State state() const { return state_; }
  Mood mood() const;

  bool isAlive() const { return state_ == State::Alive; }
  bool isFainted() const { return state_ == State::Fainted; }
  bool isGone() const { return state_ == State::Gone; }
  bool isSleeping() const { return sleeping_; }

  // Progress toward the next stage, 0..1. Useful for a debug screen.
  float stageProgress() const;

  void reset();

 private:
  void applyDecay(float minutes);
  void applyHealth(float minutes);
  void applyPoop(float minutes);
  void evolve();
  void enterFaint();

  Config config_;

  float hunger_ = 30.0f;
  float happiness_ = 80.0f;
  float energy_ = 90.0f;
  float hygiene_ = 100.0f;
  float health_ = 100.0f;
  float discipline_ = 50.0f;
  float weight_ = 50.0f;         // arbitrary grams scale, 0..100
  float careQuality_ = 50.0f;    // rolling 0..100
  float ageSeconds_ = 0.0f;

  uint16_t poops_ = 0;
  float poopTimer_ = 0.0f;
  float faintedSeconds_ = 0.0f;
  float carePoints_ = 0.0f;

  // A new pet is already hatched. The Egg stage exists for the intro cutscene,
  // not as a wait state the player sits through.
  Stage stage_ = Stage::Pinky;
  State state_ = State::Alive;
  bool sleeping_ = false;

  // reviveFree() bookkeeping: 0 means "never used"
  uint32_t lastFreeReviveDay_ = 0;
};

}  // namespace tama
