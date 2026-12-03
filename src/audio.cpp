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
void writeDuty(uint8_t duty) {
#if defined(ESP32)
  ledcWrite(gPwmPin, duty);
#else
  analogWrite(gPwmPin, duty);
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

uint8_t pwmDuty(uint8_t sample, uint8_t volume) {
  const int32_t level = volume > kMaxVolume ? kMaxVolume : volume;
  return static_cast<uint8_t>((static_cast<int32_t>(sample) - 128) * level / kMaxVolume +
                              128);
}

// ---- PWM backend: one pin, an RC low-pass, any analog amplifier -----------

#if defined(ESP32) || defined(ARDUINO_ARCH_RP2040)

namespace {

bool playPwm(const AudioClip& clip) {
  constexpr uint32_t kPeriodUs = 1000000UL / kClipSampleRate;
  uint32_t due = micros();
  for (uint32_t i = 0; i < clip.length; ++i) {
    writeDuty(pwmDuty(clip.data[i], gVolume));
    const int32_t wait = static_cast<int32_t>(due - micros());
    if (wait > 0) {
      delayMicroseconds(static_cast<uint32_t>(wait));
    }
    due += kPeriodUs;
  }
  writeDuty(128);  // half duty is silence once filtered
  return true;
}

}  // namespace

bool beginPwm(uint8_t pin) {
#if defined(ESP32)
  if (!ledcAttach(pin, kPwmCarrierHz, 8)) {
    return false;
  }
#else
  analogWriteFreq(kPwmCarrierHz);
  analogWriteRange(255);
  pinMode(pin, OUTPUT);
#endif
  gPwmPin = pin;
  writeDuty(128);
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
