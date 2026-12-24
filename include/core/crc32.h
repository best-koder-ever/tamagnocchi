// -----------------------------------------------------------------------------
// tamagnocchi — CRC-32 (IEEE 802.3: the one zlib, PNG and gzip use)
//
// The only way to get a music file onto the card is over the serial port, which
// cannot see the card and has no way to ask what landed there. A file that
// arrived one byte wrong plays as a burst of noise, so every block is summed
// into a CRC as it is written and the host sends the CRC it expected.
// -----------------------------------------------------------------------------
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace tama {

// Runs the CRC on from `crc` (0 for the first call), so a large file can be
// summed in blocks the size of the write buffer.
inline uint32_t crc32Update(uint32_t crc, const uint8_t* data, size_t n) {
  crc = ~crc;
  for (size_t i = 0; i < n; ++i) {
    crc ^= data[i];
    for (int b = 0; b < 8; ++b) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
  }
  return ~crc;
}

inline uint32_t crc32(const uint8_t* data, size_t n) { return crc32Update(0, data, n); }

}  // namespace tama
