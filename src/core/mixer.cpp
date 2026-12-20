#include "core/mixer.h"

namespace tama {
namespace {

// One cycle of a sine in 64 steps, amplitude 32767. Generated, not typed:
// tools/make_tables.py writes this array, so it cannot drift from a formula.
const int16_t kSine[64] = {
        0,   3212,   6393,   9512,  12539,  15446,  18204,  20787,
    23170,  25329,  27245,  28898,  30273,  31356,  32137,  32609,
    32767,  32609,  32137,  31356,  30273,  28898,  27245,  25329,
    23170,  20787,  18204,  15446,  12539,   9512,   6393,   3212,
        0,  -3212,  -6393,  -9512, -12539, -15446, -18204, -20787,
   -23170, -25329, -27245, -28898, -30273, -31356, -32137, -32609,
   -32767, -32609, -32137, -31356, -30273, -28898, -27245, -25329,
   -23170, -20787, -18204, -15446, -12539,  -9512,  -6393,  -3212,
};

uint16_t rampStep(uint32_t rateHz, uint16_t ms) {
  const uint32_t samples = (rateHz * ms) / 1000u;
  if (samples == 0) return 255 * 256;
  return static_cast<uint16_t>(255u * 256u / samples);
}

}  // namespace

void Mixer::begin(uint32_t rateHz) {
  rate_ = rateHz == 0 ? kDefaultRateHz : rateHz;
  for (uint8_t i = 0; i < kVoices; ++i) {
    Voice& v = voices_[i];
    v.phase = 0;
    v.gain = 0;
    v.volume = 0;
    v.wave = Wave::Square;
    v.state = kIdle;
    v.attackStep = rampStep(rate_, kAttackMs);
    v.releaseStep = rampStep(rate_, kReleaseMs);
  }
}

void Mixer::setVolume(uint8_t percent) { master_ = percent > 100 ? 100 : percent; }

void Mixer::noteOn(uint8_t voice, uint16_t hz, uint8_t volume, Wave wave) {
  if (voice >= kVoices) return;
  Voice& v = voices_[voice];
  if (hz == 0) {
    noteOff(voice);
    return;
  }
  v.step = static_cast<uint32_t>((static_cast<uint64_t>(hz) << 32) / rate_);
  v.volume = volume;
  v.wave = wave;
  v.attackStep = rampStep(rate_, kAttackMs);
  v.releaseStep = rampStep(rate_, kReleaseMs);
  // A fresh note starts its phase at zero and its gain wherever it was: from
  // silence that is a ramp from zero (no step), and on a retrigger it is a
  // continued ramp from the current amplitude (also no step).
  if (v.state == kIdle) v.phase = 0;
  v.state = kAttack;
}

void Mixer::noteOff(uint8_t voice) {
  if (voice >= kVoices) return;
  Voice& v = voices_[voice];
  if (v.state == kIdle) return;
  if (v.state != kRelease) {
    v.releaseStep = rampStep(rate_, kReleaseMs);
    v.state = kRelease;
  }
}

void Mixer::allOff() {
  for (uint8_t i = 0; i < kVoices; ++i) noteOff(i);
}

bool Mixer::sounding(uint8_t voice) const {
  return voice < kVoices && voices_[voice].state != kIdle;
}

uint8_t Mixer::soundingVoices() const {
  uint8_t n = 0;
  for (uint8_t i = 0; i < kVoices; ++i) {
    if (voices_[i].state != kIdle) ++n;
  }
  return n;
}

int16_t Mixer::sampleAt(Voice& v) {
  switch (v.wave) {
    case Wave::Pulse:
      return (v.phase >> 16) < 0x4000 ? 24000 : -24000;
    case Wave::Triangle: {
      const uint16_t p = static_cast<uint16_t>(v.phase >> 16);
      const int32_t t = p < 0x8000 ? (static_cast<int32_t>(p) * 2 - 32768)
                                   : (98303 - static_cast<int32_t>(p) * 2);
      return static_cast<int16_t>(t);
    }
    case Wave::Sine: {
      const uint8_t i = static_cast<uint8_t>((v.phase >> 16) >> 10);
      return kSine[i & 63];
    }
    case Wave::Noise: {
      // xorshift32: cheap, flat enough, and one step per sample so the spectrum
      // does not depend on the note's pitch.
      v.noise ^= v.noise << 13;
      v.noise ^= v.noise >> 17;
      v.noise ^= v.noise << 5;
      return (v.noise & 0x80000000u) ? 26000 : -26000;
    }
    case Wave::Square:
    default:
      return (v.phase & 0x80000000u) ? 26000 : -26000;
  }
}

void Mixer::mix(int16_t* out, uint32_t n) {
  const int32_t master = master_;
  for (uint32_t i = 0; i < n; ++i) {
    int32_t acc = 0;
    for (uint8_t vi = 0; vi < kVoices; ++vi) {
      Voice& v = voices_[vi];
      if (v.state == kIdle) continue;

      if (v.state == kAttack) {
        v.gain = static_cast<uint16_t>(v.gain + v.attackStep);
        if (v.gain >= kGainFull) {
          v.gain = kGainFull;
          v.state = kHold;
        }
      } else if (v.state == kRelease) {
        if (v.gain > v.releaseStep) {
          v.gain = static_cast<uint16_t>(v.gain - v.releaseStep);
        } else {
          v.gain = 0;
          v.state = kIdle;
          v.volume = 0;
          continue;
        }
      }

      const int32_t s = sampleAt(v);
      const int32_t amp = ((static_cast<int32_t>(v.gain >> 8) * v.volume) >> 8) * master >> 8;
      acc += (s * amp) >> 8;
      v.phase += v.step;

      // Noise is a hit, not a tone: it fades with a 16 ms time constant the way
      // a hi-hat does. Holding a note of hiss for its whole length - a sixteenth
      // of noise, every sixteenth - put a wall of white noise under the music,
      // and that is what "background hiss" was. The held envelope below still
      // shapes the tone and pulse voices exactly as before.
      if (v.wave == Wave::Noise && v.state == kHold) {
        uint16_t step = v.gain >> 9;
        if (step == 0) step = 1;
        v.gain = static_cast<uint16_t>(v.gain > step ? v.gain - step : 0);
        if (v.gain == 0) {
          v.state = kIdle;
          v.volume = 0;
        }
      }
    }
    if (acc > 32767) acc = 32767;
    if (acc < -32768) acc = -32768;
    out[i] = static_cast<int16_t>(acc);
  }
}

}  // namespace tama
