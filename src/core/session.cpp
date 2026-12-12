#include "core/session.h"

namespace tama {
namespace {

float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

// How much a run pleases the rat. Deliberately independent of the coin cap: a
// player who has hit the daily limit can still make their pet happy. The curve
// is gentle so one great run cannot fill the meter from empty.
constexpr float kCheerBase = 4.0f;
constexpr float kCheerPerScore = 1.0f / 50.0f;
constexpr float kCheerMax = 20.0f;

}  // namespace

void Session::setDay(uint32_t dayIndex) {
  if (dayIndex == day_) return;
  day_ = dayIndex;
  earnedToday_ = 0;
  playedMask_ = 0;
}

uint32_t Session::remainingToday() const {
  return earnedToday_ >= kDailyCoinCap ? 0 : kDailyCoinCap - earnedToday_;
}

bool Session::playedToday(uint8_t gameId) const {
  if (gameId >= kMaxGames) return false;
  return (playedMask_ & (1u << gameId)) != 0;
}

RunAward Session::award(uint8_t gameId, uint32_t score, Pet& pet, Wallet& wallet) {
  RunAward out;

  // An out-of-range id cannot claim a bit, but the run still pays: a registry
  // mistake is not the player's fault.
  const bool known = gameId < kMaxGames;
  out.firstToday = known && !playedToday(gameId);

  const uint32_t base = payoutForScore(score, out.firstToday);
  // A cared-for rat lifts the pay, and only ever lifts it. Never applied to the
  // score: the best-score table stays a record of play, not of feeding.
  out.spiritPercent = pet.spiritPercent();
  const uint32_t want = base + base * out.spiritPercent / 100;
  const uint32_t room = remainingToday();
  out.coins = want < room ? want : room;
  out.cappedByDaily = out.coins < want;

  // Report the mood's share of what was actually paid, after the cap, so the
  // number on the result screen adds up to the coins in the wallet.
  out.spiritCoins = out.coins > base ? out.coins - base : 0;

  earnedToday_ += out.coins;
  wallet.coins += out.coins;
  if (known && out.firstToday) playedMask_ |= (1u << gameId);

  const float cheer =
      clampf(kCheerBase + static_cast<float>(score) * kCheerPerScore, 0.0f, kCheerMax);
  out.happiness = pet.cheer(cheer);
  return out;
}

void Session::restoreDay(uint32_t dayIndex, uint32_t earned, uint32_t mask) {
  day_ = dayIndex;
  earnedToday_ = earned > kDailyCoinCap ? kDailyCoinCap : earned;
  playedMask_ = mask;
}

}  // namespace tama
