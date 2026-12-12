// The panel backlights.
//
// The modules ship with the backlight LED strapped to 3V3, which is why it is
// too bright: there is nothing to turn down. Two panels, two pins, GP8 and GP9.
//
// What has to be between the pin and the LED is not decided here, because it is
// an electrical question: measure the LED current first. An RP2040 pad sources
// 12 mA, and a 1.8" white backlight is usually over that, so most boards want a
// transistor - in which case this pin drives the base and carries no LED current
// at all. Under 12 mA and the pin can feed the LED directly. Routes, parts and
// the measurement are in docs/hardware.md; driving it either way is the same
// code, which is the point of keeping the decision out of the firmware.
//
// The mapping is perceptual, not linear: the eye responds roughly to the square
// root of luminance, so a linear PWM duty reads as "bright, bright, bright,
// slightly less bright" and the bottom half of the range is wasted.
//
// Inverting variants: a high-side P-channel switch (needed when the module has
// only one `LED` pad) needs an NPN in front of it, so a HIGH pin turns the light
// OFF. As written this driver is non-inverting; flip it if you build that one.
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
