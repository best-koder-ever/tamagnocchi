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

// A KY-023 is two pots on a square board, so a quarter turn of the module swaps
// which pot is horizontal and which way each one counts. That is a property of
// the case, not of the app: the pots are turned once, here, into the screen's
// (+x right, +y up) and everything downstream keeps its sign.
//
// The reference position (turn None) is the one the module's own pots describe:
// its X pot horizontal and counting to the right, its Y pot vertical and
// counting *down*. Down is not a mistake - this module's Y pot reads lower when
// the stick is pushed away, which is the bench note that made the S3 firmware
// invert Y, and a plain rotation of the quarter turn in the case came out with
// the horizontal axis mirrored until this was written down. The reference frame
// is therefore mirrored, which is why the turn is a rotation of a flipped pair
// and not just a rotation.
enum class StickTurn : uint8_t {
  None = 0,   // pots at the reference: X counts right, Y counts down
  Ccw90 = 1,  // turned a quarter turn anticlockwise in the case
  Half = 2,   // upside down
  Cw90 = 3,   // turned a quarter turn clockwise
};

struct StickVector {
  int8_t x = 0;
  int8_t y = 0;
};

// The pots in the screen's axes. The reference position is turned into a
// right-handed pair first (negate the Y pot, which counts down), and that pair
// is rotated a quarter turn anticlockwise per step: (x, y) -> (-y, x). So
// Ccw90 is (x, y) -> (y, x) - the module's X pot is the screen's up, the module's
// Y pot the screen's right. A rotation keeps the length, so a full push stays a
// full push and a wobble stays inside the deadzone stickAxis already applied.
inline StickVector turnStick(StickVector module, StickTurn turn) {
  StickVector v = {module.x, static_cast<int8_t>(-module.y)};
  for (uint8_t i = 0; i < static_cast<uint8_t>(turn); ++i) {
    const int8_t nx = static_cast<int8_t>(-v.y);
    v.y = v.x;
    v.x = nx;
  }
  return v;
}

}  // namespace hal
}  // namespace tama
