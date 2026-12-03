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
// This stick reads lower on the Y axis when pushed away, so flip it here and
// keep "y positive = pushed away" everywhere else.
constexpr bool kInvertY = true;
constexpr uint16_t kAdcMax = 4095;
constexpr uint16_t kDeadZone = 250;  // +- around centre, pots are noisy
constexpr uint32_t kReportMs = 100;
constexpr uint32_t kWiringMs = 5000;
constexpr uint8_t kPinAssist = 15;  // GP15 = physical pin 20: a 3.3 V source for the stick
constexpr uint8_t kPinLed = 25;     // onboard LED: proof the chip is running
constexpr uint32_t kLedMs = 500;
constexpr uint32_t kDrawMs = 33;     // ~30 fps
// Geometry follows whatever rotation is active, so kRotation can be changed
// (or cycled with the joystick button) without touching the drawing code.
uint16_t scrW = 128, scrH = 160;
int16_t scrCx = 64, scrCy = 97;
uint8_t rotation = 0;

Adafruit_ST7735 tft(kPinTftCs, kPinTftDc, kPinTftRst);
uint32_t lastReport = 0;
uint32_t lastWiring = 0;
uint32_t lastLed = 0;
bool ledOn = false;

uint32_t lastDraw = 0;
int16_t dotX = 0, dotY = 0;
bool dotPressed = false, dotSeen = false, wasPressed = false;

struct Stick {
  uint16_t rawX = 0;
  uint16_t rawY = 0;
  bool pressed = false;
  int16_t x = 0;  // -100..100 after dead zone
  int16_t y = 0;
};

// A floating ADC pin follows the internal pull-up or pull-down; a real
// potentiometer (10 k, so a few k of source impedance) barely moves. That
// difference is what tells "not wired" apart from "wired but off-centre".
uint16_t readAvg(uint8_t pin) {
  uint32_t sum = 0;
  for (int i = 0; i < 24; ++i) {
    sum += analogRead(pin);
    delay(2);
  }
  return static_cast<uint16_t>(sum / 24);
}

struct AxisVerdict {
  uint16_t down, up, swing;
  const char* state;
};

AxisVerdict checkAxis(uint8_t pin) {
  pinMode(pin, INPUT_PULLDOWN);
  delay(5);
  const uint16_t down = readAvg(pin);
  pinMode(pin, INPUT_PULLUP);
  delay(5);
  const uint16_t up = readAvg(pin);
  pinMode(pin, INPUT);
  const uint16_t swing = up > down ? up - down : down - up;
  const char* state = "connected";
  if (swing > 3000) state = "FLOATING";
  else if (up < 900) state = "dead 3V3";
  else if (up > 3900 && down > 3900) state = "stuck at 3V3";
  else if (up < 200 && down < 200) state = "stuck at GND";
  return {down, up, swing, state};
}

void reportAxis(const char* name, uint8_t pin) {
  const AxisVerdict v = checkAxis(pin);
  Serial.printf("[wiring] %s = GP%u: pulled low %4u, pulled high %4u, swing %4u -> %s",
                name, pin, v.down, v.up, v.swing, v.state);
  if (v.swing > 3000) Serial.print(" (no pot on this pad: check the wiper wire and the stick's GND and 3V3)");
  else if (v.swing < 900) Serial.print(" (a pot IS attached, but it sits at the bottom: its supply end is dead. "
                                       "Pin 37 is 3V3_EN, which has only a 100k pull-up and cannot power anything - "
                                       "3V3 is pin 36, the 5th pad from the USB end of the right-hand row)");
  else if (v.state[0] == 'c') Serial.printf(" (about %u of 4095, centre is near 2048)", v.up);
  Serial.println();
}

Stick readStick() {
  Stick s;
  s.rawX = analogRead(kPinJoyX);
  s.rawY = analogRead(kPinJoyY);
  s.pressed = digitalRead(kPinJoySw) == LOW;
  const int centre = kAdcMax / 2;
  int dx = static_cast<int>(s.rawX) - centre;
  int dy = static_cast<int>(s.rawY) - centre;
  if (kInvertY) dy = -dy;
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

constexpr uint16_t kCross = 0x2945;

void drawStatic() {
  tft.fillScreen(ST77XX_BLACK);
  tft.setTextColor(ST77XX_CYAN);
  tft.setTextSize(2);
  tft.setCursor(6, 4);
  tft.print(F("TAMAGNOCCHI"));
  tft.setTextSize(1);
  tft.setTextColor(ST77XX_WHITE);
  tft.setCursor(6, 26);
  tft.print(F("pico + joystick test"));
  tft.drawRect(4, 40, scrW - 8, scrH - 46, ST77XX_WHITE);
  tft.drawFastVLine(scrCx, 41, scrH - 48, kCross);
  tft.drawFastHLine(4, scrCy, scrW - 8, kCross);
}

// Erase only the dot's own square and put back whatever it covered, so the
// screen is never cleared while it is being looked at.
void eraseDot(int16_t x, int16_t y) {
  const int16_t x0 = x - 8, y0 = y - 8;
  tft.fillRect(x0, y0, 16, 16, ST77XX_BLACK);
  if (scrCx >= x0 && scrCx < x0 + 16) tft.drawFastVLine(scrCx, y0, 16, kCross);
  if (scrCy >= y0 && scrCy < y0 + 16) tft.drawFastHLine(x0, scrCy, 16, kCross);
}

void drawDot(int16_t x, int16_t y, bool pressed) {
  if (pressed) {
    tft.fillCircle(x, y, 6, ST77XX_YELLOW);
  } else {
    tft.drawCircle(x, y, 6, ST77XX_GREEN);
    tft.drawPixel(x, y, ST77XX_GREEN);
  }
}

}  // namespace

void applyRotation();

void setup() {
  Serial.begin(115200);
  delay(600);
  pinMode(kPinTftBlk, OUTPUT);
  digitalWrite(kPinTftBlk, HIGH);  // backlight on
  pinMode(kPinJoySw, INPUT_PULLUP);
  pinMode(kPinLed, OUTPUT);
  pinMode(kPinAssist, OUTPUT);
  digitalWrite(kPinAssist, HIGH);

  Serial.println();
  Serial.println("tamagnocchi pico screen test");
  Serial.println("TFT on SPI0: SCL=GP18 SDA=GP19 CS=GP17 DC=GP16 RES=GP20 BLK=GP21");
  Serial.println("stick: VRx=GP26 VRy=GP27 SW=GP22 (active low)");

  analogReadResolution(12);
  const uint16_t vsysRaw = analogRead(29);  // ADC3 is VSYS through a 3:1 divider
  const uint32_t vsysMv = static_cast<uint32_t>(vsysRaw) * 3300UL * 3UL / 4095UL;
  Serial.printf("[power] VSYS reads %u counts = %lu mV, so the board is powered\n",
                vsysRaw, static_cast<unsigned long>(vsysMv));
  Serial.println("[led] the onboard LED on GP25 blinks twice a second: if it blinks, "
                 "the chip is running even if a pin measures nothing");
  Serial.println("[assist] GP15 (physical pin 20) is now a steady 3.3 V. If the stick's "
                 "+5V wire will not read 3.3 V on pin 36, move that one wire here instead: "
                 "the axes must then swing 0..4095 and the pots are proven good.");

  Serial.println("[wiring] checking the two axes...");
  reportAxis("VRx", kPinJoyX);
  reportAxis("VRy", kPinJoyY);
  pinMode(kPinJoySw, INPUT_PULLUP);
  Serial.printf("[wiring] SW = GP%u: %s\n", kPinJoySw,
                digitalRead(kPinJoySw) == LOW ? "LOW at rest - pressed, or stuck to GND"
                                             : "high at rest - fine");

  tft.initR(INITR_BLACKTAB);  // 1.8" 128x160 red module
  colourTest();
  applyRotation();
  Serial.println("[screen] press the stick button to cycle rotation 0-3 and keep the one you like");
  Serial.println("if the colour test was anything but red/green/blue/white,");
  Serial.println("try INITR_GREENTAB or setRotation(1) in src/pico_screen/main.cpp");
}

void applyRotation() {
  tft.setRotation(rotation);
  scrW = tft.width();
  scrH = tft.height();
  scrCx = scrW / 2;
  scrCy = static_cast<int16_t>((scrH - 46) / 2 + 40);
  drawStatic();
  dotSeen = false;
  Serial.printf("[screen] rotation %u: %ux%u (press the stick to cycle)\n",
                rotation, scrW, scrH);
}

void loop() {
  const Stick s = readStick();

  if (Serial.availableForWrite() >= 96 && millis() - lastReport >= kReportMs) {
    lastReport = millis();
    Serial.printf("VRx=%4u VRy=%4u SW=%d  x=%4d y=%4d\n", s.rawX, s.rawY,
                  s.pressed ? 1 : 0, s.x, s.y);
  }

  if (millis() - lastLed >= kLedMs) {
    lastLed = millis();
    ledOn = !ledOn;
    digitalWrite(kPinLed, ledOn ? HIGH : LOW);
  }

  if (millis() - lastWiring >= kWiringMs) {
    lastWiring = millis();
    if (Serial.availableForWrite() >= 160) {
      const AxisVerdict vx = checkAxis(kPinJoyX);
      const AxisVerdict vy = checkAxis(kPinJoyY);
      const uint16_t vsysRaw = analogRead(29);
      const uint32_t vsysMv = static_cast<uint32_t>(vsysRaw) * 3300UL * 3UL / 4095UL;
      Serial.printf("[wiring] VSYS %lu mV | VRx low %4u high %4u swing %4u %-13s | "
                    "VRy low %4u high %4u swing %4u %-13s | SW %s | GP15 %s\n",
                    static_cast<unsigned long>(vsysMv),
                    vx.down, vx.up, vx.swing, vx.state,
                    vy.down, vy.up, vy.swing, vy.state,
                    digitalRead(kPinJoySw) == LOW ? "LOW" : "high",
                    "3.3V");
    }
  }

  if (s.pressed && !wasPressed) {
    rotation = (rotation + 1) & 3;
    applyRotation();
  }
  wasPressed = s.pressed;

  if (millis() - lastDraw >= kDrawMs) {
    lastDraw = millis();
    const int16_t px = constrain(scrCx + s.x * (scrW / 2 - 20) / 100, 14, scrW - 14);
    const int16_t py = constrain(scrCy - s.y * (scrH / 2 - 34) / 100, 50, scrH - 16);
    if (px != dotX || py != dotY || s.pressed != dotPressed) {
      if (dotSeen) eraseDot(dotX, dotY);
      drawDot(px, py, s.pressed);
      dotX = px; dotY = py; dotPressed = s.pressed; dotSeen = true;
    }
  }
}
