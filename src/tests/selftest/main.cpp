// Board self-test: proves the toolchain, USB serial and GPIO work before any
// display or sensor is connected. Blinks GPIO2 and prints chip information.
#include <Arduino.h>

namespace {
uint32_t counter = 0;
}

void setup() {
  Serial.begin(115200);
  delay(1200);

  Serial.println();
  Serial.println("========================");
  Serial.println(" tamagnocchi board test");
  Serial.println("========================");
  Serial.print("chip      : ");
  Serial.println(ESP.getChipModel());
  Serial.print("revision  : ");
  Serial.println(ESP.getChipRevision());
  Serial.print("cores     : ");
  Serial.println(ESP.getChipCores());
  Serial.print("cpu MHz   : ");
  Serial.println(getCpuFrequencyMhz());
  Serial.print("flash KB  : ");
  Serial.println(ESP.getFlashChipSize() / 1024);
  Serial.print("heap KB   : ");
  Serial.println(ESP.getFreeHeap() / 1024);
  Serial.print("psram KB  : ");
  Serial.println(ESP.getPsramSize() / 1024);
  Serial.println("------------------------");
  Serial.println("toggling GPIO2 every 500 ms");
  Serial.println();

  pinMode(2, OUTPUT);
}

void loop() {
  digitalWrite(2, !digitalRead(2));

  Serial.print("hello tamagnocchi #");
  Serial.print(counter++);
  Serial.print("  up=");
  Serial.print(millis());
  Serial.println(" ms");

  delay(500);
}
