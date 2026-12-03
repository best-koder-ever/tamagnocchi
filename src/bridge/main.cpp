// ESP32-S3 bridge: gives the Pico the things it cannot do alone —
// Wi-Fi time sync, logging and (later) a USB/BLE gamepad host.
//
// UART link to the Pico: GPIO18 = RX, GPIO17 = TX, 921600 8N1.
// Frame format lives in include/protocol.h.
#include <Arduino.h>
#include <WiFi.h>
#include <time.h>

#include "audio.h"
#include "protocol.h"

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
// I2S to a MAX98357A class-D amp. Free on the SuperMini (1-13 minus I2C 5/6).
constexpr uint8_t kPinAudioBclk = 9;
constexpr uint8_t kPinAudioLrc = 10;
constexpr uint8_t kPinAudioDin = 8;
constexpr uint32_t kLinkBaud = 921600;
constexpr uint32_t kTimeIntervalMs = 60000;
constexpr uint32_t kReconnectIntervalMs = 30000;
constexpr long kPlausibleEpoch = 1600000000L;

tama::proto::Decoder decoder;
uint8_t txSeq = 0;
uint32_t lastTimeSentMs = 0;
uint32_t lastReconnectMs = 0;
uint32_t petFrames = 0;

void sendHello() {
  uint8_t frame[tama::proto::kMaxFrame];
  tama::proto::Hello hello;
  hello.capabilities = 0x0001;  // Wi-Fi + time source
  const size_t length =
      tama::proto::encodeHello(hello, txSeq++, frame, sizeof(frame));
  if (length > 0) Serial1.write(frame, length);
}

void sendTime() {
  const time_t now = time(nullptr);
  if (static_cast<long>(now) < kPlausibleEpoch) return;

  uint8_t frame[tama::proto::kMaxFrame];
  const size_t length = tama::proto::encodeTime(
      static_cast<uint32_t>(now), txSeq++, frame, sizeof(frame));
  if (length > 0) {
    Serial1.write(frame, length);
    Serial.print("> time ");
    Serial.println(static_cast<unsigned long>(now));
  }
}

void sendAck(uint8_t ackedType, uint8_t ackedSeq) {
  uint8_t frame[tama::proto::kMaxFrame];
  tama::proto::Ack ack;
  ack.ackedType = ackedType;
  ack.ackedSeq = ackedSeq;
  const size_t length =
      tama::proto::encodeAck(ack, txSeq++, frame, sizeof(frame));
  if (length > 0) Serial1.write(frame, length);
}

void handleFrame(const tama::proto::Decoder& frame) {
  switch (frame.type()) {
    case tama::proto::MsgType::Hello:
      Serial.println("link: hello from pico");
      sendHello();
      break;

    case tama::proto::MsgType::PetState: {
      tama::proto::PetState state;
      if (!tama::proto::decodePetState(frame, state)) break;
      ++petFrames;
      Serial.print("pet mood=");
      Serial.print(state.mood);
      Serial.print(" hunger=");
      Serial.print(state.hunger);
      Serial.print(" joy=");
      Serial.print(state.joy);
      Serial.print(" pwr=");
      Serial.print(state.power);
      Serial.print(" hp=");
      Serial.print(state.hp);
      Serial.print(" age=");
      Serial.println(static_cast<unsigned long>(state.ageSeconds));
      break;
    }

    case tama::proto::MsgType::Cmd: {
      tama::proto::Cmd cmd;
      if (!tama::proto::decodeCmd(frame, cmd)) break;
      Serial.print("link: cmd ");
      Serial.print(cmd.id);
      Serial.print(" param ");
      Serial.println(cmd.param);
      if (cmd.id == tama::audio::kCmdPlaySfx) {
        Serial.printf("audio: play %d -> %s\n", cmd.param,
                      tama::audio::play(static_cast<uint8_t>(cmd.param)) ? "ok"
                                                                         : "unavailable");
      }
      sendAck(static_cast<uint8_t>(tama::proto::MsgType::Cmd), frame.seq());
      break;
    }

    default:
      break;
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
    Serial.print("Wi-Fi connected, ip=");
    Serial.println(WiFi.localIP());
    configTime(0, 0, "pool.ntp.org", "time.google.com");
  } else {
    Serial.println("Wi-Fi failed - offline mode, will retry");
  }
}

}  // namespace

void setup() {
  Serial.begin(115200);
  Serial1.begin(kLinkBaud, SERIAL_8N1, kPinLinkRx, kPinLinkTx);

  if (tama::audio::begin(kPinAudioBclk, kPinAudioLrc, kPinAudioDin)) {
    Serial.println("audio: i2s ready (BCLK=9 LRC=10 DIN=8)");
    tama::audio::setVolume(70);
  } else {
    Serial.println("audio: no amp detected, continuing without sound");
  }

  connectWifi();
  sendHello();

  Serial.println("tamagnocchi bridge ready");
}

void loop() {
  while (Serial1.available() > 0) {
    if (decoder.push(static_cast<uint8_t>(Serial1.read()))) {
      handleFrame(decoder);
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
