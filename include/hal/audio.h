// Turning a frequency into a pin, and nothing else. The melodies live in
// core/sfx.h as data so they can be tested without hardware.
#pragma once

#include <Arduino.h>

#include "core/sfx.h"

namespace tama {
namespace hal {

class Buzzer {
 public:
  // `pin` drives the amplifier input through the RC filter in docs/audio.md.
  void begin(uint8_t pin);

  void play(Sfx sfx);
  void stop();

  // Call every frame. Returns true while a sound is still playing.
  bool tick(uint32_t nowMicros);

  bool busy() const { return busy_; }

  // 0..100. Loudness on a PWM pin is the duty cycle, not the amplitude: a square
  // wave's fundamental peaks at 50% duty, so this deliberately never goes above
  // it. The PAM8403 is loud enough that the default is 50.
  void setVolume(uint8_t percent);
  uint8_t volume() const { return volume_; }

 private:
  uint8_t pin_ = 0;
  const Note* notes_ = nullptr;
  uint8_t count_ = 0;
  uint32_t startMs_ = 0;
  uint32_t durationMs_ = 0;
  uint16_t hz_ = 0;
  bool busy_ = false;
  uint8_t volume_ = 50;
};

}  // namespace hal
}  // namespace tama
