#include "core/wav.h"

namespace tama {
namespace {

uint16_t le16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
uint32_t le32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

bool tag(const uint8_t* p, const char* name) {
  for (int i = 0; i < 4; ++i) {
    if (p[i] != static_cast<uint8_t>(name[i])) return false;
  }
  return true;
}

}  // namespace

bool parseWavHeader(const uint8_t* bytes, size_t n, WavInfo& out, const char** error) {
  const char* ignore = "";
  if (error == nullptr) error = &ignore;
  *error = "";
  out = WavInfo{};

  // A RIFF header is 12 bytes: "RIFF", a size, "WAVE".
  if (n < 12 || !tag(bytes, "RIFF") || !tag(bytes + 8, "WAVE")) {
    *error = "not a RIFF/WAVE file";
    return false;
  }

  bool haveFmt = false;
  bool haveData = false;
  size_t at = 12;
  while (at + 8 <= n && !haveData) {
    const uint32_t size = le32(bytes + at + 4);
    const size_t body = at + 8;
    if (tag(bytes + at, "fmt ")) {
      if (size < 16 || body + 16 > n) {
        *error = "the fmt chunk is cut short";
        return false;
      }
      out.format = le16(bytes + body);
      out.channels = le16(bytes + body + 2);
      out.rate = le32(bytes + body + 4);
      out.bits = le16(bytes + body + 14);
      haveFmt = true;
      ++out.chunks;
    } else if (tag(bytes + at, "data")) {
      if (!haveFmt) {
        // Every writer puts fmt first, and "one right after the other" is what
        // the parser can promise without a second pass over the card.
        *error = "the fmt chunk must come before the data";
        return false;
      }
      out.dataOffset = static_cast<uint32_t>(body);
      // 0 and 0xFFFFFFFF both mean "the rest of the file": a recorder that was
      // still writing when it closed leaves either.
      out.dataBytes = (size == 0xFFFFFFFFu) ? 0 : size;
      haveData = true;
      ++out.chunks;
      break;
    } else {
      ++out.chunks;
    }
    // Chunks are padded to an even length.
    at = body + size + (size & 1u);
  }

  if (!haveFmt) {
    *error = "no fmt chunk";
    return false;
  }
  if (!haveData) {
    *error = "no data chunk";
    return false;
  }
  if (out.format != 1) {
    *error = "only uncompressed PCM is played";
    return false;
  }
  if (out.channels != 1) {
    *error = "only mono is played";
    return false;
  }
  if (out.bits != 16) {
    *error = "only 16-bit samples are played";
    return false;
  }
  if (out.rate == 0) {
    *error = "the sample rate is zero";
    return false;
  }
  return true;
}

}  // namespace tama
