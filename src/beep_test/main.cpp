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

constexpr uint8_t kPinAudioPwm = 8;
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
  Serial.println("tamagnochi audio test - PWM on GPIO8 -> 1k -> 10nF -> amp IN");

  if (!tama::audio::beginPwm(kPinAudioPwm)) {
    Serial.println("PWM output failed to start, nothing to test");
    while (true) {
      delay(1000);
    }
  }
  tama::audio::setVolume(kVolume);
  Serial.printf("pwm ready: carrier %lu Hz, 8-bit, volume %u/100\n",
                static_cast<unsigned long>(tama::audio::kPwmCarrierHz),
                tama::audio::volume());
  Serial.println("turn the amp's pot down first, then up slowly");
}

void loop() {
  for (const Step& step : kSteps) {
    const uint32_t start = millis();
    const bool ok = tama::audio::play(step.id);
    Serial.printf("play %-7s id=%u %s (%lums)\n", step.name, step.id,
                  ok ? "ok" : "failed", static_cast<unsigned long>(millis() - start));
    delay(kGapMs);
  }
  Serial.println("--- sequence complete, looping ---");
}
