// The panel backlights.
//
// The modules come with the backlight LED tied to 3V3, which is why it is too
// bright: there is nothing to turn down. Move that one wire - each module's
// `LED` pin from 3V3 to a free GPIO - and the firmware can dim it, which fixes
// the glare *and* most of the light bleeding out of the sides, because bleed is
// proportional to how hard the LED is driven.
//
// Two pins rather than one because a module's backlight draws about 20 mA, and
// two of them on one pin is at the edge of what the RP2040 will source. Each
// panel gets its own; they are always set together.
//
// The mapping is perceptual, not linear: the eye responds roughly to the square
// root of luminance, so a linear PWM duty reads as "bright, bright, bright,
// slightly less bright" and the bottom half of the range is wasted.
#pragma once

#include <cstdint>

namespace tama {
namespace hal {

constexpr uint8_t kBacklightMin = 0;     // off
constexpr uint8_t kBacklightMax = 100;

// Level 0..100 to a 0..255 PWM duty, squared so the slider feels even.
constexpr uint8_t backlightDuty(uint8_t level) {
  const uint16_t clamped = level > kBacklightMax ? kBacklightMax : level;
  // level^2 / 100 scaled to 255: exact integer maths, no float in a hot path.
  const uint32_t numerator = static_cast<uint32_t>(clamped) * clamped * 255u;
  return static_cast<uint8_t>(numerator / (100u * 100u));
}

// One step down or up, never wrapping and never skipping past the ends - a
// brightness control that jumps from off to full is a way to blind yourself.
constexpr uint8_t backlightStep(uint8_t level, int8_t delta, uint8_t stepSize = 10) {
  int next = static_cast<int>(level) + (delta < 0 ? -stepSize : stepSize);
  if (next < 0) next = 0;
  if (next > kBacklightMax) next = kBacklightMax;
  return static_cast<uint8_t>(next);
}

// Drives the two pins. Safe before the hardware exists: an unwired pin simply
// does nothing, because the module's LED is still on 3V3.
class Backlight {
 public:
  // `pinA` and `pinB` may be the same pin if the two LEDs were joined.
  void begin(int8_t pinA, int8_t pinB);
  void setLevel(uint8_t level);
  uint8_t level() const { return level_; }
  // Restores the level after a transient dim (the tuning screen, a boot flash).
  void restore();

 private:
  void apply();
  int8_t pinA_ = -1;
  int8_t pinB_ = -1;
  uint8_t level_ = 60;   // start below full: the panels are bright and cheap
};

}  // namespace hal
}  // namespace tama
