#include "tamagotchi.h"

namespace tama {
namespace {

// Avoids <algorithm> on purpose: the Arduino core defines min/max macros that
// clash with std::min / std::max.
float clampf(float value, float lo, float hi) {
  if (value < lo) return lo;
  if (value > hi) return hi;
  return value;
}

}  // namespace

const char* moodName(Mood mood) {
  switch (mood) {
    case Mood::Happy:
      return "HAPPY";
    case Mood::Neutral:
      return "OK";
    case Mood::Hungry:
      return "HUNGRY";
    case Mood::Bored:
      return "BORED";
    case Mood::Sleepy:
      return "SLEEPY";
    case Mood::Sick:
      return "SICK";
    case Mood::Dead:
      return "R.I.P.";
  }
  return "?";
}

Pet::Pet(const Config& config) : config_(config) {}

void Pet::update(float dtSeconds) {
  if (!alive_) return;
  if (dtSeconds <= 0.0f) return;

  ageSeconds_ += dtSeconds;
  const float minutes = dtSeconds / 60.0f;

  if (sleeping_) {
    energy_ += config_.energyRecoveryPerMinute * minutes;
    hunger_ += config_.hungerPerMinute * config_.hungerWhileAsleep * minutes;
  } else {
    hunger_ += config_.hungerPerMinute * minutes;
    happiness_ -= config_.happinessPerMinute * minutes;
    energy_ -= config_.energyPerMinute * minutes;
  }

  hunger_ = clampf(hunger_, 0.0f, 100.0f);
  happiness_ = clampf(happiness_, 0.0f, 100.0f);
  energy_ = clampf(energy_, 0.0f, 100.0f);

  applyMoodHealth(minutes);
}

void Pet::applyMoodHealth(float minutes) {
  const bool neglected = hunger_ >= config_.sickAboveHunger ||
                         happiness_ <= config_.sickBelowHappiness;
  const bool thriving = hunger_ <= config_.recoveredBelowHunger &&
                        happiness_ >= config_.recoveredAboveHappiness;

  if (neglected) {
    health_ -= config_.healthLossPerMinute * minutes;
  } else if (thriving && !sleeping_) {
    health_ += config_.healthGainPerMinute * minutes;
  }

  health_ = clampf(health_, 0.0f, 100.0f);
  if (health_ <= 0.0f) {
    health_ = 0.0f;
    alive_ = false;
    sleeping_ = false;
  }
}

bool Pet::feed() {
  if (!alive_ || sleeping_ || hunger_ <= 5.0f) return false;
  hunger_ = clampf(hunger_ - 30.0f, 0.0f, 100.0f);
  happiness_ = clampf(happiness_ + 5.0f, 0.0f, 100.0f);
  return true;
}

bool Pet::play() {
  if (!alive_ || sleeping_ || energy_ < 10.0f) return false;
  happiness_ = clampf(happiness_ + 20.0f, 0.0f, 100.0f);
  energy_ = clampf(energy_ - 10.0f, 0.0f, 100.0f);
  hunger_ = clampf(hunger_ + 5.0f, 0.0f, 100.0f);
  return true;
}

bool Pet::toggleSleep() {
  if (!alive_) return false;
  sleeping_ = !sleeping_;
  return true;
}

Mood Pet::mood() const {
  if (!alive_) return Mood::Dead;
  if (sleeping_) return Mood::Sleepy;
  if (health_ < 50.0f) return Mood::Sick;
  if (hunger_ >= 70.0f) return Mood::Hungry;
  if (energy_ < 20.0f) return Mood::Sleepy;
  if (happiness_ < 30.0f) return Mood::Bored;
  if (happiness_ > 70.0f && hunger_ < 40.0f) return Mood::Happy;
  return Mood::Neutral;
}

void Pet::reset() { *this = Pet(config_); }

}  // namespace tama
