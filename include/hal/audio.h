// -----------------------------------------------------------------------------
// tamagnocchi — audio output
//
// The pin is a 10-bit PWM DAC: one PWM period carries exactly one sample, so the
// carrier sits at the sample rate instead of being a separate tone. A DMA
// channel feeds it from a buffer that the mixer refills, which means the audio
// clock is the PWM hardware's clock and no amount of drawing, card writing or
// USB traffic can make it stutter or detune. The main loop only advances the
// effect sequencer.
//
// Why a mixer at all: `analogWriteFreq` makes a square wave and only a square
// wave, and switching one on or off steps the waveform - that step is the click
// you hear on every beep. See core/mixer.h.
// -----------------------------------------------------------------------------
#pragma once

#include <Arduino.h>

#include "core/mixer.h"
#include "core/sfx.h"

namespace tama {
namespace hal {

class AudioEngine {
 public:
  void begin(uint8_t pin);

  // Name an effect. This only points the sequencer at a table; the samples come
  // out of the mixer, which the DMA has already been feeding.
  void play(Sfx sfx);
  void stop();

  // Hold a pitch on one voice until changed or set to 0. Voice 0 belongs to the
  // effects; games and the music player use 1 and 2. Calling this every frame
  // with the same values costs nothing: it only acts on a change, so a held note
  // is one note-on, not sixty a second.
  void setVoice(uint8_t voice, uint16_t hz, uint8_t volume, Wave wave);

  // Call every frame. Returns true while an effect is still playing.
  bool tick(uint32_t nowMicros);
  bool busy() const { return busy_; }

  void setVolume(uint8_t percent);
  uint8_t volume() const { return mixer_.volume(); }

  // Diagnostics, for the on-board suite. sampleRate() is derived from the real
  // system clock, so an overclock changes the pitch rather than the timing.
  uint32_t sampleRate() const { return mixer_.rateHz(); }
  uint32_t blocksFilled() const { return blocksFilled_; }
  uint32_t isrCount() const;
  uint32_t spuriousIrqs() const;
  uint16_t level() const;
  bool running() const;
  // What the PWM registers actually say, for when the maths and the hardware
  // disagree - which they did: the DMA ran at a fifth of the rate the config
  // implied, so the config is the thing to look at, not the DMA.
  void describe(char* out, size_t size) const;
  uint32_t measuredPwmHz(uint32_t windowUs) const;
  uint8_t slice() const { return slice_; }
  bool channelB() const { return channelB_; }

  // Called from the DMA interrupt: fill `count` samples and hand back the duty
  // words. Public only because a C interrupt handler has to reach it.
  void refill(uint32_t* dest, uint32_t count);

 private:
  Mixer mixer_;
  uint8_t pin_ = 0;
  uint8_t slice_ = 0;
  bool channelB_ = false;
  bool busy_ = false;
  uint32_t blocksFilled_ = 0;
  struct VoiceMemo {
    uint16_t hz = 0xFFFF;   // forces the first call to act
    uint8_t volume = 0;
    Wave wave = Wave::Square;
  };
  VoiceMemo memo_[kVoices];
  Sfx sfx_ = Sfx::Count;
  const Note* notes_ = nullptr;
  uint8_t count_ = 0;
  uint32_t startMs_ = 0;
  uint32_t durationMs_ = 0;
  uint16_t hz_ = 0;
  int16_t samples_[256];
};

}  // namespace hal
}  // namespace tama
