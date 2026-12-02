// Tiny line protocol used between the Pico (pet + screens) and the
// ESP32-S3 (Wi-Fi, time, gamepad). Pure C++, no Arduino dependencies.
//
// Wire format:   <payload>*HH\n
//   payload  semicolon separated ASCII, e.g. "PET;0;42;88;71;100;1234"
//   HH       two hex digits, 8-bit sum of the payload bytes
#pragma once

#include <cstddef>
#include <cstdint>

namespace tama {
namespace link {

constexpr uint8_t kMaxLine = 96;
constexpr size_t kMaxFrame = kMaxLine + 8;

uint8_t checksum(const char* data, size_t length);

// Wraps a payload into a frame. Returns the frame length, or 0 if it does
// not fit.
size_t buildFrame(const char* payload, char* out, size_t size);

// Accumulates bytes and yields validated payloads.
class Reader {
 public:
  bool push(char c);

  const char* payload() const { return payload_; }
  void clear();

 private:
  char raw_[kMaxLine + 1] = {0};
  char payload_[kMaxLine + 1] = {0};
  uint8_t length_ = 0;
  bool discarding_ = false;
};

// Parses "TYPE;n1;n2;..." into values. Returns the number of integers
// parsed, or -1 when the type does not match or the payload is malformed.
int parseInts(const char* payload, const char* type, long* values,
              uint8_t maxValues);

// Formats "TIME;<unix seconds>". Returns the payload length, or 0.
size_t formatTime(long unixSeconds, char* out, size_t size);

}  // namespace link
}  // namespace tama
