// Minigames. Pure C++ - they take input and draw into a gfx::Canvas, which is
// itself Arduino-free, so a game can be unit-tested and rendered on the desktop
// without a board.
//
// Adding a game type is one class + one line in the registry. Adding *levels*
// should be data (plan 9.3); that comes with the .lvl loader.
#pragma once

#include <cstdint>

#include "gfx/canvas.h"

namespace tama {

// Joystick and button, normalised. x/y are -100..100 with 0 centred.
struct Input {
  int8_t x = 0;
  int8_t y = 0;
  bool button = false;
  bool pressed = false;   // edge: true only on the frame the button went down
};

class Minigame {
 public:
  virtual ~Minigame() = default;
  virtual const char* name() const = 0;

  virtual void reset(uint32_t seed) = 0;
  virtual void update(const Input& in, float dtSeconds) = 0;
  // Draw into panel B. Panel A is drawn by the scene, which is how the rat gets
  // to react to your play (plan 4.4).
  virtual void draw(gfx::Canvas& canvas) const = 0;

  virtual bool finished() const = 0;
  virtual uint32_t score() const = 0;

  // The rat's reaction to how you are doing, for panel A.
  enum class Reaction : uint8_t { Cheering, Neutral, Worried };
  virtual Reaction reaction() const { return Reaction::Neutral; }

  // The input a competent player would give this frame. This is how the
  // simulator and the hardware tests play at a human level instead of flailing,
  // and how "is this game winnable at all?" becomes an assertion rather than an
  // opinion. Returns false for a game that cannot say.
  virtual bool demoInput(Input& out) const {
    (void)out;
    return false;
  }
};

// --- the catalogue -----------------------------------------------------------
uint8_t minigameCount();
Minigame* makeMinigame(uint8_t index);   // returns a static instance, or nullptr
uint8_t minigameIndexOf(const char* name);

// The display name of the game at `index`, or "" out of range. Lets a menu be
// built from the registry without instantiating every game.
const char* minigameName(uint8_t index);

}  // namespace tama
