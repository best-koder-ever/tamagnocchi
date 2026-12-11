// -----------------------------------------------------------------------------
// tamagnocchi — joystick axis mapping
//
// A pot on an ADC pin maps to the -100..100 the app uses. This lives in its own
// header, as a pure function, because the bug it replaces was invisible on the
// board: the maths assumed a 12-bit ADC while analogRead() returns 10 bits by
// default, so a full push produced 28 units where the app needs 55 to see
// anything. The stick appeared dead, and only the button worked. A pure function
// can be tested from both ends of the range; a `static` in main.cpp cannot.
// -----------------------------------------------------------------------------
#pragma once

#include <stdint.h>

namespace tama {
namespace hal {

// What the product configures the ADC to, and therefore the units of `raw`.
constexpr int kStickAdcBits = 12;
constexpr int kStickHalfRange = 1 << (kStickAdcBits - 1);

// In app units, so a resting stick is silent without hiding a real push.
constexpr int8_t kStickDeadzone = 14;

// `halfRange` is the count that should read as a full push, so the caller states
// the ADC width it actually configured instead of inheriting an assumption.
inline int8_t stickAxis(int raw, int centre, int halfRange = kStickHalfRange) {
  if (halfRange <= 0) return 0;
  int v = ((raw - centre) * 100) / halfRange;
  if (v > 100) v = 100;
  if (v < -100) v = -100;
  if (v > -kStickDeadzone && v < kStickDeadzone) v = 0;
  return static_cast<int8_t>(v);
}

// Potentiometers do not all swing to the rails, and a module fed from 3.3 V
// through a series resistor can move very little. Rather than assume a span,
// remember the largest deflection seen so far and treat that as full scale: a
// weak stick then still reaches 100 instead of being permanently half-pressed.
// The starting span is a quarter of the ADC range, so noise (a count or two)
// stays inside the deadzone while any real push is already usable.
struct StickRange {
  int span = kStickHalfRange / 4;

  void observe(int raw, int centre) {
    const int d = raw > centre ? raw - centre : centre - raw;
    if (d <= span) return;
    span = d > kStickHalfRange ? kStickHalfRange : d;
  }

  int8_t map(int raw, int centre) const { return stickAxis(raw, centre, span); }
};

}  // namespace hal
}  // namespace tama
