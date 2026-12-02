#include "snake.h"

namespace tama {
namespace {

uint32_t g_randomState = 0x9E3779B9u;

uint32_t nextRandom() {
  g_randomState ^= g_randomState << 13;
  g_randomState ^= g_randomState >> 17;
  g_randomState ^= g_randomState << 5;
  return g_randomState;
}

bool isOpposite(Direction a, Direction b) {
  switch (a) {
    case Direction::Up:
      return b == Direction::Down;
    case Direction::Down:
      return b == Direction::Up;
    case Direction::Left:
      return b == Direction::Right;
    case Direction::Right:
      return b == Direction::Left;
  }
  return false;
}

}  // namespace

const char* directionName(Direction direction) {
  switch (direction) {
    case Direction::Up:
      return "UP";
    case Direction::Down:
      return "DOWN";
    case Direction::Left:
      return "LEFT";
    case Direction::Right:
      return "RIGHT";
  }
  return "?";
}

Snake::Snake(uint8_t cols, uint8_t rows)
    : cols_(cols < 4 ? 4 : cols), rows_(rows < 4 ? 4 : rows) {
  reset();
}

void Snake::reset() {
  alive_ = true;
  score_ = 0;
  ticks_ = 0;
  length_ = 0;
  direction_ = Direction::Right;
  pendingDirection_ = Direction::Right;

  const int16_t headX = cols_ / 2;
  const int16_t headY = rows_ / 2;
  // Tail first, so the head ends up at index 0 facing right.
  insertHead(headX - 2, headY, true);
  insertHead(headX - 1, headY, true);
  insertHead(headX, headY, true);

  placeFoodRandom();
}

void Snake::setDirection(Direction direction) {
  if (isOpposite(direction, direction_)) return;
  pendingDirection_ = direction;
}

bool Snake::step() {
  if (!alive_) return false;

  direction_ = pendingDirection_;

  int16_t nextX = body_[0].x;
  int16_t nextY = body_[0].y;
  switch (direction_) {
    case Direction::Up:
      --nextY;
      break;
    case Direction::Down:
      ++nextY;
      break;
    case Direction::Left:
      --nextX;
      break;
    case Direction::Right:
      ++nextX;
      break;
  }

  ++ticks_;

  if (nextX < 0 || nextY < 0 || nextX >= cols_ || nextY >= rows_) {
    alive_ = false;
    return false;
  }

  const bool eating = nextX == foodX_ && nextY == foodY_;
  // The tail cell is vacated on a normal move, so it is not a collision.
  const uint8_t cellsToCheck =
      eating ? length_ : (length_ > 1 ? length_ - 1 : 0);
  for (uint8_t i = 0; i < cellsToCheck; ++i) {
    if (body_[i].x == nextX && body_[i].y == nextY) {
      alive_ = false;
      return false;
    }
  }

  insertHead(nextX, nextY, eating);

  if (eating) {
    score_ = static_cast<uint16_t>(score_ + 10);
    placeFoodRandom();
  }

  return true;
}

bool Snake::placeFoodAt(uint8_t x, uint8_t y) {
  if (x >= cols_ || y >= rows_ || occupied(x, y)) return false;
  foodX_ = x;
  foodY_ = y;
  return true;
}

bool Snake::occupied(uint8_t x, uint8_t y) const {
  for (uint8_t i = 0; i < length_; ++i) {
    if (body_[i].x == x && body_[i].y == y) return true;
  }
  return false;
}

void Snake::insertHead(int16_t x, int16_t y, bool grow) {
  uint8_t newLength = length_;
  if (length_ == 0) {
    newLength = 1;
  } else if (grow && length_ < kMaxLength) {
    newLength = length_ + 1;
  }

  for (uint8_t i = newLength; i > 0; --i) {
    body_[i] = body_[i - 1];
  }
  body_[0].x = static_cast<uint8_t>(x);
  body_[0].y = static_cast<uint8_t>(y);
  length_ = newLength;
}

void Snake::placeFoodRandom() {
  const uint16_t cells = static_cast<uint16_t>(cols_) * rows_;
  for (uint16_t attempt = 0; attempt < cells * 2; ++attempt) {
    const uint8_t x = static_cast<uint8_t>(nextRandom() % cols_);
    const uint8_t y = static_cast<uint8_t>(nextRandom() % rows_);
    if (!occupied(x, y)) {
      foodX_ = x;
      foodY_ = y;
      return;
    }
  }

  for (uint8_t y = 0; y < rows_; ++y) {
    for (uint8_t x = 0; x < cols_; ++x) {
      if (!occupied(x, y)) {
        foodX_ = x;
        foodY_ = y;
        return;
      }
    }
  }
}

}  // namespace tama
