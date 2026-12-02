// Screen bring-up: find an I2C OLED, then draw a hello-world card so a freshly
// wired display can be confirmed by eye and by the serial log.
//
// Wiring (4 wires, 3.3 V only):
//   OLED VCC -> 3V3      OLED GND -> GND
//   OLED SDA -> GPIO4    OLED SCL -> GPIO5
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Arduino.h>
#include <Wire.h>

#include "hello_card.h"

namespace {

constexpr uint8_t kAddrPrimary = 0x3C;  // usual SSD1306 address
constexpr uint8_t kAddrAlternate = 0x3D;
constexpr uint32_t kI2cHz = 400000;
constexpr uint32_t kBlinkMs = 3000;
constexpr uint32_t kHeartbeatMs = 5000;
constexpr uint32_t kRetryMs = 5000;

Adafruit_SSD1306 oledTall(tama::kPanelW, 64, &Wire, -1);
Adafruit_SSD1306 oledShort(tama::kPanelW, 32, &Wire, -1);

struct Bus {
  uint8_t sda;
  uint8_t scl;
  const char *label;  // serial log
  const char *pins;   // compact form that fits on the display
};

// The swapped entry costs nothing and rescues the very common SDA/SCL mix-up.
constexpr Bus kBuses[] = {
    {4, 5, "SDA=4 SCL=5", "SDA4/5"},
    {5, 4, "SDA=5 SCL=4 swapped", "SDA5/4"},
};

Adafruit_SSD1306 *panel = nullptr;
const char *activeBus = "";
const char *activePins = kBuses[0].pins;
uint8_t activeAddr = 0;
uint32_t lastBlinkMs = 0;
uint32_t lastBeatMs = 0;
uint32_t frames = 0;
bool blink = false;

bool probe(uint8_t addr) {
  Wire.beginTransmission(addr);
  return Wire.endTransmission() == 0;
}

void beginBus(const Bus &bus) {
  Wire.end();
  Wire.begin(bus.sda, bus.scl, kI2cHz);
  Wire.setTimeOut(50);
}

void printScan(const Bus &bus) {
  Serial.printf("scan %-20s :", bus.label);
  uint8_t count = 0;
  for (uint8_t addr = 0x08; addr <= 0x77; ++addr) {
    if (probe(addr)) {
      Serial.printf(" 0x%02X", addr);
      ++count;
    }
  }
  if (count == 0) {
    Serial.print(" nothing answered");
  }
  Serial.println();
}

void drawCard() {
  if (panel == nullptr) {
    return;
  }
  tama::drawHelloCard(*panel, tama::CardInfo{activeAddr, activePins}, blink);
  panel->display();
  ++frames;
}

// Returns true once a panel has been initialised and drawn.
bool tryInit(uint8_t addr) {
  if (oledTall.begin(SSD1306_SWITCHCAPVCC, addr, true, false)) {
    panel = &oledTall;
  } else if (oledShort.begin(SSD1306_SWITCHCAPVCC, addr, true, false)) {
    panel = &oledShort;
  } else {
    Serial.printf("0x%02X answered but SSD1306 init failed", addr);
    Serial.println(" (SH1106 clone? try the Adafruit SH110X library)");
    return false;
  }
  Serial.printf("SSD1306 %dx%d ready at 0x%02X on %s\n", panel->width(),
                panel->height(), addr, activeBus);
  drawCard();
  return true;
}

// verbose=false keeps the retry path quiet so a missing screen does not spam.
void discover(bool verbose) {
  for (const Bus &bus : kBuses) {
    beginBus(bus);
    if (verbose) {
      printScan(bus);
    }
    activeBus = bus.label;
    activePins = bus.pins;
    for (uint8_t addr : {kAddrPrimary, kAddrAlternate}) {
      if (!probe(addr)) {
        continue;
      }
      activeAddr = addr;
      if (tryInit(addr)) {
        return;
      }
      panel = nullptr;
    }
  }
  beginBus(kBuses[0]);
  if (verbose) {
    Serial.println("no OLED found. check 3V3+GND, SDA/SCL not swapped, module is 3.3 V");
  }
}

}  // namespace

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println();
  Serial.println("tamagnochi screen test - 4 wires: VCC->3V3 GND->GND SDA->4 SCL->5");
  discover(true);
}

void loop() {
  if (panel == nullptr) {
    static uint32_t nextTry = 0;
    if (millis() >= nextTry) {
      discover(false);
      nextTry = millis() + kRetryMs;
      if (panel == nullptr) {
        Serial.println("still no OLED on SDA=4/SCL=5 - waiting, retrying every 5s");
      }
    }
    return;
  }
  const uint32_t now = millis();
  if (now - lastBlinkMs >= kBlinkMs) {
    lastBlinkMs = now;
    blink = !blink;
    drawCard();
  }
  if (now - lastBeatMs >= kHeartbeatMs) {
    lastBeatMs = now;
    Serial.printf("alive frames=%lu up=%lums %dx%d 0x%02X %s\n",
                  static_cast<unsigned long>(frames),
                  static_cast<unsigned long>(now), panel->width(),
                  panel->height(), activeAddr, activeBus);
  }
}
