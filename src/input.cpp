#include "input.h"

namespace tama {
namespace {

int16_t clampI16(int16_t value, int16_t lo, int16_t hi) {
  if (value < lo) return lo;
  if (value > hi) return hi;
  return value;
}

}  // namespace

Button::Button(uint16_t debounceMs) : debounceMs_(debounceMs) {}

bool Button::update(bool rawPressed, uint32_t nowMs) {
  pressedEdge_ = false;
  releasedEdge_ = false;

  if (rawPressed != raw_) {
    raw_ = rawPressed;
    lastChangeMs_ = nowMs;
    return false;
  }

  if (raw_ != stable_ && (nowMs - lastChangeMs_) >= debounceMs_) {
    stable_ = raw_;
    pressedEdge_ = stable_;
    releasedEdge_ = !stable_;
  }
  return pressedEdge_;
}

Joystick::Joystick(int16_t deadZone, int16_t range)
    : deadZone_(clampI16(deadZone, 0, 90)),
      range_(clampI16(range, 1, 100)) {}

void Joystick::update(int16_t rawX, int16_t rawY) {
  x_ = static_cast<int8_t>(mapAxis(rawX));
  y_ = static_cast<int8_t>(mapAxis(rawY));
}

int16_t Joystick::mapAxis(int16_t raw) const {
  const int16_t value = clampI16(raw, -100, 100);
  const int16_t magnitude = value < 0 ? static_cast<int16_t>(-value) : value;
  if (magnitude <= deadZone_) return 0;

  const int16_t scaled =
      static_cast<int16_t>((magnitude - deadZone_) * range_ / (100 - deadZone_));
  return value < 0 ? static_cast<int16_t>(-scaled) : scaled;
}

int8_t Joystick::direction8() const {
  if (x_ == 0 && y_ == 0) return -1;

  const int16_t ax = x_ < 0 ? static_cast<int16_t>(-x_) : x_;
  const int16_t ay = y_ < 0 ? static_cast<int16_t>(-y_) : y_;

  if (ax > ay * 2) return x_ > 0 ? 2 : 6;
  if (ay > ax * 2) return y_ > 0 ? 4 : 0;

  if (x_ > 0) return y_ > 0 ? 3 : 1;
  return y_ > 0 ? 5 : 7;
}

void ResistorLadder::calibrate(uint8_t index, uint16_t rawValue) {
  if (index >= kMaxButtons) return;
  values_[index] = rawValue;
  if (static_cast<uint8_t>(index + 1) > count_) {
    count_ = static_cast<uint8_t>(index + 1);
  }
}

void ResistorLadder::setReleasedValue(uint16_t rawValue) {
  released_ = rawValue;
  hasReleased_ = true;
}

void ResistorLadder::setTolerance(uint16_t tolerance) {
  tolerance_ = tolerance;
}

int8_t ResistorLadder::read(uint16_t rawValue) const {
  if (count_ == 0) return -1;

  const uint16_t releasedDistance =
      rawValue > released_ ? rawValue - released_ : released_ - rawValue;
  if (hasReleased_ && releasedDistance <= tolerance_) return -1;

  uint8_t best = 0;
  uint16_t bestDistance = 0xFFFF;
  for (uint8_t i = 0; i < count_; ++i) {
    const uint16_t distance =
        rawValue > values_[i] ? rawValue - values_[i] : values_[i] - rawValue;
    if (distance < bestDistance) {
      bestDistance = distance;
      best = i;
    }
  }

  return bestDistance <= tolerance_ ? static_cast<int8_t>(best) : -1;
}

}  // namespace tama
