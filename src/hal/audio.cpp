#include "hal/audio.h"

namespace tama {
namespace hal {
namespace {
constexpr int kDutyRange = 255;
}  // namespace

void Buzzer::begin(uint8_t pin) {
  pin_ = pin;
  pinMode(pin_, OUTPUT);
  // Fixed range and starting frequency; only the frequency and duty change
  // afterwards, which keeps the PWM slice configuration stable between notes.
  analogWriteRange(kDutyRange);
  analogWriteFreq(1000);
  analogWrite(pin_, 0);
}

void Buzzer::setVolume(uint8_t percent) {
  volume_ = percent > 100 ? 100 : percent;
}

void Buzzer::stop() {
  if (busy_) analogWrite(pin_, 0);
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
    if (hz == 0) {
      analogWrite(pin_, 0);
    } else {
      // Half of the range is 50% duty, the loudest a square wave gets; below
      // that the fundamental shrinks roughly as sin(pi * duty / range).
      const int duty = (static_cast<int>(volume_) * (kDutyRange / 2)) / 100;
      analogWriteFreq(hz);
      analogWrite(pin_, duty);
    }
  }
  return true;
}

}  // namespace hal
}  // namespace tama
