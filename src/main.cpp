#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Arduino.h>
#include <Wire.h>

#include <cstdio>
#include <cstring>

#include "input.h"
#include "protocol.h"
#include "tamagotchi.h"

namespace {

constexpr uint8_t kOledWidth = 128;
constexpr uint8_t kOledHeight = 64;
constexpr int8_t kOledResetPin = -1;
constexpr uint8_t kOledAddress = 0x3C;

// Pin map differs per board family.
#if defined(ARDUINO_ARCH_RP2040)
// Raspberry Pi Pico / RP2040 Zero.
constexpr uint8_t kPinI2cSda = 4;
constexpr uint8_t kPinI2cScl = 5;
constexpr uint8_t kPinButtonFeed = 6;
constexpr uint8_t kPinButtonPlay = 7;
constexpr uint8_t kPinButtonSleep = 8;
constexpr uint8_t kPinBuzzer = 9;
#elif defined(CONFIG_IDF_TARGET_ESP32S3)
// ESP32-S3 SuperMini only breaks out GPIO 1-13. I2C is 5/6 here, verified by
// scanning the real board; the pad silkscreen numbers run one lower than the
// GPIO numbers, so do not trust the printed label alone.
constexpr uint8_t kPinI2cSda = 5;
constexpr uint8_t kPinI2cScl = 6;
constexpr uint8_t kPinButtonFeed = 1;
constexpr uint8_t kPinButtonPlay = 2;
constexpr uint8_t kPinButtonSleep = 3;
constexpr uint8_t kPinBuzzer = 7;
#else
// Classic ESP32 devkit.
constexpr uint8_t kPinI2cSda = 21;
constexpr uint8_t kPinI2cScl = 22;
constexpr uint8_t kPinButtonFeed = 32;
constexpr uint8_t kPinButtonPlay = 33;
constexpr uint8_t kPinButtonSleep = 25;
constexpr uint8_t kPinBuzzer = 26;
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

#if defined(ARDUINO_ARCH_RP2040)
constexpr uint32_t kTelemetryBaud = 921600;
constexpr uint32_t kTelemetryMs = 33;  // PET_STATE at ~30 Hz
#endif

// The piezo on GPIO7 is painfully loud at 50 % duty, and a bare pin has no other
// volume control, so the beeps run at a fraction of full duty.
constexpr uint8_t kBuzzerDuty = 20;

void beep(uint16_t frequency, uint32_t durationMs) {
#if defined(ESP32)
  ledcAttach(kPinBuzzer, frequency, 10);
  ledcWrite(kPinBuzzer, static_cast<uint32_t>(1024) * kBuzzerDuty / 100);
  delay(durationMs);
  ledcWrite(kPinBuzzer, 0);
#else
  tone(kPinBuzzer, frequency, durationMs);
#endif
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

void handlePress(uint8_t index) {  if (!pet.isAlive()) {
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

#if defined(ARDUINO_ARCH_RP2040)
tama::proto::Decoder linkDecoder;
uint8_t linkSeq = 0;

void sendPetState() {
  tama::proto::PetState state;
  state.mood = static_cast<uint8_t>(pet.mood());
  state.hunger = static_cast<uint8_t>(pet.hunger());
  state.joy = static_cast<uint8_t>(pet.happiness());
  state.power = static_cast<uint8_t>(pet.energy());
  state.hp = static_cast<uint8_t>(pet.health());
  state.flags = pet.isAlive() ? 0 : 0x01;
  state.ageSeconds = static_cast<uint32_t>(pet.ageSeconds());

  uint8_t frame[tama::proto::kMaxFrame];
  const size_t length =
      tama::proto::encodePetState(state, linkSeq++, frame, sizeof(frame));
  if (length > 0) {
    Serial1.write(frame, length);
  }
}

void handleLinkFrame(const tama::proto::Decoder& frame) {
  switch (frame.type()) {
    case tama::proto::MsgType::Time: {
      uint32_t epoch = 0;
      if (tama::proto::decodeTime(frame, epoch)) {
        Serial.print("link: time ");
        Serial.println(static_cast<unsigned long>(epoch));
      }
      break;
    }
    case tama::proto::MsgType::Cmd: {
      tama::proto::Cmd cmd;
      if (tama::proto::decodeCmd(frame, cmd)) {
        Serial.print("link: cmd ");
        Serial.print(cmd.id);
        Serial.print(" param ");
        Serial.println(cmd.param);
      }
      break;
    }
    case tama::proto::MsgType::Event: {
      tama::proto::Event event;
      if (tama::proto::decodeEvent(frame, event)) {
        Serial.print("link: event ");
        Serial.print(event.id);
        Serial.print(" value ");
        Serial.println(event.value);
      }
      break;
    }
    case tama::proto::MsgType::Hello: {
      Serial.println("link: hello");
      uint8_t reply[tama::proto::kMaxFrame];
      tama::proto::Hello hello;
      hello.capabilities = 0x0003;  // pet sim + tft
      const size_t length =
          tama::proto::encodeHello(hello, linkSeq++, reply, sizeof(reply));
      if (length > 0) Serial1.write(reply, length);
      break;
    }
    default:
      break;
  }
}
#endif

}  // namespace

void setup() {
  Serial.begin(115200);

#if defined(ARDUINO_ARCH_RP2040)
  // GP0 (TX) / GP1 (RX): optional telemetry link to an ESP32-S3 bridge.
  Serial1.begin(kTelemetryBaud);
#endif

  pinMode(kPinButtonFeed, INPUT_PULLUP);
  pinMode(kPinButtonPlay, INPUT_PULLUP);
  pinMode(kPinButtonSleep, INPUT_PULLUP);
  pinMode(kPinBuzzer, OUTPUT);

#if defined(ARDUINO_ARCH_RP2040)
  Wire.setSDA(kPinI2cSda);
  Wire.setSCL(kPinI2cScl);
  Wire.begin();
#else
  Wire.begin(kPinI2cSda, kPinI2cScl);
#endif
  if (!display.begin(SSD1306_SWITCHCAPVCC, kOledAddress)) {
    Serial.print("SSD1306 init failed - check SDA=");
    Serial.print(kPinI2cSda);
    Serial.print(" / SCL=");
    Serial.println(kPinI2cScl);
    for (;;) {
      delay(1000);
    }
  }

  display.clearDisplay();
  display.display();

  Serial.println("tamagnocchi ready");
  render();
}

void loop() {
  const uint32_t now = millis();
  static uint32_t lastTickMs = 0;
  static uint32_t lastDrawMs = 0;
#if defined(ARDUINO_ARCH_RP2040)
  static uint32_t lastTelemetryMs = 0;
  while (Serial1.available() > 0) {
    if (linkDecoder.push(static_cast<uint8_t>(Serial1.read()))) {
      handleLinkFrame(linkDecoder);
    }
  }
#endif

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

#if defined(ARDUINO_ARCH_RP2040)
  if (now - lastTelemetryMs >= kTelemetryMs) {
    lastTelemetryMs = now;
    sendPetState();
  }
#endif

  if (now - lastDrawMs >= kDrawMs) {
    render();
    lastDrawMs = now;
  }
}
