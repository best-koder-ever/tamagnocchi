// -----------------------------------------------------------------------------
// tamagnocchi — the mixer
//
// A pure integer sample mixer: voices in, signed 16-bit samples out, no
// hardware and no floating point, so its behaviour is identical on the host and
// on the board and can be asserted rather than listened to.
//
// The one requirement that shapes this file: **a note must never click.** A
// click is a step in the waveform - amplitude appearing or disappearing between
// two samples - so every voice keeps an envelope that starts at zero and ramps
// back to zero, in 8.8 fixed point. A note that is cut short ramps down from
// wherever it is, which is why noteOff is a fade and not a switch.
// -----------------------------------------------------------------------------
#pragma once

#include <stdint.h>

#include "core/wave.h"

namespace tama {

constexpr uint8_t kVoices = 3;

class Mixer {
 public:
  // The rate the engine runs at, by default. 133 MHz / (4 * 1024) PWM steps, so
  // one PWM period carries exactly one 10-bit sample. A different clock is
  // possible: begin() takes the real rate and the pitch follows it.
  static constexpr uint32_t kDefaultRateHz = 32470;

  // Envelope times. 3 ms in and 12 ms out are short enough to keep a beep
  // crisp and long enough that neither edge is a step.
  static constexpr uint16_t kAttackMs = 3;
  static constexpr uint16_t kReleaseMs = 12;

  void begin(uint32_t rateHz);
  uint32_t rateHz() const { return rate_; }

  // `volume` is 0..255. Retriggering a sounding voice ramps from where it is,
  // so a fast arpeggio does not reintroduce the click the envelope removed.
  void noteOn(uint8_t voice, uint16_t hz, uint8_t volume, Wave wave);
  void noteOff(uint8_t voice);
  void allOff();

  void setVolume(uint8_t percent);
  uint8_t volume() const { return master_; }

  // Fill `n` samples. Silence is exactly 0, so an idle engine cannot hum.
  void mix(int16_t* out, uint32_t n);

  bool sounding(uint8_t voice) const;
  uint8_t soundingVoices() const;

 private:
  struct Voice {
    uint32_t phase = 0;      // 16.16 accumulator
    uint32_t step = 0;       // phase advance per sample
    uint32_t noise = 0x2545F491u;
    uint16_t gain = 0;       // 8.8 envelope, 0..kGainFull
    uint16_t attackStep = 0;
    uint16_t releaseStep = 0;
    uint8_t volume = 0;
    Wave wave = Wave::Square;
    uint8_t state = 0;       // 0 idle, 1 attack, 2 hold, 3 release
  };

  static constexpr uint16_t kGainFull = 255 * 256;
  static constexpr uint8_t kIdle = 0, kAttack = 1, kHold = 2, kRelease = 3;

  int16_t sampleAt(Voice& v);

  Voice voices_[kVoices];
  uint32_t rate_ = kDefaultRateHz;
  uint8_t master_ = 50;
};

}  // namespace tama
