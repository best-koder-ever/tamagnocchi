// ESP32-S3 bridge: gives the Pico the things it cannot do alone —
// Wi-Fi time sync, logging and (later) a USB/BLE gamepad host.
//
// UART link to the Pico: GPIO18 = RX, GPIO17 = TX, 460800 8N1.
#include <Arduino.h>
#include <WiFi.h>
#include <time.h>

#include <cstring>

#include "link.h"

#if defined(__has_include)
#if __has_include("secrets.h")
#include "secrets.h"
#endif
#endif

#ifndef TAMA_WIFI_SSID
#define TAMA_WIFI_SSID ""
#define TAMA_WIFI_PASSWORD ""
#endif

namespace {

constexpr uint8_t kPinLinkRx = 18;
constexpr uint8_t kPinLinkTx = 17;
constexpr uint32_t kLinkBaud = 460800;
constexpr uint32_t kTimeIntervalMs = 60000;
constexpr uint32_t kReconnectIntervalMs = 30000;
constexpr long kPlausibleEpoch = 1600000000L;

tama::link::Reader reader;
uint32_t lastTimeSentMs = 0;
uint32_t lastReconnectMs = 0;

void sendPayload(const char* payload) {
  char frame[tama::link::kMaxFrame];
  const size_t length = tama::link::buildFrame(payload, frame, sizeof(frame));
  if (length > 0) {
    Serial1.write(frame, length);
  }
}

void sendTime() {
  const time_t now = time(nullptr);
  if (static_cast<long>(now) < kPlausibleEpoch) return;

  char payload[32];
  if (tama::link::formatTime(static_cast<long>(now), payload,
                             sizeof(payload)) > 0) {
    sendPayload(payload);
    Serial.printf("> %s\n", payload);
  }
}

void connectWifi() {
  if (TAMA_WIFI_SSID[0] == '\0') {
    Serial.println("no credentials in src/bridge/secrets.h - offline mode");
    return;
  }

  WiFi.mode(WIFI_STA);
  WiFi.begin(TAMA_WIFI_SSID, TAMA_WIFI_PASSWORD);

  const uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) {
    delay(100);
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("Wi-Fi connected, ip=%s\n",
                  WiFi.localIP().toString().c_str());
    configTime(0, 0, "pool.ntp.org", "time.google.com");
  } else {
    Serial.println("Wi-Fi failed - offline mode, will retry");
  }
}

void handleLine(const char* payload) {
  Serial.printf("< %s\n", payload);

  long values[6];
  if (tama::link::parseInts(payload, "PET", values, 6) == 6) {
    Serial.printf("pet mood=%ld hunger=%ld joy=%ld pwr=%ld hp=%ld age=%lds\n",
                  values[0], values[1], values[2], values[3], values[4],
                  values[5]);
    return;
  }

  if (strcmp(payload, "PING") == 0) {
    sendPayload("PONG");
  }
}

}  // namespace

void setup() {
  Serial.begin(115200);
  Serial1.begin(kLinkBaud, SERIAL_8N1, kPinLinkRx, kPinLinkTx);

  connectWifi();
  sendPayload("PING");

  Serial.println("tamagnochi bridge ready");
}

void loop() {
  while (Serial1.available() > 0) {
    if (reader.push(static_cast<char>(Serial1.read()))) {
      handleLine(reader.payload());
    }
  }

  const uint32_t now = millis();

  if (now - lastTimeSentMs >= kTimeIntervalMs) {
    lastTimeSentMs = now;
    sendTime();
  }

  if (WiFi.status() != WL_CONNECTED && TAMA_WIFI_SSID[0] != '\0' &&
      now - lastReconnectMs >= kReconnectIntervalMs) {
    lastReconnectMs = now;
    WiFi.reconnect();
  }
}
