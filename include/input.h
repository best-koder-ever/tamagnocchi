// Debounced buttons and an analog stick, free of Arduino dependencies so the
// behaviour can be unit-tested on a PC (see test/host/games.cpp).
#pragma once

#include <cstdint>

namespace tama {

// One debounced push button. Feed it raw reads and it reports clean edges.
class Button {
 public:
  explicit Button(uint16_t debounceMs = 25);

  // Call every loop with the current raw state (true = pressed).
  // Returns true on the update where a press becomes stable.
  bool update(bool rawPressed, uint32_t nowMs);

  bool isDown() const { return stable_; }
  bool justPressed() const { return pressedEdge_; }
  bool justReleased() const { return releasedEdge_; }

 private:
  uint16_t debounceMs_;
  bool raw_ = false;
  bool stable_ = false;
  bool pressedEdge_ = false;
  bool releasedEdge_ = false;
  uint32_t lastChangeMs_ = 0;
};

// Two-axis analog stick. Expects values already centred on zero
// (-100..+100), applies a dead zone and rescales the remainder.
class Joystick {
 public:
  explicit Joystick(int16_t deadZone = 12, int16_t range = 100);

  void update(int16_t rawX, int16_t rawY);

  int8_t x() const { return x_; }
  int8_t y() const { return y_; }
  bool centered() const { return x_ == 0 && y_ == 0; }

  // Quantises the stick to one of 8 directions for grid games.
  // 0 = up, 1 = up-right, 2 = right, 3 = down-right, 4 = down,
  // 5 = down-left, 6 = left, 7 = up-left, -1 = centred.
  int8_t direction8() const;

 private:
  int16_t mapAxis(int16_t raw) const;

  int16_t deadZone_;
  int16_t range_;
  int8_t x_ = 0;
  int8_t y_ = 0;
};

// Everything the game layer needs from the player in one struct.
struct InputState {
  int8_t x = 0;
  int8_t y = 0;
  bool a = false;
  bool b = false;
  bool c = false;
  bool pressedA = false;
  bool pressedB = false;
  bool pressedC = false;
};

}  // namespace tama
