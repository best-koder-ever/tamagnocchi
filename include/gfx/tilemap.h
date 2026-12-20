// A grid of tiles drawn from a tileset of gfx::Sprite. The whole screen is
// 16x20 tiles of 8x8, so a background is 320 bytes of map plus the tiles
// themselves. Header-only and allocation-free like the rest of gfx.
#pragma once

#include <cstdint>

#include "gfx/palette.h"
#include "gfx/sprite.h"

namespace tama {
namespace gfx {

// A map byte: the low five bits are the tile index (0..31), the top two bits
// flip the tile, and bit 5 is spare. 0x00 is tile 0 drawn normally, so a
// zeroed map is a wall of tile 0 rather than a blank screen.
constexpr uint8_t kTileIndexMask = 0x1F;
constexpr uint8_t kTileFlipX = 0x80;
constexpr uint8_t kTileFlipY = 0x40;

// Draw a cols x rows grid of tiles with its top-left at x,y, clipped to the
// canvas. Tiles step by the first tile's size. Every tile of a sheet normally
// shares one palette, so the lookup table is rebuilt only when the palette
// pointer changes - one 32-byte table on the stack, not one per tile.
//
// Cost: a full 16x20 screen is 20 480 pixels; the host draws it in 50 us
// (-O2), and a rough RP2040 figure at 125 MHz is a couple of ms. Drawing the
// whole background every frame is therefore affordable, and the real limit is
// the display link, which only sends rows that changed (the shell's row pump).
inline void drawTilemap(Canvas& c, const uint8_t* map, int16_t cols, int16_t rows,
                        const Sprite* tiles, uint8_t tileCount, int16_t x, int16_t y) {
  if (map == nullptr || tiles == nullptr || tileCount == 0 || cols <= 0 || rows <= 0) return;
  if (tiles[0].width == 0 || tiles[0].height == 0) return;
  const int16_t tw = tiles[0].width;
  const int16_t th = tiles[0].height;
  uint16_t lut[16];
  const uint8_t* cached = nullptr;
  for (int16_t row = 0; row < rows; ++row) {
    for (int16_t col = 0; col < cols; ++col) {
      const uint8_t cell = map[static_cast<int>(row) * cols + col];
      const uint8_t idx = cell & kTileIndexMask;
      if (idx >= tileCount) continue;
      const Sprite& t = tiles[idx];
      if (t.pixels == nullptr) continue;
      if (t.palette != cached) {
        if (t.palette == nullptr) continue;
        spriteLut(t, lut);
        cached = t.palette;
      }
      blitLut(c, t, static_cast<int16_t>(x + col * tw), static_cast<int16_t>(y + row * th), lut,
              (cell & kTileFlipX) != 0, (cell & kTileFlipY) != 0);
    }
  }
}

}  // namespace gfx
}  // namespace tama
