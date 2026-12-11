// Host-side tests for the platform-independent core: the pet's rules, the shop
// and the save format. Plain g++, no framework, so it runs anywhere.
//
//   g++ -std=c++17 -Wall -Wextra -Iinclude src/core/pet.cpp src/core/shop.cpp
//       src/core/save.cpp test/host/main.cpp -o host_test && ./host_test
//   (or just run tools/check.sh, which also builds the firmware)
//
// A non-zero exit code means something regressed. This is the gate that stops
// milestone N+1 from quietly breaking milestone N.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>

#include "core/pet.h"
#include "core/save.h"
#include "core/minigame.h"
#include "core/shop.h"

namespace {

int g_failures = 0;
int g_checks = 0;

void check(bool condition, const char* what) {
  ++g_checks;
  if (!condition) {
    ++g_failures;
    std::printf("  FAIL %s\n", what);
  }
}

bool near(float actual, float expected, float eps = 0.05f) {
  return std::fabs(actual - expected) <= eps;
}

void section(const char* name) { std::printf("\n%s\n", name); }

using tama::Config;
using tama::Mood;
using tama::Pet;
using tama::Stage;
using tama::State;

// Advance a pet by whole minutes without the multi-step clamp interfering.
void advance(Pet& pet, float minutes) {
  for (int i = 0; i < static_cast<int>(minutes); ++i) pet.update(60.0f);
}

// Advance while actually looking after the pet. Stage tests need this: a
// neglected pet faints, and a fainted pet stops ageing on purpose.
void careFor(Pet& pet, float minutes) {
  for (int i = 0; i < static_cast<int>(minutes); ++i) {
    pet.update(60.0f);
    if (!pet.isAlive()) return;
    if (pet.hunger() > 55.0f) pet.feed();
    if (pet.happiness() < 45.0f) pet.play();
    if (pet.poops() > 0) pet.clean();
    if (pet.energy() < 15.0f) { pet.toggleSleep(); }
    else if (pet.isSleeping() && pet.energy() > 80.0f) { pet.toggleSleep(); }
  }
}

// ---------------------------------------------------------------------------
void testDefaults() {
  section("defaults");
  Pet pet;
  check(pet.isAlive(), "new pet is alive");
  check(pet.stage() == Stage::Pinky, "new pet starts as Pinky (egg hatches at once)");
  check(near(pet.hunger(), 30.0f), "hunger starts at 30");
  check(near(pet.health(), 100.0f), "health starts at 100");
  check(pet.hearts() == 5, "full health shows 5 hearts");
  check(pet.mood() == Mood::Happy, "new pet is happy");
  check(pet.poops() == 0, "new pet is clean");
  check(near(pet.hygiene(), 100.0f), "hygiene starts full");
}

void testDecay() {
  section("decay");
  Pet pet;
  pet.update(600.0f);  // 10 minutes, but the step clamp splits it
  check(pet.hunger() > 30.0f, "hunger grows while awake");
  check(pet.happiness() < 80.0f, "happiness drains while awake");
  check(pet.energy() < 90.0f, "energy drains while awake");
  check(pet.hygiene() < 100.0f, "hygiene drains while awake");
}

void testActions() {
  section("care actions");
  Pet pet;
  pet.update(600.0f);
  const float hungry = pet.hunger();
  check(pet.feed(), "feeding a hungry pet works");
  check(pet.hunger() < hungry, "feeding reduces hunger");

  Pet full;
  while (full.feed()) { }          // eat until full
  check(!full.feed(), "feeding a full pet is rejected");

  Pet player;
  const float h0 = player.happiness();
  check(player.play(), "playing works");
  check(player.happiness() > h0, "play raises happiness");

  Pet tired;
  advance(tired, 120.0f);          // energy 90 -> below 10 at ~0.7/min
  check(tired.energy() < 10.0f, "setup: the pet is exhausted");
  check(!tired.play(), "an exhausted pet refuses to play");

  Pet sleeper;
  check(sleeper.toggleSleep(), "pet can sleep");
  check(sleeper.isSleeping(), "pet reports sleeping");
  check(!sleeper.feed(), "a sleeping pet is not fed");
  check(!sleeper.play(), "a sleeping pet does not play");
  const float e0 = sleeper.energy();
  advance(sleeper, 5.0f);
  check(sleeper.energy() > e0, "energy recovers while asleep");
  check(sleeper.mood() == Mood::Sleepy, "sleeping pet reports SLEEPY");
  check(sleeper.toggleSleep(), "pet can wake");
  check(!sleeper.isSleeping(), "pet is awake again");
}

void testHygieneAndPoop() {
  section("hygiene and mess");
  Pet pet;
  advance(pet, 100.0f);
  check(pet.isAlive(), "the pet is still alive after 100 idle minutes");
  check(pet.poops() > 0, "a fed, awake pet eventually makes a mess");
  check(pet.hygiene() < 100.0f, "a mess costs hygiene");
  // Hungry outranks dirty in mood(), so feed it before checking the mess.
  while (pet.feed()) { }
  check(pet.mood() == Mood::Dirty, "a messy pet reports DIRTY");
  check(pet.clean(), "cleaning works");
  check(pet.poops() == 0, "cleaning clears the mess");
  check(near(pet.hygiene(), 100.0f), "cleaning restores hygiene");
  check(!pet.clean(), "cleaning an already-clean pet is rejected");
}

void testHearts() {
  section("hearts (plan 5.3)");
  Pet pet;
  check(pet.hearts() == 5, "5 hearts at full health");

  // Force the "neglected" condition so the health drain actually applies.
  Config c;
  c.sickAboveHunger = 0.0f;        // always considered starving
  c.healthLossPerMinute = 10.0f;   // fast, for the test only
  Pet fast(c);
  advance(fast, 3.0f);
  check(fast.health() < 100.0f, "neglect costs health");
  Pet exact(c);
  advance(exact, 1.0f);           // health 100 -> 90, should be 5 hearts
  check(exact.hearts() == 5, "90 health still shows 5 hearts (rounds up)");
  advance(exact, 1.0f);           // -> 80, exactly 4 hearts
  check(exact.hearts() == 4, "80 health shows 4 hearts");
}

void testFaintAndRevive() {
  section("faint and revive (plan 5.3)");
  Config c;
  c.sickAboveHunger = 0.0f;        // always considered starving
  c.healthLossPerMinute = 40.0f;   // reach zero quickly
  Pet pet(c);
  advance(pet, 3.0f);
  check(pet.isFainted(), "a pet at zero health faints rather than dying");
  check(!pet.isAlive(), "a fainted pet is not 'alive'");
  check(pet.mood() == Mood::Fainted, "fainted mood reported");
  check(pet.hearts() == 0, "no hearts when fainted");
  check(!pet.feed(), "a fainted pet cannot be fed normally");

  // route 1: care
  Pet care(c);
  advance(care, 5.0f);
  check(care.isFainted(), "setup: fainted");
  check(!care.reviveByCare(), "not revivable before enough care");
  for (int i = 0; i < 30; ++i) care.play();   // accumulates care points
  // play() is rejected while fainted, so care must be given before fainting;
  // the model therefore allows reviveByCare only via points banked beforehand.
  check(care.isFainted(), "still fainted without banked care");

  // route 2: medicine
  Pet med(c);
  advance(med, 5.0f);
  check(med.reviveByMedicine(), "medicine revives a fainted pet");
  check(med.isAlive(), "alive after medicine");
  check(med.hearts() >= 2, "medicine restores a couple of hearts");

  // route 3: one free revive per day
  Pet free(c);
  advance(free, 5.0f);
  check(free.reviveFree(1), "first free revive of the day works");
  check(free.isAlive(), "alive after a free revive");
  Pet free2(c);
  advance(free2, 5.0f);
  check(free2.reviveFree(1), "setup: day 1 revive");
  // force a second faint on the same day
  for (int i = 0; i < 10 && !free2.isFainted(); ++i) free2.update(60.0f);
  check(free2.isFainted(), "setup: fainted again the same day");
  check(!free2.reviveFree(1), "a second free revive on the same day is refused");
  check(free2.reviveFree(2), "the next day's revive is allowed");

  // the 24 h window
  Pet gone(c);
  advance(gone, 5.0f);
  check(gone.isFainted(), "setup: fainted");
  for (int i = 0; i < 25; ++i) gone.update(3600.0f);   // 25 hours, no revive
  check(gone.isGone(), "unrevived for 24 h becomes Gone");
  check(!gone.isAlive(), "Gone is not alive");
  check(!gone.reviveByMedicine(), "Gone cannot be revived");
}

void testStages() {
  section("lifecycle stages (plan 5.1)");
  Pet pet;
  check(pet.stage() == Stage::Pinky, "starts Pinky");
  careFor(pet, 31.0f);
  check(pet.stage() == Stage::Fuzz, "Fuzz after ~30 min");
  careFor(pet, 400.0f);
  check(pet.stage() == Stage::Adult, "Adult after ~6.5 h");
  careFor(pet, 3000.0f);
  check(pet.stage() == Stage::Elder, "Elder after ~48 h");
  check(near(pet.stageProgress(), 1.0f), "Elder is fully progressed");
  check(pet.ageMinutes() > 3000.0f, "age accumulates");
}

void testSnapshotRoundtrip() {
  section("snapshot round-trip");
  Pet pet;
  advance(pet, 90.0f);
  pet.feed();
  pet.play();
  const tama::Snapshot snap = pet.snapshot();
  Pet copy;
  copy.restore(snap);
  check(near(copy.hunger(), pet.hunger()), "hunger survives");
  check(near(copy.happiness(), pet.happiness()), "happiness survives");
  check(near(copy.health(), pet.health()), "health survives");
  check(near(copy.hygiene(), pet.hygiene()), "hygiene survives");
  check(copy.poops() == pet.poops(), "poops survive");
  check(copy.stage() == pet.stage(), "stage survives");
  check(copy.state() == pet.state(), "state survives");
  check(near(copy.ageMinutes(), pet.ageMinutes()), "age survives");
}

// ---------------------------------------------------------------------------
void testShop() {
  section("shop (plan 6.3)");
  tama::Wallet w;
  check(w.coins == 0, "wallet starts empty");
  check(!w.owns(1), "owns nothing");

  tama::Wallet out;
  check(!tama::tryBuy(w, 1, out), "cannot buy with no coins");

  w.coins = 10;
  check(!tama::tryBuy(w, 99, out), "unknown item refused");
  check(tama::tryBuy(w, 1, out), "cheese affordable at 5");
  check(out.coins == 5, "5 coins deducted");
  check(out.count(1) == 1, "one cheese in the bag");
  check(w.coins == 10, "tryBuy does not mutate the input (transaction)");

  // buy again: consumables stack
  check(tama::tryBuy(out, 1, out), "cheese buyable again when affordable");

  // durable: owned once
  tama::Wallet rich;
  rich.coins = 1000;
  tama::Wallet r1, r2;
  check(tama::tryBuy(rich, 8, r1), "ball affordable");
  check(!tama::tryBuy(r1, 8, r2), "a durable item cannot be bought twice");

  // consume
  tama::Wallet after;
  check(tama::consume(out, 1, after), "cheese can be consumed");
  check(after.count(1) == out.count(1) - 1, "consuming decrements the stack");
  check(!tama::consume(rich, 1, after), "cannot consume what you do not have");

  // payout
  check(tama::payoutForScore(0, false) == 0, "zero score pays nothing");
  check(tama::payoutForScore(50, false) == 1, "a completed run pays at least 1");
  check(tama::payoutForScore(300, false) == 3, "300 points pays 3");
  check(tama::payoutForScore(300, true) == 4, "variety bonus adds 50%");
}

void testShopFloorItem() {
  section("shop floor item (plan 6.3 rule 3)");
  uint16_t cheapest = 0xFFFF;
  for (uint8_t i = 0; i < tama::catalogueSize(); ++i) {
    if (tama::catalogue()[i].price < cheapest) cheapest = tama::catalogue()[i].price;
  }
  check(cheapest <= 5, "something is always affordable (<=5 coins)");
}

// ---------------------------------------------------------------------------
void testSaveRoundtrip() {
  section("save round-trip (plan 8.1)");
  Pet pet;
  advance(pet, 120.0f);
  pet.feed();

  tama::save::Record rec;
  rec.pet = pet.snapshot();
  rec.wallet.coins = 123;
  rec.wallet.markOwned(8);
  rec.wallet.inventory[0] = 4;
  rec.wallet.equipped[2] = 14;
  rec.slot = 1;
  rec.sequence = 7;

  uint8_t buf[tama::save::kRecordSize];
  tama::save::encode(rec, buf);

  tama::save::Record got;
  check(tama::save::decode(buf, got), "a fresh record decodes");
  check(got.wallet.coins == 123, "coins survive");
  check(got.wallet.owns(8), "owned bitmask survives");
  check(got.wallet.inventory[0] == 4, "inventory survives");
  check(got.wallet.equipped[2] == 14, "equipped survives");
  check(got.slot == 1, "slot survives");
  check(got.sequence == 7, "sequence survives");
  check(near(got.pet.hunger, pet.hunger(), 1.5f), "hunger survives quantisation");
  check(near(got.pet.ageSeconds, pet.ageSeconds(), 2.0f), "age survives");
}

void testSaveRejectsCorruption() {
  section("save rejects corruption (plan 8.4)");
  Pet pet;
  tama::save::Record rec;
  rec.pet = pet.snapshot();
  rec.wallet.coins = 50;

  uint8_t good[tama::save::kRecordSize];
  tama::save::encode(rec, good);

  uint8_t bad[tama::save::kRecordSize];
  std::memcpy(bad, good, sizeof bad);
  bad[20] ^= 0xFF;   // flip a payload byte
  tama::save::Record out;
  check(!tama::save::decode(bad, out), "a bit-flipped payload is rejected");

  std::memcpy(bad, good, sizeof bad);
  bad[0] = 'X';
  check(!tama::save::decode(bad, out), "a bad magic is rejected");

  std::memcpy(bad, good, sizeof bad);
  bad[4] = 99;
  check(!tama::save::decode(bad, out), "an unknown version is rejected");
}

void testSaveFuzzEveryOffset() {
  section("save fuzz: every byte, every value never crashes");
  Pet pet;
  tama::save::Record rec;
  rec.pet = pet.snapshot();
  rec.wallet.coins = 999;
  uint8_t good[tama::save::kRecordSize];
  tama::save::encode(rec, good);

  uint8_t work[tama::save::kRecordSize];
  tama::save::Record out;
  int survived = 0;
  for (size_t i = 0; i < tama::save::kRecordSize; ++i) {
    for (int v : {0x00, 0xFF, 0x7F, 0x80}) {
      std::memcpy(work, good, sizeof work);
      work[i] = static_cast<uint8_t>(v);
      (void)tama::save::decode(work, out);   // must never crash
      ++survived;
    }
  }
  check(survived == static_cast<int>(tama::save::kRecordSize) * 4,
        "every offset and value was exercised");

  // Truncation-style corruption: zero the tail.
  std::memcpy(work, good, sizeof work);
  for (size_t i = 64; i < tama::save::kRecordSize; ++i) work[i] = 0;
  check(!tama::save::decode(work, out) || out.wallet.coins <= 999,
        "a zeroed tail is either rejected or decoded sanely");
}

void testSaveChooseNewest() {
  section("save slot selection (plan 8.1)");
  Pet pet;
  tama::save::Record a, b;
  a.pet = pet.snapshot();
  a.wallet.coins = 10;
  a.sequence = 5;
  b.pet = pet.snapshot();
  b.wallet.coins = 20;
  b.sequence = 6;

  uint8_t ba[tama::save::kRecordSize], bb[tama::save::kRecordSize];
  tama::save::encode(a, ba);
  tama::save::encode(b, bb);

  tama::save::Record out;
  bool usedB = false;
  check(tama::save::chooseNewest(ba, bb, out, usedB), "picks a record");
  check(out.wallet.coins == 20, "the higher sequence wins");
  check(usedB, "reports slot B");

  // Corrupt the newer slot: the older one must save the day.
  bb[30] ^= 0x5A;
  check(tama::save::chooseNewest(ba, bb, out, usedB), "falls back to the valid slot");
  check(out.wallet.coins == 10, "the older valid copy is used");

  // Both corrupt: a new card.
  ba[30] ^= 0x5A;
  check(!tama::save::chooseNewest(ba, bb, out, usedB),
        "two corrupt slots report 'no save', not garbage");

  // Sequence wrap: 65535 -> 0 must still pick 0 as newer.
  tama::save::Record w1, w2;
  w1.pet = pet.snapshot(); w1.wallet.coins = 1; w1.sequence = 65535;
  w2.pet = pet.snapshot(); w2.wallet.coins = 2; w2.sequence = 0;
  tama::save::encode(w1, ba);
  tama::save::encode(w2, bb);
  check(tama::save::chooseNewest(ba, bb, out, usedB), "wrap: picks a record");
  check(out.wallet.coins == 2, "sequence wrap is handled as newer");
}


// ---------------------------------------------------------------------------
// The same scenarios the on-board suite runs (src/tests/autotest), so a
// regression is caught in CI before anyone reaches for the board.
void testFuzzInvariants() {
  section("fuzz: invariants hold under random input");
  uint32_t rng = 0x12345678u;
  auto next = [&rng]() {
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
  };

  Pet pet;
  int faults = 0;
  for (int i = 0; i < 3000; ++i) {
    switch (next() % 7) {
      case 0: pet.feed(); break;
      case 1: pet.play(); break;
      case 2: pet.clean(); break;
      case 3: pet.pet(); break;
      case 4: pet.toggleSleep(); break;
      case 5: pet.reviveFree(next() % 4); break;
      default: pet.update(static_cast<float>(next() % 240)); break;
    }
    const float vals[] = {pet.hunger(), pet.happiness(), pet.energy(),
                          pet.hygiene(), pet.health(), pet.discipline()};
    for (float v : vals) {
      if (!(v >= 0.0f && v <= 100.0f)) ++faults;   // catches NaN as well
    }
    if (pet.hearts() > 5) ++faults;
  }
  check(faults == 0, "3000 random actions leave every stat in range");
  check(pet.hearts() <= 5, "hearts never exceed the maximum");
}

void testThreeDaysOfCare() {
  section("sim: three in-game days of care");
  Pet pet;
  int faults = 0;
  int saves = 0;
  for (int minute = 0; minute < 3 * 24 * 60; ++minute) {
    pet.update(60.0f);
    if (pet.hunger() > 55.0f) pet.feed();
    if (pet.happiness() < 45.0f) pet.play();
    if (pet.poops() > 0) pet.clean();
    if (pet.health() < 40.0f) pet.pet();

    if (minute % 720 == 0) {
      tama::save::Record rec;
      rec.pet = pet.snapshot();
      uint8_t bytes[tama::save::kRecordSize];
      tama::save::encode(rec, bytes);
      tama::save::Record out;
      if (!tama::save::decode(bytes, out)) {
        ++faults;
      } else {
        Pet copy;
        copy.restore(out.pet);
        if (copy.stage() != pet.stage()) ++faults;
        ++saves;
      }
    }
  }
  check(faults == 0, "save/load every 12 h never disagrees with the live pet");
  check(saves >= 6, "at least six save round-trips happened");
  check(pet.stage() >= Stage::Adult, "a cared-for rat reaches Adult in 3 days");
  check(pet.isAlive(), "a cared-for rat is still alive after 3 days");
}

void testNeglectIsSurvivable() {
  section("sim: neglect faints but never erases");
  Config c;
  Pet pet(c);
  // Ignore it entirely for 8 hours.
  for (int i = 0; i < 8 * 60; ++i) pet.update(60.0f);
  check(pet.isFainted() || pet.isAlive(), "8 h of neglect does not reach Gone");
  check(!pet.isGone(), "the pet is never silently erased");
  if (pet.isFainted()) {
    check(pet.reviveFree(1), "it can still be brought back");
  }
}


// ---------------------------------------------------------------------------
void testMinigames() {
  section("minigames (plan 6)");
  check(tama::minigameCount() >= 2, "at least two games in the catalogue");
  check(tama::minigameIndexOf("Cheese Rush") != 0xFF, "Cheese Rush is registered");
  check(tama::minigameIndexOf("Nuzzle") != 0xFF, "Nuzzle is registered");
  check(tama::makeMinigame(99) == nullptr, "an out-of-range index is refused");

  // Cheese Rush: a run is deterministic from its seed, and collecting scores.
  tama::Minigame* rush = tama::makeMinigame(tama::minigameIndexOf("Cheese Rush"));
  check(rush != nullptr, "Cheese Rush can be created");
  if (rush != nullptr) {
    rush->reset(1234);
    check(!rush->finished(), "a fresh run is not finished");
    tama::Input in;
    in.x = 0;
    in.y = 0;
    // Run the full 30 s with no input: the timer must end the run.
    for (int i = 0; i < 31 * 60; ++i) rush->update(in, 1.0f / 60.0f);
    check(rush->finished(), "the timer ends the run");
    check(rush->score() <= 100000, "score is a sane value");

    // Two identical seeds must produce identical scores with identical input.
    rush->reset(777);
    for (int i = 0; i < 600; ++i) rush->update(in, 1.0f / 60.0f);
    const uint32_t a = rush->score();
    rush->reset(777);
    for (int i = 0; i < 600; ++i) rush->update(in, 1.0f / 60.0f);
    check(a == rush->score(), "the same seed replays identically");

    // Drawing must not crash or run off the panel.
    uint16_t buf[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
    tama::gfx::Canvas canvas(buf, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);
    rush->draw(canvas);
    check(true, "Cheese Rush draws without crashing");
  }

  // Nuzzle: reversing the stick scores, holding one direction does not.
  tama::Minigame* nuzzle = tama::makeMinigame(tama::minigameIndexOf("Nuzzle"));
  check(nuzzle != nullptr, "Nuzzle can be created");
  if (nuzzle != nullptr) {
    nuzzle->reset(1);
    tama::Input in;
    in.x = 90;
    in.y = 0;
    for (int i = 0; i < 30; ++i) nuzzle->update(in, 1.0f / 60.0f);
    check(nuzzle->score() == 0, "holding one direction does not score");
    in.x = -90;
    nuzzle->update(in, 1.0f / 60.0f);
    check(nuzzle->score() == 8, "reversing direction scores a stroke");
  }
}

}  // namespace

int main() {
  std::printf("tamagnocchi core tests\n");

  testDefaults();
  testDecay();
  testActions();
  testHygieneAndPoop();
  testHearts();
  testFaintAndRevive();
  testStages();
  testSnapshotRoundtrip();
  testShop();
  testShopFloorItem();
  testSaveRoundtrip();
  testSaveRejectsCorruption();
  testSaveFuzzEveryOffset();
  testSaveChooseNewest();
  testFuzzInvariants();
  testThreeDaysOfCare();
  testNeglectIsSurvivable();
  testMinigames();

  std::printf("\n%d checks, %d failed\n", g_checks, g_failures);
  return g_failures == 0 ? 0 : 1;
}
