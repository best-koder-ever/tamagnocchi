#include "audio.h"

#include "audio_clips.h"

#if defined(ESP32) || defined(ARDUINO_ARCH_RP2040)
#include <Arduino.h>
#endif
#if defined(ESP32)
#include <driver/i2s_std.h>
#endif

namespace tama {
namespace audio {
namespace {

constexpr AudioClip kClips[] = {
    {static_cast<uint8_t>(Sfx::Hello), clips::kHello, clips::kHelloLen},
    {static_cast<uint8_t>(Sfx::Blip), clips::kBlip, clips::kBlipLen},
    {static_cast<uint8_t>(Sfx::Happy), clips::kHappy, clips::kHappyLen},
    {static_cast<uint8_t>(Sfx::Hungry), clips::kHungry, clips::kHungryLen},
    {static_cast<uint8_t>(Sfx::Sleep), clips::kSleep, clips::kSleepLen},
    {static_cast<uint8_t>(Sfx::Death), clips::kDeath, clips::kDeathLen},
};

uint8_t gVolume = 70;
Output gOutput = Output::None;

#if defined(ESP32) || defined(ARDUINO_ARCH_RP2040)
uint8_t gPwmPin = 0;
#endif

#if defined(ESP32)
i2s_chan_handle_t gTx = nullptr;
constexpr size_t kFramesPerWrite = 256;
#endif

#if defined(ESP32) || defined(ARDUINO_ARCH_RP2040)
void writeLevel(uint32_t level) {
#if defined(ESP32)
  ledcWrite(gPwmPin, level);
#else
  analogWrite(gPwmPin, level);
#endif
}
#endif

}  // namespace

const AudioClip* findClip(uint8_t id) {
  for (const AudioClip& clip : kClips) {
    if (clip.id == id) {
      return &clip;
    }
  }
  return nullptr;
}

uint8_t clipCount() { return sizeof(kClips) / sizeof(kClips[0]); }

int16_t scaleSample(uint8_t sample, uint8_t volume) {
  const int32_t level = volume > kMaxVolume ? kMaxVolume : volume;
  return static_cast<int16_t>((static_cast<int32_t>(sample) - 128) * 256 * level /
                              kMaxVolume);
}

uint32_t pwmLevel(uint8_t sample, uint8_t volume, uint8_t bits) {
  const int32_t level = volume > kMaxVolume ? kMaxVolume : volume;
  const int32_t full = (1 << bits) - 1;   // 255 or 4095
  const int32_t centre = (full + 1) / 2;  // 128 or 2048: silence once filtered
  const int32_t delta = static_cast<int32_t>(sample) - 128;
  // Scale by the headroom actually available on that side, so both rails are
  // reachable at full volume whatever the bit depth.
  const int32_t span = delta >= 0 ? (full - centre) : centre;
  const int32_t denom = delta >= 0 ? 127 : 128;
  const int64_t scale = static_cast<int64_t>(delta) * level * span;
  const int32_t offset = static_cast<int32_t>(scale / (kMaxVolume * denom));
  return static_cast<uint32_t>(centre + offset);
}

uint8_t pwmDuty(uint8_t sample, uint8_t volume) {
  return static_cast<uint8_t>(pwmLevel(sample, volume, kEsp32PwmBits));
}

uint8_t pwmBits() {
#if defined(ARDUINO_ARCH_RP2040)
  return kRp2040PwmBits;
#else
  return kEsp32PwmBits;
#endif
}

// ---- PWM backend: one pin, an RC low-pass, any analog amplifier -----------

#if defined(ESP32) || defined(ARDUINO_ARCH_RP2040)

namespace {

bool playPwm(const AudioClip& clip) {
  constexpr uint32_t kPeriodUs = 1000000UL / kClipSampleRate;
  uint32_t due = micros();
  const uint8_t bits = pwmBits();
  for (uint32_t i = 0; i < clip.length; ++i) {
    writeLevel(pwmLevel(clip.data[i], gVolume, bits));
    const int32_t wait = static_cast<int32_t>(due - micros());
    if (wait > 0) {
      delayMicroseconds(static_cast<uint32_t>(wait));
    }
    due += kPeriodUs;
  }
  writeLevel(pwmLevel(128, 100, pwmBits()));  // half scale is silence once filtered
  return true;
}

}  // namespace

bool beginPwm(uint8_t pin) {
#if defined(ESP32)
  if (!ledcAttach(pin, kPwmCarrierHz, kEsp32PwmBits)) {
    return false;
  }
#else
  // 12-bit needs a slower carrier: 125 MHz / 2^12 is about 30 kHz.
  analogWriteFreq(30000);
  analogWriteRange((1 << kRp2040PwmBits) - 1);
  pinMode(pin, OUTPUT);
#endif
  gPwmPin = pin;
  writeLevel(pwmLevel(128, 100, pwmBits()));
  gOutput = Output::Pwm;
  return true;
}

#else

bool beginPwm(uint8_t) { return false; }

#endif

// ---- I2S backend: MAX98357A-style DAC + class-D amp ----------------------

#if defined(ESP32)

bool begin(uint8_t bclkPin, uint8_t lrcPin, uint8_t dataPin) {
  if (gOutput == Output::I2s) {
    return true;
  }
  i2s_chan_config_t channel = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
  channel.auto_clear = true;
  if (i2s_new_channel(&channel, &gTx, nullptr) != ESP_OK) {
    gTx = nullptr;
    return false;
  }

  i2s_std_config_t config = {};
  config.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(kClipSampleRate);
  // Stereo slots with the sample duplicated: the MAX98357A in (L+R)/2 mode then
  // reproduces the level exactly instead of halving a single left channel.
  config.slot_cfg = I2S_STD_MSB_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT,
                                                   I2S_SLOT_MODE_STEREO);
  config.gpio_cfg.mclk = I2S_GPIO_UNUSED;
  config.gpio_cfg.bclk = static_cast<gpio_num_t>(bclkPin);
  config.gpio_cfg.ws = static_cast<gpio_num_t>(lrcPin);
  config.gpio_cfg.dout = static_cast<gpio_num_t>(dataPin);
  config.gpio_cfg.din = I2S_GPIO_UNUSED;

  if (i2s_channel_init_std_mode(gTx, &config) != ESP_OK ||
      i2s_channel_enable(gTx) != ESP_OK) {
    i2s_del_channel(gTx);
    gTx = nullptr;
    return false;
  }
  gOutput = Output::I2s;
  return true;
}

namespace {

bool playI2s(const AudioClip& clip) {
  int16_t buffer[kFramesPerWrite * 2];
  uint32_t offset = 0;
  while (offset < clip.length) {
    const size_t frames =
        (clip.length - offset) < kFramesPerWrite ? (clip.length - offset) : kFramesPerWrite;
    for (size_t i = 0; i < frames; ++i) {
      const int16_t sample = scaleSample(clip.data[offset + i], gVolume);
      buffer[i * 2] = sample;
      buffer[i * 2 + 1] = sample;
    }
    size_t written = 0;
    const size_t bytes = frames * 2 * sizeof(int16_t);
    if (i2s_channel_write(gTx, buffer, bytes, &written, portMAX_DELAY) != ESP_OK ||
        written != bytes) {
      return false;
    }
    offset += frames;
  }
  return true;
}

}  // namespace

#else

bool begin(uint8_t, uint8_t, uint8_t) { return false; }

#endif

// ---- shared --------------------------------------------------------------

Output output() { return gOutput; }

bool isReady() { return gOutput != Output::None; }

void setVolume(uint8_t percent) {
  gVolume = percent > kMaxVolume ? kMaxVolume : percent;
}

uint8_t volume() { return gVolume; }

bool playClip(const AudioClip& clip) {
  if (clip.data == nullptr || clip.length == 0) {
    return false;
  }
#if defined(ESP32) || defined(ARDUINO_ARCH_RP2040)
  if (gOutput == Output::Pwm) {
    return playPwm(clip);
  }
#endif
#if defined(ESP32)
  if (gOutput == Output::I2s) {
    return playI2s(clip);
  }
#endif
  return false;
}

bool play(uint8_t id) {
  const AudioClip* clip = findClip(id);
  return clip != nullptr && playClip(*clip);
}

}  // namespace audio
}  // namespace tama
