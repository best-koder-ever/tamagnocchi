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
#include <hardware/clocks.h>
#include <hardware/pwm.h>
#include <pico/time.h>

extern "C" {
extern const uint8_t _binary_data_music_10s_wav_start[];
extern const uint8_t _binary_data_music_10s_wav_end[];
}

namespace {

constexpr uint8_t kPinA = 6, kPinB = 7;   // PWM slice 3, channels A and B
constexpr uint8_t kPinButton = 22;
constexpr uint8_t kPinLed = 25;
// Resolution and carrier trade against each other: at 133 MHz the carrier is
// sysclk / (range + 1), so 12-bit is stuck at 32 kHz and 10-bit reaches 130 kHz.
// That matters because the PWM square is 3.3 V whatever the volume: its 32 kHz
// fundamental (2.1 V peak) is LOUDER than full-scale audio (1.65 V peak), and a
// 15 kHz RC only takes 7 dB off it. The amp then amplifies the carrier, not the
// music. At 130 kHz the same RC takes 18 dB off, which is the point.
#ifndef AUDIO_PWM_BITS
#define AUDIO_PWM_BITS 12
#endif
#ifndef AUDIO_CARRIER_HZ
#define AUDIO_CARRIER_HZ 32000
#endif
constexpr uint32_t kCarrierHz = AUDIO_CARRIER_HZ;
constexpr uint16_t kRange = (1u << AUDIO_PWM_BITS) - 1;
constexpr uint16_t kMid = (1u << (AUDIO_PWM_BITS - 1));   // 50 % duty
constexpr int kShift = 16 - AUDIO_PWM_BITS;               // int16 -> duty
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

// Round instead of truncating. Truncation biases every sample down by half a
// step, which is a DC offset plus crossover distortion at low levels - the
// usual "grainy" sound below -40 dB. The clamp stops a rounded peak from
// wrapping past full scale.
inline uint16_t dutyOf(int32_t scaled) {
  const int32_t q = (scaled + (1 << (kShift - 1))) >> kShift;
  const int32_t d = static_cast<int32_t>(kMid) + q;
  if (d < 0) return 0;
  if (d > static_cast<int32_t>(kRange)) return kRange;
  return static_cast<uint16_t>(d);
}

inline void playSample(int32_t scaled) {
  const uint16_t duty = dutyOf(scaled);
  analogWrite(kPinA, duty);
  analogWrite(kPinB, kRange - duty);
}

// The last sample handed to the PWM. The fade-out ramps *this* down instead of
// jumping to mid-scale: that jump was a step from wherever the music happened
// to be to silence, and it is exactly the click heard when playback stops.
int16_t gLast = 0;

// 22.05 kHz sample clock. Everything here must stay short: ~5900 cycles budget.
bool onSample(repeating_timer_t*) {
  if (!gPlaying) {
    if (gGain > 0.0f) {                        // fading out, never a hard cut
      gGain -= gGainStep;
      if (gGain < 0.0f) gGain = 0.0f;
      playSample(static_cast<int32_t>(gLast * gGain * kVolume));
    }
    return true;
  }
  if (gGain < 1.0f) gGain += gGainStep;        // fade in
  const int16_t s = reinterpret_cast<const int16_t*>(gPcm)[gPos];
  gLast = s;
  playSample(static_cast<int32_t>(s * gGain * kVolume));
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
  Serial.printf("[pins] GP%u + GP%u complementary PWM, %lu Hz carrier, %u-bit\n",
                kPinA, kPinB, static_cast<unsigned long>(kCarrierHz),
                static_cast<unsigned>(AUDIO_PWM_BITS));

  if (!parseWav()) {
    Serial.println("[wav] NOT FOUND - check board_build.embed_files in platformio.ini");
    while (true) delay(1000);
  }
  // printf("%.2f") prints nothing on arduino-pico, so report milliseconds.
  Serial.printf("[wav] %u samples, %u ms at 22050 Hz\n",
                static_cast<unsigned>(gSamples),
                static_cast<unsigned>(gSamples * 1000UL / 22050UL));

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
    const int drive = static_cast<int>(32767.0f * kVolume) >> kShift;
    const uint32_t divreg = pwm_hw->slice[kPinA / 2].div;
    const uint32_t top = pwm_hw->slice[kPinA / 2].top;
    // read back what the hardware actually got, not what we asked for
    const float div = static_cast<float>(divreg >> 4) + (divreg & 0xF) / 16.0f;
    const float hz = static_cast<float>(clock_get_hz(clk_sys)) / (div * (top + 1));
    Serial.printf("[play] %lu ms, sample %d, drive +/-%d of %u, %d.%d kHz\n",
                  static_cast<unsigned long>(gPos * 1000UL / 22050UL), peak,
                  drive, static_cast<unsigned>(kMid),
                  static_cast<int>(hz / 1000.0f),
                  static_cast<int>(hz / 100.0f) % 10);
  }
}
