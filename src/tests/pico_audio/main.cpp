// Best sound a bare Pico can make: 12-bit complementary PWM straight into a
// small speaker, playing the embedded 22.05 kHz track.
//
// Wiring (docs/wiring/wiring-pico-speaker.svg):
//   GP6 (pin 9)  --[ 100R ]-- speaker +      PWM slice 3 A
//   GP7 (pin 10) --[ 100R ]-- speaker -      PWM slice 3 B, driven inverted
//
// Driving the pair in anti-phase puts 6.6 V peak-to-peak across the coil and
// keeps 0 V DC on it, which is why no blocking capacitor is needed.
#include <Arduino.h>
#include <pico/time.h>

extern "C" {
extern const uint8_t _binary_data_music_10s_wav_start[];
extern const uint8_t _binary_data_music_10s_wav_end[];
}

namespace {

constexpr uint8_t kPinA = 6, kPinB = 7;   // PWM slice 3, channels A and B
constexpr uint8_t kPinButton = 22;
constexpr uint8_t kPinLed = 25;
constexpr uint32_t kCarrierHz = 32000;    // as high as 12-bit PWM allows
constexpr uint16_t kRange = 4095;         // 12-bit
constexpr uint16_t kMid = 2048;           // 50 % duty: 0 V across the speaker
constexpr float kFadeSec = 0.020f;        // 20 ms ramps kill start/stop pops

// Through an amplifier the signal must arrive small: a PAM8403 has 24 dB of
// gain, so a full-scale 3.3 V input asks for 40 V peak-to-peak out of a 5 V
// rail and the whole track clips into a buzz. 12 % is the 1/5.5 pad that a
// bare pin does not need. Set with -DAUDIO_VOLUME_PERCENT in the env.
#ifndef AUDIO_VOLUME_PERCENT
#define AUDIO_VOLUME_PERCENT 100
#endif
constexpr float kVolume = AUDIO_VOLUME_PERCENT / 100.0f;

const uint8_t* gPcm = nullptr;
size_t gSamples = 0;
volatile size_t gPos = 0;
volatile bool gPlaying = false;
volatile float gGain = 0.0f;
float gGainStep = 0.0f;
repeating_timer_t gTimer;
uint32_t lastLed = 0;
bool ledOn = false;

// Find the data chunk instead of assuming a 44-byte header.
bool parseWav() {
  const uint8_t* b = _binary_data_music_10s_wav_start;
  const size_t n = _binary_data_music_10s_wav_end - _binary_data_music_10s_wav_start;
  if (n < 44 || memcmp(b, "RIFF", 4) || memcmp(b + 8, "WAVE", 4)) return false;
  size_t i = 12;
  while (i + 8 < n) {
    const uint32_t len = b[i + 4] | (b[i + 5] << 8) | (b[i + 6] << 16) | (uint32_t(b[i + 7]) << 24);
    if (!memcmp(b + i, "data", 4)) {
      gPcm = b + i + 8;
      gSamples = len / 2;  // 16-bit mono
      return true;
    }
    i += 8 + len + (len & 1);
  }
  return false;
}

inline void writePins(uint16_t dutyA) {
  analogWrite(kPinA, dutyA);
  analogWrite(kPinB, kRange - dutyA);  // anti-phase
}

// 22.05 kHz sample clock. Everything here must stay short: ~5900 cycles budget.
bool onSample(repeating_timer_t*) {
  if (!gPlaying) {
    if (gGain > 0.0f) {                        // fading out, never a hard cut
      gGain -= gGainStep;
      if (gGain < 0.0f) gGain = 0.0f;
      writePins(kMid);
    }
    return true;
  }
  if (gGain < 1.0f) gGain += gGainStep;        // fade in
  const int16_t s = reinterpret_cast<const int16_t*>(gPcm)[gPos];
  const int32_t scaled = static_cast<int32_t>(s * gGain * kVolume);
  writePins(static_cast<uint16_t>(kMid + (scaled >> 4)));
  if (++gPos >= gSamples) {
    gPlaying = false;
    gPos = 0;
  }
  return true;
}

}  // namespace

void setup() {
  Serial.begin(115200);
  delay(600);
  pinMode(kPinLed, OUTPUT);
  pinMode(kPinButton, INPUT_PULLUP);

  Serial.println();
  Serial.println("tamagnocchi pico audio test");
  Serial.printf("[pins] GP%u + GP%u complementary PWM, %lu Hz carrier, 12-bit\n",
                kPinA, kPinB, static_cast<unsigned long>(kCarrierHz));

  if (!parseWav()) {
    Serial.println("[wav] NOT FOUND - check board_build.embed_files in platformio.ini");
    while (true) delay(1000);
  }
  Serial.printf("[wav] %u samples, %.2f s at 22050 Hz\n",
                static_cast<unsigned>(gSamples), gSamples / 22050.0);

  analogWriteFreq(kCarrierHz);
  analogWriteRange(kRange);
  writePins(kMid);                       // mid before anything else happens
  gGainStep = 1.0f / (kFadeSec * 22050.0f);
  add_repeating_timer_us(-1000000L / 22050, onSample, nullptr, &gTimer);
  Serial.printf("[vol] %u %% of full scale%s\n", static_cast<unsigned>(AUDIO_VOLUME_PERCENT),
                AUDIO_VOLUME_PERCENT == 100 ? " - bare pin" : " - amplifier build");
  Serial.println("[run] press the stick button to play / stop");
  gPos = 0; gGain = 0.0f; gPlaying = true;   // play once as soon as we boot
  Serial.println("[play] auto-start");
}

void loop() {
  static bool wasPressed = false;
  const bool pressed = digitalRead(kPinButton) == LOW;
  if (pressed && !wasPressed) {
    if (gPlaying) {
      gPlaying = false;
      Serial.println("[play] stopping with a 20 ms fade");
    } else {
      gPos = 0; gGain = 0.0f; gPlaying = true;
      Serial.println("[play] start");
    }
  }
  wasPressed = pressed;

  if (millis() - lastLed >= (gPlaying ? 100 : 500)) {
    lastLed = millis();
    ledOn = !ledOn;
    digitalWrite(kPinLed, ledOn ? HIGH : LOW);
  }

  static uint32_t lastPrint = 0;
  if (gPlaying && millis() - lastPrint >= 1000 && Serial.availableForWrite() >= 48) {
    lastPrint = millis();
    const int16_t peak = reinterpret_cast<const int16_t*>(gPcm)[gPos];
    // Peak duty this build can reach: the number that says whether the PWM is
    // swinging the whole range or a small slice of it.
    const int drive = static_cast<int>((32767.0f * kVolume) / 16.0f);
    Serial.printf("[play] %lu ms, sample %d, drive +/-%d of %u\n",
                  static_cast<unsigned long>(gPos * 1000UL / 22050UL), peak,
                  drive, static_cast<unsigned>(kMid));
  }
}
