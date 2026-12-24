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
#include "core/pcm.h"
#include "core/sfx.h"

namespace tama {
namespace hal {

class AudioEngine {
 public:
  void begin(uint8_t pin);

  // The *other* channel of the same PWM slice, driven with the identical duty
  // in phase: a passive piezo buzzer wired straight to that pin (GP7, when the
  // speaker is on GP6) plays exactly what the amplifier plays - same samples,
  // same volume, no second timer, no DMA, no amplifier. It costs one extra
  // register write per sample and nothing else.
  //
  // Returns false and touches nothing if `pin` is not the other channel of this
  // slice, so a wrong pin is a quiet no rather than a second PWM fighting the
  // audio. See docs/hardware.md "A buzzer on GP7".
  bool attachSecondOutput(uint8_t pin);
  bool hasSecondOutput() const { return second_ >= 0; }
  // Both halves of the compare register from a single read. Reading the two
  // channels separately can catch a DMA write in between and look like a
  // mismatch that never existed - it did, until this existed.
  uint32_t compareWord() const;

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

  // Streaming: a WAV on the card is read by the main loop into this ring and
  // mixed into the speaker's half, one block per refill. The interrupt never
  // touches the card. `enableStream(false)` fades the stream out within a block
  // and leaves the ring alone, so a pause resumes exactly where it stopped once
  // the device has seeked and reset the ring.
  void attachStream(PcmRing* ring) { ring_ = ring; }
  void enableStream(bool on) { streamOn_ = on; }
  bool streamEnabled() const { return streamOn_; }
  uint16_t streamGain() const { return streamGain_; }
  uint32_t streamUnderruns() const { return underruns_; }
  void clearStreamStats() { underruns_ = 0; }

  // The balance between the two outputs, in percent of the mixed sample (see
  // core/mixer.h). Adjustable at runtime because it can only be set by ear:
  // the piezo wants several times the swing the speaker does, and how much is
  // decided with the toy in the hand rather than from a datasheet. The DMA
  // interrupt reads these, so they are plain 16-bit words - one load, no
  // tearing.
  void setTrim(Out out, uint16_t percent);
  uint16_t trim(Out out) const;

  // Which output(s) a voice goes to: the speaker (the amplifier), the buzzer
  // (the piezo on the other channel of the same slice), or both. Call after
  // attachSecondOutput: with no second output every voice is forced back to
  // the speaker, so a missing pin cannot swallow a sound.
  void setRoute(uint8_t voice, Out out);

  // Diagnostics, for the on-board suite. sampleRate() is derived from the real
  // system clock, so an overclock changes the pitch rather than the timing.
  uint32_t sampleRate() const { return mixer_.rateHz(); }
  uint32_t blocksFilled() const { return blocksFilled_; }
  // How many audio samples one refill makes, and how many PWM words that is.
  // The on-board suite turns a count of refills into a sample rate with these.
  static constexpr uint16_t kBlockSamples = 32;
  static constexpr uint16_t kWordsPerBlock = kBlockSamples * static_cast<uint16_t>(kDacTicks);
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
  // The live trims, read from the DMA interrupt. Written by the main loop, so
  // whole 16-bit words only: a percent that changed mid-word would be a click.
  volatile uint16_t speakerTrim_ = kSpeakerTrimPercent;
  volatile uint16_t buzzerTrim_ = kBuzzerTrimPercent;
  PcmRing* ring_ = nullptr;
  volatile bool streamOn_ = false;
  volatile uint32_t underruns_ = 0;
  uint16_t streamGain_ = 0;     // 8.8 fade, so a start or a pause is a ramp
  int16_t pcm_[256];            // the stream's block, kept off the interrupt stack
  // One error-feedback history per output: the speaker's and the buzzer's
  // duties are modulated independently, on the same slice clock.
  DacModulator modA_;
  DacModulator modB_;
  uint8_t pin_ = 0;
  uint8_t slice_ = 0;
  bool channelB_ = false;
  int8_t second_ = -1;      // the buzzer pin, or -1 for none
  bool busy_ = false;
  // Written by the DMA interrupt and read by the main loop (and by the timer
  // that counts periods), so it has to be volatile: without it the compiler
  // cached the read across the busy-wait and reported a PWM rate of 0.
  volatile uint32_t blocksFilled_ = 0;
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
  void addStream(uint32_t count);
  int16_t samples_[256];        // the speaker's mix
  int16_t buzzSamples_[256];    // the buzzer's mix
};

}  // namespace hal
}  // namespace tama
