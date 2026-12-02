#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Arduino.h>
#include <Wire.h>

#include <cstdio>
#include <cstring>

#include "input.h"
#include "tamagotchi.h"

namespace {

constexpr uint8_t kOledWidth = 128;
constexpr uint8_t kOledHeight = 64;
constexpr int8_t kOledResetPin = -1;
constexpr uint8_t kOledAddress = 0x3C;

// Pin map differs per board family.
#if defined(ARDUINO_ARCH_RP2040)
// Raspberry Pi Pico / RP2040 Zero: Wire defaults to GP4/GP5.
constexpr uint8_t kPinButtonFeed = 6;
constexpr uint8_t kPinButtonPlay = 7;
constexpr uint8_t kPinButtonSleep = 8;
constexpr uint8_t kPinBuzzer = 9;
constexpr const char* kI2cHint = "SDA=GP4 / SCL=GP5";
#else
// ESP32 / ESP32-S3: Wire defaults to GPIO 21/22.
constexpr uint8_t kPinButtonFeed = 32;
constexpr uint8_t kPinButtonPlay = 33;
constexpr uint8_t kPinButtonSleep = 25;
constexpr uint8_t kPinBuzzer = 26;
constexpr const char* kI2cHint = "SDA=GPIO21 / SCL=GPIO22";
#endif

constexpr uint32_t kDebounceMs = 30;
constexpr uint32_t kTickMs = 250;
constexpr uint32_t kDrawMs = 200;
constexpr uint32_t kBeepMs = 60;

Adafruit_SSD1306 display(kOledWidth, kOledHeight, &Wire, kOledResetPin);
tama::Pet pet;

const uint8_t kButtonPins[3] = {kPinButtonFeed, kPinButtonPlay,
                               kPinButtonSleep};
tama::Button buttons[3] = {tama::Button(kDebounceMs),
                           tama::Button(kDebounceMs),
                           tama::Button(kDebounceMs)};

void beep(uint16_t frequency, uint32_t durationMs) {
  tone(kPinBuzzer, frequency, durationMs);
}

void drawBar(int16_t x, int16_t y, int16_t w, int16_t h, float percent) {
  display.drawRect(x, y, w, h, SSD1306_WHITE);
  const int16_t inner = static_cast<int16_t>(w - 2);
  int16_t fill = static_cast<int16_t>(percent / 100.0f * inner);
  fill = constrain(fill, static_cast<int16_t>(0), inner);
  if (fill > 0) {
    display.fillRect(x + 1, y + 1, fill, static_cast<int16_t>(h - 2),
                     SSD1306_WHITE);
  }
}

void drawStatRow(int16_t y, const char* label, float percent) {
  display.setCursor(0, y);
  display.print(label);
  drawBar(32, y, 94, 8, percent);
}

void formatAge(char* out, size_t size) {
  const unsigned long total = static_cast<unsigned long>(pet.ageSeconds());
  const unsigned long days = total / 86400UL;
  const unsigned long hours = (total % 86400UL) / 3600UL;
  const unsigned long minutes = (total % 3600UL) / 60UL;

  if (days > 0) {
    snprintf(out, size, "%lud %02luh", days, hours);
  } else if (hours > 0) {
    snprintf(out, size, "%luh %02lum", hours, minutes);
  } else {
    snprintf(out, size, "%lum", minutes);
  }
}

void render() {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);

  if (!pet.isAlive()) {
    display.setTextSize(2);
    display.setCursor(16, 8);
    display.print("GAME");
    display.setCursor(38, 28);
    display.print("OVER");
    display.setTextSize(1);
    display.setCursor(10, 52);
    display.print("PRESS ANY BUTTON");
    display.display();
    return;
  }

  char age[16];
  formatAge(age, sizeof(age));

  display.setCursor(0, 0);
  display.print(tama::moodName(pet.mood()));
  display.setCursor(static_cast<int16_t>(kOledWidth - 6 * strlen(age)), 0);
  display.print(age);
  display.drawFastHLine(0, 10, kOledWidth, SSD1306_WHITE);

  if (pet.isSleeping()) {
    display.setTextSize(3);
    display.setCursor(32, 20);
    display.print("zZz");
    display.setTextSize(1);
    display.setCursor(40, 52);
    display.print("SLEEPING...");
  } else {
    drawStatRow(16, "FOOD", 100.0f - pet.hunger());
    drawStatRow(26, "JOY", pet.happiness());
    drawStatRow(36, "PWR", pet.energy());
    drawStatRow(46, "HP", pet.health());
    display.setCursor(0, 56);
    display.print("A feed  B play  C rest");
  }

  display.display();
}

void handlePress(uint8_t index) {
  if (!pet.isAlive()) {
    pet.reset();
    beep(880, kBeepMs);
    render();
    return;
  }

  bool acted = false;
  switch (index) {
    case 0:
      acted = pet.feed();
      break;
    case 1:
      acted = pet.play();
      break;
    default:
      acted = pet.toggleSleep();
      break;
  }

  beep(acted ? 1200 : 300, kBeepMs);
  render();
}

}  // namespace

void setup() {
  Serial.begin(115200);

  pinMode(kPinButtonFeed, INPUT_PULLUP);
  pinMode(kPinButtonPlay, INPUT_PULLUP);
  pinMode(kPinButtonSleep, INPUT_PULLUP);
  pinMode(kPinBuzzer, OUTPUT);

  Wire.begin();
  if (!display.begin(SSD1306_SWITCHCAPVCC, kOledAddress)) {
    Serial.print("SSD1306 init failed - check wiring (");
    Serial.print(kI2cHint);
    Serial.println(")");
    for (;;) {
      delay(1000);
    }
  }

  display.clearDisplay();
  display.display();

  Serial.println("tamagnochi ready");
  render();
}

void loop() {
  const uint32_t now = millis();
  static uint32_t lastTickMs = 0;
  static uint32_t lastDrawMs = 0;

  for (uint8_t i = 0; i < 3; ++i) {
    const bool pressed = digitalRead(kButtonPins[i]) == LOW;
    if (buttons[i].update(pressed, now)) {
      handlePress(i);
    }
  }

  if (now - lastTickMs >= kTickMs) {
    pet.update((now - lastTickMs) / 1000.0f);
    lastTickMs = now;
  }

  if (now - lastDrawMs >= kDrawMs) {
    render();
    lastDrawMs = now;
  }
}
