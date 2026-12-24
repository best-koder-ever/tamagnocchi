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

#include "core/comic.h"
#include "app/fight.h"
#include "core/graveyard.h"
#include "core/minigame.h"
#include "core/mixer.h"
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

// `Comics` is the chooser and `Comic` is the reader. Two screens rather than a
// mode flag, so "back" from a page lands on the list the player picked from.
enum class Screen : uint8_t {
  Home,
  Menu,
  Games,
  Shop,
  Game,
  Result,
  Stats,
  Music,
  Comics,
  Comic,
  Funeral,
  Graveyard,
  Fight,
};

// Feed, Play, Clean, Nuzzle, Shop, Stats, Heal, Music, Comics, Graves, Fight. New
// items go on the end so that adding one never moves the entries the tests and
// the simulator navigate to - which it did the first time.
constexpr uint8_t kMenuItems = 11;

// How long a game shows its instruction before the clock starts. The panel is
// small: an instruction drawn over a field that is already moving hides the
// bottom of that field for the first two seconds, which is exactly when the
// player is trying to look at it.
constexpr float kGameIntro = 2.5f;

constexpr uint8_t kMaxComics = 8;

// 12, not 8: the three built-in chip tunes plus the five or so real recordings
// the card now streams - a limit reached by the music someone actually puts on
// the card, which is the one kind of limit worth raising before it bites.
constexpr uint8_t kMaxSongs = 12;
constexpr uint8_t kSongNameLength = 24;

class App {
 public:
  void begin(uint32_t seed);

  // One frame. `dt` is seconds; `in` is already normalised and edge-detected.
  void tick(float dt, const Input& in);

  // Panel A is the rat, panel B is the interface. Two calls, two canvases.
  // Forget the panel B cache, so the next drawMain draws even if nothing it
  // shows has changed. For anything that writes panel B behind the shell's back.
  void forceRedraw() const { hudValid_ = false; }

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
    uint16_t hz[4] = {0, 0, 0, 0};
    uint8_t volume[4] = {0, 0, 0, 0};
    Wave wave[4] = {Wave::Square, Wave::Square, Wave::Square, Wave::Square};
    // Where each voice is heard: the speaker for a tune, the buzzer for a beep.
    // A game's own note is a beep (Simon Squeak is four notes and nothing else),
    // so it is asked for on the buzzer; everything the music player wants stays
    // on the speaker.
    Out route[4] = {Out::Speaker, Out::Speaker, Out::Speaker, Out::Speaker};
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

  // A streamed track is a WAV on the card, played straight out of a ring buffer
  // by the device: there are no notes to schedule here, so the app only shows
  // it and steers it. It answers the same request the .sng player answers, and
  // the device reports how far the audio actually got so the bar on screen is
  // the audio's own clock rather than a second one that drifts.
  void provideStream(uint32_t durationMs);
  void setStreamPosition(uint32_t ms);
  bool streamLoaded() const { return streamLoaded_; }
  // Ask again for the track the player is pointing at. The card's contents can
  // change under the player - a file arrives or is deleted over the serial port -
  // and after that the one thing that must not happen is a screen still offering
  // a track that is no longer there.
  void reloadSong() { requestSong(songIndex_); }
  // True while a streamed track should be sounding: loaded, playing, not
  // paused, and the Music screen is open - the device feeds the ring on this.
  bool streamWanted() const;

  // What the screen shows, whichever kind of track is loaded, so the Music
  // screen does not have to know which one it is looking at.
  bool trackLoaded() const { return streamLoaded_ || songLoaded_; }
  uint32_t trackDurationMs() const;
  uint32_t trackPositionMs() const;
  bool trackPaused() const;
  bool trackPlaying() const;
  // For the playtester and the simulator: jump straight into a game instead of
  // walking the menu, and read back what the last run scored.
  void playGame(uint8_t index);
  uint32_t lastScore() const { return lastScore_; }
  const RunAward& award() const { return award_; }
  // What a competent player would do this frame, and whether the run is over.
  // Both exist so the playtester can model a *slow* player: the same knowledge,
  // arriving a few frames late, which is the difference between "winnable" and
  // "playable".
  bool gameInputForTest(Input& out) const;
  bool gameOverForTest() const;

  uint8_t songIndex() const { return songIndex_; }

  // The running game's one-line instruction, while it is still worth showing.
  const char* gameHint() const;
  // Which game the Game screen is running - the serial console prints it, so a
  // session driving the board by hand can say what it is looking at.
  uint8_t gameIndex() const { return gameSlot_; }

  // --- content packs ----------------------------------------------------------
  // A game may name a text file on the card (its level table, a story). The app
  // cannot read the card, so it reports what the running game asked for and the
  // product layer hands the bytes back - the same shape as the music player's
  // request. A game whose pack is missing or broken keeps the built-in copy in
  // flash, so no card never means no game.
  const char* takePackRequest();                        // card path wanted, or nullptr
  void providePack(const char* text, uint32_t length);  // nullptr = built-in default


  // --- best scores ---
  // Kept per game and saved, because "beat your best" is the whole reason to
  // press Play a second time - and the player reviews of pet toys are blunt
  // about devices where the numbers never remember anything.
  uint16_t bestScore(uint8_t gameIndex) const {
    return gameIndex < save::kMaxGames ? best_[gameIndex] : 0;
  }
  bool lastRunWasBest() const { return newBest_; }

  // --- comics ---
  // A comic is a file on the card (or the built-in sample in flash). The app
  // holds a borrowed pointer and decodes a page straight into the panel canvas,
  // so a full page of art costs no RAM of its own.
  //
  // The card can hold more than one, so the app keeps only the *names*: the
  // product layer owns the file bytes and hands one over when the player picks
  // it, exactly like the music player. That keeps a second full comic out of RAM.
  void setComicList(const char* const* names, uint8_t count);
  uint8_t comicCount() const { return comicCount_; }
  const char* comicName(uint8_t index) const;
  uint8_t takeComicRequest();   // index, or 0xFF if nothing was asked for
  void provideComic(const uint8_t* bytes, uint32_t length);   // opens the reader
  void setComic(const uint8_t* bytes, uint32_t length);
  ComicError comicError() const { return comicError_; }
  uint16_t comicPages() const { return comic_.pages; }
  uint16_t comicPage() const { return comicPage_; }
  // How long the last page decode took, in microseconds. Zero on the host, where
  // the clock is stubbed out; the board fills it in.
  uint32_t comicDecodeMicros() const;
  // The loaded file, so a diagnostic can time a decode without the app owning a
  // second copy of the page buffer.
  const uint8_t* comicBytes() const { return comicBytes_; }
  uint32_t comicLength() const { return comicLength_; }
  const ComicHeader& comicHeader() const { return comic_; }
  // Test hook, the same shape as playGame: open a comic at page `page`.
  void openComic(uint16_t page);
  bool songPlaying() const { return trackPlaying(); }

  // --- the graveyard ---
  // Every rat that has died, newest first. Kept because the alternative - being
  // silently replaced by the next one - is the thing that makes a virtual pet
  // feel like a spreadsheet. The file on the card belongs to the product layer,
  // like the music and the comics; the app owns the list.
  const Graveyard& graveyard() const { return graves_; }
  // The current rat's name, which is only ever used at the funeral: a name that
  // is on screen all the time would be one more thing to read on a 128 px panel.
  const char* ratName() const { return ratName_; }
  // True once after a grave is added, so the shell knows to rewrite the file.
  bool takeGraveyardDirty();
  // For the shell to hand back what it read at boot. Never called by the app.
  void setGraveyard(const Graveyard& graves) { graves_ = graves; }
  // Test hook: put the pet on its death bed without waiting 24 real hours.
  void forceGoneForTest();

  // --- the fight ---
  // Its own screen rather than a ninth minigame: it has a title and a victory
  // scene of its own, and the shell's instruction banner and result screen would
  // both land on top of them.
  Fight& fight() { return fight_; }
  // The menu entry "Fight!" and the session id the fight pays under. The id is 31,
  // the top of the session's own limit of 32, so it sits clear of every minigame
  // index the save file has room for (16) with the ids 16..30 never used.
  static constexpr uint8_t kFightMenuItem = 10;
  static constexpr uint8_t kFightGameId = 31;
  // The item the machine pays out. Id 17 in the catalogue, and the only reason it
  // has an id at all is that it must be edible.
  static constexpr uint8_t kCandyItem = 17;
  const Fight& fight() const { return fight_; }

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
  // Not static: a comic's parent depends on how many comics the card holds.
  Screen parentOf(Screen screen) const;
  void goBack();
  void activate();
  void startGame(uint8_t gameIndex);
  void tickGame(float dt, const Input& in);
  void note(const char* message);
  uint8_t listLength() const;
  void step(int8_t delta);
  bool useBestItem(ItemKind kind);
  void bury();
  void nameNewRat();

  Pet pet_;
  Wallet wallet_;
  Session session_;
  Minigame* game_ = nullptr;
  uint8_t gameSlot_ = 0;
  const char* packWanted_ = nullptr;   // the running game's pack, until asked

  Screen screen_ = Screen::Home;
  uint8_t sel_ = 0;

  // Panel B is not redrawn when the fight HUD would come out identical - see
  // Fight::hudSignature. The screen and the buffer are part of the match so a
  // different canvas, or coming back to the fight from elsewhere, always draws.
  mutable uint32_t hudSig_ = 0;
  mutable const uint16_t* hudBuf_ = nullptr;
  mutable Screen hudScreen_ = Screen::Home;
  mutable bool hudValid_ = false;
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
  // Pays a finished fight through the session and moves to the result screen.
  void finishFight();
  void requestSong(uint8_t index);
  char songNames_[kMaxSongs][kSongNameLength] = {};
  uint8_t songCount_ = 0;
  uint8_t songIndex_ = 0;
  uint8_t songRequest_ = 0xFF;
  float gameClock_ = 0.0f;   // seconds into the current run
  Graveyard graves_;
  Fight fight_;
  // Where the result screen goes back to: the menu for a fight, the game list for
  // a minigame. Without this the fight dumped the player in the games list, which
  // is not where they came from.
  bool runWasFight_ = false;
  uint8_t candyWon_ = 0;   // sweets from the bonus stage, for the result screen
  char ratName_[kGraveNameLength] = {0};
  bool gravesDirty_ = false;
  uint16_t ratsBorn_ = 1;
  // The stick, smoothed into something a drawing can use: the rat leans the way
  // the player steers, so panel A is playing too.
  int8_t leanX_ = 0;
  int8_t leanY_ = 0;

  uint16_t best_[save::kMaxGames] = {};
  bool newBest_ = false;

  // comics
  void tickComic(float dt, const Input& in);
  const uint8_t* comicBytes_ = nullptr;
  uint32_t comicLength_ = 0;
  ComicHeader comic_ = {};
  ComicCursor comicCursor_ = {};
  ComicError comicError_ = ComicError::NoPages;
  uint16_t comicPage_ = 0;
  void requestComic(uint8_t index);
  uint8_t comicCount_ = 0;
  uint8_t comicIndex_ = 0;
  uint8_t comicRequest_ = 0xFF;
  const char* comicNames_[kMaxComics] = {};
  bool songLoaded_ = false;
  Song song_;
  SongPlayer player_;
  // A streamed (WAV) track: duration from its header, position from the device.
  bool streamLoaded_ = false;
  bool streamPlaying_ = false;
  bool streamPaused_ = false;
  uint32_t streamDurationMs_ = 0;
  uint32_t streamPositionMs_ = 0;

  VoiceWish wish_;
  Sfx sfx_ = Sfx::Count;   // Count means "nothing requested"
};

}  // namespace app
}  // namespace tama
