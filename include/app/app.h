// -----------------------------------------------------------------------------
// tamagnocchi — the application shell
//
// Everything the player sees and every decision the game makes lives here, and
// none of it knows about Arduino, SPI or the panel driver. It draws into a
// gfx::Canvas and takes an Input, which is why the same code runs on the board,
// in the desktop simulator and in the host tests.
//
// src/product/main.cpp is the thin layer that connects this to pins.
// -----------------------------------------------------------------------------
#pragma once

#include <stdint.h>

#include "core/minigame.h"
#include "core/pet.h"
#include "core/save.h"
#include "core/sfx.h"
#include "core/session.h"
#include "core/shop.h"
#include "gfx/canvas.h"

namespace tama {
namespace app {

enum class Screen : uint8_t { Home, Menu, Shop, Game, Result, Stats };

// Feed, Play, Clean, Nuzzle, Shop, Stats.
constexpr uint8_t kMenuItems = 6;
constexpr uint8_t kGameOrder[] = {0, 1};   // indices into the minigame registry
constexpr uint8_t kGameOrderCount = sizeof(kGameOrder) / sizeof(kGameOrder[0]);

class App {
 public:
  void begin(uint32_t seed);

  // One frame. `dt` is seconds; `in` is already normalised and edge-detected.
  void tick(float dt, const Input& in);

  // Panel A is the rat, panel B is the interface. Two calls, two canvases.
  void drawTop(gfx::Canvas& c) const;
  void drawMain(gfx::Canvas& c) const;

  // --- state, for tests and the shell ---
  Screen screen() const { return screen_; }
  const Pet& pet() const { return pet_; }
  const Wallet& wallet() const { return wallet_; }
  Session& session() { return session_; }
  uint8_t selection() const { return sel_; }
  const char* menuLabel(uint8_t i) const;
  const char* toast() const { return toast_; }

  // The last sound the app wanted, cleared as it is read. The app never touches
  // a pin, so this is how it stays testable.
  Sfx takeSfx();

  // --- saving ---
  void toRecord(save::Record& rec, uint8_t slot, uint16_t sequence) const;
  void fromRecord(const save::Record& rec);
  bool consumeDirty();   // true once after anything worth saving changed
  void setDay(uint32_t day);

 private:
  void goBack();
  void activate();
  void startGame(uint8_t orderIndex);
  void tickGame(float dt, const Input& in);
  void note(const char* message);
  uint8_t listLength() const;
  void step(int8_t delta);

  Pet pet_;
  Wallet wallet_;
  Session session_;
  Minigame* game_ = nullptr;
  uint8_t gameSlot_ = 0;

  Screen screen_ = Screen::Home;
  Screen back_ = Screen::Home;
  uint8_t sel_ = 0;
  uint8_t orderIndex_ = 0;
  uint32_t seed_ = 1;

  RunAward award_;
  uint32_t lastScore_ = 0;
  float navTimer_ = 0.0f;
  bool navHeld_ = false;
  float toastTime_ = 0.0f;
  float backHold_ = 0.0f;
  float anim_ = 0.0f;
  float blink_ = 0.0f;
  bool dirty_ = false;
  char toast_[28] = {0};
  Sfx sfx_ = Sfx::Count;   // Count means "nothing requested"
};

}  // namespace app
}  // namespace tama
