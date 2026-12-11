#include "app/app.h"

#include <stdio.h>
#include <string.h>

#include "app/rat.h"
#include "gfx/sprite.h"

namespace tama {
namespace app {
namespace {

constexpr uint16_t kBg = gfx::rgb565(26, 24, 36);
constexpr uint16_t kCard = gfx::rgb565(44, 42, 58);
constexpr uint16_t kInk = gfx::rgb565(238, 234, 242);
constexpr uint16_t kDim = gfx::rgb565(142, 138, 158);
constexpr uint16_t kAccent = gfx::rgb565(242, 198, 92);
constexpr uint16_t kGood = gfx::rgb565(122, 212, 132);
constexpr uint16_t kBad = gfx::rgb565(232, 112, 112);
constexpr uint16_t kHeart = gfx::rgb565(234, 92, 112);

constexpr int8_t kNavDeadzone = 55;
constexpr int8_t kBackDeflection = -70;
constexpr float kRepeatDelay = 0.20f;
constexpr float kBackHoldTime = 0.35f;

uint16_t barColour(float v) {
  if (v < 25.0f) return kBad;
  if (v < 55.0f) return kAccent;
  return kGood;
}

void bar(gfx::Canvas& c, int16_t x, int16_t y, int16_t w, const char* label, float value,
         uint16_t colour) {
  gfx::drawText(c, label, x, y, kDim, 1);
  const int16_t bx = static_cast<int16_t>(x + 30);
  const int16_t bw = static_cast<int16_t>(w - 30);
  float v = value < 0.0f ? 0.0f : (value > 100.0f ? 100.0f : value);
  c.frameRect(bx, static_cast<int16_t>(y - 1), bw, 7, kDim);
  const int16_t fill = static_cast<int16_t>(bw * v / 100.0f);
  if (fill > 2) c.rect(static_cast<int16_t>(bx + 1), y, static_cast<int16_t>(fill - 2), 5, colour);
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
  static const char* const kLabels[kMenuItems] = {"Feed", "Play",  "Clean", "Nuzzle",
                                                  "Shop", "Stats", "Heal"};
  return i < kMenuItems ? kLabels[i] : "";
}

uint8_t App::listLength() const {
  switch (screen_) {
    case Screen::Menu: return kMenuItems;
    case Screen::Games: return minigameCount();
    case Screen::Shop: return catalogueSize();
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
  screen_ = Screen::Home;
  back_ = Screen::Home;
  sel_ = 0;
  anim_ = 0.0f;
  navTimer_ = 0.0f;
  navHeld_ = false;
  backHold_ = 0.0f;
  toast_[0] = '\0';
  toastTime_ = 0.0f;
  dirty_ = true;
}

void App::setDay(uint32_t day) { session_.setDay(day); }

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
  rec.slot = slot;
  rec.sequence = sequence;
}

void App::fromRecord(const save::Record& rec) {
  pet_.restore(rec.pet);
  wallet_ = rec.wallet;
  session_.restoreDay(rec.day, rec.earnedToday, rec.playedMask);
  screen_ = Screen::Home;
  back_ = Screen::Home;
  sel_ = 0;
  game_ = nullptr;
  dirty_ = false;
}

// ---------------------------------------------------------------------------
// actions
// ---------------------------------------------------------------------------

void App::goBack() {
  screen_ = back_;
  sel_ = 0;
  game_ = nullptr;
}

void App::startGame(uint8_t gameIndex) {
  if (gameIndex >= minigameCount()) return;
  gameSlot_ = gameIndex;
  game_ = makeMinigame(gameSlot_);
  if (game_ == nullptr) return;
  // A different seed every run, so the field is never the same twice.
  game_->reset(seed_ + static_cast<uint32_t>(anim_ * 60.0f) * 2654435761u);
  sfx_ = Sfx::Play;
  back_ = Screen::Games;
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
    case Screen::Home:
      back_ = Screen::Home;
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
        case 1: back_ = Screen::Menu; screen_ = Screen::Games; sel_ = 0; break;
        case 2:
          if (pet_.clean()) { note("so clean"); sfx_ = Sfx::Yes; } else { note("not now"); sfx_ = Sfx::No; }
          dirty_ = true;
          break;
        case 3:
          if (pet_.pet()) { note("brrrp"); sfx_ = Sfx::Yes; } else { note("not now"); sfx_ = Sfx::No; }
          dirty_ = true;
          break;
        case 4: back_ = Screen::Menu; screen_ = Screen::Shop; sel_ = 0; break;
        case 5: back_ = Screen::Menu; screen_ = Screen::Stats; sel_ = 0; break;
        case 6:
          if (useBestItem(ItemKind::Health)) {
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

    case Screen::Result:
      // Back to the game list, so playing again is one press away.
      screen_ = Screen::Games;
      back_ = Screen::Menu;
      sel_ = gameSlot_;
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

void App::tickGame(float dt, const Input& in) {
  if (game_ == nullptr) {
    goBack();
    return;
  }
  game_->update(in, dt);
  if (!game_->finished()) return;

  lastScore_ = game_->score();
  award_ = session_.award(gameSlot_, game_->score(), pet_, wallet_);
  // A run that paid nothing gets the sad noise; anything else is a win.
  sfx_ = award_.coins > 0 ? Sfx::Win : Sfx::Lose;
  // Coins, joy and the day's takings all moved, so this is worth a save.
  dirty_ = true;
  screen_ = Screen::Result;
}

void App::tick(float dt, const Input& in) {
  if (dt <= 0.0f) dt = 0.001f;
  if (animating_) anim_ += dt;
  if (toastTime_ > 0.0f) toastTime_ -= dt;

  pet_.update(dt);

  if (screen_ == Screen::Game) {
    tickGame(dt, in);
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

  // Holding the stick left is "back", so the button stays "yes".
  if (in.x <= kBackDeflection) {
    backHold_ += dt;
    if (backHold_ >= kBackHoldTime && screen_ != Screen::Home) {
      backHold_ = 0.0f;
      goBack();
    }
  } else {
    backHold_ = 0.0f;
  }

  if (in.pressed && screen_ != Screen::Game) activate();
}

// ---------------------------------------------------------------------------
// drawing — panel A is the rat, panel B is the interface
// ---------------------------------------------------------------------------

void App::drawTop(gfx::Canvas& c) const {
  c.fill(kBg);

  if (screen_ == Screen::Game && game_ != nullptr) {
    // During a game panel A belongs to the rat's reactions, which is the whole
    // point of having two screens.
    const Minigame::Reaction r = game_->reaction();
    const Mood mood = r == Minigame::Reaction::Cheering ? Mood::Happy
                      : r == Minigame::Reaction::Worried ? Mood::Neutral
                                                         : Mood::Neutral;
    drawRat(c, mood, anim_, gfx::rgb565(170, 160, 152), gfx::rgb565(226, 218, 210));
    if (r == Minigame::Reaction::Cheering) {
      gfx::drawTextCentred(c, "yes!", 64, 12, kGood, 2);
    } else if (r == Minigame::Reaction::Worried) {
      gfx::drawTextCentred(c, "...", 64, 12, kDim, 2);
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

  c.rect(0, 146, gfx::kPanelWidth, 14, kCard);
  const char* mood = moodName(pet_.mood());
  gfx::drawTextCentred(c, mood, 64, 150, kInk, 1);

  if (toastTime_ > 0.0f && toast_[0] != '\0') {
    gfx::drawTextCentred(c, toast_, 64, 132, kAccent, 1);
  }
}

void App::drawMain(gfx::Canvas& c) const {
  c.fill(kBg);

  switch (screen_) {
    case Screen::Home: {
      gfx::drawTextCentred(c, "TAMAGNOCCHI", 64, 8, kAccent, 2);
      gfx::drawTextCentred(c, stageName(pet_.stage()), 64, 28, kInk, 1);

      c.rect(6, 40, 116, 46, kCard);
      bar(c, 12, 48, 104, "Fd", pet_.hunger(), barColour(100.0f - pet_.hunger()));
      bar(c, 12, 62, 104, "Hp", pet_.happiness(), barColour(pet_.happiness()));
      bar(c, 12, 76, 104, "En", pet_.energy(), barColour(pet_.energy()));

      char buf[32];
      snprintf(buf, sizeof buf, "%u coins", static_cast<unsigned>(wallet_.coins));
      gfx::drawTextCentred(c, buf, 64, 96, kAccent, 1);

      char age[32];
      snprintf(age, sizeof age, "%luh %lum", static_cast<unsigned long>(pet_.ageMinutes() / 60),
               static_cast<unsigned long>(pet_.ageMinutes()) % 60);
      gfx::drawTextCentred(c, age, 64, 110, kDim, 1);

      if (pet_.state() != State::Alive) {
        gfx::drawTextCentred(c, "needs help", 64, 126, kBad, 1);
      }
      gfx::drawTextCentred(c, "press to start", 64, 142, kDim, 1);
      break;
    }

    case Screen::Menu: {
      gfx::drawTextCentred(c, "what now?", 64, 8, kAccent, 1);
      for (uint8_t i = 0; i < kMenuItems; ++i) {
        const int16_t y = static_cast<int16_t>(30 + i * 20);
        const bool on = i == sel_;
        if (on) c.rect(4, static_cast<int16_t>(y - 4), 120, 18, kCard);
        if (on) arrow(c, 8, static_cast<int16_t>(y + 1), kAccent);
        gfx::drawText(c, menuLabel(i), 22, y, on ? kInk : kDim, 1);
        if (i == 1) gfx::drawText(c, "games", 100, y, kDim, 1);
      }
      gfx::drawTextCentred(c, "left = back", 64, 150, kDim, 1);
      break;
    }

    case Screen::Games: {
      gfx::drawTextCentred(c, "pick a game", 64, 8, kAccent, 1);
      const uint8_t n = minigameCount();
      for (uint8_t i = 0; i < n; ++i) {
        const int16_t y = static_cast<int16_t>(34 + i * 22);
        const bool on = i == sel_;
        if (on) c.rect(4, static_cast<int16_t>(y - 4), 120, 20, kCard);
        if (on) arrow(c, 8, static_cast<int16_t>(y + 2), kAccent);
        gfx::drawText(c, minigameName(i), 22, y, on ? kInk : kDim, 1);
      }
      gfx::drawTextCentred(c, "left = back", 64, 150, kDim, 1);
      break;
    }

    case Screen::Shop: {
      char head[32];
      snprintf(head, sizeof head, "%u coins", static_cast<unsigned>(wallet_.coins));
      gfx::drawTextCentred(c, head, 64, 6, kAccent, 1);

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
        const int16_t y = static_cast<int16_t>(26 + row * 24);
        const bool on = i == sel_;
        if (on) c.rect(2, static_cast<int16_t>(y - 4), 124, 22, kCard);
        const bool afford = wallet_.coins >= it->price;
        gfx::drawText(c, it->name, 8, y, on ? kInk : kDim, 1);
        char price[16];
        snprintf(price, sizeof price, "%u", static_cast<unsigned>(it->price));
        gfx::drawText(c, price, 100, y, afford ? kAccent : kBad, 1);
        if (wallet_.owns(it->id) && it->maxStack == 0) {
          gfx::drawText(c, "*", 116, y, kGood, 1);
        }
      }
      gfx::drawTextCentred(c, "press to buy", 64, 150, kDim, 1);
      break;
    }

    case Screen::Game: {
      if (game_ != nullptr) game_->draw(c);
      break;
    }

    case Screen::Result: {
      gfx::drawTextCentred(c, "finished!", 64, 14, kAccent, 2);
      char buf[40];
      snprintf(buf, sizeof buf, "score %u", static_cast<unsigned>(lastScore_));
      gfx::drawTextCentred(c, buf, 64, 48, kInk, 1);
      snprintf(buf, sizeof buf, "+%u coins", static_cast<unsigned>(award_.coins));
      gfx::drawTextCentred(c, buf, 64, 66, kAccent, 1);
      if (award_.firstToday) gfx::drawTextCentred(c, "new today!", 64, 82, kGood, 1);
      if (award_.cappedByDaily) gfx::drawTextCentred(c, "daily limit", 64, 96, kBad, 1);
      snprintf(buf, sizeof buf, "joy +%d", static_cast<int>(award_.happiness));
      gfx::drawTextCentred(c, buf, 64, 110, kInk, 1);
      snprintf(buf, sizeof buf, "%u total", static_cast<unsigned>(wallet_.coins));
      gfx::drawTextCentred(c, buf, 64, 128, kDim, 1);
      gfx::drawTextCentred(c, "press", 64, 148, kDim, 1);
      break;
    }

    case Screen::Stats: {
      char buf[40];
      gfx::drawTextCentred(c, stageName(pet_.stage()), 64, 6, kAccent, 1);
      bar(c, 8, 24, 112, "Hp", pet_.health(), barColour(pet_.health()));
      bar(c, 8, 38, 112, "Hy", pet_.hygiene(), barColour(pet_.hygiene()));
      bar(c, 8, 52, 112, "Ds", pet_.discipline(), barColour(pet_.discipline()));
      bar(c, 8, 66, 112, "Wt", pet_.weight(), kAccent);
      snprintf(buf, sizeof buf, "care %u%%", static_cast<unsigned>(pet_.careQuality()));
      gfx::drawText(c, buf, 8, 86, kInk, 1);
      snprintf(buf, sizeof buf, "poops %u", static_cast<unsigned>(pet_.poops()));
      gfx::drawText(c, buf, 8, 100, kDim, 1);
      snprintf(buf, sizeof buf, "today %u/%u", static_cast<unsigned>(session_.earnedToday()),
               static_cast<unsigned>(kDailyCoinCap));
      gfx::drawText(c, buf, 8, 114, kDim, 1);
      snprintf(buf, sizeof buf, "age %luh", static_cast<unsigned long>(pet_.ageMinutes() / 60));
      gfx::drawText(c, buf, 8, 128, kDim, 1);
      gfx::drawTextCentred(c, "left = back", 64, 148, kDim, 1);
      break;
    }
  }
}

}  // namespace app
}  // namespace tama
