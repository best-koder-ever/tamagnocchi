// Comics: a small container for pages that are already 128x160.
//
// The device has 128x160 RGB565 panels and 264 KB of RAM, and it reads the card
// at about 1 MB/s. A full raw page is 40 960 bytes, so a twenty-page comic would
// be 800 KB of card and a quarter of a second per page turn. So the pages are
// run-length encoded, which is honest for comic art - flat colour, big shapes,
// few gradients - and shrinks my sample comic by an order of magnitude.
//
// The point of parsing it in `core/` rather than in the driver is that every way
// a file can be wrong becomes a test on the desktop: the screen must show a
// message, not garbage, when someone drops a PNG onto the card and calls it a
// comic.
#pragma once

#include <cstdint>

#include "gfx/canvas.h"

namespace tama {

constexpr uint16_t kComicWidth = gfx::kPanelWidth;
constexpr uint16_t kComicHeight = gfx::kPanelHeight;
constexpr uint32_t kComicPixels = static_cast<uint32_t>(kComicWidth) * kComicHeight;

// "TBC1" or "TBC2", then: u16 pages, u16 width, u16 height, u16 colour count,
// then one u32 offset per page, then the pages.
//
//   TBC1  a page is runs of (u16 RGB565 colour, u16 count)
//   TBC2  a page is runs of (u8 palette index, u8 run length), and the palette
//         sits after the offset table as `colours` RGB565 values. A run of 1-254
//         pixels costs two bytes; a length of 0 means "u8 then u16", for a run
//         too long to count in a byte. So a long flat run costs the same four
//         bytes TBC1 spends and a busy run costs half - never more.
//
// TBC2 exists because a 128x160 page holds far fewer *colours* than pixels: the
// sample comic uses about 40. One byte per pixel instead of two, with the runs
// stored as (index, count) pairs, cuts the sample from 12 888 bytes to a
// fraction of that, and a page turn from the card is what the player feels.
constexpr uint8_t kComicHeaderBytes = 12;
constexpr uint8_t kComicMaxPages = 64;
constexpr uint8_t kComicMaxColours = 64;
constexpr uint16_t kComicPaletteBytes = kComicMaxColours * 2;

// Which page encoding a file uses, read from its magic.
enum class ComicFormat : uint8_t { V1Runs, V2Palette };

// Everything a caller needs to show a comic, and everything a writer needs to
// produce one.
struct ComicHeader {
  uint16_t pages = 0;
  uint16_t width = 0;
  uint16_t height = 0;
  ComicFormat format = ComicFormat::V1Runs;
  uint8_t colours = 0;                                 // palette entries, TBC2
  uint16_t palette[kComicMaxColours] = {};             // RGB565, TBC2
  uint32_t pageOffset[kComicMaxPages] = {};
};

enum class ComicError : uint8_t {
  None,
  TooShort,       // fewer bytes than the header
  BadMagic,       // not a comic at all
  NoPages,        // zero pages
  TooManyPages,   // more than kComicMaxPages
  WrongSize,      // not 128x160: the panels are not
  PageOutOfRange, // an offset points past the end of the file
  TooManyColours, // TBC2 with a palette larger than kComicMaxColours
};

// Short, fixed strings so the caller can put them on a 128 px screen without
// printf and without a format bug.
const char* comicErrorText(ComicError error);

// Validates `bytes` (which is the whole file) and fills `out`. A partial header
// is refused rather than partly trusted: half a comic draws half a screen.
ComicError parseComicHeader(const uint8_t* bytes, uint32_t length, ComicHeader& out);

// Decodes page `index` into `pixels` (kComicPixels of them). Returns false if the
// stream is short, malformed or does not produce exactly one screen of pixels.
bool decodeComicPage(const uint8_t* bytes, uint32_t length, const ComicHeader& header,
                     uint16_t index, uint16_t* pixels);

// Encodes `pixels` as one page's run-length stream into `out` (at most `capacity`
// bytes) and returns the length written, or 0 if it does not fit. Used by the
// generator and by the tests, so the format has one implementation and not two.
uint32_t encodeComicPage(const uint16_t* pixels, uint8_t* out, uint32_t capacity);

// Builds the palette for one page: the distinct colours in first-seen order, up
// to kComicMaxColours. Returns the count, or 0 if the page uses more colours than
// the format allows (the caller then falls back to TBC1 for that file).
uint8_t buildComicPalette(const uint16_t* pixels, uint16_t* palette);

// Encodes one page as TBC2: runs of (index, count), with a 16-bit count escape
// for runs longer than a byte can hold, so a page is never bigger than in TBC1.
uint32_t encodeComicPagePalette(const uint16_t* pixels, const uint16_t* palette,
                                uint8_t colours, uint8_t* out, uint32_t capacity);

// The header a writer must emit before the pages, and the total size it implies
// once the page lengths are known.
void writeComicHeader(uint8_t* out, uint16_t pages, const uint32_t* pageLengths,
                      uint32_t* pageOffsets, ComicFormat format = ComicFormat::V1Runs,
                      uint8_t colours = 0, const uint16_t* palette = nullptr);

// Page turning, with the wrap behaviour of a book rather than a form: push past
// the last page and you are at the end, not at the start.
struct ComicCursor {
  uint16_t page = 0;
  uint16_t pages = 0;

  void begin(uint16_t pageCount);
  void next();
  void previous();
  bool atEnd() const { return pages > 0 && page + 1 >= pages; }
};

}  // namespace tama
