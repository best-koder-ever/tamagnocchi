#include "app/app.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "app/grave.h"

// The desktop build has no micros(); the board has no stdio problem. Only the
// comic page-decode timing uses a clock, and only for a diagnostic counter.
#ifdef ARDUINO
#include <Arduino.h>
#define TAMA_MICROS() micros()
#else
#define TAMA_MICROS() 0u
#endif

#include "app/grave.h"
#include "app/rat.h"
#include "core/mixer.h"
#include "gfx/hud.h"
#include "gfx/sprite.h"

namespace tama {
namespace app {
namespace {

// ---------------------------------------------------------------------------
// The palette, chosen for a cheap TN panel.
//
// These panels have a narrow viewing cone and wash out off-axis: a mid-grey
// glyph is readable dead-on and gone at 20 degrees. So every colour used for
// *text* here is at L>=200 (Rec.601), and `testTextIsBrightEnoughToRead` renders
// every screen and fails the build if any string is drawn dimmer than that. That
// is what stops "a slightly softer grey" creeping back in - the report was right
// and the eye cannot be trusted to hold the line.
//
// Dark colours are still used, but only as *fields* behind bright text, never as
// the text itself.
// ---------------------------------------------------------------------------
constexpr uint16_t kBg = gfx::rgb565(16, 14, 20);       // near black, maximum contrast
constexpr uint16_t kCard = gfx::rgb565(58, 56, 74);     // a bar or card background
constexpr uint16_t kInk = gfx::rgb565(255, 255, 255);   // L255, all primary text
constexpr uint16_t kDim = gfx::rgb565(206, 206, 220);   // L208, secondary text
constexpr uint16_t kAccent = gfx::rgb565(255, 214, 110);  // L214, titles
constexpr uint16_t kGood = gfx::rgb565(150, 255, 170);    // L214
constexpr uint16_t kBad = gfx::rgb565(255, 200, 170);     // L210: a warm warning,
                                                          // because a deep red is
                                                          // L148 and unreadable here
constexpr uint16_t kHeart = gfx::rgb565(255, 150, 170);   // a shape, not text

// Text sizes. The font is 3x5 at scale 1, which is 5 pixels tall on a 128x160
// panel: legible only up close. Scale 3 (9x15) is what the player reads, and
// scale 2 is the floor for a sentence that must fit the width.
constexpr uint8_t kReadScale = 3;    // labels and numbers the player must not guess
constexpr uint8_t kNoteScale = 2;    // sentences and hints
constexpr uint8_t kBrandScale = 2;   // 'TAMAGNOCCHI' at scale 3 is 129px, 1 too wide

// Half deflection moves a list, and back is half deflection too. These were 55
// and 70, which assumed the stick always reaches 100 - it only does once the
// span has been learned, and a weak module may never get there. Half is far
// above the axis deadzone (14) so a resting stick is still silent, and low
// enough that "back" is always reachable. Games are unaffected: tick() returns
// before this for Screen::Game, so holding left in a game cannot abort it.
constexpr int8_t kNavDeadzone = 40;
constexpr int8_t kBackDeflection = -50;
constexpr float kRepeatDelay = 0.20f;
constexpr float kBackHoldTime = 0.35f;
// Reading speed, not repeat speed: a held stick turns a page about every half
// second, which is enough to read a panel and slow enough not to skip one.
constexpr float kComicRepeat = 0.5f;

uint16_t barColour(float v) {
  if (v < 25.0f) return kBad;
  if (v < 55.0f) return kAccent;
  return kGood;
}


// Label on its own line, value bar underneath. Used where the label is a real
// word ('Discipline') rather than a two-letter code, because a word plus a bar
// side by side does not fit 128 pixels at a readable size.
void stackedBar(gfx::Canvas& c, int16_t x, int16_t y, const char* label, float value,
                uint16_t colour) {
  gfx::drawText(c, label, x, y, kInk, kReadScale);
  const int16_t by = static_cast<int16_t>(y + gfx::kFontHeight * kReadScale + 1);
  const int16_t bw = static_cast<int16_t>(gfx::kPanelWidth - x * 2);
  float v = value < 0.0f ? 0.0f : (value > 100.0f ? 100.0f : value);
  c.frameRect(x, by, bw, 7, kDim);
  const int16_t fill = static_cast<int16_t>(bw * v / 100.0f);
  if (fill > 2) c.rect(static_cast<int16_t>(x + 1), by, static_cast<int16_t>(fill - 2), 5, colour);
}

void heartIcon(gfx::Canvas& c, int16_t x, int16_t y, bool full) {
  const uint16_t col = full ? kHeart : gfx::rgb565(70, 64, 80);
  c.circle(static_cast<int16_t>(x + 2), y, 3, col);
  c.circle(static_cast<int16_t>(x + 7), y, 3, col);
  c.triangle(x, static_cast<int16_t>(y + 2), static_cast<int16_t>(x + 9),
             static_cast<int16_t>(y + 2), static_cast<int16_t>(x + 5),
             static_cast<int16_t>(y + 8), col);
}

void arrow(gfx::Canvas& c, int16_t x, int16_t y, uint16_t colour) {
  c.triangle(x, y, static_cast<int16_t>(x + 6), static_cast<int16_t>(y + 4), x,
             static_cast<int16_t>(y + 8), colour);
}

}  // namespace

// ---------------------------------------------------------------------------
// catalogue and navigation
// ---------------------------------------------------------------------------

const char* App::menuLabel(uint8_t i) const {
  static const char* const kLabels[kMenuItems] = {"Feed",  "Play",   "Clean", "Pet",    "Shop",
                                                  "Stats", "Heal",   "Music", "Comics", "Graves",
                                                  "Fight!"};
  return i < kMenuItems ? kLabels[i] : "";
}

uint8_t App::listLength() const {
  switch (screen_) {
    case Screen::Menu: return kMenuItems;
    case Screen::Games: return minigameCount();
    case Screen::Comics: return comicCount_;
    case Screen::Shop: return catalogueSize();
    case Screen::Graveyard: return graves_.count();
    default: return 0;
  }
}

void App::step(int8_t delta) {
  const uint8_t n = listLength();
  if (n == 0) return;
  int16_t next = static_cast<int16_t>(sel_) + delta;
  if (next < 0) next = n - 1;
  if (next >= n) next = 0;
  sel_ = static_cast<uint8_t>(next);
}

// ---------------------------------------------------------------------------
// lifecycle
// ---------------------------------------------------------------------------

void App::begin(uint32_t seed) {
  seed_ = seed ? seed : 1;
  pet_ = Pet();
  wallet_ = Wallet();
  session_.setDay(0);
  game_ = nullptr;
  gameSlot_ = 0;
  packWanted_ = nullptr;
  screen_ = Screen::Home;
  sel_ = 0;
  anim_ = 0.0f;
  navTimer_ = 0.0f;
  navHeld_ = false;
  backHold_ = 0.0f;
  toast_[0] = '\0';
  toastTime_ = 0.0f;
  dirty_ = true;
  graves_ = Graveyard();
  gravesDirty_ = false;
  ratsBorn_ = 1;
  nameNewRat();
}

// A name for the rat that just started. Derived from the seed and how many rats
// this save has had, so the same save always produces the same names and a test
// can pin them - but two rats in a row are not called Nutmeg twice.
void App::nameNewRat() {
  tama::ratName(ratsBorn_ * 7919u + seed_, ratName_, kGraveNameLength);
}

bool App::takeGraveyardDirty() {
  const bool was = gravesDirty_;
  gravesDirty_ = false;
  return was;
}

void App::forceGoneForTest() {
  Pet dead = pet_;
  // Age it until it faints, then hold it fainted long enough to be gone. Done
  // through the real update path rather than a setter, so the test exercises the
  // same transitions the toy does.
  for (int i = 0; i < 200000 && !dead.isFainted() && !dead.isGone(); ++i) dead.update(30.0f);
  for (int i = 0; i < 200 && !dead.isGone(); ++i) dead.update(600.0f);
  pet_ = dead;
}

// Bury the rat and start the next one. The whole point of the graveyard: the toy
// remembers, so the player has something to lose.
void App::bury() {
  Grave g;
  uint16_t i = 0;
  for (; ratName_[i] != '\0' && i + 1 < kGraveNameLength; ++i) g.name[i] = ratName_[i];
  g.name[i] = '\0';
  const float minutes = pet_.ageMinutes();
  g.minutes = static_cast<uint16_t>(minutes > 65535.0f ? 65535 : (minutes < 0.0f ? 0 : minutes));
  g.stage = static_cast<uint8_t>(pet_.stage());
  const uint32_t day = session_.day();
  g.day = static_cast<uint16_t>(day > 65535u ? 65535u : day);
  const float care = pet_.careQuality();
  g.care = static_cast<uint8_t>(care < 0.0f ? 0 : (care > 100.0f ? 100 : care));

  graves_.add(g);
  gravesDirty_ = true;

  ++ratsBorn_;
  pet_.reset();
  nameNewRat();
  // Land in the yard rather than back at the pet. The point of burying is to see
  // the row you have added to: dropping the player straight onto a brand-new rat
  // makes the old one look replaced, which is the exact feeling this exists to
  // avoid.
  screen_ = Screen::Graveyard;
  sel_ = 0;
  game_ = nullptr;
  note("rest well");
  sfx_ = Sfx::Lose;
  dirty_ = true;
}

void App::setDay(uint32_t day) { session_.setDay(day); }

// ---------------------------------------------------------------------------
// music
// ---------------------------------------------------------------------------

void App::setSongList(const char* const* names, uint8_t count) {
  songCount_ = count > kMaxSongs ? kMaxSongs : count;
  for (uint8_t i = 0; i < songCount_; ++i) {
    snprintf(songNames_[i], kSongNameLength, "%s", names[i]);
  }
  if (songIndex_ >= songCount_) songIndex_ = 0;
}

const char* App::gameHint() const {
  // Two and a half seconds is long enough to read four words and short enough
  // that it is gone before it gets in the way.
  if (screen_ != Screen::Game || game_ == nullptr || gameClock_ > kGameIntro) return "";
  return game_->hint();
}

const char* App::takePackRequest() {
  const char* w = packWanted_;
  packWanted_ = nullptr;
  return w;
}

void App::providePack(const char* text, uint32_t length) {
  if (game_ == nullptr) return;
  game_->setPack(text, length);
}

uint8_t App::takeSongRequest() {
  const uint8_t r = songRequest_;
  songRequest_ = 0xFF;
  return r;
}

void App::provideSong(const Song& song) {
  song_ = song;
  songLoaded_ = true;
  streamLoaded_ = false;
  player_.play(&song_);
}

void App::provideStream(uint32_t durationMs) {
  player_.stop();
  songLoaded_ = false;
  streamLoaded_ = durationMs > 0;
  streamPlaying_ = streamLoaded_;
  streamPaused_ = false;
  streamDurationMs_ = durationMs;
  streamPositionMs_ = 0;
}

void App::setStreamPosition(uint32_t ms) { streamPositionMs_ = ms; }

bool App::streamWanted() const {
  return streamLoaded_ && streamPlaying_ && !streamPaused_ && screen_ == Screen::Music;
}

uint32_t App::trackDurationMs() const {
  if (streamLoaded_) return streamDurationMs_;
  return songLoaded_ ? player_.durationMs() : 0;
}

uint32_t App::trackPositionMs() const {
  if (streamLoaded_) return streamPositionMs_;
  return songLoaded_ ? player_.positionMs() : 0;
}

bool App::trackPaused() const { return streamLoaded_ ? streamPaused_ : player_.paused(); }

bool App::trackPlaying() const {
  if (streamLoaded_) return streamPlaying_ && !streamPaused_;
  return player_.playing() && !player_.paused();
}

void App::requestSong(uint8_t index) {
  player_.stop();
  songLoaded_ = false;
  streamLoaded_ = false;
  streamPlaying_ = false;
  streamPaused_ = false;
  streamDurationMs_ = 0;
  streamPositionMs_ = 0;
  songIndex_ = index;
  songRequest_ = index;
}

void App::tickMusic(float dt, const Input& in) {
  // Up and down choose a track, the button plays and pauses, left goes back.
  if (navTimer_ > 0.0f) navTimer_ -= dt;
  if (songCount_ > 0 && navTimer_ <= 0.0f) {
    if (in.y >= kNavDeadzone) {
      navTimer_ = kRepeatDelay;
      requestSong(static_cast<uint8_t>((songIndex_ + 1) % songCount_));
      sfx_ = Sfx::Blip;
    } else if (in.y <= -kNavDeadzone) {
      navTimer_ = kRepeatDelay;
      requestSong(static_cast<uint8_t>((songIndex_ + songCount_ - 1) % songCount_));
      sfx_ = Sfx::Blip;
    }
  }

  // A streamed track has no notes to hand the mixer: the samples are already
  // being read off the card by the device, and this only decides whether they
  // should be sounding. The device loops the file, so it never "finishes".
  if (streamLoaded_) {
    if (in.pressed) {
      streamPaused_ = !streamPaused_;
      streamPlaying_ = true;
      sfx_ = Sfx::Blip;
    }
    return;
  }

  if (in.pressed && songLoaded_) {
    if (!player_.playing() && !player_.paused()) {
      // The track has run out: the button starts it again rather than toggling
      // a pause on a song that is no longer playing, which did nothing at all
      // and left the screen saying "finished" until another track was picked.
      player_.play(&song_);
    } else {
      player_.setPaused(!player_.paused());
    }
    sfx_ = Sfx::Blip;
  }

  if (songLoaded_ && !player_.paused()) {
    player_.update(static_cast<uint32_t>(dt * 1000.0f));
    SongPlayer::VoiceState v[kSongVoices];
    player_.voices(v);
    // Mixer voices 1..3 carry the song's three voices; voice 0 is the effects,
    // so a blip never stops the music. All three are mapped - before this the
    // third line of a track file was parsed and then dropped, which is why the
    // percussion never sounded.
    for (uint8_t i = 0; i < kSongVoices; ++i) {
      const tama::Wave w = v[i].hz == 0 ? tama::Wave::Triangle : v[i].wave;
      wish_.hz[kMusicVoice0 + i] = v[i].hz;
      wish_.volume[kMusicVoice0 + i] = v[i].volume;
      wish_.wave[kMusicVoice0 + i] = w;
      wish_.route[kMusicVoice0 + i] = Out::Speaker;   // music is the speaker's job
    }
  } else {
    // Paused means silent, not "holding a steady note": leaving the pitch
    // sounding turns a pause into a drone. The mixer's envelope makes both
    // edges click-free, so this is safe to do on any frame.
    wish_.hz[kMusicVoice0] = 0;
    wish_.hz[kMusicVoice0 + 1] = 0;
    wish_.hz[kMusicVoice0 + 2] = 0;
  }
}

Sfx App::takeSfx() {
  const Sfx s = sfx_;
  sfx_ = Sfx::Count;
  return s;
}

bool App::consumeDirty() {
  const bool was = dirty_;
  dirty_ = false;
  return was;
}

void App::note(const char* message) {
  snprintf(toast_, sizeof toast_, "%s", message);
  toastTime_ = 1.8f;
}

void App::toRecord(save::Record& rec, uint8_t slot, uint16_t sequence) const {
  rec.pet = pet_.snapshot();
  rec.wallet = wallet_;
  rec.day = session_.day();
  rec.earnedToday = session_.earnedToday();
  rec.playedMask = session_.playedMask();
  for (uint8_t i = 0; i < save::kMaxGames; ++i) rec.bestScore[i] = best_[i];
  for (uint8_t i = 0; i < kGraveNameLength; ++i) rec.ratName[i] = ratName_[i];
  rec.ratsBorn = ratsBorn_;
  rec.slot = slot;
  rec.sequence = sequence;
}

void App::fromRecord(const save::Record& rec) {
  pet_.restore(rec.pet);
  wallet_ = rec.wallet;
  session_.restoreDay(rec.day, rec.earnedToday, rec.playedMask);
  for (uint8_t i = 0; i < save::kMaxGames; ++i) best_[i] = rec.bestScore[i];
  // A record from before names existed has an empty one: name this rat rather
  // than showing a blank at its funeral.
  ratsBorn_ = rec.ratsBorn == 0 ? 1 : rec.ratsBorn;
  if (rec.ratName[0] == '\0') {
    nameNewRat();
  } else {
    for (uint8_t i = 0; i < kGraveNameLength; ++i) ratName_[i] = rec.ratName[i];
    ratName_[kGraveNameLength - 1] = '\0';
  }
  screen_ = Screen::Home;
  sel_ = 0;
  game_ = nullptr;
  dirty_ = false;
}

// ---------------------------------------------------------------------------
// actions
// ---------------------------------------------------------------------------

// Where "back" goes, derived from the screen itself. This used to be a field
// written on the way in and *not* rewound on the way out, so Home -> Menu ->
// Shop -> back landed on Menu with back_ still pointing at Menu: the stick then
// did nothing and the player was stuck in the menu for good. A parent that is a
// function of the screen cannot go stale.
Screen App::parentOf(Screen screen) const {
  switch (screen) {
    case Screen::Menu:
    case Screen::Games:
    case Screen::Shop:
    case Screen::Stats:
    case Screen::Music:
    case Screen::Comics:
    case Screen::Graveyard:
    case Screen::Fight:
      return screen == Screen::Menu ? Screen::Home : Screen::Menu;
    case Screen::Funeral:
      // Deliberately unreachable: goBack() is never called from the funeral,
      // because walking away from a dead rat is not an option the toy offers.
      return Screen::Home;
    case Screen::Comic:
      // With one comic the reader was opened straight from the menu, so back
      // goes there; with several the player came through the chooser, so back
      // belongs to the list they picked from.
      return comicCount_ > 1 ? Screen::Comics : Screen::Menu;
    case Screen::Game:
    case Screen::Result:
      return Screen::Games;
    case Screen::Home:
      break;
  }
  return Screen::Home;
}

// Holding the stick left is "back", so the button stays "yes". The music screen
// needs this too, and it returns before the list navigation, so it calls this
// rather than growing a second copy of the timer.
void App::handleBack(float dt, const Input& in) {
  if (in.x > kBackDeflection) {
    backHold_ = 0.0f;
    return;
  }
  backHold_ += dt;
  if (backHold_ >= kBackHoldTime && screen_ != Screen::Home) {
    backHold_ = 0.0f;
    goBack();
  }
}

void App::goBack() {
  screen_ = parentOf(screen_);
  sel_ = 0;
  game_ = nullptr;
}

bool App::gameInputForTest(Input& out) const {
  return game_ != nullptr && game_->demoInput(out);
}

bool App::gameOverForTest() const { return game_ == nullptr || game_->finished(); }

void App::playGame(uint8_t gameIndex) {
  screen_ = Screen::Games;
  sel_ = gameIndex;
  startGame(gameIndex);
}

void App::startGame(uint8_t gameIndex) {
  if (gameIndex >= minigameCount()) return;
  gameSlot_ = gameIndex;
  gameClock_ = 0.0f;
  game_ = makeMinigame(gameSlot_);
  if (game_ == nullptr) return;
  // A game that reads a file from the card asks for it now: the product layer
  // serves it during the instruction card, before the first update.
  packWanted_ = game_->packPath();
  // A different seed every run, so the field is never the same twice.
  game_->reset(seed_ + static_cast<uint32_t>(anim_ * 60.0f) * 2654435761u);
  sfx_ = Sfx::Play;
  screen_ = Screen::Game;
}

// Uses the cheapest owned item of `kind` that would actually do something, and
// applies its effects. Returns false when there is nothing worth using.
bool App::useBestItem(ItemKind kind) {
  const ItemDef* best = nullptr;
  for (uint8_t i = 0; i < catalogueSize(); ++i) {
    const ItemDef* item = &catalogue()[i];
    if (item->kind != kind) continue;
    if (wallet_.count(item->id) == 0) continue;
    if (best == nullptr || item->price < best->price) best = item;
  }
  if (best == nullptr) return false;

  // Check the effect lands before spending the item, so nothing is wasted.
  const bool wouldHelp = (kind == ItemKind::Food && pet_.hunger() > 2.0f) ||
                         (kind == ItemKind::Health && pet_.health() < 100.0f);
  if (!wouldHelp) return false;

  Wallet after;
  if (!consume(wallet_, best->id, after)) return false;
  if (!pet_.nourish(static_cast<float>(best->hunger), static_cast<float>(best->happiness),
                    static_cast<uint8_t>(best->hearts))) {
    return false;   // the pet refused; do not charge for it
  }
  wallet_ = after;
  return true;
}

void App::activate() {
  switch (screen_) {
    case Screen::Funeral:
      // Reached only from tick when the pet is gone; the press that gets here is
      // the one that buries it.
      bury();
      break;

    case Screen::Graveyard:
      // Nothing to open: a grave is a record, not a door. Kept as a case so the
      // switch stays exhaustive and a future addition has to think about it.
      sfx_ = Sfx::Blip;
      break;

    case Screen::Fight:
      // The fight consumes its own input - a press there is a punch - so the
      // shell must not also treat it as "activate this screen".
      break;

    case Screen::Home:
      screen_ = Screen::Menu;
      sel_ = 0;
      sfx_ = Sfx::Blip;
      break;

    case Screen::Menu:
      switch (sel_) {
        case 0:
          // Prefer a bought treat: that is what makes the shop mean anything.
          // A plain feed is always available so care never becomes impossible.
          if (useBestItem(ItemKind::Food)) {
            note("yum!");
            sfx_ = Sfx::Eat;
            dirty_ = true;
          } else if (pet_.feed()) {
            note("yum!");
            sfx_ = Sfx::Eat;
            dirty_ = true;
          } else {
            note("not now");
            sfx_ = Sfx::No;
          }
          break;
        case 1: screen_ = Screen::Games; sel_ = 0; break;
        case 2:
          if (pet_.clean()) { note("so clean"); sfx_ = Sfx::Yes; } else { note("not now"); sfx_ = Sfx::No; }
          dirty_ = true;
          break;
        case 3:
          if (pet_.pet()) { note("brrrp"); sfx_ = Sfx::Yes; } else { note("not now"); sfx_ = Sfx::No; }
          dirty_ = true;
          break;
        case 4: screen_ = Screen::Shop; sel_ = 0; break;
        case 5: screen_ = Screen::Stats; sel_ = 0; break;
        case 7: screen_ = Screen::Music; sel_ = 0; requestSong(songCount_ == 0 ? 0xFF : 0); break;
        case 8:
          // With one comic the list is a pointless extra tap, so it opens the
          // page directly; with several, the player picks.
          if (comicCount_ <= 1) {
            screen_ = Screen::Comic;
            sel_ = 0;
            comicCursor_.begin(comic_.pages);
            comicPage_ = 0;
          } else {
            screen_ = Screen::Comics;
            sel_ = 0;
          }
          sfx_ = Sfx::Blip;
          break;
        case 9: screen_ = Screen::Graveyard; sel_ = 0; break;
        case 10:
          fight_.begin(seed_ ^ static_cast<uint32_t>(session_.day()));
          screen_ = Screen::Fight;
          sfx_ = Sfx::Play;
          break;
        case 6:
          // Heal. A fainted rat used to be revivable only with a medicine item,
          // and a player who had none had no move left except to watch the
          // 24-hour clock run: the funeral existed before any way to avoid it.
          // The plan always had three routes back, so this is the missing one.
          if (pet_.isFainted()) {
            if (pet_.reviveFree(session_.day())) {
              note("back with us");
              sfx_ = Sfx::Win;
              dirty_ = true;
            } else if (useBestItem(ItemKind::Health)) {
              note("medicine!");
              sfx_ = Sfx::Win;
              dirty_ = true;
            } else if (pet_.reviveByCare()) {
              note("nuzzled back");
              sfx_ = Sfx::Yes;
              dirty_ = true;
            } else {
              // Out of free revives for today and out of medicine. Say what to
              // do instead of refusing silently.
              note("come back tomorrow");
              sfx_ = Sfx::No;
            }
          } else if (useBestItem(ItemKind::Health)) {
            note("better!");
            sfx_ = Sfx::Yes;
            dirty_ = true;
          } else {
            note("nothing to use");
            sfx_ = Sfx::No;
          }
          break;
        default: break;
      }
      break;

    case Screen::Games:
      startGame(sel_);
      break;

    case Screen::Shop: {
      const ItemDef* item = findItem(static_cast<uint8_t>(sel_ + 1));
      if (item == nullptr) break;
      if (wallet_.owns(item->id) && item->maxStack == 0) {
        note("already have it");
        sfx_ = Sfx::No;
        break;
      }
      Wallet next;
      if (tryBuy(wallet_, item->id, next)) {
        wallet_ = next;
        note("bought!");
        sfx_ = Sfx::Coin;
        dirty_ = true;
      } else {
        note("not enough coins");
        sfx_ = Sfx::No;
      }
      break;
    }

    case Screen::Music:
      // The button is play/pause there, not "activate".
      break;

    case Screen::Comics:
      if (sel_ < comicCount_) {
        requestComic(sel_);
        screen_ = Screen::Comic;
        sfx_ = Sfx::Blip;
      }
      break;

    case Screen::Comic:
      // The button turns the page, which tickComic already does from the edge.
      break;

    case Screen::Result:
      if (runWasFight_) {
        // Back to the menu with the cursor on Fight!, so another round is one
        // press away and the player is not dumped in the games list.
        screen_ = Screen::Menu;
        sel_ = kFightMenuItem;
        runWasFight_ = false;
      } else {
        // Back to the game list, so playing again is one press away.
        screen_ = Screen::Games;
        sel_ = gameSlot_;
      }
      game_ = nullptr;
      sfx_ = Sfx::Blip;
      break;

    case Screen::Game:
    case Screen::Stats:
      goBack();
      break;
  }
}

// ---------------------------------------------------------------------------
// update
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// comics
// ---------------------------------------------------------------------------

// How long the last page decode took, for the "page turn" report. A plain
// file-scope counter rather than a member: the reader is the only writer and the
// serial command the only reader.
//
// The clock is conditional (see the top of the file) because this file is
// compiled for the desktop too. On the host the counter stays zero and nothing
// depends on it - the decode itself is identical either way.
uint32_t g_comicDecodeUs = 0;
uint32_t App::comicDecodeMicros() const { return g_comicDecodeUs; }

void App::setComicList(const char* const* names, uint8_t count) {
  comicCount_ = count > kMaxComics ? kMaxComics : count;
  for (uint8_t i = 0; i < comicCount_; ++i) comicNames_[i] = names[i];
  if (comicIndex_ >= comicCount_) comicIndex_ = 0;
}

const char* App::comicName(uint8_t index) const {
  return index < comicCount_ ? comicNames_[index] : "";
}

uint8_t App::takeComicRequest() {
  const uint8_t r = comicRequest_;
  comicRequest_ = 0xFF;
  return r;
}

void App::requestComic(uint8_t index) {
  if (index >= comicCount_) return;
  comicIndex_ = index;
  comicRequest_ = index;
}

// The product hands the bytes back after a request; this is where the reader
// actually opens them, so the chooser and the reader cannot disagree about
// which comic is on screen.
void App::provideComic(const uint8_t* bytes, uint32_t length) {
  setComic(bytes, length);
  comicCursor_.begin(comicError_ == ComicError::None ? comic_.pages : 0);
  comicPage_ = 0;
  screen_ = Screen::Comic;
}

void App::setComic(const uint8_t* bytes, uint32_t length) {
  comicBytes_ = bytes;
  comicLength_ = bytes == nullptr ? 0 : length;
  comicError_ = parseComicHeader(comicBytes_, comicLength_, comic_);
  comicCursor_.begin(comicError_ == ComicError::None ? comic_.pages : 0);
  comicPage_ = 0;
}

void App::openComic(uint16_t page) {
  screen_ = Screen::Comic;
  comicCursor_.begin(comic_.pages);
  comicCursor_.page = page < comic_.pages ? page : 0;
  comicPage_ = comicCursor_.page;
}

void App::tickComic(float dt, const Input& in) {
  if (navTimer_ > 0.0f) navTimer_ -= dt;
  const bool advance = in.x >= kNavDeadzone || in.y <= -kNavDeadzone || in.pressed;
  const bool back = in.y >= kNavDeadzone;
  if (navTimer_ > 0.0f) {
    // A held direction turns pages at a readable rate rather than as fast as the
    // stick repeats.
    return;
  }
  if (advance) {
    const uint16_t before = comicCursor_.page;
    comicCursor_.next();
    if (comicCursor_.page != before) {
      sfx_ = Sfx::Blip;
      navTimer_ = kComicRepeat;
    }
  } else if (back) {
    const uint16_t before = comicCursor_.page;
    comicCursor_.previous();
    if (comicCursor_.page != before) {
      sfx_ = Sfx::Blip;
      navTimer_ = kComicRepeat;
    }
  }
  comicPage_ = comicCursor_.page;
}

void App::tickGame(float dt, const Input& in) {
  gameClock_ += dt;
  if (game_ == nullptr) {
    goBack();
    return;
  }
  // The instruction owns the panel until it has been read, and the game does not
  // run underneath it: whatever it hid would be a thing the player never saw.
  if (gameClock_ <= kGameIntro) return;
  game_->update(in, dt);
  if (!game_->finished()) return;

  lastScore_ = game_->score();
  newBest_ = false;
  if (gameSlot_ < save::kMaxGames) {
    const uint32_t capped = lastScore_ > 0xFFFFu ? 0xFFFFu : lastScore_;
    if (capped > best_[gameSlot_]) {
      best_[gameSlot_] = static_cast<uint16_t>(capped);
      newBest_ = true;
    }
  }
  award_ = session_.award(gameSlot_, game_->score(), pet_, wallet_);
  // A run that paid nothing gets the sad noise; anything else is a win.
  sfx_ = award_.coins > 0 ? Sfx::Win : Sfx::Lose;
  // Coins, joy and the day's takings all moved, so this is worth a save.
  dirty_ = true;
  screen_ = Screen::Result;
}

void App::finishFight() {
  const Fight& f = fight_;
  lastScore_ = f.score();
  // The fight has no best-score slot: it pays under id 31 (kFightGameId), and the
  // save file records bests only for the 16 minigame indices. Paying it through
  // the session is fine - the session has its own limit of 32 ids and a persisted
  // mask - but there is nowhere to record a best, so the result screen simply
  // does not claim one.
  newBest_ = false;

  // What is at stake, and the rule the stage exists for: only a win reaches the
  // machine, and taking the machine apart costs the whole payout - coins and
  // sweets both. Stopping while it still has life in it keeps them.
  const bool reachedMachine = f.phase() == FightPhase::Bonus;
  const bool lostTheLot = reachedMachine && f.machineBroke();
  if (reachedMachine && !lostTheLot) {
    candyWon_ = f.candyWon();
    award_ = session_.award(kFightGameId, lastScore_, pet_, wallet_);
    if (candyWon_ > 0) wallet_.addCount(kCandyItem, static_cast<int8_t>(candyWon_));
    sfx_ = award_.coins > 0 ? Sfx::Win : Sfx::Lose;
  } else {
    // No award call at all: asking for zero would still mark the fight as played
    // today and deny the first-of-the-day bonus to the next one.
    award_ = RunAward{};
    candyWon_ = 0;
    sfx_ = Sfx::Lose;
  }
  dirty_ = true;
  runWasFight_ = true;
  game_ = nullptr;
  screen_ = Screen::Result;
}

void App::tick(float dt, const Input& in) {
  if (dt <= 0.0f) dt = 0.001f;

  // A little smoothing, so the rat leans into a turn instead of snapping: the
  // target is the stick divided by 40, clamped, which is about 2 px at half
  // deflection and 3 px at full.
  {
    const int8_t wantX = static_cast<int8_t>(in.x / 40);
    const int8_t wantY = static_cast<int8_t>(in.y / 40);
    const auto approach = [dt](int8_t now, int8_t want) {
      const float next = now + (want - now) * (dt * 12.0f > 1.0f ? 1.0f : dt * 12.0f);
      return static_cast<int8_t>(next < 0 ? (next > -3 ? next - 0.5f : -3)
                                          : (next < 3 ? next + 0.5f : 3));
    };
    leanX_ = approach(leanX_, wantX);
    leanY_ = approach(leanY_, wantY);
  }
  if (animating_) anim_ += dt;
  if (toastTime_ > 0.0f) toastTime_ -= dt;

  pet_.update(dt);

  // Death is the one thing the toy does not let the player walk past. It takes
  // over any screen except a run in progress and the result of that run, which
  // are allowed to finish so a score already earned is still seen.
  if (pet_.isGone() && screen_ != Screen::Funeral && screen_ != Screen::Game &&
      screen_ != Screen::Result && screen_ != Screen::Fight) {
    screen_ = Screen::Funeral;
    sel_ = 0;
    game_ = nullptr;
    sfx_ = Sfx::Lose;
    dirty_ = true;
  }

  // Voices 1..3 belong to the app: a game's squeak, or the music player.
  wish_.hz[1] = 0;
  wish_.hz[2] = 0;
  wish_.hz[3] = 0;
  wish_.route[1] = Out::Speaker;
  wish_.route[2] = Out::Speaker;
  wish_.route[3] = Out::Speaker;

  if (screen_ == Screen::Game) {
    wish_.hz[1] = game_ != nullptr ? game_->toneHz() : 0;
    wish_.volume[1] = 150;
    wish_.wave[1] = Wave::Triangle;
    // A game's note is a beep, not music: Simon Squeak is four pitches and that
    // is the whole game, so it goes to the buzzer while the speaker stays free.
    wish_.route[1] = Out::Buzzer;
    tickGame(dt, in);
    return;
  }

  if (screen_ == Screen::Fight) {
    // Out is only offered when a round is not being played: left is how you walk
    // in a fight, so a held-left back would quit every time you retreat.
    if (fight_.phase() != FightPhase::Fight) {
      handleBack(dt, in);
      if (screen_ != Screen::Fight) return;
      // A press here used to silently restart the fight, so a run that earned
      // nothing never said so and the coins the fight pays were never minted.
      // Only a finished fight, not the title card: the press that starts a round
      // is a press on a phase that is also "not Fight", and swallowing it left the
      // toy sitting on "press to fight" forever. A win is not finished here: it
      // goes to the bonus stage, which Fight itself enters, and the payout waits
      // until the machine is done.
      const FightPhase ended = fight_.phase();
      if (ended == FightPhase::Lost && in.pressed) {
        finishFight();
        return;
      }
      if (ended == FightPhase::Bonus && fight_.bonusFinished()) {
        finishFight();
        return;
      }
    }
    if (screen_ == Screen::Fight) {
      fight_.update(in, dt);
      const Sfx fromFight = fight_.takeSfx();
      if (fromFight != Sfx::Count) sfx_ = fromFight;
    }
    return;
  }

  if (screen_ == Screen::Music) {
    handleBack(dt, in);
    if (screen_ == Screen::Music) tickMusic(dt, in);   // back may have left it
    return;
  }

  if (screen_ == Screen::Comic) {
    handleBack(dt, in);
    if (screen_ == Screen::Comic) tickComic(dt, in);
    return;
  }

  if (screen_ == Screen::Funeral) {
    // One press to bury. No back, no stick: this is the one screen in the toy
    // that insists on being acknowledged.
    if (in.pressed) bury();
    return;
  }

  // Navigation: one step on the push, then a repeat while it is held.
  const bool up = in.y >= kNavDeadzone;
  const bool down = in.y <= -kNavDeadzone;
  const bool pushing = up || down;
  if (pushing) {
    if (!navHeld_) {
      step(up ? -1 : 1);
      navTimer_ = kRepeatDelay;
    } else {
      navTimer_ -= dt;
      if (navTimer_ <= 0.0f) {
        step(up ? -1 : 1);
        navTimer_ = kRepeatDelay;
      }
    }
  } else {
    navTimer_ = 0.0f;
  }
  navHeld_ = pushing;

    handleBack(dt, in);

  if (in.pressed && screen_ != Screen::Game) activate();
}

// ---------------------------------------------------------------------------
// drawing — panel A is the rat, panel B is the interface
// ---------------------------------------------------------------------------

void App::drawTop(gfx::Canvas& c) const {
  c.fill(kBg);

  if (screen_ == Screen::Fight) {
    fight_.drawArena(c);
    return;
  }

  if (screen_ == Screen::Funeral) {
    // The one screen in the toy that is a picture rather than a status panel.
    drawFuneralScene(c, anim_, ratName_[0]);
    return;
  }

  if (screen_ == Screen::Graveyard) {
    drawYardScene(c, anim_, graves_.count());
    return;
  }

  if (screen_ == Screen::Game && game_ != nullptr) {
    // During a game panel A belongs to the rat's reactions, which is the whole
    // point of having two screens.
    const Minigame::Reaction r = game_->reaction();
    const Mood mood = r == Minigame::Reaction::Cheering ? Mood::Happy
                      : r == Minigame::Reaction::Worried ? Mood::Neutral
                                                         : Mood::Neutral;
    drawRat(c, mood, anim_, gfx::rgb565(170, 160, 152), gfx::rgb565(226, 218, 210), leanX_,
            leanY_);
    // The rat says how the game is going, and it says it as a picture: a ring
    // of gold stars when the run is going well, a blue sweat drop when it is
    // going badly. The words "yes!" and "..." used to sit there.
    if (r == Minigame::Reaction::Cheering) {
      for (uint8_t i = 0; i < 5; ++i) {
        const float a = anim_ * 2.4f + static_cast<float>(i) * 1.2566f;
        gfx::hud::star(c, static_cast<int16_t>(64 + cosf(a) * 46.0f),
                       static_cast<int16_t>(52 + sinf(a) * 26.0f), (i & 1) ? 4 : 6,
                       kAccent);
      }
    } else if (r == Minigame::Reaction::Worried) {
      gfx::hud::drop(c, 104, static_cast<int16_t>(48 + 2.0f * sinf(anim_ * 3.0f)), 5,
                     gfx::hud::kBlue);
    }
  } else {
    drawRat(c, pet_.mood(), anim_, gfx::rgb565(170, 160, 152), gfx::rgb565(226, 218, 210));
  }

  // hearts along the top, mood along the bottom
  const uint8_t hearts = pet_.hearts();
  const uint8_t maxHearts = pet_.config().maxHearts;
  for (uint8_t i = 0; i < maxHearts; ++i) {
    heartIcon(c, static_cast<int16_t>(8 + i * 12), 6, i < hearts);
  }

  c.rect(0, 144, gfx::kPanelWidth, 16, kCard);
  const char* mood = moodName(pet_.mood());
  gfx::drawTextCentred(c, mood, 64, 147, kInk, kNoteScale);

  if (toastTime_ > 0.0f && toast_[0] != '\0') {
    // Its own dark bar, for the same reason the game hints have one: a message
    // over the rat's pale fur is unreadable, and the contrast guard said so.
    c.rect(0, 126, gfx::kPanelWidth, 14, kBg);
    gfx::drawTextCentred(c, toast_, 64, 128, kAccent, kNoteScale);
  }
}

void App::drawMain(gfx::Canvas& c) const {
  // The fight HUD is drawn only when it would come out different. Drawing it
  // thirty times a second was half the cost of a fight frame and the governor
  // had dropped the whole game to ten frames a second to pay for it; the panel
  // changes about once a second, so the pixels were never the problem. The
  // buffer is part of the match: a different canvas has to be drawn in full.
  if (screen_ == Screen::Fight) {
    const uint32_t sig = fight_.hudSignature();
    if (hudValid_ && hudScreen_ == screen_ && hudSig_ == sig && hudBuf_ == c.data()) {
      return;
    }
    hudValid_ = true;
    hudScreen_ = screen_;
    hudSig_ = sig;
    hudBuf_ = c.data();
  } else {
    hudValid_ = false;
  }
  c.fill(kBg);

  switch (screen_) {
    case Screen::Home: {
      gfx::drawTextCentred(c, "TAMAGNOCCHI", 64, 2, kAccent, kBrandScale);
      gfx::drawTextCentred(c, stageName(pet_.stage()), 64, 16, kInk, kReadScale);

      // Words, not codes: 'Fd', 'Hp' and 'En' made the player decode the screen.
      // Food shows how *fed* the rat is, so a full bar is a good thing - the pet
      // stores hunger, which runs the other way.
      c.rect(2, 34, 124, 78, kCard);
      stackedBar(c, 6, 36, "Food", 100.0f - pet_.hunger(), barColour(100.0f - pet_.hunger()));
      stackedBar(c, 6, 62, "Happy", pet_.happiness(), barColour(pet_.happiness()));
      stackedBar(c, 6, 88, "Energy", pet_.energy(), barColour(pet_.energy()));

      char buf[32];
      snprintf(buf, sizeof buf, "%u coins", static_cast<unsigned>(wallet_.coins));
      gfx::drawTextCentred(c, buf, 64, 116, kAccent, kReadScale);

      const unsigned long mins = static_cast<unsigned long>(pet_.ageMinutes());
      char age[32];
      if (mins >= 60) {
        snprintf(age, sizeof age, "%lu hours %lu min", mins / 60, mins % 60);
      } else {
        snprintf(age, sizeof age, "%lu min old", mins);
      }
      gfx::drawTextCentred(c, age, 64, 133, kDim, kNoteScale);

      if (pet_.state() != State::Alive) {
        gfx::drawTextCentred(c, "needs help", 64, 133, kBad, kNoteScale);
      }
      gfx::drawTextCentred(c, "press to start", 64, 148, kDim, kNoteScale);
      break;
    }

    case Screen::Menu: {
      gfx::drawTextCentred(c, "what now?", 64, 4, kAccent, kNoteScale);
      // Eight rows fit between the title and the footer: 10 px of text on a
      // 16 px stride from y=20. The ninth item went under "left = back", so the
      // list scrolls a window around the cursor - the same fix the game list
      // needed when the sixth game arrived.
      constexpr uint8_t kMenuRows = 8;
      int16_t first = static_cast<int16_t>(sel_) - kMenuRows + 1;
      if (first < 0) first = 0;
      if (first > static_cast<int16_t>(kMenuItems) - kMenuRows) {
        first = static_cast<int16_t>(kMenuItems) - kMenuRows;
      }
      for (uint8_t row = 0; row < kMenuRows && first + row < kMenuItems; ++row) {
        const uint8_t i = static_cast<uint8_t>(first + row);
        const int16_t y = static_cast<int16_t>(20 + row * 16);
        const bool on = i == sel_;
        if (on) c.frameRect(4, static_cast<int16_t>(y - 3), 120, 16, kAccent);
        if (on) arrow(c, 8, static_cast<int16_t>(y + 1), kAccent);
        gfx::drawText(c, menuLabel(i), 22, y, on ? kInk : kDim, kNoteScale);
        if (i == 1) gfx::drawText(c, "games", 88, y, kDim, kNoteScale);
      }
      gfx::drawTextCentred(c, "left = back", 64, 146, kDim, kNoteScale);
      break;
    }

    case Screen::Fight: {
      fight_.drawHud(c);
      break;
    }

    case Screen::Funeral: {
      gfx::drawTextCentred(c, "goodbye", 64, 4, kBad, kNoteScale);
      // The name is the one thing here at the biggest size: at this point it is
      // the only word on the panel that means anything.
      gfx::drawTextCentred(c, ratName_, 64, 28, kAccent, kReadScale);

      char buf[24];
      formatAge(pet_.ageMinutes() > 65535.0f ? 65535 : static_cast<uint16_t>(pet_.ageMinutes()), buf,
                sizeof buf);
      gfx::drawTextCentred(c, buf, 64, 56, kInk, kNoteScale);
      gfx::drawTextCentred(c, stageName(pet_.stage()), 64, 74, kDim, kNoteScale);
      // A flower each side of the epitaph. The picture is on the other panel;
      // this is what stops the two screens feeling like different screens.
      // Out at the margins: the widest epitaph is 102 px, so x 13..115 belongs to
      // the text and a flower any closer grows through a letter.
      drawFlower(c, 8, 120, 14);
      drawFlower(c, 120, 118, 16);
      const float care = pet_.careQuality();
      gfx::drawTextCentred(c, graveEpitaph(static_cast<uint8_t>(care < 0.0f ? 0
                                                                   : (care > 100.0f ? 100 : care))),
                           64, 96, kAccent, kNoteScale);
      gfx::drawTextCentred(c, "press to bury", 64, 140, kInk, kNoteScale);
      break;
    }

    case Screen::Graveyard: {
      gfx::drawTextCentred(c, "graveyard", 64, 4, kAccent, kNoteScale);
      if (graves_.count() == 0) {
        gfx::drawTextCentred(c, "no rats yet", 64, 62, kInk, kNoteScale);
        gfx::drawTextCentred(c, "keep this one", 64, 80, kDim, kNoteScale);
      } else {
        // Six rows of name and age, scrolling a window around the cursor: the
        // yard holds twelve, and a list that runs off the panel is a list the
        // player cannot read.
        constexpr uint8_t kGraveRows = 6;
        int16_t first = static_cast<int16_t>(sel_) - kGraveRows + 1;
        if (first < 0) first = 0;
        if (first > static_cast<int16_t>(graves_.count()) - kGraveRows) {
          first = static_cast<int16_t>(graves_.count()) - kGraveRows;
        }
        if (first < 0) first = 0;
        for (uint8_t row = 0; row < kGraveRows && first + row < graves_.count(); ++row) {
          const Grave& g = graves_.at(static_cast<uint8_t>(first + row));
          const int16_t y = static_cast<int16_t>(24 + row * 18);
          const bool on = (first + row) == sel_;
          if (on) c.frameRect(2, static_cast<int16_t>(y - 3), 124, 16, kAccent);
          drawStoneIcon(c, 7, static_cast<int16_t>(y - 1), on ? kInk : kDim);
          gfx::drawText(c, g.name, 22, y, on ? kInk : kDim, kNoteScale);
          char age[16];
          formatAge(g.minutes, age, sizeof age);
          // Right-aligned, so the ages line up into a column and can be compared
          // at a glance. That is the whole reason to show them.
          gfx::drawText(c, age, static_cast<int16_t>(122 - gfx::textWidth(age, kNoteScale)), y,
                        on ? kInk : kDim, kNoteScale);
        }
      }
      gfx::drawTextCentred(c, "left = back", 64, 146, kDim, kNoteScale);
      break;
    }

    case Screen::Games: {
      // The title line carries the highlighted game's best score. Putting it on
      // the row itself collided with the longer names - "Cheese Snake" at scale
      // 2 already reaches x=116 - and shortening the names would be worse than
      // moving the number.
      if (bestScore(sel_) > 0) {
        char head[20];
        snprintf(head, sizeof head, "best %u", static_cast<unsigned>(bestScore(sel_)));
        gfx::drawTextCentred(c, head, 64, 4, kAccent, kNoteScale);
      } else {
        gfx::drawTextCentred(c, "pick a game", 64, 4, kAccent, kNoteScale);
      }
      const uint8_t n = minigameCount();
      // Five rows fit between the title and the footer. The sixth game used to
      // be drawn on top of "left = back", so the list scrolls a window around
      // the cursor instead - the same way the shop does it.
      int16_t first = static_cast<int16_t>(sel_) - 2;
      if (first < 0) first = 0;
      if (first > static_cast<int16_t>(n) - 5) first = static_cast<int16_t>(n) - 5;
      if (first < 0) first = 0;
      for (int16_t row = 0; row < 5 && first + row < static_cast<int16_t>(n); ++row) {
        const uint8_t i = static_cast<uint8_t>(first + row);
        const int16_t y = static_cast<int16_t>(26 + row * 24);
        const bool on = i == sel_;
        if (on) c.frameRect(4, static_cast<int16_t>(y - 4), 120, 18, kAccent);
        if (on) arrow(c, 8, static_cast<int16_t>(y + 2), kAccent);
        // x=16, not 22: "Whisker Reflex" is 110 px at scale 2 and ran 4 px off
        // the panel from 22. The arrow ends at 14.
        gfx::drawText(c, minigameName(i), 16, y, on ? kInk : kDim, kNoteScale);
      }
      gfx::drawTextCentred(c, "left = back", 64, 146, kDim, kNoteScale);
      break;
    }

    case Screen::Shop: {
      char head[32];
      snprintf(head, sizeof head, "%u coins", static_cast<unsigned>(wallet_.coins));
      gfx::drawTextCentred(c, head, 64, 4, kAccent, kNoteScale);

      const uint8_t n = catalogueSize();
      // A window of five around the cursor, so long lists still fit.
      int16_t first = static_cast<int16_t>(sel_) - 2;
      if (first < 0) first = 0;
      if (first > static_cast<int16_t>(n) - 5) first = static_cast<int16_t>(n) - 5;
      if (first < 0) first = 0;

      for (int16_t row = 0; row < 5 && first + row < static_cast<int16_t>(n); ++row) {
        const uint8_t i = static_cast<uint8_t>(first + row);
        const ItemDef* it = findItem(static_cast<uint8_t>(i + 1));
        if (it == nullptr) continue;
        const int16_t y = static_cast<int16_t>(24 + row * 24);
        const bool on = i == sel_;
        if (on) c.frameRect(2, static_cast<int16_t>(y - 5), 124, 20, kAccent);
        const bool afford = wallet_.coins >= it->price;
        // 'Little hat' is the longest name at 78 px; the price column starts at
        // 96 so the two can never meet, and a three-digit price ends at 118,
        // leaving room for the owned marker at 120.
        gfx::drawText(c, it->name, 8, y, on ? kInk : kDim, kNoteScale);
        char price[16];
        snprintf(price, sizeof price, "%u", static_cast<unsigned>(it->price));
        gfx::drawText(c, price, 96, y, afford ? kAccent : kBad, kNoteScale);
        if (wallet_.owns(it->id) && it->maxStack == 0) {
          gfx::drawText(c, "*", 120, y, kGood, kNoteScale);
        }
      }
      gfx::drawTextCentred(c, "press to buy", 64, 146, kDim, kNoteScale);
      break;
    }

    case Screen::Game: {
      if (game_ != nullptr) game_->draw(c);
      // The instruction card names the game, states the goal and gives the
      // control. A short objective by itself reads like a title, not a lesson.
      const char* hint = gameHint();
      if (hint[0] != '\0') {
        // A card across the middle, not a strip over the bottom: the field is
        // frozen while this is up, so the player is reading an instruction and
        // not playing past it.
        c.rect(0, 54, gfx::kPanelWidth, 52, gfx::rgb565(18, 16, 26));
        c.rect(0, 54, gfx::kPanelWidth, 1, kAccent);
        c.rect(0, 105, gfx::kPanelWidth, 1, kAccent);
        gfx::drawTextCentred(c, game_->name(), 64, 58, kDim, 1);
        gfx::drawTextCentred(c, hint, 64, 70, kAccent, 2);
        gfx::drawTextCentred(c, game_->controlHint(), 64, 88, kInk, 1);
      }
      break;
    }

    case Screen::Result: {
      // A run produces up to seven lines and the panel holds seven at scale 2,
      // so they are collected first and laid out downwards: a plain run gets a
      // short screen and nothing can overlap. The overlap is what happened when
      // "new today!" and the mood bonus were added one at a time to fixed y
      // values - 90 and 92 on top of each other.
      //
      // A number that has a picture gets the picture and just the number: a gold
      // star is the score, a coin is coins, a sweet is the fight's candy, a
      // heart is the rat's mood. Words are kept for the news - "new best!", the
      // two ways a fight pays nothing - because no icon says those.
      enum class Mark : uint8_t { None, Star, Coin, Sweet, Heart };
      struct Line {
        char text[28] = {};
        uint16_t colour = 0;
        Mark mark = Mark::None;
      };
      Line lines[8];
      uint8_t count = 0;
      auto addText = [&](uint16_t colour, const char* text) {
        if (count >= 8) return;
        snprintf(lines[count].text, sizeof lines[count].text, "%s", text);
        lines[count].colour = colour;
        lines[count].mark = Mark::None;
        ++count;
      };
      auto addNumber = [&](uint16_t colour, Mark mark, const char* format, unsigned value) {
        if (count >= 8) return;
        snprintf(lines[count].text, sizeof lines[count].text, format, value);
        lines[count].colour = colour;
        lines[count].mark = mark;
        ++count;
      };

      addNumber(kInk, Mark::Star, "%u", static_cast<unsigned>(lastScore_));
      addNumber(kAccent, Mark::Coin, "+%u", static_cast<unsigned>(award_.coins));
      // The fight's own two lines. A loss or a wrecked machine pays nothing, and
      // the screen has to say which, or "+0 coins" after a win looks like a bug.
      if (runWasFight_) {
        if (fight_.phase() == FightPhase::Bonus && fight_.machineBroke()) {
          addText(kBad, "it blew up! nothing");
        } else if (fight_.phase() == FightPhase::Lost) {
          addText(kBad, "calvin won, no pay");
        }
        if (candyWon_ > 0) addNumber(kGood, Mark::Sweet, "%u", static_cast<unsigned>(candyWon_));
      }
      // Why a cared-for rat is worth playing for: said out loud, and only ever
      // as a bonus. Hidden multipliers are the thing players do not forgive.
      if (award_.spiritCoins > 0) {
        addNumber(kGood, Mark::None, "happy rat +%u", static_cast<unsigned>(award_.spiritCoins));
      }
      if (newBest_) addText(kGood, "new best!");
      if (award_.cappedByDaily) {
        addText(kBad, "daily limit");
      } else if (award_.firstToday) {
        addText(kGood, "new today!");
      }
      // 'happy' rather than 'joy': the pet's own word for it is happiness. Said
      // only when it happened - a rat already at full happiness gains nothing,
      // and "happy +0" reads like a bug.
      if (award_.happiness > 0) {
        addNumber(kInk, Mark::Heart, "+%u", static_cast<unsigned>(award_.happiness));
      }
      addNumber(kDim, Mark::Coin, "%u", static_cast<unsigned>(wallet_.coins));

      auto drawMark = [&c](Mark m, int16_t x, int16_t y) {
        switch (m) {
          case Mark::Star:
            gfx::hud::star(c, static_cast<int16_t>(x + 5), static_cast<int16_t>(y + 5), 6, kAccent);
            break;
          case Mark::Coin:
            gfx::hud::coin(c, static_cast<int16_t>(x + 5), static_cast<int16_t>(y + 5), 5);
            break;
          case Mark::Sweet:
            gfx::hud::sweet(c, static_cast<int16_t>(x + 5), static_cast<int16_t>(y + 5), kAccent, 1.0f);
            break;
          case Mark::Heart:
            gfx::hud::heart(c, static_cast<int16_t>(x + 5), static_cast<int16_t>(y + 5), 5, kHeart);
            break;
          default:
            break;
        }
      };

      gfx::drawTextCentred(c, "finished!", 64, 4, kAccent, kNoteScale);
      int16_t y = 22;
      for (uint8_t i = 0; i < count; ++i) {
        const int16_t w = gfx::textWidth(lines[i].text, kNoteScale);
        const int16_t gap = lines[i].mark == Mark::None ? 0 : 15;
        const int16_t x = static_cast<int16_t>(64 - (w + gap) / 2);
        if (gap > 0) drawMark(lines[i].mark, x, static_cast<int16_t>(y - 2));
        gfx::drawText(c, lines[i].text, static_cast<int16_t>(x + gap), y, lines[i].colour,
                      kNoteScale);
        y = static_cast<int16_t>(y + 15);
      }
      gfx::drawTextCentred(c, "press to go on", 64, 146, kDim, kNoteScale);
      break;
    }

    case Screen::Comics: {
      gfx::drawTextCentred(c, "pick a comic", 64, 4, kAccent, kNoteScale);
      // A window of five around the cursor, the same as the shop and the game
      // list: the card can hold up to eight.
      int16_t first = static_cast<int16_t>(sel_) - 2;
      if (first < 0) first = 0;
      if (first > static_cast<int16_t>(comicCount_) - 5) {
        first = static_cast<int16_t>(comicCount_) - 5;
      }
      if (first < 0) first = 0;
      for (int16_t row = 0; row < 5 && first + row < static_cast<int16_t>(comicCount_); ++row) {
        const uint8_t i = static_cast<uint8_t>(first + row);
        const int16_t y = static_cast<int16_t>(26 + row * 24);
        const bool on = i == sel_;
        if (on) c.frameRect(4, static_cast<int16_t>(y - 4), 120, 18, kAccent);
        if (on) arrow(c, 8, static_cast<int16_t>(y + 2), kAccent);
        gfx::drawText(c, comicName(i), 16, y, on ? kInk : kDim, kNoteScale);
      }
      gfx::drawTextCentred(c, "left = back", 64, 146, kDim, kNoteScale);
      break;
    }

    case Screen::Comic: {
      // Straight into the panel's own buffer: a full page of art costs no RAM.
      if (comicError_ != ComicError::None) {
        c.fill(gfx::rgb565(26, 24, 30));
        gfx::drawTextCentred(c, "no comics yet", 64, 60, kInk, kNoteScale);
        if (comicError_ != ComicError::NoPages) {
          gfx::drawTextCentred(c, comicErrorText(comicError_), 64, 84, kBad, 1);
        }
        gfx::drawTextCentred(c, "put .tbc in comics/", 64, 128, kDim, 1);
        break;
      }
      const uint32_t t0 = TAMA_MICROS();
      const bool decoded = decodeComicPage(comicBytes_, comicLength_, comic_, comicPage_, c.data());
      g_comicDecodeUs = TAMA_MICROS() - t0;
      if (!decoded) {
        c.fill(gfx::rgb565(26, 24, 30));
        gfx::drawTextCentred(c, "that page is broken", 64, 70, kBad, kNoteScale);
        break;
      }
      // The page number, in a strip of its own so it never sits on the art.
      c.rect(0, gfx::kPanelHeight - 10, gfx::kPanelWidth, 10, gfx::rgb565(18, 16, 22));
      char buf[24];
      snprintf(buf, sizeof buf, "page %u of %u", static_cast<unsigned>(comicPage_ + 1),
               static_cast<unsigned>(comic_.pages));
      gfx::drawTextCentred(c, buf, 64, gfx::kPanelHeight - 9, kDim, 1);
      break;
    }

    case Screen::Music: {
      gfx::drawTextCentred(c, "music", 64, 4, kAccent, kNoteScale);

      if (songCount_ == 0) {
        gfx::drawTextCentred(c, "no songs yet", 64, 56, kInk, kNoteScale);
        gfx::drawTextCentred(c, "put .sng or .wav", 64, 78, kDim, kNoteScale);
        gfx::drawTextCentred(c, "the music folder", 64, 90, kDim, kNoteScale);
        gfx::drawTextCentred(c, "on the card", 64, 102, kDim, kNoteScale);
        gfx::drawTextCentred(c, "left = back", 64, 146, kDim, kNoteScale);
        break;
      }

      // Which track, and which of how many.
      char buf[40];
      snprintf(buf, sizeof buf, "%u of %u", static_cast<unsigned>(songIndex_ + 1),
               static_cast<unsigned>(songCount_));
      gfx::drawTextCentred(c, buf, 64, 24, kDim, kNoteScale);

      // The name may be longer than the panel: trim rather than clip.
      char name[16];
      snprintf(name, sizeof name, "%.14s", songNames_[songIndex_]);
      gfx::drawTextCentred(c, name, 64, 40, kInk, kNoteScale);

      const uint32_t total = trackDurationMs();
      const uint32_t here = trackPositionMs();
      c.frameRect(8, 66, 112, 9, kDim);
      if (total > 0) {
        const int16_t fill = static_cast<int16_t>(112 * here / total);
        if (fill > 1) c.rect(9, 67, static_cast<int16_t>(fill - 1), 7, kAccent);
      }

      if (!trackLoaded()) {
        gfx::drawTextCentred(c, "loading...", 64, 90, kDim, kNoteScale);
      } else if (trackPaused()) {
        gfx::drawTextCentred(c, "paused", 64, 90, kAccent, kNoteScale);
      } else if (trackPlaying()) {
        gfx::drawTextCentred(c, "playing", 64, 90, kGood, kNoteScale);
      } else {
        gfx::drawTextCentred(c, "finished", 64, 90, kDim, kNoteScale);
      }

      snprintf(buf, sizeof buf, "%lu of %lu seconds", static_cast<unsigned long>(here / 1000),
               static_cast<unsigned long>(total / 1000));
      gfx::drawTextCentred(c, buf, 64, 108, kDim, kNoteScale);

      // 13 characters is 102 px at this size; "up and down choose" was 142 and
      // the text guard caught it before it reached the panel.
      gfx::drawTextCentred(c, "press to play", 64, 124, kDim, kNoteScale);
      gfx::drawTextCentred(c, "up/down chooses", 64, 136, kDim, kNoteScale);
      gfx::drawTextCentred(c, "left = back", 64, 146, kDim, kNoteScale);
      break;
    }

    case Screen::Stats: {
      char buf[40];
      gfx::drawTextCentred(c, stageName(pet_.stage()), 64, 1, kAccent, kReadScale);

      // Four full words stacked with their bars, because 'Hp Hy Ds Wt' in a row
      // asked the player to remember what each letter meant.
      // 24 rows apart, because a bar block is 15 (label) + 1 + 7 (bar) = 23.
      // At 22 the next label's first row sampled the previous bar's frame.
      stackedBar(c, 6, 14, "Health", pet_.health(), barColour(pet_.health()));
      stackedBar(c, 6, 38, "Hygiene", pet_.hygiene(), barColour(pet_.hygiene()));
      stackedBar(c, 6, 62, "Discipline", pet_.discipline(), barColour(pet_.discipline()));
      stackedBar(c, 6, 86, "Weight", pet_.weight(), kAccent);

      // The bottom four lines are 11 px apart, not 10: at 10 the age line and the
      // footer overlapped by two rows and the footer was drawn over the age.
      // The contrast guard caught it - the sample landed on a glyph of the line
      // underneath and reported a contrast of zero.
      snprintf(buf, sizeof buf, "care %u%%", static_cast<unsigned>(pet_.careQuality()));
      gfx::drawText(c, buf, 6, 112, kInk, kNoteScale);
      snprintf(buf, sizeof buf, "poops %u", static_cast<unsigned>(pet_.poops()));
      gfx::drawText(c, buf, 70, 112, kDim, kNoteScale);

      // 16 characters is 126 px at this size - the widest this line can ever be,
      // because the cap is three digits by construction (see the static_assert
      // in core/session.h). Anything longer would be clipped, and the text guard
      // in gfx/sprite.h would fail the build's tests rather than lose letters.
      snprintf(buf, sizeof buf, "today %u of %u", static_cast<unsigned>(session_.earnedToday()),
               static_cast<unsigned>(kDailyCoinCap));
      gfx::drawTextCentred(c, buf, 64, 124, kDim, kNoteScale);

      const unsigned long mins = static_cast<unsigned long>(pet_.ageMinutes());
      snprintf(buf, sizeof buf, "age %lu hours", mins / 60);
      gfx::drawTextCentred(c, buf, 64, 135, kDim, kNoteScale);

      gfx::drawTextCentred(c, "left = back", 64, 148, kDim, kNoteScale);
      break;
    }
  }
}

}  // namespace app
}  // namespace tama
