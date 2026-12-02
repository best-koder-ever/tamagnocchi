#include "link.h"

#include <cstdio>
#include <cstring>

namespace tama {
namespace link {
namespace {

char hexDigit(uint8_t value) {
  return value < 10 ? static_cast<char>('0' + value)
                    : static_cast<char>('A' + (value - 10));
}

int hexPair(const char* text) {
  if (text == nullptr) return -1;
  int result = 0;
  for (uint8_t i = 0; i < 2; ++i) {
    const char c = text[i];
    int nibble = -1;
    if (c >= '0' && c <= '9') {
      nibble = c - '0';
    } else if (c >= 'A' && c <= 'F') {
      nibble = 10 + (c - 'A');
    } else if (c >= 'a' && c <= 'f') {
      nibble = 10 + (c - 'a');
    }
    if (nibble < 0) return -1;
    result = (result << 4) | nibble;
  }
  return result;
}

}  // namespace

uint8_t checksum(const char* data, size_t length) {
  uint8_t sum = 0;
  for (size_t i = 0; i < length; ++i) {
    sum = static_cast<uint8_t>(sum + static_cast<uint8_t>(data[i]));
  }
  return sum;
}

size_t buildFrame(const char* payload, char* out, size_t size) {
  if (payload == nullptr || out == nullptr) return 0;
  const size_t length = strlen(payload);
  if (length == 0 || length > kMaxLine) return 0;
  if (size < length + 5) return 0;

  memcpy(out, payload, length);
  out[length] = '*';
  const uint8_t sum = checksum(payload, length);
  out[length + 1] = hexDigit(static_cast<uint8_t>(sum >> 4));
  out[length + 2] = hexDigit(static_cast<uint8_t>(sum & 0x0F));
  out[length + 3] = '\n';
  out[length + 4] = '\0';
  return length + 4;
}

bool Reader::push(char c) {
  if (c == '\r') return false;

  if (discarding_) {
    if (c == '\n') discarding_ = false;
    return false;
  }

  if (c != '\n') {
    if (length_ < kMaxLine) {
      raw_[length_++] = c;
    } else {
      // Too long: drop everything until the next newline so the following
      // frame starts clean.
      discarding_ = true;
      length_ = 0;
      raw_[0] = '\0';
    }
    return false;
  }

  raw_[length_] = '\0';
  length_ = 0;

  char* star = strrchr(raw_, '*');
  if (star == nullptr) {
    raw_[0] = '\0';
    return false;
  }

  const int given = hexPair(star + 1);
  const size_t payloadLength = static_cast<size_t>(star - raw_);
  const bool valid =
      given >= 0 && payloadLength > 0 &&
      static_cast<uint8_t>(given) == checksum(raw_, payloadLength);

  if (valid) {
    memcpy(payload_, raw_, payloadLength);
    payload_[payloadLength] = '\0';
  }
  raw_[0] = '\0';
  return valid;
}

void Reader::clear() {
  length_ = 0;
  discarding_ = false;
  raw_[0] = '\0';
  payload_[0] = '\0';
}

int parseInts(const char* payload, const char* type, long* values,
              uint8_t maxValues) {
  if (payload == nullptr || type == nullptr || values == nullptr) return -1;

  const size_t typeLength = strlen(type);
  if (strncmp(payload, type, typeLength) != 0) return -1;
  if (payload[typeLength] != ';') return -1;

  int count = 0;
  const char* cursor = payload + typeLength;
  while (*cursor == ';') {
    ++cursor;
    if (count >= maxValues) return -1;

    bool negative = false;
    if (*cursor == '-') {
      negative = true;
      ++cursor;
    }
    if (*cursor < '0' || *cursor > '9') return -1;

    long value = 0;
    while (*cursor >= '0' && *cursor <= '9') {
      value = value * 10 + (*cursor - '0');
      ++cursor;
    }
    values[count++] = negative ? -value : value;
  }

  return *cursor == '\0' ? count : -1;
}

size_t formatTime(long unixSeconds, char* out, size_t size) {
  if (out == nullptr) return 0;
  const int written = snprintf(out, size, "TIME;%ld", unixSeconds);
  if (written <= 0 || static_cast<size_t>(written) >= size) return 0;
  return static_cast<size_t>(written);
}

}  // namespace link
}  // namespace tama
