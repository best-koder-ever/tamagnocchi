// What flash chip is actually on the board.
//
// The board file says 2 MB and the linker is told to budget for 2 MB, but this
// is a Pico-format clone and the bootloader's INFO_UF2.TXT states no flash size
// at all - it just says "Raspberry Pi RP2". So the size is measured, not
// assumed: the JEDEC ID (command 0x9F) carries the capacity as a power of two,
// and that is the only thing on the chip that knows how big it is.
//
// The decoding is pure and lives here so it can be tested on the desktop; the
// actual bus transaction is in src/hal/flashid.cpp, which only the firmware
// builds.
#pragma once

#include <cstdint>

namespace tama {
namespace hal {

struct FlashId {
  uint8_t manufacturer = 0;
  uint8_t memoryType = 0;
  uint8_t capacity = 0;    // JEDEC capacity byte: log2 of the byte count
  uint32_t bytes = 0;      // 0 when the read failed or the byte was impossible
  bool ok = false;
};

// JEDEC standard: the capacity byte is log2(size in bytes), so 0x14 is 1 MB,
// 0x15 is 2 MB, 0x16 is 4 MB. A byte of 0xFF is what a floating bus returns, so
// it is rejected rather than reported as 2^255.
constexpr uint32_t jedecCapacityBytes(uint8_t capacityByte) {
  if (capacityByte >= 32) return 0;
  return 1u << capacityByte;
}

// The manufacturer IDs that actually turn up on Pico-format clones. Anything
// else is reported as unknown rather than guessed at.
inline const char* flashVendorName(uint8_t manufacturer) {
  switch (manufacturer) {
    case 0xEF: return "Winbond";
    case 0xC8: return "GigaDevice";
    case 0xC2: return "Macronix";
    case 0x0B: return "XTX";
    case 0x85: return "Puya";
    case 0x68: return "Boya";
    case 0x5E: return "Zbit";
    case 0x1C: return "EON";
    case 0x9D: return "ISSI";
    case 0x01: return "Spansion";
    case 0x2C: return "Micron";
    case 0x1F: return "Adesto";
    default: return "unknown";
  }
}

// Decodes the bytes a JEDEC ID read returns. On this board the first byte is
// 0xFF - a turnaround artefact of the SSI - and the answer follows as
// "FF 68 40 15": Boya (0x68), type 0x40, capacity 0x15 = 2 MB. So the leading
// 0x00/0xFF junk is skipped rather than assumed absent, which is the difference
// between "the chip is Boya, 2 MB" and "the chip did not answer".
inline FlashId decodeJedec(const uint8_t* rx, uint32_t length) {
  FlashId id;
  if (rx == nullptr) return id;
  uint32_t at = 0;
  while (at < length && (rx[at] == 0xFF || rx[at] == 0x00)) ++at;
  if (at + 3u > length) return id;   // nothing but junk
  id.manufacturer = rx[at];
  id.memoryType = rx[at + 1];
  id.capacity = rx[at + 2];
  id.bytes = jedecCapacityBytes(id.capacity);
  id.ok = id.bytes != 0;
  return id;
}

// Reads the chip. Defined only for the firmware build.
FlashId readFlashId();

}  // namespace hal
}  // namespace tama
