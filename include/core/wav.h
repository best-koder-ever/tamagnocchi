// -----------------------------------------------------------------------------
// tamagnocchi — WAV headers for streamed music
//
// A .sng track is a few hundred bytes of notes and lives in RAM. Real music is
// megabytes, so it stays on the card and is read while it plays. The one thing
// the player has to understand is the header: where the samples start and what
// shape they are in. Only the shape the DAC can play is accepted - PCM, 16 bits,
// one channel - and anything else is a named error instead of silence, because
// "the track does not play" with no reason is the worst answer a card can give.
// -----------------------------------------------------------------------------
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace tama {

struct WavInfo {
  uint16_t format = 0;      // 1 = uncompressed PCM
  uint16_t channels = 0;
  uint32_t rate = 0;
  uint16_t bits = 0;
  uint32_t dataOffset = 0;  // where the samples begin, counted from byte 0
  uint32_t dataBytes = 0;   // 0 = "to the end of the file", see below
  uint32_t chunks = 0;      // chunks walked, for the serial log

  uint32_t samples() const { return dataBytes / 2; }
  uint32_t durationMs() const {
    if (rate == 0) return 0;
    return static_cast<uint32_t>((static_cast<uint64_t>(samples()) * 1000ull) / rate);
  }
};

// Walks the RIFF chunks in `bytes` (the start of the file, 64 bytes is plenty).
// Returns false and points `error` at a fixed string when the file is not
// something the DAC can play. `dataBytes` may be 0 or 0xFFFFFFFF in a file
// written by a streamer: the caller then takes the rest of the file.
bool parseWavHeader(const uint8_t* bytes, size_t n, WavInfo& out, const char** error);

}  // namespace tama
