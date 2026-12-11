#include "hal/audio.h"

namespace tama {
namespace hal {
void Buzzer::begin(uint8_t pin) {
  pin_ = pin;
  pinMode(pin_, OUTPUT);
  noTone(pin_);
}

void Buzzer::stop() {
  if (busy_) noTone(pin_);
  busy_ = false;
  hz_ = 0;
  notes_ = nullptr;
  count_ = 0;
}

void Buzzer::play(Sfx sfx) {
  uint8_t count = 0;
  const Note* notes = sfxNotes(sfx, count);
  if (notes == nullptr || count == 0) return;
  notes_ = notes;
  count_ = count;
  durationMs_ = durationMs(notes, count);
  startMs_ = millis();
  busy_ = true;
  hz_ = 0;   // force the first note to be applied on the next tick
}

bool Buzzer::tick(uint32_t nowMicros) {
  (void)nowMicros;
  if (!busy_) return false;

  const uint32_t elapsed = millis() - startMs_;
  if (elapsed >= durationMs_) {
    stop();
    return false;
  }

  const uint16_t hz = frequencyAt(notes_, count_, elapsed);
  if (hz != hz_) {
    hz_ = hz;
    // tone() on the RP2040 core takes the pin over with a hardware PWM slice
    // and, given no duration, returns immediately. Do not mix analogWrite into
    // the same pin: the two fight for it.
    if (hz == 0) {
      noTone(pin_);
    } else {
      tone(pin_, hz);
    }
  }
  return true;
}

}  // namespace hal
}  // namespace tama
