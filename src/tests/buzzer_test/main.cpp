// Passive buzzer showcase.
//
// A passive buzzer has no oscillator: it clicks once on DC and stays silent, so
// it is driven with a square wave at the note frequency. A piezo disc is loudest
// at its resonance, which is why this runs a range test before any music.
//
// The suite tests what actually limits a buzzer - usable bandwidth, whether fast
// notes smear together, and how short a note can get before it stops sounding.
//
// Wiring (match the printed marks, not the position):
//   "-"      -> GND
//   middle   -> 3V3  (5V is louder if the module is rated for it)
//   "S"      -> GPIO7
#include <Arduino.h>
#include <math.h>

namespace {

constexpr uint8_t kPinBuzzer = 7;
constexpr uint8_t kLedcResolutionBits = 10;

struct Note {
  uint16_t hz;  // 0 = rest
  uint16_t ms;
};

// Semitones from A4 = 440 Hz, so the tables read as musical intervals.
uint16_t semi(int8_t steps) {
  return static_cast<uint16_t>(lround(440.0 * pow(2.0, steps / 12.0)));
}

//                C4  D4  E4  F4  G4  A4  B4  C5  D5  E5  F5  G5  A5  B5  C6
constexpr int8_t kScale[] = {3, 5, 7, 8, 10, 12, 14, 15, 17, 19, 20, 22, 24, 26, 27};

struct Section {
  const char* name;
  const char* what;
};

// Duty is the only volume control a bare pin gives you: 50 % is loudest, lower
// duty is quieter (and brighter). The default is deliberately low - a piezo at
// resonance driven from a 3.3 V square is genuinely painful at 50 %.
constexpr uint8_t kDefaultDuty = 18;
uint8_t gDutyPercent = kDefaultDuty;

void tone(uint16_t hz, uint16_t ms) {
  if (hz == 0) {
    ledcWrite(kPinBuzzer, 0);
    delay(ms);
    return;
  }
  ledcChangeFrequency(kPinBuzzer, hz, kLedcResolutionBits);
  ledcWrite(kPinBuzzer, static_cast<uint32_t>(1024) * gDutyPercent / 100);
  delay(ms);
  ledcWrite(kPinBuzzer, 0);
}

void rest(uint16_t ms) { delay(ms); }

void begin(const Section& s) {
  Serial.printf("\n[%s] %s\n", s.name, s.what);
  ledcWrite(kPinBuzzer, 0);
  delay(250);
}

// ---------------------------------------------------------------------------

void sectionRange() {
  begin({"range", "A2 to C7 chromatically, 110 ms each. Note where it gets loud "
                  "(resonance) and where it thins out."});
  for (int8_t s = -24; s <= 27; ++s) {  // A2 .. C7
    const uint16_t hz = semi(s);
    Serial.printf("  %4u Hz\n", hz);
    tone(hz, 110);
  }
}

void sectionVolume() {
  begin({"volume", "2 kHz at falling duty: this is the only volume knob a bare "
                   "pin has. Pick the level you would tolerate on a desk, then "
                   "set kDefaultDuty to it."});
  for (uint8_t duty : {50, 30, 20, 12, 8, 4}) {
    gDutyPercent = duty;
    Serial.printf("  duty %2u%%  (approx %d dB re 50%%)\n", duty,
                  static_cast<int>(lround(10.0 * log10(duty / 50.0))));
    tone(2000, 300);
    rest(200);
  }
  gDutyPercent = kDefaultDuty;
}

void sectionLegato() {
  begin({"legato", "C4 to C6 and back, connected. Should sound like a scale, "
                   "not a machine gun."});
  for (int8_t s : kScale) tone(semi(s), 170);
  for (int i = 14; i >= 0; --i) tone(semi(kScale[i]), 170);
}

void sectionStaccato() {
  begin({"staccato", "the same scale chopped short. If notes blur together the "
                     "buzzer cannot follow the envelope."});
  for (int8_t s : kScale) {
    tone(semi(s), 55);
    rest(70);
  }
}

void sectionChords() {
  begin({"arpeggios", "C - F - G - C, one note at a time. A single buzzer cannot "
                      "play chords, but fast arpeggios read as harmony."});
  const int8_t chords[4][4] = {
      {3, 7, 10, 15},   // C major
      {8, 12, 15, 20},  // F major
      {10, 14, 17, 22}, // G major
      {15, 19, 22, 27}, // C major, octave up
  };
  for (const auto& chord : chords) {
    for (int8_t s : chord) tone(semi(s), 95);
    rest(90);
  }
}

void sectionBass() {
  begin({"bass", "A2 up to C4. Small piezos struggle here - if it goes quiet or "
                 "clicks, this is the floor of the usable range."});
  for (int8_t s = -24; s <= 3; s += 2) tone(semi(s), 230);
}

void sectionSpeed() {
  begin({"speed", "C5 to C6 in 55 ms steps. This is the fastest a message can be "
                  "articulated."});
  for (int8_t s = 15; s <= 27; ++s) tone(semi(s), 55);
  for (int8_t s = 27; s >= 15; --s) tone(semi(s), 55);
}

// Original tune, C major pentatonic so it stays consonant on a square wave.
// Deliberately spans G3 to A5 so one melody exercises the whole usable range.
constexpr Note kTheme[] = {
    // pickup
    {392, 160}, {523, 160},
    // phrase A
    {659, 260}, {587, 130}, {523, 260}, {440, 390},
    {523, 130}, {587, 130}, {659, 260}, {523, 390},
    // phrase B, climbing
    {784, 260}, {880, 260}, {784, 130}, {659, 130}, {587, 390},
    {659, 130}, {784, 130}, {880, 390},
    // phrase C, falling to the low register
    {784, 200}, {659, 200}, {587, 200}, {523, 200}, {440, 400},
    // closing cadence
    {392, 200}, {523, 200}, {659, 200}, {523, 600},
};

void themeAt(int8_t transpose, const char* label) {
  Serial.printf("  theme %s\n", label);
  const double ratio = pow(2.0, transpose / 12.0);
  for (const Note& n : kTheme) {
    if (n.hz == 0) {
      rest(n.ms);
      continue;
    }
    const uint16_t hz = static_cast<uint16_t>(lround(n.hz * ratio));
    tone(hz, static_cast<uint16_t>(n.ms * 0.86));  // the gap articulates the note
    rest(static_cast<uint16_t>(n.ms * 0.14));
  }
}

void sectionTheme() {
  begin({"theme", "an original C-pentatonic tune, first as written then an "
                  "octave up. Whichever sounds better tells you where this "
                  "buzzer actually lives."});
  themeAt(0, "as written (G3-A5)");
  rest(400);
  themeAt(12, "one octave up (G4-A6)");
}

void sectionTremolo() {
  begin({"tremolo", "two notes alternating at 25 ms. Reads as a chord - the "
                    "cheapest way to fake polyphony on one buzzer."});
  for (int i = 0; i < 30; ++i) {
    tone(semi(15), 25);  // C5
    tone(semi(19), 25);  // E5
  }
}

}  // namespace

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println();
  Serial.println("tamagnocchi passive buzzer showcase - GPIO7");
  const uint16_t hz = 440;
  (void)hz;
  Serial.println("wire: '-' = GND, 'S' = GPIO7  (middle pin does nothing here)");
  Serial.printf("default volume: %u%% duty (see the [volume] section)\n",
                kDefaultDuty);

  if (!ledcAttach(kPinBuzzer, 1000, kLedcResolutionBits)) {
    Serial.println("ledcAttach failed - nothing to test");
    while (true) {
      delay(1000);
    }
  }
  Serial.println("ledc attached, 10-bit resolution");
}

void loop() {
  const uint32_t start = millis();
  sectionRange();
  sectionBass();
  sectionVolume();
  sectionLegato();
  sectionStaccato();
  sectionChords();
  sectionSpeed();
  sectionTheme();
  sectionTremolo();
  Serial.printf("\n=== suite complete in %lu ms, repeating ===\n",
                static_cast<unsigned long>(millis() - start));
  delay(2500);
}
