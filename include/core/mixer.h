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

// Four, not three. Voice 0 is the effects, and a song needs three of its own:
// a lead, a bass and a noise hit. With only two music voices the third line of
// every track file - the percussion - was parsed, played and then dropped on
// the floor, so a track could only ever be melody plus bass.
constexpr uint8_t kVoices = 4;
constexpr uint8_t kSfxVoice = 0;      // songs use 1..3, never this one
constexpr uint8_t kMusicVoice0 = 1;

// Two outputs, two mixes. The speaker is the 3 W one through the amplifier and
// gets the music; the buzzer is the piezo on the other channel of the same PWM
// slice (GP7) and gets the beeps - a one-shot effect or a game's note. They are
// separate sums, so a blip on the buzzer and a bass line on the speaker sound
// at the same time without being the same sound.
enum class Out : uint8_t {
  Speaker = 1,
  Buzzer = 2,
  Both = 3,
};

// The master volume the engine starts at, in percent. The PAM8403 has 24 dB of
// gain on a 5 V rail and the speaker sits in the palm of your hand: 50 % was too
// loud for the user, 35 % is that cut by 30 %. Serial '+'/'-' still steps it.
constexpr uint8_t kDefaultVolumePercent = 35;

// The DAC. An 8-bit PWM clocked at 519.5 kHz - sixteen periods per sample - with
// second-order error feedback.
//
// The previous DAC carried one sample per PWM period at 12 bits: 133 MHz / 4096
// = 32.47 kHz. One count of that duty is -72 dBFS, which is fine for a full
// scale signal and useless at the level this toy plays at: master 35 of 256 and
// the speaker trim at 30 % leave a recording's peak at 75 of 2048 counts and its
// RMS at 17. The quantisation step is then a third of the RMS - an in-band SNR
// of 32 dB, six bits - and that is what the crackle under a quiet passage was.
//
// Noise shaping buys the bits back without touching the level. The PWM runs at
// 133 MHz / 256 = 519.5 kHz and the duty is chosen sixteen times per sample by
// an error-feedback modulator: each period's rounding error is carried forward
// twice, which pushes the quantisation noise to the top of the band where the
// 15 kHz filter on the way to the amplifier throws it away.
//
// Simulated on the real track through the real chain (master 35, trim 30 %), in
// band 100 Hz - 8 kHz:
//     12-bit, no shaping            31.8 dB
//     8-bit at 519 kHz, 1st order   42.4 dB
//     8-bit at 519 kHz, 2nd order   67.8 dB
// The carrier moves from 32 kHz to 519 kHz with it, which is the hiss gone too.
constexpr int32_t kDacSteps = 256;         // 8 bits of duty
constexpr int32_t kDacCenter = kDacSteps / 2;   // silence, and exactly 50 %
constexpr int32_t kDacTicks = 16;          // PWM periods per audio sample

// One sample in, sixteen duties out: call step() once per PWM period, holding
// the sample still for kDacTicks periods.
class DacModulator {
 public:
  // The duty for this period, 0..kDacSteps-1.
  int32_t step(int16_t sample) {
    // The full 16-bit swing mapped onto the duty range in 8 fractional bits:
    // 0 -> kDacCenter exactly, +32767 -> the top, -32768 -> the bottom.
    const int32_t x = static_cast<int32_t>(sample) + 32768;
    const int32_t want = x + 2 * e1_ - e2_;
    int32_t q = (want + 128) >> 8;
    if (q < 0) q = 0;
    if (q > kDacSteps - 1) q = kDacSteps - 1;
    e2_ = e1_;
    e1_ = want - (q << 8);
    return q;
  }

  // Nothing to shape: silence in, the centre duty out, and every bit of the
  // rest of the block can skip the work. `trimSample(0)` is exactly 0, so an
  // unused output really is idle rather than merely quiet.
  bool idle() const { return e1_ == 0 && e2_ == 0; }
  void reset() { e1_ = e2_ = 0; }

 private:
  int32_t e1_ = 0;   // the last rounding error, in 1/256 duty steps
  int32_t e2_ = 0;   // and the one before it
};

// A block of streamed samples - a real recording off the card - added into a
// block of the mixer's own output: the speaker's half, at the master volume and
// saturating. The stream is much hotter than a note (a WAV is mastered at a
// fraction of full scale, a square wave at volume 150 is 6 % of it), so the sum
// really can reach the rails and must clamp there rather than wrap into a click.
// `masterPercent` is scaled the way the mixer scales it: master_ * x >> 8, so
// the same knob moves the music and the notes together.
inline void mixStream(int16_t* mix, const int16_t* pcm, uint32_t n, uint8_t masterPercent) {
  const int32_t master = masterPercent > 100 ? 100 : masterPercent;
  for (uint32_t i = 0; i < n; ++i) {
    // /256, not >>8: a negative sample shifted rounds towards minus infinity,
    // which leaves a one-unit DC offset on a quiet block - inaudible, and free
    // to avoid.
    const int32_t s = (static_cast<int32_t>(pcm[i]) * master) / 256;
    const int32_t sum = static_cast<int32_t>(mix[i]) + s;
    mix[i] = sum > 32767 ? 32767 : (sum < -32768 ? -32768 : static_cast<int16_t>(sum));
  }
}

// The balance between the two outputs, as a percentage of the mixed sample. The
// master volume moves both together; these are the trims underneath it, because
// the two transducers are nothing alike: the speaker is a 3 W driver behind
// 24 dB of amplifier, and the piezo has no gain stage at all and needs several
// times the swing to be heard. Set by ear on the bench and adjustable live over
// serial ('w'/'W' the speaker, 'k'/'K' the buzzer, 'v' prints both): the first
// try at plus and minus 20 % was in the noise - 1.6 dB is not a change anyone
// notices - and the numbers that were heard are the speaker at 30 % of the mix
// (half of what it was) and the piezo at 12.7 times it. That is about as far as
// the piezo goes at the boot volume: a full-volume effect peaks at 30 800 of
// 32 767, so the master '+' has almost no room left above 35
// (testTheSpeakerAndTheBuzzerAreTrimmedApart says how much).
constexpr uint16_t kSpeakerTrimPercent = 30;
constexpr uint16_t kBuzzerTrimPercent = 1267;

// One mixed sample scaled by a trim, saturated rather than wrapped: a wrapped
// sample is a full-scale step and a click, which is the one thing the mixer
// exists to prevent.
inline int16_t trimSample(int16_t sample, uint16_t percent) {
  const int32_t scaled = static_cast<int32_t>(sample) * percent / 100;
  if (scaled > 32767) return 32767;
  if (scaled < -32768) return -32768;
  return static_cast<int16_t>(scaled);
}

class Mixer {
 public:
  // The rate the engine runs at, by default. 133 MHz / 4096 PWM steps, so one
  // PWM period carries exactly one 12-bit sample. A different clock is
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

  // Which output(s) a voice is mixed into. Default is Speaker for every voice,
  // so a caller that never asks behaves exactly like the single-output mixer
  // did. A voice may go to both, which is how one sound is heard in two places.
  void setRoute(uint8_t voice, Out out);
  Out route(uint8_t voice) const;

  // Fill `n` samples. Silence is exactly 0, so an idle engine cannot hum.
  // mix() is the speaker's half of the mix; mixTwo() produces both halves.
  void mix(int16_t* out, uint32_t n);
  void mixTwo(int16_t* speaker, int16_t* buzzer, uint32_t n);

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
  uint8_t route_[kVoices] = {static_cast<uint8_t>(Out::Speaker),
                             static_cast<uint8_t>(Out::Speaker),
                             static_cast<uint8_t>(Out::Speaker),
                             static_cast<uint8_t>(Out::Speaker)};
  uint32_t rate_ = kDefaultRateHz;
  uint8_t master_ = kDefaultVolumePercent;
};

}  // namespace tama
