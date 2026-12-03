// Pico bring-up: proves the board, the toolchain and USB serial all work.
#include <Arduino.h>

#ifndef LED_BUILTIN
#define LED_BUILTIN 25
#endif

namespace {
constexpr uint32_t kBlinkMs = 250;
uint32_t ticks = 0;
uint32_t frames = 0;
}

// The USB device and the host's udev rules need a moment, so the banner is
// repeated: a bring-up tool should be readable whenever you attach, not only in
// the first 600 ms after a reset.
void printBanner() {
  Serial.println();
  Serial.println("tamagnocchi pico test");
  Serial.printf("cpu: %lu Hz, arduino core %d.%d.%d\n",
                static_cast<unsigned long>(F_CPU), ARDUINO / 10000,
                (ARDUINO / 100) % 100, ARDUINO % 100);
  Serial.printf("led: GP%d, blink every %lu ms\n", LED_BUILTIN,
                static_cast<unsigned long>(kBlinkMs));
}

void setup() {
  Serial.begin(115200);
  delay(600);
  pinMode(LED_BUILTIN, OUTPUT);
  printBanner();
}

void loop() {
  static bool on = false;
  if (millis() - ticks >= kBlinkMs) {
    ticks = millis();
    on = !on;
    digitalWrite(LED_BUILTIN, on ? HIGH : LOW);
  }
  static uint32_t lastBanner = 0;
  if (millis() - lastBanner >= 10000) {
    lastBanner = millis();
    printBanner();
  }
  if (millis() % 2000 < 2) {
    static uint32_t lastPrint = 0;
    if (millis() - lastPrint > 500) {
      lastPrint = millis();
      Serial.printf("alive #%lu up=%lu ms led=%d\n",
                    static_cast<unsigned long>(++frames),
                    static_cast<unsigned long>(millis()), on ? 1 : 0);
    }
  }
}
