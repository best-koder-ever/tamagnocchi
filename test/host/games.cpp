// Host-side tests for the input layer and the Snake mini-game.
// Build & run:
//   g++ -std=c++17 -Wall -Wextra -Iinclude src/input.cpp src/snake.cpp test/host/games.cpp -o games_test
//   ./games_test
#include <cstdio>

#include "input.h"
#include "snake.h"

namespace {

int failures = 0;

void check(bool condition, const char* what) {
  if (condition) {
    std::printf("ok   %s\n", what);
  } else {
    ++failures;
    std::printf("FAIL %s\n", what);
  }
}

void testButtons() {
  tama::Button button(25);

  check(!button.isDown(), "button starts released");
  check(!button.update(true, 1000), "raw press does not fire immediately");
  check(!button.update(true, 1010), "bounce inside the window is ignored");
  check(button.update(true, 1030), "press fires once the debounce expires");
  check(button.isDown(), "button reports down after debounce");
  check(!button.update(true, 1040), "no repeat press edge while held");

  check(!button.update(false, 1100), "raw release does not fire immediately");
  check(button.isDown(), "button still down during release debounce");
  button.update(false, 1130);
  check(!button.isDown(), "button reports up after debounce");
  check(!button.justPressed(), "release does not look like a press");

  tama::Button quick(25);
  check(!quick.update(true, 500), "mirrors the first press");
  check(quick.update(true, 530), "second press debounces normally");
}

void testJoystick() {
  tama::Joystick stick(15);

  stick.update(0, 0);
  check(stick.centered(), "centred stick reads zero");

  stick.update(10, -8);
  check(stick.centered(), "small wobble stays inside the dead zone");

  stick.update(100, 0);
  check(stick.x() == 100 && stick.y() == 0, "full right reaches +100");

  stick.update(-100, 0);
  check(stick.x() == -100, "full left reaches -100");

  stick.update(0, 57);
  check(stick.y() > 0 && stick.y() < 57, "outside the dead zone is rescaled");
  check(stick.x() == 0, "untouched axis stays centred");

  stick.update(400, -400);
  check(stick.x() == 100 && stick.y() == -100, "out-of-range input clamps");

  stick.update(0, 0);
  check(stick.direction8() == -1, "no direction while centred");
  stick.update(0, -100);
  check(stick.direction8() == 0, "up is 0");
  stick.update(100, -100);
  check(stick.direction8() == 1, "up-right is 1");
  stick.update(100, 0);
  check(stick.direction8() == 2, "right is 2");
  stick.update(100, 100);
  check(stick.direction8() == 3, "down-right is 3");
  stick.update(0, 100);
  check(stick.direction8() == 4, "down is 4");
  stick.update(-100, 100);
  check(stick.direction8() == 5, "down-left is 5");
  stick.update(-100, 0);
  check(stick.direction8() == 6, "left is 6");
  stick.update(-100, -100);
  check(stick.direction8() == 7, "up-left is 7");
  stick.update(100, -10);
  check(stick.direction8() == 2, "near-axis nudge stays cardinal");
  stick.update(10, 100);
  check(stick.direction8() == 4, "near-axis nudge stays cardinal (down)");
}

void testResistorLadder() {
  tama::ResistorLadder ladder;

  check(ladder.buttonCount() == 0, "empty ladder reports no buttons");
  check(ladder.read(500) == -1, "empty ladder matches nothing");

  ladder.setReleasedValue(4000);
  ladder.setTolerance(120);
  ladder.calibrate(0, 500);
  ladder.calibrate(1, 1500);
  ladder.calibrate(2, 2500);
  ladder.calibrate(3, 3500);

  check(ladder.buttonCount() == 4, "four buttons calibrated");
  check(ladder.read(4000) == -1, "released reading maps to nothing");
  check(ladder.read(490) == 0, "button 0 matches inside tolerance");
  check(ladder.read(1560) == 1, "button 1 matches inside tolerance");
  check(ladder.read(2380) == 2, "button 2 matches inside tolerance");
  check(ladder.read(3550) == 3, "button 3 matches inside tolerance");
  check(ladder.read(2000) == -1, "reading between bands is no press");
  check(ladder.read(4500) == -1, "outlying reading is no press");

  ladder.calibrate(9, 100);
  check(ladder.buttonCount() == 4, "out-of-range calibration is ignored");
}

void testSnakeBasics() {
  tama::Snake snake(16, 12);
  check(snake.isAlive(), "snake starts alive");
  check(snake.length() == 3, "snake starts with three segments");
  check(snake.score() == 0, "snake starts with no score");
  check(snake.direction() == tama::Direction::Right,
        "snake starts heading right");

  const tama::Cell head = snake.body(0);
  check(snake.body(1).x == head.x - 1 && snake.body(1).y == head.y,
        "body trails behind the head");

  check(snake.step(), "first step survives");
  check(snake.body(0).x == head.x + 1, "head moved one cell right");
}

void testSnakeEating() {
  tama::Snake snake(16, 12);
  const tama::Cell head = snake.body(0);
  check(snake.placeFoodAt(static_cast<uint8_t>(head.x + 1), head.y),
        "food can be placed ahead of the snake");
  check(snake.placeFoodAt(head.x, head.y) == false,
        "food cannot be placed on the body");

  check(snake.step(), "snake survives eating");
  check(snake.length() == 4, "eating grows the snake by one");
  check(snake.score() == 10, "eating awards 10 points");
}

void testSnakeWalls() {
  tama::Snake snake(5, 5);
  check(snake.step(), "step 1 ok");
  check(snake.step(), "step 2 ok");
  check(!snake.step(), "running into the right wall is fatal");
  check(!snake.isAlive(), "snake is dead after the wall");
  check(!snake.step(), "dead snake ignores further steps");
}

void testSnakeTurns() {
  tama::Snake snake(16, 12);
  snake.setDirection(tama::Direction::Left);
  check(snake.direction() == tama::Direction::Right,
        "180-degree reversal is ignored");
  check(snake.step(), "still alive after the ignored reversal");
  check(snake.body(0).x > snake.body(1).x, "kept moving right");

  snake.setDirection(tama::Direction::Down);
  check(snake.step(), "turned down");
  const tama::Cell head = snake.body(0);
  check(snake.body(1).y == head.y - 1, "head moved one row down");
}

void testSnakeSelfCollision() {
  tama::Snake snake(10, 10);
  const tama::Cell start = snake.body(0);

  snake.placeFoodAt(static_cast<uint8_t>(start.x + 1), start.y);
  snake.step();
  snake.placeFoodAt(static_cast<uint8_t>(start.x + 1),
                    static_cast<uint8_t>(start.y + 1));
  snake.setDirection(tama::Direction::Down);
  snake.step();
  snake.setDirection(tama::Direction::Left);
  snake.placeFoodAt(0, 0);
  snake.step();
  snake.setDirection(tama::Direction::Up);
  check(!snake.step(), "running into its own body is fatal");
  check(!snake.isAlive(), "snake is dead after self collision");
}

void testSnakeReset() {
  tama::Snake snake(16, 12);
  snake.step();
  snake.step();
  snake.reset();
  check(snake.isAlive() && snake.length() == 3 && snake.score() == 0 &&
            snake.ticks() == 0,
        "reset restores a fresh snake");
}

}  // namespace

int main() {
  testButtons();
  testJoystick();
  testResistorLadder();
  testSnakeBasics();
  testSnakeEating();
  testSnakeWalls();
  testSnakeTurns();
  testSnakeSelfCollision();
  testSnakeReset();

  if (failures == 0) {
    std::printf("\nAll checks passed.\n");
    return 0;
  }
  std::printf("\n%d check(s) failed.\n", failures);
  return 1;
}
