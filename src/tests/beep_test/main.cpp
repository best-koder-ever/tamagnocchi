// Amplifier bring-up: plays every effect in turn so a freshly wired amp can be
// checked by ear, with the same information on the serial log.
//
// Wiring (analog amp board, one pin):
//   GPIO8 --[1k]--+-- amp IN
//                 |
//             [10nF]
//                 |
//                GND
//   amp VCC -> 5V, amp GND -> GND, amp OUT -> speaker
// Start with the amp's volume pot turned right down.
#include <Arduino.h>

#include "audio.h"

namespace {

#if defined(TAMA_AUDIO_I2S)
constexpr uint8_t kPinI2sBclk = 9;
constexpr uint8_t kPinI2sLrc = 10;
constexpr uint8_t kPinI2sDin = 8;
#else
constexpr uint8_t kPinAudioPwm = 8;
#endif
constexpr uint8_t kVolume = 60;
constexpr uint32_t kGapMs = 900;

struct Step {
  uint8_t id;
  const char* name;
};

constexpr Step kSteps[] = {
    {static_cast<uint8_t>(tama::audio::Sfx::Hello), "hello"},
    {static_cast<uint8_t>(tama::audio::Sfx::Blip), "blip"},
    {static_cast<uint8_t>(tama::audio::Sfx::Happy), "happy"},
    {static_cast<uint8_t>(tama::audio::Sfx::Hungry), "hungry"},
    {static_cast<uint8_t>(tama::audio::Sfx::Sleep), "sleep"},
    {static_cast<uint8_t>(tama::audio::Sfx::Death), "death"},
};

}  // namespace

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println();
#if defined(TAMA_AUDIO_I2S)
  Serial.println("tamagnocchi audio test - I2S BCLK=9 LRC=10 DIN=8 -> MAX98357A");
  if (!tama::audio::begin(kPinI2sBclk, kPinI2sLrc, kPinI2sDin)) {
    Serial.println("I2S failed to start: check the amp's power and the three data wires");
    while (true) {
      delay(1000);
    }
  }
#else
  Serial.println("tamagnocchi audio test - PWM on GPIO8 -> 1k -> 10nF -> amp IN");
  if (!tama::audio::beginPwm(kPinAudioPwm)) {
    Serial.println("PWM output failed to start, nothing to test");
    while (true) {
      delay(1000);
    }
  }
#endif
  tama::audio::setVolume(kVolume);
  Serial.printf("pwm ready: carrier %lu Hz, 8-bit, volume %u/100\n",
                static_cast<unsigned long>(tama::audio::kPwmCarrierHz),
                tama::audio::volume());
  Serial.println("turn the amp's pot down first, then up slowly");
}

void playAll(uint8_t volume) {
  tama::audio::setVolume(volume);
  Serial.printf("--- volume %u/100 ---\n", volume);
  for (const Step& step : kSteps) {
    const uint32_t start = millis();
    const bool ok = tama::audio::play(step.id);
    Serial.printf("play %-7s id=%u %s (%lums)\n", step.name, step.id,
                  ok ? "ok" : "failed", static_cast<unsigned long>(millis() - start));
    delay(kGapMs);
  }
}

void loop() {
  // Silence first: whatever you hear now is the amplifier's own noise floor,
  // because a 50 % duty PWM output filtered is a steady mid-rail voltage.
  Serial.println("--- 3 s of silence: hiss here is the amp, not the signal ---");
  tama::audio::setVolume(0);
  delay(3000);

  playAll(60);   // the normal level
  playAll(12);   // quiet: shows whether it sits above the noise floor or in it
  Serial.println("--- cycling, 3 s of silence next ---");
  delay(1500);
}
