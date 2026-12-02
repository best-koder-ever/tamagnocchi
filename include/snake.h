// Snake, the first mini-game: pure grid logic, no drawing, no Arduino.
#pragma once

#include <cstdint>

namespace tama {

enum class Direction : uint8_t { Up, Down, Left, Right };

const char* directionName(Direction direction);

struct Cell {
  uint8_t x = 0;
  uint8_t y = 0;
};

class Snake {
 public:
  static constexpr uint8_t kMaxLength = 64;

  Snake(uint8_t cols = 16, uint8_t rows = 12);

  void reset();

  // Queues a turn. 180-degree reversals are ignored.
  void setDirection(Direction direction);
  Direction direction() const { return direction_; }

  // Advances one tick. Returns true while the snake is still alive.
  bool step();

  // Places food on a chosen cell (used by tests). Fails outside the grid or
  // on top of the body.
  bool placeFoodAt(uint8_t x, uint8_t y);

  uint8_t cols() const { return cols_; }
  uint8_t rows() const { return rows_; }
  uint8_t length() const { return length_; }
  Cell body(uint8_t index) const {
    return index < length_ ? body_[index] : Cell{};
  }
  Cell food() const { return Cell{foodX_, foodY_}; }
  uint16_t score() const { return score_; }
  bool isAlive() const { return alive_; }
  uint32_t ticks() const { return ticks_; }

 private:
  bool occupied(uint8_t x, uint8_t y) const;
  void insertHead(int16_t x, int16_t y, bool grow);
  void placeFoodRandom();

  uint8_t cols_;
  uint8_t rows_;
  uint8_t length_ = 0;
  Cell body_[kMaxLength + 1];
  uint8_t foodX_ = 0;
  uint8_t foodY_ = 0;
  uint16_t score_ = 0;
  uint32_t ticks_ = 0;
  Direction direction_ = Direction::Right;
  Direction pendingDirection_ = Direction::Right;
  bool alive_ = true;
};

}  // namespace tama
