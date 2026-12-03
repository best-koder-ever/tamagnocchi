// Sound effects and voice playback.
//
// Clips are 8 kHz, 8-bit unsigned mono PCM kept in flash and played through an
// I2S class-D amplifier (MAX98357A-style: DAC and amp in one chip, no MCLK).
// Anything longer than a few seconds belongs on the SD card instead — see
// docs/audio.md for the size arithmetic and the wiring.
#pragma once

#include <cstddef>
#include <cstdint>

namespace tama {
namespace audio {

// Ids travel over the link in a Cmd payload, so keep them stable.
enum class Sfx : uint8_t {
  Hello = 1,   // boot
  Blip = 2,    // button press
  Happy = 3,   // fed / played with
  Hungry = 4,  // wants attention
  Sleep = 5,   // going to sleep
  Death = 6,   // game over
};

// Cmd id that asks the other board to play a clip; param carries the Sfx id.
constexpr uint8_t kCmdPlaySfx = 0x20;

struct AudioClip {
  uint8_t id;
  const uint8_t* data;
  uint32_t length;  // bytes == samples, this format is 8 bit
};

// Which output drives the speaker. I2s needs a MAX98357A-style chip; Pwm needs
// only an RC low-pass into any analog amplifier (PAM8403, TDA2822, LM386...).
enum class Output : uint8_t { None = 0, I2s = 1, Pwm = 2 };

constexpr uint8_t kMaxVolume = 100;

// PWM bit depth differs by platform and is the main quality knob on that path:
//   ESP32 LEDC  : 8 bit at 62.5 kHz  (~50 dB SNR)
//   RP2040 PWM  : 12 bit at 30 kHz   (~74 dB SNR, needs a two-pole filter)
constexpr uint32_t kPwmCarrierHz = 62500;
constexpr uint8_t kEsp32PwmBits = 8;
constexpr uint8_t kRp2040PwmBits = 12;
constexpr uint32_t kClipSampleRate = 8000;

const AudioClip* findClip(uint8_t id);
uint8_t clipCount();

// 8-bit unsigned PCM to signed 16-bit at the given volume (clamped to 100).
// Exposed so the mapping can be unit-tested without any hardware.
int16_t scaleSample(uint8_t sample, uint8_t volume);

// 8-bit unsigned PCM to a PWM level of `bits` resolution. 128 (silence) always
// maps to half scale, whatever the volume.
uint32_t pwmLevel(uint8_t sample, uint8_t volume, uint8_t bits);
uint8_t pwmDuty(uint8_t sample, uint8_t volume);  // 8-bit convenience wrapper
uint8_t pwmBits();                                // what this platform uses

// Hardware side. Returns false when the amp is absent or the platform has no
// I2S (the RP2040 build uses the stub until PWM audio is wired up).
bool begin(uint8_t bclkPin, uint8_t lrcPin, uint8_t dataPin);
bool beginPwm(uint8_t pin);
Output output();
bool isReady();
void setVolume(uint8_t percent);
uint8_t volume();

bool play(uint8_t id);                   // look the clip up, then play it
bool playClip(const AudioClip& clip);    // play a specific clip

}  // namespace audio
}  // namespace tama
