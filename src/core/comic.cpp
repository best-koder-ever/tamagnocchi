#include "core/comic.h"

#include <cstring>

namespace tama {
namespace {

uint16_t readU16(const uint8_t* p) {
  return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
}

uint32_t readU32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

void writeU16(uint8_t* p, uint16_t v) {
  p[0] = static_cast<uint8_t>(v & 0xFF);
  p[1] = static_cast<uint8_t>(v >> 8);
}

void writeU32(uint8_t* p, uint32_t v) {
  p[0] = static_cast<uint8_t>(v & 0xFF);
  p[1] = static_cast<uint8_t>((v >> 8) & 0xFF);
  p[2] = static_cast<uint8_t>((v >> 16) & 0xFF);
  p[3] = static_cast<uint8_t>((v >> 24) & 0xFF);
}

constexpr uint8_t kMagicV1[4] = {'T', 'B', 'C', '1'};
constexpr uint8_t kMagicV2[4] = {'T', 'B', 'C', '2'};

}  // namespace

const char* comicErrorText(ComicError error) {
  switch (error) {
    case ComicError::None: return "";
    case ComicError::TooShort: return "file is too short";
    case ComicError::BadMagic: return "not a comic file";
    case ComicError::NoPages: return "no pages in it";
    case ComicError::TooManyPages: return "too many pages";
    case ComicError::WrongSize: return "wrong page size";
    case ComicError::PageOutOfRange: return "page is missing";
    case ComicError::TooManyColours: return "too many colours";
  }
  return "cannot read it";
}

ComicError parseComicHeader(const uint8_t* bytes, uint32_t length, ComicHeader& out) {
  out = ComicHeader{};
  if (bytes == nullptr || length < kComicHeaderBytes) return ComicError::TooShort;

  ComicFormat format;
  if (std::memcmp(bytes, kMagicV1, sizeof kMagicV1) == 0) {
    format = ComicFormat::V1Runs;
  } else if (std::memcmp(bytes, kMagicV2, sizeof kMagicV2) == 0) {
    format = ComicFormat::V2Palette;
  } else {
    return ComicError::BadMagic;
  }

  const uint16_t pages = readU16(bytes + 4);
  const uint16_t width = readU16(bytes + 6);
  const uint16_t height = readU16(bytes + 8);
  const uint16_t colours = readU16(bytes + 10);
  if (pages == 0) return ComicError::NoPages;
  if (pages > kComicMaxPages) return ComicError::TooManyPages;
  if (width != kComicWidth || height != kComicHeight) return ComicError::WrongSize;

  uint32_t tableBytes =
      static_cast<uint32_t>(kComicHeaderBytes) + 4u * static_cast<uint32_t>(pages);
  if (length < tableBytes) return ComicError::TooShort;

  uint32_t paletteBytes = 0;
  if (format == ComicFormat::V2Palette) {
    if (colours == 0 || colours > kComicMaxColours) return ComicError::TooManyColours;
    paletteBytes = 2u * static_cast<uint32_t>(colours);
    if (length < tableBytes + paletteBytes) return ComicError::TooShort;
    out.colours = static_cast<uint8_t>(colours);
    for (uint16_t i = 0; i < colours; ++i) {
      out.palette[i] = readU16(bytes + tableBytes + 2u * i);
    }
  } else if (colours != 0) {
    // TBC1 has no palette; the field was reserved and must be zero, or the file
    // is not what it claims to be.
    return ComicError::BadMagic;
  }

  const uint32_t firstPage = tableBytes + paletteBytes;
  out.format = format;
  out.pages = pages;
  out.width = width;
  out.height = height;
  for (uint16_t i = 0; i < pages; ++i) {
    const uint32_t offset = readU32(bytes + kComicHeaderBytes + 4u * i);
    // A page has to start inside the file and before the next page's offset, or
    // a corrupt table would read whatever happened to be in memory.
    if (offset < firstPage || offset >= length) return ComicError::PageOutOfRange;
    if (i > 0 && offset <= out.pageOffset[i - 1]) return ComicError::PageOutOfRange;
    out.pageOffset[i] = offset;
  }
  return ComicError::None;
}

bool decodeComicPage(const uint8_t* bytes, uint32_t length, const ComicHeader& header,
                     uint16_t index, uint16_t* pixels) {
  if (bytes == nullptr || pixels == nullptr) return false;
  if (index >= header.pages) return false;
  uint32_t at = header.pageOffset[index];
  const uint32_t end = index + 1 < header.pages ? header.pageOffset[index + 1] : length;
  if (end > length || at >= end) return false;

  uint32_t written = 0;
  if (header.format == ComicFormat::V1Runs) {
    while (at + 4 <= end) {
      const uint16_t colour = readU16(bytes + at);
      const uint16_t count = readU16(bytes + at + 2);
      at = at + 4;
      if (count == 0) continue;
      if (written + count > kComicPixels) return false;   // more runs than pixels
      for (uint16_t i = 0; i < count; ++i) pixels[written++] = colour;
    }
  } else {
    while (at + 2 <= end) {
      const uint8_t slot = bytes[at];
      uint32_t count = bytes[at + 1];
      at = at + 2;
      if (count == 0) {
        // The 16-bit escape: a run too long for a byte.
        if (at + 2 > end) return false;
        count = static_cast<uint32_t>(bytes[at]) | (static_cast<uint32_t>(bytes[at + 1]) << 8);
        at = at + 2;
      }
      if (slot >= header.colours) return false;
      if (count == 0 || written + count > kComicPixels) return false;
      const uint16_t colour = header.palette[slot];
      for (uint32_t i = 0; i < count; ++i) pixels[written++] = colour;
    }
  }
  // A page that does not fill the screen would leave the previous page showing
  // through in the gaps, which looks like a broken panel rather than a bad file.
  return written == kComicPixels;
}

uint32_t encodeComicPage(const uint16_t* pixels, uint8_t* out, uint32_t capacity) {
  if (pixels == nullptr || out == nullptr) return 0;
  uint32_t written = 0;
  uint32_t i = 0;
  while (i < kComicPixels) {
    const uint16_t colour = pixels[i];
    uint32_t run = 1;
    while (i + run < kComicPixels && pixels[i + run] == colour && run < 0xFFFFu) ++run;
    if (written + 4 > capacity) return 0;
    writeU16(out + written, colour);
    writeU16(out + written + 2, static_cast<uint16_t>(run));
    written += 4;
    i += run;
  }
  return written;
}

uint8_t buildComicPalette(const uint16_t* pixels, uint16_t* palette) {
  if (pixels == nullptr || palette == nullptr) return 0;
  uint8_t n = 0;
  for (uint32_t i = 0; i < kComicPixels; ++i) {
    const uint16_t colour = pixels[i];
    uint8_t slot = 0;
    for (; slot < n; ++slot) {
      if (palette[slot] == colour) break;
    }
    if (slot == n) {
      if (n >= kComicMaxColours) return 0;   // this page needs TBC1
      palette[n++] = colour;
    }
  }
  return n;
}

uint32_t encodeComicPagePalette(const uint16_t* pixels, const uint16_t* palette, uint8_t colours,
                                uint8_t* out, uint32_t capacity) {
  if (pixels == nullptr || palette == nullptr || out == nullptr || colours == 0) return 0;
  uint32_t written = 0;
  uint32_t i = 0;
  while (i < kComicPixels) {
    const uint16_t colour = pixels[i];
    uint8_t slot = 0;
    for (; slot < colours; ++slot) {
      if (palette[slot] == colour) break;
    }
    if (slot == colours) return 0;   // a colour the palette does not hold
    uint32_t run = 1;
    while (i + run < kComicPixels && pixels[i + run] == colour && run < 0xFFFFu) ++run;
    if (run < 255u) {
      if (written + 2 > capacity) return 0;
      out[written] = slot;
      out[written + 1] = static_cast<uint8_t>(run);
      written += 2;
    } else {
      // Too long for a byte: length 0, then a 16-bit count. Four bytes, which is
      // exactly what TBC1 would have spent - so no page is ever worse off.
      if (written + 4 > capacity) return 0;
      out[written] = slot;
      out[written + 1] = 0;
      out[written + 2] = static_cast<uint8_t>(run & 0xFF);
      out[written + 3] = static_cast<uint8_t>(run >> 8);
      written += 4;
    }
    i += run;
  }
  return written;
}

void writeComicHeader(uint8_t* out, uint16_t pages, const uint32_t* pageLengths,
                      uint32_t* pageOffsets, ComicFormat format, uint8_t colours,
                      const uint16_t* palette) {
  if (out == nullptr) return;
  const bool v2 = format == ComicFormat::V2Palette;
  std::memcpy(out, v2 ? kMagicV2 : kMagicV1, 4);
  writeU16(out + 4, pages);
  writeU16(out + 6, kComicWidth);
  writeU16(out + 8, kComicHeight);
  writeU16(out + 10, v2 ? colours : 0);

  uint32_t offset =
      static_cast<uint32_t>(kComicHeaderBytes) + 4u * static_cast<uint32_t>(pages);
  if (v2) {
    for (uint8_t i = 0; i < colours; ++i) writeU16(out + offset + 2u * i, palette[i]);
    offset += 2u * static_cast<uint32_t>(colours);
  }
  for (uint16_t i = 0; i < pages; ++i) {
    if (pageOffsets != nullptr) pageOffsets[i] = offset;
    writeU32(out + kComicHeaderBytes + 4u * i, offset);
    offset += pageLengths != nullptr ? pageLengths[i] : 0;
  }
}

void ComicCursor::begin(uint16_t pageCount) {
  pages = pageCount;
  page = 0;
}

void ComicCursor::next() {
  if (pages == 0) return;
  if (page + 1 < pages) ++page;
}

void ComicCursor::previous() {
  if (pages == 0) return;
  if (page > 0) --page;
}

}  // namespace tama
