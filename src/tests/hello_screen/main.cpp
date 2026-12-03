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

// Verified on this board: the panel answers on SDA=GPIO5, SCL=GPIO6. 4/5 is
// kept because a matching clone may really route I2C there; a full pin sweep
// runs at boot if none of these work.
constexpr Bus kBuses[] = {
    {5, 6, "SDA=5 SCL=6", "SDA5/6"},
    {6, 5, "SDA=6 SCL=5 swapped", "SDA6/5"},
    {4, 5, "SDA=4 SCL=5", "SDA4/5"},
    {5, 4, "SDA=5 SCL=4 swapped", "SDA5/4"},
};

Adafruit_SSD1306 *panel = nullptr;
char activeBus[40] = "SDA=5 SCL=6";
char activePins[16] = "SDA5/6";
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

// Reports whether the module's own pull-ups are holding the bus high. A silent
// bus that reads high has a live module; a bare bus that floats does not.
void reportLevels(uint8_t sda, uint8_t scl) {
  Wire.end();
  pinMode(sda, INPUT);
  pinMode(scl, INPUT);
  delay(5);
  const int bareSda = digitalRead(sda);
  const int bareScl = digitalRead(scl);
  pinMode(sda, INPUT_PULLUP);
  pinMode(scl, INPUT_PULLUP);
  delay(5);
  const int pullSda = digitalRead(sda);
  const int pullScl = digitalRead(scl);

  Serial.printf("idle levels: SDA bare=%d pull-up=%d | SCL bare=%d pull-up=%d\n",
                bareSda, pullSda, bareScl, pullScl);
  if (bareSda && bareScl) {
    Serial.println("  -> external pull-ups seen: the module has power and is connected");
  } else {
    Serial.println("  -> no external pull-up: module unpowered, or SDA/SCL not reaching it");
  }
  if (!pullSda) {
    Serial.println("  -> SDA held LOW even with a pull-up: short to GND, or wrong pad");
  }
  if (!pullScl) {
    Serial.println("  -> SCL held LOW even with a pull-up: short to GND, or wrong pad");
  }
  pinMode(sda, INPUT);
  pinMode(scl, INPUT);
}

void reportError(uint8_t addr) {
  Wire.beginTransmission(addr);
  const uint8_t err = Wire.endTransmission();
  const char *why = err == 0   ? "ACK"
                    : err == 2 ? "address NACK - nothing at this address"
                    : err == 3 ? "data NACK"
                    : err == 5 ? "timeout - bus held low?"
                               : "other error";
  Serial.printf("  probe 0x%02X -> error %u (%s)\n", addr, err, why);
}

// Last resort: try every ordered pin pair once at boot. Rescues a clone whose
// pads are labelled differently from the board they were designed after.
bool sweep(uint8_t &foundSda, uint8_t &foundScl, uint8_t &foundAddr) {
  constexpr uint8_t kCandidates[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13};
  Serial.println("sweeping every pin pair for an ACK ...");
  uint16_t pairs = 0;
  for (uint8_t sda : kCandidates) {
    for (uint8_t scl : kCandidates) {
      if (sda == scl) {
        continue;
      }
      ++pairs;
      Wire.end();
      Wire.begin(sda, scl, 100000);
      Wire.setTimeOut(5);
      for (uint8_t addr : {kAddrPrimary, kAddrAlternate}) {
        if (probe(addr)) {
          foundSda = sda;
          foundScl = scl;
          foundAddr = addr;
          Serial.printf("  FOUND 0x%02X on SDA=GPIO%u SCL=GPIO%u\n", addr, sda, scl);
          return true;
        }
      }
    }
  }
  Serial.printf("  %u pin pairs tried, nothing acknowledged\n", pairs);
  Wire.end();
  return false;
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
    snprintf(activeBus, sizeof activeBus, "%s", bus.label);
    snprintf(activePins, sizeof activePins, "%s", bus.pins);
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
  if (!verbose) {
    return;
  }

  Serial.println("no ACK on any known pair - diagnosing:");
  reportLevels(kBuses[0].sda, kBuses[0].scl);
  beginBus(kBuses[0]);
  reportError(kAddrPrimary);
  reportError(kAddrAlternate);

  uint8_t sda = 0, scl = 0, addr = 0;
  if (sweep(sda, scl, addr)) {
    snprintf(activeBus, sizeof activeBus, "SDA=%u SCL=%u", sda, scl);
    snprintf(activePins, sizeof activePins, "SDA%u/%u", sda, scl);
    activeAddr = addr;
    if (tryInit(addr)) {
      Serial.printf("-> rewire to SDA=GPIO%u SCL=GPIO%u for a stable hookup\n", sda, scl);
      return;
    }
    panel = nullptr;
  }
  beginBus(kBuses[0]);
  Serial.println("if the sweep found nothing: check the module is powered (VCC on 3V3,");
  Serial.println("not 5V), that GND is shared, and that the data wires are seated.");
}

}  // namespace

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println();
  Serial.println("tamagnocchi screen test - 4 wires: VCC->3V3 GND->GND SDA->5 SCL->6");
  Serial.println("(if nothing answers it will diagnose the bus and sweep every pin)");
  discover(true);
}

void loop() {
  if (panel == nullptr) {
    static uint32_t nextTry = 0;
    if (millis() >= nextTry) {
      discover(false);
      nextTry = millis() + kRetryMs;
      if (panel == nullptr) {
        Serial.println("still no OLED - waiting, retrying every 5s");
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
