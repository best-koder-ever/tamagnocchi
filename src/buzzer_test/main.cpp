// Passive buzzer bring-up.
//
// A passive buzzer has no oscillator: it clicks once on DC and stays silent.
// It needs a square wave, so this test drives the pin with LEDC at the note
// frequency. A piezo disc is loudest near its resonance, which is why the
// sequence starts with a sweep - listen for where it peaks on yours.
//
// Wiring (match the printed marks, not the position):
//   "-"      -> GND
//   middle   -> 3V3  (5V is louder if the module is rated for it)
//   "S"      -> GPIO7
#include <Arduino.h>

namespace {

constexpr uint8_t kPinBuzzer = 7;
constexpr uint8_t kLedcResolutionBits = 10;

// Note frequencies, equal temperament from A4 = 440 Hz.
constexpr uint16_t kC4 = 262, kD4 = 294, kE4 = 330, kF4 = 349, kG4 = 392;
constexpr uint16_t kA4 = 440, kAs4 = 466, kB4 = 494;
constexpr uint16_t kC5 = 523, kD5 = 587, kE5 = 659, kG5 = 784, kC6 = 1047;

struct Note {
  uint16_t hz;  // 0 = rest
  uint16_t ms;
};

constexpr Note kHello[] = {{kG4, 120}, {kC5, 170}};
constexpr Note kBlip[] = {{1200, 30}};
constexpr Note kHappy[] = {{kC5, 90}, {kE5, 90}, {kG5, 90}, {kC6, 150}};
constexpr Note kHungry[] = {{kA4, 160}, {kE4, 220}};
constexpr Note kSleep[] = {{kA4, 200}, {kE4, 200}, {kC4, 320}};
constexpr Note kDeath[] = {{kG4, 240}, {kAs4, 240}, {kC4, 320}};
constexpr Note kAlarm[] = {{kC6, 90}, {0, 70}, {kC6, 90}, {0, 70}, {kC6, 90}};

struct Tune {
  const char* name;
  const Note* notes;
  size_t count;
};

#define TUNE(n) {#n, k##n, sizeof(k##n) / sizeof(k##n[0])}

constexpr Tune kTunes[] = {
    TUNE(Hello), TUNE(Blip), TUNE(Happy), TUNE(Hungry), TUNE(Sleep), TUNE(Death), TUNE(Alarm)};

void note(uint16_t hz, uint16_t ms) {
  if (hz == 0) {
    ledcWriteTone(kPinBuzzer, 0);
  } else {
    ledcWriteTone(kPinBuzzer, hz);
  }
  delay(ms);
  ledcWriteTone(kPinBuzzer, 0);
}

void playTune(const Tune& tune) {
  Serial.printf("tune %-7s", tune.name);
  const uint32_t start = millis();
  for (size_t i = 0; i < tune.count; ++i) {
    note(tune.notes[i].hz, tune.notes[i].ms);
  }
  Serial.printf(" %lums\n", static_cast<unsigned long>(millis() - start));
}

}  // namespace

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println();
  Serial.println("tamagnochi passive buzzer test - GPIO7");
  Serial.println("wire: '-' = GND, middle = 3V3, 'S' = GPIO7");

  if (!ledcAttach(kPinBuzzer, 1000, kLedcResolutionBits)) {
    Serial.println("ledcAttach failed - nothing to test");
    while (true) {
      delay(1000);
    }
  }
  Serial.println("ledc attached, 10-bit resolution");

  // A passive buzzer is loudest at its resonance; a sweep finds it by ear.
  Serial.println("sweeping 100 Hz to 5 kHz - note where it is loudest:");
  for (uint16_t hz = 100; hz <= 5000; hz += (hz < 1000 ? 100 : 250)) {
    Serial.printf("  %u Hz\n", hz);
    note(hz, 110);
  }
  Serial.println("sweep done. a dead-silent sweep means the buzzer is active,");
  Serial.println("not passive, or the pins are wrong.");
}

void loop() {
  for (const Tune& tune : kTunes) {
    playTune(tune);
    delay(700);
  }
  Serial.println("--- all tunes done, looping ---");
  delay(2000);
}
