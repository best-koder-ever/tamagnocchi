// The two ST7735 panels, as something that accepts a gfx::Canvas.
//
// This is the only place that knows about SPI and the display driver. Everything
// above it draws into a plain buffer, which is why the same drawing code also
// runs in the desktop simulator (docs/DEV-LOOP.md).
#pragma once

#include <Adafruit_ST7735.h>
#include <Arduino.h>

#include "gfx/canvas.h"

namespace tama {
namespace hal {

class Panel {
 public:
  Panel(uint8_t cs, uint8_t dc, uint8_t rst);

  void begin(uint8_t rotation = 0);

  // Full-frame push.
  void present(const gfx::Canvas& canvas);

  // Dirty-rect push. Keep the rect small: a full 128x160 frame is ~10.5 ms of
  // bus time (constitution 1.3), so partial updates are what makes 15 fps work.
  void present(const gfx::Canvas& canvas, int16_t x, int16_t y, int16_t w, int16_t h);

  // Microseconds spent in the last present(), for the frame-budget readout.
  uint32_t lastBlitMicros() const { return lastBlitUs_; }

 private:
  Adafruit_ST7735 tft_;
  uint16_t line_[gfx::kPanelWidth];   // reused row buffer, no allocation
  uint32_t lastBlitUs_ = 0;
};

// The two panels as a pair, matching the wiring in docs/pins.md:
// shared SCK/MOSI/DC, separate CS and RESET.
class DualPanel {
 public:
  DualPanel();
  void begin();

  Panel& a() { return a_; }
  Panel& b() { return b_; }

  // Present both canvases in one go (still two separate bus transactions).
  void presentBoth(const gfx::Canvas& a, const gfx::Canvas& b);

  uint32_t totalBlitMicros() const { return a_.lastBlitMicros() + b_.lastBlitMicros(); }

 private:
  Panel a_;
  Panel b_;
};

}  // namespace hal
}  // namespace tama
