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
#include "core/song.h"
#include "core/wave.h"
#include "core/session.h"
#include "core/shop.h"
#include "gfx/canvas.h"

namespace tama {
namespace app {

enum class Screen : uint8_t { Home, Menu, Games, Shop, Game, Result, Stats, Music };

// Feed, Play, Clean, Nuzzle, Shop, Stats, Heal, Music. New items go on the end so
// that adding one never moves the entries the tests and the simulator navigate
// to - which it did the first time.
constexpr uint8_t kMenuItems = 8;

constexpr uint8_t kMaxSongs = 8;
constexpr uint8_t kSongNameLength = 24;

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

  // What the app wants on the non-effect voices this frame. Voice 0 belongs to
  // the sound effects, so a squeak or a song never cuts a coin sound short.
  struct VoiceWish {
    uint16_t hz[3] = {0, 0, 0};
    uint8_t volume[3] = {0, 0, 0};
    Wave wave[3] = {Wave::Square, Wave::Square, Wave::Square};
  };
  const VoiceWish& voiceWish() const { return wish_; }

  // --- music ----------------------------------------------------------------
  // The card is not the app's business: main.cpp scans the folder at boot, gives
  // the names, and answers requests by reading and parsing a file. That keeps
  // the whole player - selection, play/pause, what sounds when - testable on the
  // host without a card.
  void setSongList(const char* const* names, uint8_t count);
  // The track main.cpp should load now, or 0xFF. Cleared once taken.
  uint8_t takeSongRequest();
  void provideSong(const Song& song);
  uint8_t songIndex() const { return songIndex_; }
  bool songPlaying() const { return player_.playing() && !player_.paused(); }

  // --- saving ---
  void toRecord(save::Record& rec, uint8_t slot, uint16_t sequence) const;
  void fromRecord(const save::Record& rec);
  bool consumeDirty();   // true once after anything worth saving changed
  void setDay(uint32_t day);

  // The frame governor's lowest levels stop the visual animation while the pet
  // keeps ageing in real time - the rat stops bobbing, it does not stop living.
  void setAnimating(bool on) { animating_ = on; }
  bool animating() const { return animating_; }

 private:
  static Screen parentOf(Screen screen);
  void goBack();
  void activate();
  void startGame(uint8_t gameIndex);
  void tickGame(float dt, const Input& in);
  void note(const char* message);
  uint8_t listLength() const;
  void step(int8_t delta);
  bool useBestItem(ItemKind kind);

  Pet pet_;
  Wallet wallet_;
  Session session_;
  Minigame* game_ = nullptr;
  uint8_t gameSlot_ = 0;

  Screen screen_ = Screen::Home;
  uint8_t sel_ = 0;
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
  bool animating_ = true;
  char toast_[28] = {0};
  // music
  void tickMusic(float dt, const Input& in);
  void handleBack(float dt, const Input& in);
  void requestSong(uint8_t index);
  char songNames_[kMaxSongs][kSongNameLength] = {};
  uint8_t songCount_ = 0;
  uint8_t songIndex_ = 0;
  uint8_t songRequest_ = 0xFF;
  bool songLoaded_ = false;
  Song song_;
  SongPlayer player_;

  VoiceWish wish_;
  Sfx sfx_ = Sfx::Count;   // Count means "nothing requested"
};

}  // namespace app
}  // namespace tama
