#include "hal/backlight.h"

#include <Arduino.h>

namespace tama {
namespace hal {

void Backlight::begin(int8_t pinA, int8_t pinB) {
  pinA_ = pinA;
  pinB_ = pinB;
  // The RP2040's PWM is 16-bit in this core; an 8-bit range is enough for a
  // backlight and keeps the duty in one byte.
  if (pinA_ >= 0) {
    pinMode(static_cast<uint8_t>(pinA_), OUTPUT);
    analogWriteRange(255);
    analogWriteFreq(20000);   // above hearing: a dimmed LED can be a buzz
  }
  if (pinB_ >= 0 && pinB_ != pinA_) {
    pinMode(static_cast<uint8_t>(pinB_), OUTPUT);
  }
  apply();
}

void Backlight::setLevel(uint8_t level) {
  level_ = level > kBacklightMax ? kBacklightMax : level;
  apply();
}

void Backlight::restore() { apply(); }

void Backlight::apply() {
  const uint8_t duty = backlightDuty(level_);
  if (pinA_ >= 0) analogWrite(static_cast<uint8_t>(pinA_), duty);
  if (pinB_ >= 0 && pinB_ != pinA_) analogWrite(static_cast<uint8_t>(pinB_), duty);
}

}  // namespace hal
}  // namespace tama
