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

// --- the field a minigame may use -------------------------------------------
// The panels are portrait 128x160 and the shell is portrait, so games are
// designed for portrait. These margins are the contract: the top 4 rows and the
// bottom 14 are for score and timer text, and the sides keep a few pixels clear.
// A game that confines itself to a band wastes half the screen, which is what
// Cheese Rush did when its cheese only spawned in rows 20..100.
constexpr int16_t kFieldLeft = 6;
constexpr int16_t kFieldRight = gfx::kPanelWidth - 6;
constexpr int16_t kFieldTop = 18;
constexpr int16_t kFieldBottom = gfx::kPanelHeight - 14;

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

  // One line telling the player what to do, drawn over the game for the first
  // few seconds. Every game must have one: a field appearing with no words is
  // how "the games do not work" happens even when the code is perfect.
  virtual const char* hint() const { return ""; }

  // The concrete control for that objective. The short objective alone often
  // reads like a title ("copy the squeak", "eat and grow") and leaves the
  // player guessing whether to use the stick or button.
  virtual const char* controlHint() const { return ""; }

  // The pitch the game wants sounded right now, or 0 for silence. A game should
  // not know that a pin exists, so it names a frequency and the app hands it to
  // the mixer - which is how Simon Squeak can squeak at you.
  virtual uint16_t toneHz() const { return 0; }

  // The input a competent player would give this frame. This is how the
  // simulator and the hardware tests play at a human level instead of flailing,
  // and how "is this game winnable at all?" becomes an assertion rather than an
  // opinion. Returns false for a game that cannot say.
  virtual bool demoInput(Input& out) const {
    (void)out;
    return false;
  }

  // A text file on the card this game wants when it starts, or nullptr for one
  // that needs no data. The whole card path, e.g. "/tama/levels/millipe.lvl".
  // The app asks the moment the game starts, so the bytes arrive while the
  // instruction card is still on screen.
  virtual const char* packPath() const { return nullptr; }

  // The pack, once the product layer has found it: the file's bytes (not
  // NUL-terminated - use the length), or nullptr for "nothing on the card, use
  // the built-in copy". Called before the first update. A game must still be
  // playable after bad text: the pack is somebody's edit, not a promise.
  virtual void setPack(const char* text, uint32_t length) {
    (void)text;
    (void)length;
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
