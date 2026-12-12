#include "core/pet.h"

namespace tama {
namespace {

// Avoids <algorithm>: the Arduino core defines min/max macros that clash.
float clampf(float v, float lo, float hi) {
  if (v < lo) return lo;
  if (v > hi) return hi;
  return v;
}

}  // namespace

const char* stageName(Stage stage) {
  switch (stage) {
    case Stage::Egg:   return "EGG";
    case Stage::Pinky: return "PINKY";
    case Stage::Fuzz:  return "FUZZ";
    case Stage::Adult: return "ADULT";
    case Stage::Elder: return "ELDER";
  }
  return "?";
}

const char* stateName(State state) {
  switch (state) {
    case State::Alive:   return "ALIVE";
    case State::Fainted: return "FAINTED";
    case State::Gone:    return "GONE";
  }
  return "?";
}

const char* moodName(Mood mood) {
  switch (mood) {
    case Mood::Happy:   return "HAPPY";
    case Mood::Neutral: return "OK";
    case Mood::Hungry:  return "HUNGRY";
    case Mood::Dirty:   return "DIRTY";
    case Mood::Bored:   return "BORED";
    case Mood::Sleepy:  return "SLEEPY";
    case Mood::Sick:    return "SICK";
    case Mood::Fainted: return "FAINTED";
    case Mood::Gone:    return "GONE";
  }
  return "?";
}

Pet::Pet(const Config& config) : config_(config) {}

// The thresholds are generous on purpose: a rat that has been fed and played
// with this week is "bright", and the bonus stops at 20% because the economy is
// tuned around a coin per ten points. A fainted or gone rat gets nothing extra
// and no penalty.
uint8_t Pet::spiritPercent() const {
  if (state_ == State::Gone) return 0;
  if (happiness_ >= 60.0f && health_ >= 50.0f) return 20;
  if (happiness_ >= 30.0f && health_ >= 25.0f) return 10;
  return 0;
}

uint8_t Pet::hearts() const {
  if (state_ == State::Gone) return 0;
  if (state_ == State::Fainted) return 0;
  const float per = 100.0f / static_cast<float>(config_.maxHearts);
  // ceil, so a sliver of health still shows as a whole heart
  int h = static_cast<int>((health_ + per - 0.001f) / per);
  if (h < 0) h = 0;
  if (h > config_.maxHearts) h = config_.maxHearts;
  return static_cast<uint8_t>(h);
}

void Pet::update(float dtSeconds) {
  if (state_ == State::Gone) return;
  if (dtSeconds <= 0.0f) return;

  // A fainted pet does not decay; it only counts down toward Gone.
  if (state_ == State::Fainted) {
    faintedSeconds_ += dtSeconds;
    if (faintedSeconds_ >= config_.faintedToGoneMinutes * 60.0f) {
      state_ = State::Gone;
    }
    return;
  }

  ageSeconds_ += dtSeconds;
  const float minutes = dtSeconds / 60.0f;

  // Cap a single step so a huge catch-up dt cannot skip stages in one lurch.
  const float step = minutes > 30.0f ? 30.0f : minutes;
  int steps = static_cast<int>(minutes / (step > 0.0f ? step : 1.0f));
  if (steps < 1) steps = 1;
  for (int i = 0; i < steps; ++i) {
    applyDecay(step);
    applyHealth(step);
    applyPoop(step);
    if (state_ != State::Alive) break;
  }

  evolve();
}

void Pet::applyDecay(float minutes) {
  if (sleeping_) {
    energy_ += config_.energyRecoveryPerMinute * minutes;
    hunger_ += config_.hungerPerMinute * config_.hungerWhileAsleep * minutes;
  } else {
    hunger_ += config_.hungerPerMinute * minutes;
    happiness_ -= config_.happinessPerMinute * minutes;
    energy_ -= config_.energyPerMinute * minutes;
    hygiene_ -= config_.hygienePerMinute * minutes;
  }

  // Discipline and care quality drift down when nothing is being done.
  discipline_ -= 0.05f * minutes;
  careQuality_ -= 0.20f * minutes;

  hunger_ = clampf(hunger_, 0.0f, 100.0f);
  happiness_ = clampf(happiness_, 0.0f, 100.0f);
  energy_ = clampf(energy_, 0.0f, 100.0f);
  hygiene_ = clampf(hygiene_, 0.0f, 100.0f);
  discipline_ = clampf(discipline_, 0.0f, 100.0f);
  careQuality_ = clampf(careQuality_, 0.0f, 100.0f);
}

void Pet::applyHealth(float minutes) {
  const bool neglected = hunger_ >= config_.sickAboveHunger ||
                         happiness_ <= config_.sickBelowHappiness ||
                         hygiene_ <= 10.0f;
  const bool thriving = hunger_ <= config_.recoveredBelowHunger &&
                        happiness_ >= config_.recoveredAboveHappiness &&
                        hygiene_ >= 40.0f;

  if (neglected) {
    health_ -= config_.healthLossPerMinute * minutes;
  } else if (thriving && !sleeping_) {
    health_ += config_.healthGainPerMinute * minutes;
  }

  health_ = clampf(health_, 0.0f, 100.0f);
  if (health_ <= 0.0f) {
    health_ = 0.0f;
    enterFaint();
  }
}

void Pet::applyPoop(float minutes) {
  if (sleeping_ || hunger_ > 85.0f) return;   // does not make a mess while asleep
  poopTimer_ += minutes;
  if (poopTimer_ >= config_.poopIntervalMinutes) {
    poopTimer_ = 0.0f;
    ++poops_;
    hygiene_ = clampf(hygiene_ - config_.hygieneLossPerPoop, 0.0f, 100.0f);
  }
}

void Pet::enterFaint() {
  if (state_ != State::Alive) return;
  state_ = State::Fainted;
  sleeping_ = false;
  faintedSeconds_ = 0.0f;
  carePoints_ = 0.0f;
}

void Pet::evolve() {
  const float m = ageMinutes();
  Stage next = stage_;
  if (m >= config_.pinkyMinutes + config_.fuzzMinutes + config_.adultMinutes) {
    next = Stage::Elder;
  } else if (m >= config_.pinkyMinutes + config_.fuzzMinutes) {
    next = Stage::Adult;
  } else if (m >= config_.pinkyMinutes) {
    next = Stage::Fuzz;
  } else {
    next = Stage::Pinky;
  }
  if (next != stage_) {
    stage_ = next;
    // A cared-for rat evolves into a brighter adult; a neglected one into a
    // scruffier one. We record it in careQuality so the renderer can pick art.
    careQuality_ = clampf(careQuality_, 0.0f, 100.0f);
  }
}

float Pet::stageProgress() const {
  const float m = ageMinutes();
  float span = 0.0f, done = 0.0f;
  switch (stage_) {
    case Stage::Egg:
    case Stage::Pinky:
      span = config_.pinkyMinutes; done = m; break;
    case Stage::Fuzz:
      span = config_.fuzzMinutes; done = m - config_.pinkyMinutes; break;
    case Stage::Adult:
      span = config_.adultMinutes;
      done = m - config_.pinkyMinutes - config_.fuzzMinutes; break;
    case Stage::Elder:
      return 1.0f;
  }
  if (span <= 0.0f) return 1.0f;
  return clampf(done / span, 0.0f, 1.0f);
}

bool Pet::feed() {
  if (state_ != State::Alive || sleeping_) return false;
  if (hunger_ <= 5.0f) return false;
  hunger_ = clampf(hunger_ - 30.0f, 0.0f, 100.0f);
  happiness_ = clampf(happiness_ + 5.0f, 0.0f, 100.0f);
  weight_ = clampf(weight_ + 4.0f, 0.0f, 100.0f);
  // Feeding promptly is good discipline; feeding a rat that is not hungry is not.
  discipline_ = clampf(discipline_ + (hunger_ > 50.0f ? 3.0f : -2.0f), 0.0f, 100.0f);
  careQuality_ = clampf(careQuality_ + 4.0f, 0.0f, 100.0f);
  return true;
}

int8_t Pet::cheer(float amount) {
  if (state_ != State::Alive || sleeping_ || amount <= 0.0f) return 0;
  const float before = happiness_;
  happiness_ = clampf(happiness_ + amount, 0.0f, 100.0f);
  careQuality_ = clampf(careQuality_ + amount * 0.25f, 0.0f, 100.0f);
  carePoints_ += amount * 0.25f;
  return static_cast<int8_t>(happiness_ - before + 0.5f);
}

bool Pet::nourish(float hungerRelief, float happiness, uint8_t hearts) {
  if (state_ != State::Alive) return false;
  const float h0 = hunger_, j0 = happiness_, hp0 = health_;
  hunger_ = clampf(hunger_ - hungerRelief, 0.0f, 100.0f);
  happiness_ = clampf(happiness_ + happiness, 0.0f, 100.0f);
  // One heart is 20 points of health (constitution: 5 hearts = 100).
  health_ = clampf(health_ + static_cast<float>(hearts) * 20.0f, 0.0f, 100.0f);
  const bool changed = hunger_ != h0 || happiness_ != j0 || health_ != hp0;
  if (changed) {
    carePoints_ += 4.0f;
    careQuality_ = clampf(careQuality_ + 3.0f, 0.0f, 100.0f);
  }
  return changed;
}

bool Pet::play() {
  if (state_ != State::Alive || sleeping_) return false;
  if (energy_ < 10.0f) return false;
  happiness_ = clampf(happiness_ + 20.0f, 0.0f, 100.0f);
  energy_ = clampf(energy_ - 10.0f, 0.0f, 100.0f);
  hunger_ = clampf(hunger_ + 5.0f, 0.0f, 100.0f);
  weight_ = clampf(weight_ - 2.0f, 0.0f, 100.0f);
  careQuality_ = clampf(careQuality_ + 5.0f, 0.0f, 100.0f);
  carePoints_ += 5.0f;
  return true;
}

bool Pet::clean() {
  if (state_ != State::Alive || sleeping_) return false;
  if (poops_ == 0 && hygiene_ >= 95.0f) return false;
  poops_ = 0;
  hygiene_ = 100.0f;
  happiness_ = clampf(happiness_ + 5.0f, 0.0f, 100.0f);
  discipline_ = clampf(discipline_ + 2.0f, 0.0f, 100.0f);
  careQuality_ = clampf(careQuality_ + 4.0f, 0.0f, 100.0f);
  carePoints_ += 4.0f;
  return true;
}

bool Pet::pet() {
  if (state_ != State::Alive || sleeping_) return false;
  happiness_ = clampf(happiness_ + 8.0f, 0.0f, 100.0f);
  careQuality_ = clampf(careQuality_ + 3.0f, 0.0f, 100.0f);
  carePoints_ += 3.0f;
  return true;
}

bool Pet::toggleSleep() {
  if (state_ != State::Alive) return false;
  sleeping_ = !sleeping_;
  return true;
}

bool Pet::reviveByCare() {
  if (state_ != State::Fainted) return false;
  if (carePoints_ < config_.reviveCareNeeded) return false;
  state_ = State::Alive;
  health_ = 25.0f;            // one heart and a bit: alive but fragile
  hunger_ = clampf(hunger_, 0.0f, 50.0f);
  happiness_ = clampf(happiness_, 20.0f, 60.0f);
  faintedSeconds_ = 0.0f;
  carePoints_ = 0.0f;
  return true;
}

bool Pet::reviveByMedicine() {
  if (state_ != State::Fainted) return false;
  state_ = State::Alive;
  health_ = 45.0f;
  hygiene_ = clampf(hygiene_ + 30.0f, 0.0f, 100.0f);
  faintedSeconds_ = 0.0f;
  carePoints_ = 0.0f;
  return true;
}

bool Pet::reviveFree(uint32_t dayNumber) {
  if (state_ != State::Fainted) return false;
  if (lastFreeReviveDay_ == dayNumber) return false;   // already spent today
  lastFreeReviveDay_ = dayNumber;
  state_ = State::Alive;
  health_ = 35.0f;
  faintedSeconds_ = 0.0f;
  carePoints_ = 0.0f;
  return true;
}

Mood Pet::mood() const {
  if (state_ == State::Gone) return Mood::Gone;
  if (state_ == State::Fainted) return Mood::Fainted;
  if (sleeping_) return Mood::Sleepy;
  if (health_ < 50.0f) return Mood::Sick;
  if (hunger_ >= 70.0f) return Mood::Hungry;
  if (hygiene_ < 30.0f || poops_ > 0) return Mood::Dirty;
  if (energy_ < 20.0f) return Mood::Sleepy;
  if (happiness_ < 30.0f) return Mood::Bored;
  if (happiness_ > 70.0f && hunger_ < 40.0f) return Mood::Happy;
  return Mood::Neutral;
}

Snapshot Pet::snapshot() const {
  Snapshot s;
  s.hunger = hunger_;
  s.happiness = happiness_;
  s.energy = energy_;
  s.hygiene = hygiene_;
  s.health = health_;
  s.discipline = discipline_;
  s.weight = weight_;
  s.careQuality = careQuality_;
  s.ageSeconds = ageSeconds_;
  s.poopTimer = poopTimer_;
  s.faintedSeconds = faintedSeconds_;
  s.carePoints = carePoints_;
  s.poops = poops_;
  s.stage = static_cast<uint8_t>(stage_);
  s.state = static_cast<uint8_t>(state_);
  s.flags = sleeping_ ? 0x01 : 0x00;
  s.lastFreeReviveDay = lastFreeReviveDay_;
  return s;
}

void Pet::restore(const Snapshot& s) {
  hunger_ = clampf(s.hunger, 0.0f, 100.0f);
  happiness_ = clampf(s.happiness, 0.0f, 100.0f);
  energy_ = clampf(s.energy, 0.0f, 100.0f);
  hygiene_ = clampf(s.hygiene, 0.0f, 100.0f);
  health_ = clampf(s.health, 0.0f, 100.0f);
  discipline_ = clampf(s.discipline, 0.0f, 100.0f);
  weight_ = clampf(s.weight, 0.0f, 100.0f);
  careQuality_ = clampf(s.careQuality, 0.0f, 100.0f);
  ageSeconds_ = s.ageSeconds < 0.0f ? 0.0f : s.ageSeconds;
  poopTimer_ = s.poopTimer < 0.0f ? 0.0f : s.poopTimer;
  faintedSeconds_ = s.faintedSeconds < 0.0f ? 0.0f : s.faintedSeconds;
  carePoints_ = s.carePoints < 0.0f ? 0.0f : s.carePoints;
  poops_ = s.poops;
  stage_ = static_cast<Stage>(s.stage <= static_cast<uint8_t>(Stage::Elder)
                                  ? s.stage : static_cast<uint8_t>(Stage::Adult));
  state_ = static_cast<State>(s.state <= static_cast<uint8_t>(State::Gone)
                                  ? s.state : static_cast<uint8_t>(State::Alive));
  sleeping_ = (s.flags & 0x01) != 0 && state_ == State::Alive;
  lastFreeReviveDay_ = s.lastFreeReviveDay;
}

void Pet::reset() { *this = Pet(config_); }

}  // namespace tama
