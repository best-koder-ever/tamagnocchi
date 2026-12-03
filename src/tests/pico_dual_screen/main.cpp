// Two 1.8" KMR-1.8 TFTs on one SPI bus. Proves both chip selects work and
// puts different content on each panel.
//
// Shared bus:  SCK=GP18  SDA=GP19  A0=GP16
// Panel A:     CS=GP17  RESET=GP20
// Panel B:     CS=GP21  RESET=GP28
// Stick:       VRx=GP26  VRy=GP27  SW=GP22
// Wiring: docs/wiring/wiring-pico-tft.svg and -b.svg
#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
#include <Arduino.h>
#include <SPI.h>

namespace {

constexpr uint8_t kCsA = 17, kRstA = 20;
constexpr uint8_t kCsB = 21, kRstB = 28;
constexpr uint8_t kDc = 16;
constexpr uint8_t kJoyX = 26, kJoyY = 27, kJoySw = 22, kLed = 25;
constexpr uint16_t kAdcMax = 4095, kDead = 250;
constexpr uint32_t kDrawMs = 33, kReportMs = 250, kLedMs = 500;

Adafruit_ST7735 pa(kCsA, kDc, kRstA);
Adafruit_ST7735 pb(kCsB, kDc, kRstB);

uint32_t lastDraw = 0, lastReport = 0, lastLed = 0;
bool ledOn = false;

int16_t dotX = 0, dotY = 0, dotW = 128, dotH = 160, cx = 64, cy = 97;
bool dotSeen = false;
uint16_t lastRawX = 0xFFFF, lastRawY = 0xFFFF;
int16_t swX = -1;

struct Stick {
  uint16_t rawX, rawY;
  bool pressed;
  int16_t x, y;
};

Stick readStick() {
  Stick s;
  s.rawX = analogRead(kJoyX);
  s.rawY = analogRead(kJoyY);
  s.pressed = digitalRead(kJoySw) == LOW;
  const int centre = kAdcMax / 2;
  int dx = static_cast<int>(s.rawX) - centre;
  int dy = centre - static_cast<int>(s.rawY);  // this stick reads low when pushed away
  if (abs(dx) < kDead) dx = 0;
  if (abs(dy) < kDead) dy = 0;
  s.x = static_cast<int16_t>(constrain(dx * 100 / (centre - kDead), -100, 100));
  s.y = static_cast<int16_t>(constrain(dy * 100 / (centre - kDead), -100, 100));
  return s;
}

// ---- panel A: a dot that follows the stick ----------------------------------
void staticA() {
  pa.fillScreen(ST77XX_BLACK);
  pa.setTextSize(2);
  pa.setTextColor(ST77XX_CYAN);
  pa.setCursor(6, 4);
  pa.print(F("SCREEN A"));
  pa.setTextSize(1);
  pa.setTextColor(ST77XX_WHITE);
  pa.setCursor(6, 26);
  pa.print(F("stick position"));
  pa.drawRect(4, 40, dotW - 8, dotH - 46, ST77XX_WHITE);
  pa.drawFastVLine(cx, 41, dotH - 48, 0x2945);
  pa.drawFastHLine(4, cy, dotW - 8, 0x2945);
  dotSeen = false;
}

void eraseDot() {
  const int16_t x0 = dotX - 8, y0 = dotY - 8;
  pa.fillRect(x0, y0, 16, 16, ST77XX_BLACK);
  if (cx >= x0 && cx < x0 + 16) pa.drawFastVLine(cx, y0, 16, 0x2945);
  if (cy >= y0 && cy < y0 + 16) pa.drawFastHLine(x0, cy, 16, 0x2945);
}

void drawA(const Stick& s) {
  const int16_t px = constrain(cx + s.x * (dotW / 2 - 20) / 100, 14, dotW - 14);
  const int16_t py = constrain(cy - s.y * (dotH / 2 - 34) / 100, 50, dotH - 16);
  if (dotSeen && px == dotX && py == dotY) return;
  if (dotSeen) eraseDot();
  if (s.pressed) {
    pa.fillCircle(px, py, 6, ST77XX_YELLOW);
  } else {
    pa.drawCircle(px, py, 6, ST77XX_GREEN);
    pa.drawPixel(px, py, ST77XX_GREEN);
  }
  dotX = px; dotY = py; dotSeen = true;
}

// ---- panel B: raw axis bars, so the two panels never look alike ------------
void bar(int16_t y, uint16_t value, uint16_t colour) {
  constexpr int16_t kInner = 110;
  const int16_t w = static_cast<int32_t>(value) * kInner / kAdcMax;
  pb.fillRect(9, y + 2, w, 14, colour);
  pb.fillRect(9 + w, y + 2, kInner - w, 14, ST77XX_BLACK);
}

void staticB() {
  pb.fillScreen(ST77XX_BLACK);
  pb.setTextSize(2);
  pb.setTextColor(ST77XX_MAGENTA);
  pb.setCursor(6, 4);
  pb.print(F("SCREEN B"));
  pb.setTextSize(1);
  pb.setTextColor(ST77XX_WHITE);
  pb.setCursor(6, 26);
  pb.print(F("raw axes"));
  pb.setTextColor(ST77XX_WHITE);
  pb.setCursor(8, 46);
  pb.print(F("VRx"));
  pb.drawRect(8, 52, 112, 18, ST77XX_WHITE);
  pb.setCursor(8, 82);
  pb.print(F("VRy"));
  pb.drawRect(8, 88, 112, 18, ST77XX_WHITE);
  pb.setCursor(8, 118);
  pb.print(F("SW"));
  lastRawX = lastRawY = 0xFFFF;
  swX = -1;
}

void drawB(const Stick& s) {
  if (abs(static_cast<int>(s.rawX) - static_cast<int>(lastRawX)) >= 6) {
    bar(52, s.rawX, ST77XX_CYAN);
    lastRawX = s.rawX;
  }
  if (abs(static_cast<int>(s.rawY) - static_cast<int>(lastRawY)) >= 6) {
    bar(88, s.rawY, ST77XX_GREEN);
    lastRawY = s.rawY;
  }
  const int16_t want = s.pressed ? 1 : 0;
  if (want != swX) {
    swX = want;
    pb.fillRect(26, 114, 90, 10, ST77XX_BLACK);
    pb.setTextColor(s.pressed ? ST77XX_YELLOW : ST77XX_WHITE);
    pb.setCursor(26, 118);
    pb.print(s.pressed ? F("pressed") : F("open"));
  }
}

}  // namespace

void setup() {
  Serial.begin(115200);
  delay(600);
  pinMode(kLed, OUTPUT);
  pinMode(kJoySw, INPUT_PULLUP);
  analogReadResolution(12);

  Serial.println();
  Serial.println("tamagnocchi dual screen test");
  Serial.println("[bus] shared: SCK=GP18 SDA=GP19 A0=GP16");
  Serial.println("[bus] panel A: CS=GP17 RESET=GP20   panel B: CS=GP21 RESET=GP28");

  pa.initR(INITR_BLACKTAB);
  pb.initR(INITR_BLACKTAB);
  dotW = pa.width(); dotH = pa.height();
  cx = dotW / 2; cy = (dotH - 46) / 2 + 40;
  Serial.printf("[dual] A %ux%u   B %ux%u\n", pa.width(), pa.height(), pb.width(), pb.height());

  // One panel at a time: if both change together, the two CS lines are joined.
  const uint16_t seqA[] = {ST77XX_RED, ST77XX_GREEN, ST77XX_BLUE, ST77XX_BLACK};
  const uint16_t seqB[] = {ST77XX_BLUE, ST77XX_WHITE, ST77XX_RED, ST77XX_BLACK};
  const char* namesA[] = {"red", "green", "blue", "off"};
  const char* namesB[] = {"blue", "white", "red", "off"};
  for (uint8_t i = 0; i < 4; ++i) {
    pa.fillScreen(seqA[i]);
    Serial.printf("[test] A=%s ...\n", namesA[i]);
    delay(500);
    pb.fillScreen(seqB[i]);
    Serial.printf("[test]        B=%s\n", namesB[i]);
    delay(500);
  }
  Serial.println("[test] only one panel should have changed at a time");

  staticA();
  staticB();
  Serial.println("[run] A follows the stick, B shows the raw axes");
}

void loop() {
  const Stick s = readStick();

  if (millis() - lastLed >= kLedMs) {
    lastLed = millis();
    ledOn = !ledOn;
    digitalWrite(kLed, ledOn ? HIGH : LOW);
  }

  if (millis() - lastDraw >= kDrawMs) {
    lastDraw = millis();
    drawA(s);
    drawB(s);
  }

  if (millis() - lastReport >= kReportMs && Serial.availableForWrite() >= 96) {
    lastReport = millis();
    Serial.printf("A(%d,%d) B raw %4u/%4u SW=%d\n", s.x, s.y, s.rawX, s.rawY,
                  s.pressed ? 1 : 0);
  }
}
