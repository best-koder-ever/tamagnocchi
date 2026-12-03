// Pico screen test: 1.8" ST7735 TFT + KY-023 joystick.
//
// Wiring (see docs/pico-tft-joystick.svg):
//   TFT  VCC -> 3V3    GND -> GND
//        SCL -> GP18   SDA -> GP19   CS -> GP17
//        DC  -> GP16   RES -> GP20   BLK -> GP21
//   STICK GND -> GND   +5V -> 3V3    VRx -> GP26   VRy -> GP27   SW -> GP22
#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
#include <Arduino.h>
#include <SPI.h>

namespace {

constexpr uint8_t kPinTftCs = 17;
constexpr uint8_t kPinTftDc = 16;
constexpr uint8_t kPinTftRst = 20;
constexpr uint8_t kPinTftBlk = 21;
constexpr uint8_t kPinJoyX = 26;  // ADC0
constexpr uint8_t kPinJoyY = 27;  // ADC1
constexpr uint8_t kPinJoySw = 22;
constexpr uint16_t kWidth = 128;
constexpr uint16_t kHeight = 160;
constexpr uint16_t kAdcMax = 4095;
constexpr uint16_t kDeadZone = 250;  // +- around centre, pots are noisy
constexpr uint32_t kReportMs = 100;
constexpr uint32_t kDrawMs = 33;     // ~30 fps

Adafruit_ST7735 tft(kPinTftCs, kPinTftDc, kPinTftRst);
uint32_t lastReport = 0;
uint32_t lastDraw = 0;

struct Stick {
  uint16_t rawX = 0;
  uint16_t rawY = 0;
  bool pressed = false;
  int16_t x = 0;  // -100..100 after dead zone
  int16_t y = 0;
};

Stick readStick() {
  Stick s;
  s.rawX = analogRead(kPinJoyX);
  s.rawY = analogRead(kPinJoyY);
  s.pressed = digitalRead(kPinJoySw) == LOW;
  const int centre = kAdcMax / 2;
  int dx = static_cast<int>(s.rawX) - centre;
  int dy = static_cast<int>(s.rawY) - centre;
  if (abs(dx) < kDeadZone) dx = 0;
  if (abs(dy) < kDeadZone) dy = 0;
  s.x = static_cast<int16_t>(constrain(dx * 100 / (centre - kDeadZone), -100, 100));
  s.y = static_cast<int16_t>(constrain(dy * 100 / (centre - kDeadZone), -100, 100));
  return s;
}

void colourTest() {
  const uint16_t colours[] = {ST77XX_RED, ST77XX_GREEN, ST77XX_BLUE, ST77XX_WHITE};
  const char* names[] = {"red", "green", "blue", "white"};
  for (uint8_t i = 0; i < 4; ++i) {
    tft.fillScreen(colours[i]);
    Serial.printf("colour test: %s\n", names[i]);
    delay(450);
  }
  tft.fillScreen(ST77XX_BLACK);
}

void drawUi(const Stick& s) {
  tft.fillScreen(ST77XX_BLACK);
  tft.setTextColor(ST77XX_CYAN);
  tft.setTextSize(2);
  tft.setCursor(6, 4);
  tft.print(F("TAMAGNOCHI"));
  tft.setTextSize(1);
  tft.setTextColor(ST77XX_WHITE);
  tft.setCursor(6, 26);
  tft.print(F("pico + joystick test"));

  // frame and crosshair
  tft.drawRect(4, 40, kWidth - 8, kHeight - 46, ST77XX_WHITE);
  const int16_t cx = (kWidth - 8) / 2 + 4;
  const int16_t cy = (kHeight - 46) / 2 + 40;
  tft.drawFastVLine(cx, 41, kHeight - 48, 0x2945);
  tft.drawFastHLine(4, cy, kWidth - 8, 0x2945);

  const int16_t px = constrain(cx + s.x * (kWidth / 2 - 10) / 100, 6, kWidth - 8);
  const int16_t py = constrain(cy - s.y * (kHeight / 2 - 26) / 100, 42, kHeight - 8);
  if (s.pressed) {
    tft.fillCircle(px, py, 6, ST77XX_YELLOW);
  } else {
    tft.drawCircle(px, py, 6, ST77XX_GREEN);
    tft.drawPixel(px, py, ST77XX_GREEN);
  }
}

}  // namespace

void setup() {
  Serial.begin(115200);
  delay(600);
  pinMode(kPinTftBlk, OUTPUT);
  digitalWrite(kPinTftBlk, HIGH);  // backlight on
  pinMode(kPinJoySw, INPUT_PULLUP);

  Serial.println();
  Serial.println("tamagnochi pico screen test");
  Serial.println("TFT on SPI0: SCL=GP18 SDA=GP19 CS=GP17 DC=GP16 RES=GP20 BLK=GP21");
  Serial.println("stick: VRx=GP26 VRy=GP27 SW=GP22 (active low)");

  tft.initR(INITR_BLACKTAB);  // 1.8" 128x160 red module
  tft.setRotation(0);
  Serial.printf("tft: %dx%d\n", tft.width(), tft.height());
  colourTest();
  Serial.println("if the colour test was anything but red/green/blue/white,");
  Serial.println("try INITR_GREENTAB or setRotation(1) in src/pico_screen/main.cpp");
}

void loop() {
  const Stick s = readStick();
  if (millis() - lastReport >= kReportMs) {
    lastReport = millis();
    Serial.printf("VRx=%4u VRy=%4u SW=%d  x=%4d y=%4d\n", s.rawX, s.rawY,
                  s.pressed ? 1 : 0, s.x, s.y);
  }
  if (millis() - lastDraw >= kDrawMs) {
    lastDraw = millis();
    drawUi(s);
  }
}
