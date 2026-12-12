// -----------------------------------------------------------------------------
// tamagnocchi — the session layer
//
// One finished minigame has to change two different worlds: coins go into the
// Wallet, joy goes into the Pet, and both are bounded by rules that live in plain,
// testable code rather than in the UI loop. This class is that
// bridge and nothing else.
//
// The board has no RTC, so the day number is supplied by the caller. Nothing
// here reads a clock, which is what lets the whole economy replay exactly in a
// host test.
// -----------------------------------------------------------------------------
#pragma once

#include <stdint.h>

#include "core/pet.h"
#include "core/shop.h"

namespace tama {

// One bit per game for the "first play today" bonus, so 32 distinct games.
constexpr uint8_t kMaxGames = 32;

// What a run actually earned, which is not always what it asked for once the
// daily cap is in reach.
struct RunAward {
  uint32_t coins = 0;         // coins added to the wallet
  bool firstToday = false;    // the variety bonus applied
  bool cappedByDaily = false; // asked for more than the day had left
  int8_t happiness = 0;       // happiness the rat actually gained
  // The part of `coins` that came from the rat's mood rather than the score, and
  // the percentage that produced it, so the result screen can say why.
  uint32_t spiritCoins = 0;
  uint8_t spiritPercent = 0;
};

class Session {
 public:
  // Advances the calendar. Resets the day's takings and the bonus mask.
  void setDay(uint32_t dayIndex);
  uint32_t day() const { return day_; }

  uint32_t earnedToday() const { return earnedToday_; }
  uint32_t remainingToday() const;
  bool playedToday(uint8_t gameId) const;

  // Applies one finished run. Mutates the pet and the wallet, honours the cap,
  // and reports what really happened so the UI can say "daily limit" honestly
  // instead of silently paying zero.
  RunAward award(uint8_t gameId, uint32_t score, Pet& pet, Wallet& wallet);

  // Persistence without widening the 128-byte save record.
  uint32_t playedMask() const { return playedMask_; }
  void restoreDay(uint32_t dayIndex, uint32_t earned, uint32_t mask);

 private:
  uint32_t day_ = 0;
  uint32_t earnedToday_ = 0;
  uint32_t playedMask_ = 0;
};

}  // namespace tama
