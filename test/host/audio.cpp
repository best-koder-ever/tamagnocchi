// Verifies the audio layer's hardware-independent parts: the clip catalogue,
// the PCM scaling and the failure path when no amplifier is present.
// Build & run:
//   g++ -std=c++17 -Wall -Wextra -Iinclude src/audio.cpp test/host/audio.cpp -o audio_test
//   ./audio_test
#include <cstdio>

#include "audio.h"

namespace {

int failures = 0;

void check(bool condition, const char* what) {
  if (condition) {
    std::printf("ok   %s\n", what);
  } else {
    ++failures;
    std::printf("FAIL %s\n", what);
  }
}

// A clip that is all one value would be silence or DC: useless as a test tone.
bool hasSignal(const tama::audio::AudioClip& clip) {
  uint8_t low = 255;
  uint8_t high = 0;
  for (uint32_t i = 0; i < clip.length; ++i) {
    if (clip.data[i] < low) low = clip.data[i];
    if (clip.data[i] > high) high = clip.data[i];
  }
  return high > 156 && low < 100;
}

}  // namespace

int main() {
  {
    check(tama::audio::clipCount() == 6, "six clips are registered");
    check(tama::audio::findClip(0) == nullptr, "clip id 0 is not used");
    check(tama::audio::findClip(7) == nullptr, "unknown id returns null");
    check(tama::audio::findClip(255) == nullptr, "far-out id returns null");
  }

  {
    const uint8_t ids[] = {1, 2, 3, 4, 5, 6};
    for (uint8_t id : ids) {
      const tama::audio::AudioClip* clip = tama::audio::findClip(id);
      char what[48];
      std::snprintf(what, sizeof what, "effect %u resolves to real data", id);
      check(clip != nullptr && clip->data != nullptr && clip->length > 0, what);
    }
  }

  {
    const tama::audio::AudioClip* blip = tama::audio::findClip(static_cast<uint8_t>(tama::audio::Sfx::Blip));
    const tama::audio::AudioClip* sleep = tama::audio::findClip(static_cast<uint8_t>(tama::audio::Sfx::Sleep));
    check(blip != nullptr && blip->length < blip->length * 2, "blip has a length");
    // 30 ms at 8 kHz is 240 samples; allow slack for envelope rounding.
    check(blip != nullptr && blip->length >= 200 && blip->length <= 280,
          "blip is about 30 ms long");
    check(sleep != nullptr && sleep->length >= 4600 && sleep->length <= 5000,
          "sleep tone is about 600 ms long");
  }

  {
    bool all_have_signal = true;
    for (uint8_t id = 1; id <= 6; ++id) {
      const tama::audio::AudioClip* clip = tama::audio::findClip(id);
      if (clip == nullptr || !hasSignal(*clip)) {
        all_have_signal = false;
      }
    }
    check(all_have_signal, "no clip is silent or stuck at DC");
  }

  {
    check(tama::audio::scaleSample(128, 100) == 0, "mid-scale PCM maps to zero");
    check(tama::audio::scaleSample(128, 0) == 0, "silence stays silent at any volume");
    check(tama::audio::scaleSample(255, 100) == 32512, "full-scale positive sample");
    // 8-bit unsigned PCM is asymmetric: 128 steps below centre, 127 above, so
    // the negative rail reaches -32768 while the positive tops out at +32512.
    check(tama::audio::scaleSample(0, 100) == -32768, "full-scale negative sample");
    check(tama::audio::scaleSample(255, 50) == 16256, "half volume halves the amplitude");
    check(tama::audio::scaleSample(255, 200) == tama::audio::scaleSample(255, 100),
          "volume above 100 is clamped");
    check(tama::audio::scaleSample(255, 0) == 0, "zero volume mutes");
  }

  {
    check(tama::audio::pwmDuty(128, 100) == 128, "silence is half duty");
    check(tama::audio::pwmDuty(128, 0) == 128, "mute is still half duty");
    check(tama::audio::pwmDuty(255, 100) == 255, "full scale drives full duty");
    check(tama::audio::pwmDuty(0, 100) == 0, "negative full scale drives zero duty");
    check(tama::audio::pwmDuty(255, 50) == 191, "half volume halves the swing");
    check(tama::audio::pwmDuty(255, 200) == 255, "pwm volume clamps too");

    // 12-bit is what the RP2040 path uses, and it is the whole reason the Pico
    // can sound better than the ESP32's 8-bit LEDC path.
    check(tama::audio::pwmLevel(128, 100, 12) == 2048, "12-bit silence is half scale");
    check(tama::audio::pwmLevel(255, 100, 12) == 4095, "12-bit full scale");
    check(tama::audio::pwmLevel(0, 100, 12) == 0, "12-bit zero");
    check(tama::audio::pwmLevel(255, 50, 12) == 3071,
          "12-bit half volume halves the swing");
    check(tama::audio::pwmLevel(128, 0, 12) == 2048, "12-bit mute stays at half scale");
    check(tama::audio::pwmBits() == 8, "host build reports the 8-bit default");
  }

  {
    check(tama::audio::output() == tama::audio::Output::None,
          "no output backend until one is opened");
    check(!tama::audio::beginPwm(9), "beginPwm fails without a timer peripheral");
    check(!tama::audio::isReady(), "no amplifier on the host");
    check(!tama::audio::play(static_cast<uint8_t>(tama::audio::Sfx::Hello)),
          "play reports failure when no amp is present");
    check(!tama::audio::play(42), "play rejects an unknown id without touching hardware");
  }

  {
    tama::audio::setVolume(150);
    check(tama::audio::volume() == 100, "setVolume clamps to 100");
    tama::audio::setVolume(30);
    check(tama::audio::volume() == 30, "setVolume stores a normal level");
  }

  if (failures == 0) {
    std::printf("\nall audio checks passed\n");
    return 0;
  }
  std::printf("\n%d audio check(s) failed\n", failures);
  return 1;
}
