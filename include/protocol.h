// Binary link protocol shared by the Pico (real-time board) and the
// ESP32-S3 (dashboard/radio board). No Arduino dependencies.
//
// Frame:  A5 5A | ver:4 type:4 | seq | len | payload[len] | crc8
//   crc8 is CCITT (poly 0x07, init 0x00) over ver/type, seq, len and payload.
//
// Sized for the plan in docs/architecture.md: PET_STATE at 30 Hz and IMU at
// 100 Hz together use well under 3 KB/s of a 921600 baud link.
#pragma once

#include <cstddef>
#include <cstdint>

namespace tama {
namespace proto {

constexpr uint8_t kSync1 = 0xA5;
constexpr uint8_t kSync2 = 0x5A;
constexpr uint8_t kVersion = 1;
constexpr uint8_t kMaxPayload = 64;
constexpr size_t kMaxFrame = 6 + kMaxPayload;

enum class MsgType : uint8_t {
  Hello = 1,
  PetState = 2,
  Imu = 3,
  Env = 4,
  Time = 5,
  Event = 6,
  Cmd = 7,
  Ack = 8,
};

uint8_t crc8(uint8_t crc, uint8_t data);

// Encodes one frame. Returns the frame length, or 0 if it does not fit.
size_t encode(MsgType type, uint8_t seq, const uint8_t* payload, uint8_t length,
              uint8_t* out, size_t outSize);

class Decoder {
 public:
  // Returns true when a complete, CRC-valid frame is available.
  bool push(uint8_t byte);
  void reset();

  MsgType type() const { return type_; }
  uint8_t seq() const { return seq_; }
  const uint8_t* payload() const { return payload_; }
  uint8_t length() const { return length_; }

 private:
  enum class State : uint8_t { Sync1, Sync2, Header, Payload, Check };

  State state_ = State::Sync1;
  uint8_t header_[3] = {0, 0, 0};
  uint8_t headerIndex_ = 0;
  uint8_t offset_ = 0;
  uint8_t crc_ = 0;
  MsgType type_ = MsgType::Hello;
  uint8_t seq_ = 0;
  uint8_t length_ = 0;
  uint8_t payload_[kMaxPayload] = {0};
};

// ---- typed payloads -------------------------------------------------------

struct Hello {
  uint8_t version = kVersion;
  uint16_t capabilities = 0;
};

struct PetState {
  uint8_t mood = 0;
  uint8_t hunger = 0;
  uint8_t joy = 0;
  uint8_t power = 0;
  uint8_t hp = 0;
  uint8_t flags = 0;
  uint32_t ageSeconds = 0;
};

struct Imu {
  int16_t ax = 0;
  int16_t ay = 0;
  int16_t az = 0;
  int16_t gx = 0;
  int16_t gy = 0;
  int16_t gz = 0;
};

struct Env {
  int16_t temperatureCenti = 0;  // 0.01 degC
  uint16_t humidityDeci = 0;     // 0.1 %
  uint32_t pressurePa = 0;       // Pa
  uint16_t lux = 0;              // lx
};

struct Event {
  uint8_t id = 0;
  int16_t value = 0;
};

struct Cmd {
  uint8_t id = 0;
  int16_t param = 0;
};

struct Ack {
  uint8_t ackedType = 0;
  uint8_t ackedSeq = 0;
};

size_t encodeHello(const Hello& msg, uint8_t seq, uint8_t* out, size_t size);
size_t encodePetState(const PetState& msg, uint8_t seq, uint8_t* out,
                      size_t size);
size_t encodeImu(const Imu& msg, uint8_t seq, uint8_t* out, size_t size);
size_t encodeEnv(const Env& msg, uint8_t seq, uint8_t* out, size_t size);
size_t encodeTime(uint32_t epochSeconds, uint8_t seq, uint8_t* out,
                  size_t size);
size_t encodeEvent(const Event& msg, uint8_t seq, uint8_t* out, size_t size);
size_t encodeCmd(const Cmd& msg, uint8_t seq, uint8_t* out, size_t size);
size_t encodeAck(const Ack& msg, uint8_t seq, uint8_t* out, size_t size);

bool decodeHello(const Decoder& frame, Hello& out);
bool decodePetState(const Decoder& frame, PetState& out);
bool decodeImu(const Decoder& frame, Imu& out);
bool decodeEnv(const Decoder& frame, Env& out);
bool decodeTime(const Decoder& frame, uint32_t& epochSeconds);
bool decodeEvent(const Decoder& frame, Event& out);
bool decodeCmd(const Decoder& frame, Cmd& out);
bool decodeAck(const Decoder& frame, Ack& out);

}  // namespace proto
}  // namespace tama
