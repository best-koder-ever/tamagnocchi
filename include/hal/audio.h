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

 private:
  uint8_t pin_ = 0;
  const Note* notes_ = nullptr;
  uint8_t count_ = 0;
  uint32_t startMs_ = 0;
  uint32_t durationMs_ = 0;
  uint16_t hz_ = 0;
  bool busy_ = false;
};

}  // namespace hal
}  // namespace tama
