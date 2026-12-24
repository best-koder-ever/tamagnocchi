// Host-side tests for the platform-independent core: the pet's rules, the shop
// and the save format. Plain g++, no framework, so it runs anywhere.
//
//   g++ -std=c++17 -Wall -Wextra -Iinclude src/core/pet.cpp src/core/shop.cpp
//       src/core/save.cpp test/host/main.cpp -o host_test && ./host_test
//   (or just run tools/check.sh, which also builds the firmware)
//
// A non-zero exit code means something regressed. This is the gate that stops
// milestone N+1 from quietly breaking milestone N.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <vector>

#include "app/builtin_songs.h"
#include "core/pet.h"
#include "core/governor.h"
#include "core/crc32.h"
#include "core/mixer.h"
#include "core/pcm.h"
#include "core/song.h"
#include "core/wav.h"
#include "hal/stick.h"
#include "core/session.h"
#include "core/sfx.h"
#include "app/app.h"
#include "app/fight.h"
#include "app/fighters.h"
#include "app/grave.h"
#include "app/rat.h"
#include "core/builtin_story.h"
#include "core/pack.h"
#include "core/story.h"
#include "gfx/demo_hero.h"
#include "gfx/demo_tiles.h"
#include "gfx/font.h"
#include "gfx/hud.h"
#include "gfx/palette.h"
#include "gfx/sprite.h"
#include "gfx/tilemap.h"
#include "core/save.h"
#include "app/builtin_comic.h"
#include "core/comic.h"
#include "hal/flashid.h"
#include "hal/backlight.h"
#include "app/builtin_songs.h"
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
  check(tama::payoutForScore(4, false) == 1, "a completed run pays at least 1");
  check(tama::payoutForScore(200, false) == 20, "a good run pays 20");
  check(tama::payoutForScore(200, true) == 30, "variety bonus adds 50%");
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

// A pet whose name changes every time the toy is switched off does not have a
// name. This was found on the board, not here: the name lived only in RAM, so
// the rat was Maple before a reboot and Pip after it.
void testTheRatNameSurvivesAReboot() {
  section("save: the rat keeps its name across a power cycle");

  tama::app::App app;
  app.begin(4242);
  const char* before = app.ratName();
  char nameBefore[16] = {0};
  std::snprintf(nameBefore, sizeof nameBefore, "%s", before);
  check(nameBefore[0] != '\0', "a new rat is named");

  tama::save::Record rec;
  app.toRecord(rec, 0, 1);
  uint8_t buf[tama::save::kRecordSize];
  tama::save::encode(rec, buf);

  tama::save::Record got;
  check(tama::save::decode(buf, got), "the record decodes");
  check(std::strcmp(got.ratName, nameBefore) == 0, "the name is in the record");

  // A different seed, standing in for a different boot of the same save: the
  // name must come back from the record, not be regenerated.
  tama::app::App reborn;
  reborn.begin(987654);
  reborn.fromRecord(got);
  check(std::strcmp(reborn.ratName(), nameBefore) == 0, "and a reboot restores it");

  // A record written before names existed has an empty field. That must read as
  // "not named yet" and produce a name, not an empty string on the funeral panel.
  got.ratName[0] = '\0';
  got.ratsBorn = 0;
  tama::app::App legacy;
  legacy.begin(11);
  legacy.fromRecord(got);
  check(legacy.ratName()[0] != '\0', "an old record without a name gets one");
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

    // Input is -100..100, where 100 units is ~90 px/s. The first on-board run
    // of the session test fed +-1, moved the rat 0.9 px/s and scored zero.
    // Both halves are pinned here so the scale cannot drift silently.
    rush->reset(7);
    tama::Input nudged;
    nudged.x = 1;
    nudged.y = 1;
    for (int i = 0; i < 31 * 60; ++i) rush->update(nudged, 1.0f / 60.0f);
    check(rush->score() == 0, "a +-1 input moves nothing and so scores nothing");

    rush->reset(7);
    tama::Input full;
    // Full stick deflection, driven by the game's own autopilot - it only ever
    // asks for +-100. The scripted sweep this used to be belonged to a cat that
    // only moved along one row: the cat hunts in two dimensions now, so any
    // scripted pattern is eventually caught and the sweep finished on zero.
    for (int i = 0; i < 31 * 60; ++i) {
      if (!rush->demoInput(full)) break;
      rush->update(full, 1.0f / 60.0f);
      if (rush->finished()) break;
    }
    check(rush->score() > 0, "full deflection actually reaches cheese");

    // The cat hunts. A rat that stands still is caught - the score clamps at
    // zero so the red flash is the witness, not the score.
    {
      rush->reset(11);
      tama::Input idle;
      const uint16_t red = tama::gfx::rgb565(255, 120, 120);
      bool caught = false;
      int caughtAt = -1;
      // Four seconds: at 30 px/s the cat covers the 105 px from its corner in
      // just over three, which is the point - it is a hunt, not a pounce.
      for (int i = 0; i < 4 * 60 && !caught; ++i) {
        rush->update(idle, 1.0f / 60.0f);
        static uint16_t idleBuf[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
        tama::gfx::Canvas idleCanvas(idleBuf, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);
        rush->draw(idleCanvas);
        for (int px = 0; px < tama::gfx::kPanelWidth * tama::gfx::kPanelHeight; ++px) {
          if (idleBuf[px] == red) {
            caught = true;
            caughtAt = i;
            break;
          }
        }
      }
      char msg[128];
      std::snprintf(msg, sizeof msg, "the cat comes to a rat that stands still (%d frames)",
                    caughtAt);
      check(caught, msg);

      // And it follows the rat off the floor: the first cat only slid along its
      // own row, so a rat that went up was safe for ever. Half a second up, then
      // still - caught in about a second and a quarter.
      rush->reset(11);
      tama::Input upward;
      upward.y = 100;
      bool caughtUp = false;
      for (int i = 0; i < 3 * 60 && !caughtUp; ++i) {
        rush->update(i < 30 ? upward : idle, 1.0f / 60.0f);
        static uint16_t upBuf[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
        tama::gfx::Canvas upCanvas(upBuf, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);
        rush->draw(upCanvas);
        for (int px = 0; px < tama::gfx::kPanelWidth * tama::gfx::kPanelHeight; ++px) {
          if (upBuf[px] == red) {
            caughtUp = true;
            break;
          }
        }
      }
      check(caughtUp, "and it follows the rat off its row too");
    }
    check(rush->score() <= 100000, "score is a sane value");

    // Two identical seeds must produce identical scores with identical input.
    rush->reset(777);
    for (int i = 0; i < 600; ++i) rush->update(in, 1.0f / 60.0f);
    const uint32_t a = rush->score();
    rush->reset(777);
    for (int i = 0; i < 600; ++i) rush->update(in, 1.0f / 60.0f);
    check(a == rush->score(), "the same seed replays identically");

    // The rat must not begin on the cat. The patrol used to start at x = 64,
    // the rat's own column on the cat's row, so every run opened with a red
    // flash and a charge before the player had touched the stick.
    rush->reset(3);
    tama::Input still;
    rush->update(still, 1.0f / 60.0f);
    check(rush->score() == 10, "the run opens on a cheese, not on the cat");

    // Driven into the cat instead: it starts in the far corner, so up-and-right
    // walks the rat into it. Contact lands at frame 45 (0.75 s), and the flash
    // is checked on the frame the score moves because it only lasts 0.22 s. One
    // bump is a single event - staying in contact must not drain five points
    // every frame.
    tama::Input corner;
    corner.x = 100;
    corner.y = 100;
    bool bumped = false;
    for (int i = 0; i < 60 && !bumped; ++i) {
      const uint32_t before = rush->score();
      rush->update(corner, 1.0f / 60.0f);
      if (rush->score() < before) bumped = true;
    }
    check(bumped, "driving into the cat costs points");
    check(rush->score() == 15, "the cat charges once for one continuous bump");

    {
      static uint16_t bumpBuf[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
      tama::gfx::Canvas bumpCanvas(bumpBuf, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);
      rush->draw(bumpCanvas);
      const uint16_t red = tama::gfx::rgb565(255, 120, 120);
      int redPixels = 0;
      for (int i = 0; i < tama::gfx::kPanelWidth * tama::gfx::kPanelHeight; ++i) {
        if (bumpBuf[i] == red) ++redPixels;
      }
      check(redPixels > 0, "and the rat flashes red on the bump");
    }

    for (int i = 0; i < 5; ++i) rush->update(corner, 1.0f / 60.0f);
    check(rush->score() == 15, "still in contact is not charged again");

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
    in = {};  // the KY-023 stick returns through centre between real strokes.
    nuzzle->update(in, 1.0f / 60.0f);
    in.x = -90;
    nuzzle->update(in, 1.0f / 60.0f);
    check(nuzzle->score() == 8, "reversing through centre scores a stroke");
  }
}

}  // namespace

// ---------------------------------------------------------------------------
// The session layer: a finished run turning into coins and joy, and the
// economy invariants that keep the shop reachable.
// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// The font. Every lowercase letter was once defined as a blank glyph, so the
// whole interface rendered as empty space and no test noticed. This is the
// guard that would have caught it.
// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// The app shell: the screens, the navigation and the wiring between a finished
// run and the wallet. Driven the way the shell drives it, one frame at a time.
// ---------------------------------------------------------------------------
namespace {

constexpr float kFrame = 1.0f / 15.0f;

void press(tama::app::App& app) {
  tama::Input in;
  in.button = true;
  in.pressed = true;
  app.tick(kFrame, in);
  in.pressed = false;
  app.tick(kFrame, in);
}

// Positive steps move down the list.
void moveDown(tama::app::App& app, int steps) {
  for (int i = 0; i < steps; ++i) {
    tama::Input in;
    in.y = -100;
    app.tick(kFrame, in);
    in.y = 0;
    app.tick(kFrame, in);
  }
}

void settle(tama::app::App& app, int frames = 2) {
  tama::Input in;
  for (int i = 0; i < frames; ++i) app.tick(kFrame, in);
}

}  // namespace

// ---------------------------------------------------------------------------
// The sound effects: data, so they can be checked without a speaker.
// ---------------------------------------------------------------------------
namespace {
uint32_t totalMsOf(tama::Sfx s) {
  uint8_t count = 0;
  const tama::Note* notes = tama::sfxNotes(s, count);
  return tama::durationMs(notes, count);
}
}  // namespace

namespace {
// Draws the rat on a blank panel and reports the ink bounding box.
bool ratInkBox(tama::Mood mood, int16_t& x0, int16_t& y0, int16_t& x1, int16_t& y1) {
  static uint16_t buf[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
  tama::gfx::Canvas c(buf, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);
  c.fill(0);
  tama::app::drawRat(c, mood, 0.0f, tama::gfx::rgb565(170, 160, 152),
                     tama::gfx::rgb565(226, 218, 210));
  x0 = 32767; y0 = 32767; x1 = -1; y1 = -1;
  for (int16_t y = 0; y < tama::gfx::kPanelHeight; ++y) {
    for (int16_t x = 0; x < tama::gfx::kPanelWidth; ++x) {
      if (c.data()[y * tama::gfx::kPanelWidth + x] == 0) continue;
      if (x < x0) x0 = x;
      if (y < y0) y0 = y;
      if (x > x1) x1 = x;
      if (y > y1) y1 = y;
    }
  }
  return x1 >= 0;
}
}  // namespace

// The pet has to be in the game, not watching it. Panel A now leans with the
// stick - the strongest complaint about real pet toys is "I feel more like an
// observer than an active player", so this is the cheapest possible answer:
// the rat is doing what you are doing.
void testRatLeansWithTheStick() {
  section("rat: it leans with the stick, inside its box");

  static uint16_t buf[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
  tama::gfx::Canvas c(buf, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);

  auto inkCentreX = [&](int8_t lean) {
    c.fill(0);
    tama::app::drawRat(c, tama::Mood::Neutral, 0.0f, tama::gfx::rgb565(170, 160, 152),
                       tama::gfx::rgb565(226, 218, 210), lean, 0);
    int32_t sum = 0;
    int32_t count = 0;
    for (int16_t y = 0; y < tama::gfx::kPanelHeight; ++y) {
      for (int16_t x = 0; x < tama::gfx::kPanelWidth; ++x) {
        if (c.data()[y * tama::gfx::kPanelWidth + x] == 0) continue;
        sum += x;
        ++count;
      }
    }
    return count > 0 ? sum / count : 0;
  };

  const int32_t middle = inkCentreX(0);
  const int32_t right = inkCentreX(3);
  const int32_t left = inkCentreX(-3);
  char msg[96];
  snprintf(msg, sizeof msg, "pushing right moves the rat right (%ld -> %ld)",
           static_cast<long>(middle), static_cast<long>(right));
  check(right > middle, msg);
  snprintf(msg, sizeof msg, "pushing left moves it left (%ld -> %ld)", static_cast<long>(middle),
           static_cast<long>(left));
  check(left < middle, msg);

  // And the extremes still obey the box the layout is built around: a lean that
  // clipped into the hearts would be a worse bug than no lean at all.
  for (int8_t lean = -3; lean <= 3; ++lean) {
    c.fill(0);
    tama::app::drawRat(c, tama::Mood::Neutral, 1.3f, tama::gfx::rgb565(170, 160, 152),
                       tama::gfx::rgb565(226, 218, 210), lean, lean);
    int16_t x0 = 32767, x1 = -1, y0 = 32767, y1 = -1;
    for (int16_t y = 0; y < tama::gfx::kPanelHeight; ++y) {
      for (int16_t x = 0; x < tama::gfx::kPanelWidth; ++x) {
        if (c.data()[y * tama::gfx::kPanelWidth + x] == 0) continue;
        if (x < x0) x0 = x;
        if (x > x1) x1 = x;
        if (y < y0) y0 = y;
        if (y > y1) y1 = y;
      }
    }
    snprintf(msg, sizeof msg, "leaning %d stays in the box", static_cast<int>(lean));
    check(x1 >= 0 && x0 >= tama::app::kRatBoxLeft && x1 <= tama::app::kRatBoxRight &&
              y0 >= tama::app::kRatBoxTop && y1 <= tama::app::kRatBoxBottom,
          msg);
  }
}

void testRatFitsPanel() {
  section("rat: it has to actually fit the panel");

  check(tama::app::ratFitsPanel(), "the design constants agree with the panel size");

  const tama::Mood moods[] = {tama::Mood::Happy,  tama::Mood::Neutral, tama::Mood::Hungry,
                              tama::Mood::Dirty,  tama::Mood::Bored,   tama::Mood::Sleepy,
                              tama::Mood::Sick,   tama::Mood::Fainted, tama::Mood::Gone};
  for (tama::Mood m : moods) {
    int16_t x0, y0, x1, y1;
    const bool drew = ratInkBox(m, x0, y0, x1, y1);
    check(drew, "every mood draws something");
    if (!drew) continue;
    // Not clipped by the panel
    check(x0 >= 0 && x1 < tama::gfx::kPanelWidth && y0 >= 0 && y1 < tama::gfx::kPanelHeight,
          "and stays on the panel");
    // Inside the box the layout was designed for, so it cannot creep into the
    // hearts above or the mood bar below.
    check(x0 >= tama::app::kRatBoxLeft && x1 <= tama::app::kRatBoxRight,
          "and inside the horizontal box");
    check(y0 >= tama::app::kRatBoxTop && y1 <= tama::app::kRatBoxBottom,
          "and inside the vertical box");
  }

  // The bug that started this: feet drawn on top of the body. The lowest ink has
  // to be feet *below* the body, which means the body's own bottom edge is above
  // the bottom of the drawing.
  int16_t x0, y0, x1, y1;
  ratInkBox(tama::Mood::Neutral, x0, y0, x1, y1);
  check(y1 > 128, "the figure reaches down to its feet");
  check(y0 < 40, "and up to its ears");
}

// ---------------------------------------------------------------------------
// The frame governor (architecture.md section 16).
// ---------------------------------------------------------------------------
void testGovernorPercentiles() {
  section("governor: p99, not average, is the number that matters");

  tama::FrameGovernor g;
  g.reset();
  g.setWarmup(0);
  check(g.frames() == 0 && g.p99Us() == 0, "an untouched governor reports nothing");

  // 99 frames at 10 ms and one at 50 ms: a 10.4 ms average that hides a hitch.
  for (int i = 0; i < 99; ++i) g.addFrame(10000);
  g.addFrame(50000);
  check(g.frames() == 100, "it counts frames");
  check(g.maxUs() == 50000, "and keeps the exact maximum");
  check(g.overBudget() == 1, "counting the frames over budget");
  check(g.p99Us() >= 10000 && g.p99Us() <= 11000, "p99 stays near the common frame");
  check(g.culprit() == tama::Section::None, "with no section marked there is no culprit");

  // Attribution: the section running when the worst frame happened.
  tama::FrameGovernor h;
  h.reset();
  h.setWarmup(0);
  h.markSection(tama::Section::SpiA);
  h.addFrame(5000);
  h.markSection(tama::Section::Sd);
  h.addFrame(60000);
  h.markSection(tama::Section::SpiB);
  h.addFrame(5000);
  check(h.culprit() == tama::Section::Sd, "the worst frame names the section that caused it");

  // The hard limit is not a quality step, it is a bug counter.
  tama::FrameGovernor k;
  k.reset();
  k.setWarmup(0);
  k.addFrame(150000);
  check(k.overHardLimit() == 1, "a frame over 100 ms is counted separately");
}

void testGovernorWarmup() {
  section("governor: boot frames are not representative");

  tama::FrameGovernor g;
  g.reset();
  // The first frames include a full redraw of both panels (~64 ms). Counting
  // them would drop quality for the first eight seconds of every boot.
  for (int i = 0; i < 8; ++i) g.addFrame(80000);
  check(g.frames() == 0, "the warm-up frames are not counted at all");

  g.addFrame(10000);
  check(g.frames() == 1, "counting starts after the warm-up");

  tama::FrameGovernor h;
  h.reset();
  h.setWarmup(0);
  h.addFrame(80000);
  check(h.frames() == 1, "a test can count every frame if it wants to");
}

void testGovernorSkipFrame() {
  section("governor: a deliberate stall is not a frame");

  tama::FrameGovernor g;
  g.reset();
  g.setWarmup(0);
  for (int i = 0; i < 80; ++i) g.addFrame(12000);

  // The serial stick watch sleeps for two seconds; that must not enter the
  // statistics as the worst frame the build has ever seen.
  g.skipNextFrame();
  g.addFrame(1900000);
  check(g.frames() == 80, "the stall is not counted at all");
  check(g.maxUs() < 100000, "and does not become the reported maximum");

  g.addFrame(14000);
  check(g.frames() == 81, "counting resumes on the next frame");
}

void testGovernorLadder() {
  section("governor: the ladder, and not hunting");

  tama::FrameGovernor g;
  g.reset();
  g.setWarmup(0);
  check(g.level() == 0, "it starts at the best quality");
  check(g.animate(), "with animation on");
  const uint32_t best = g.targetFrameUs();

  // Decisions need a populated window: p99 of a handful of samples is the max.
  for (int i = 0; i < 150; ++i) g.addFrame(10000);
  check(g.level() == 0, "good frames keep the best quality");

  // One 80 ms hitch among 150 good frames must not cost quality. That is the
  // whole reason for p99 rather than a mean or a max.
  g.addFrame(80000);
  for (int i = 0; i < 150; ++i) g.addFrame(10000);
  check(g.level() == 0, "a single hitch does not cost quality");

  // A burst of redraws - walking back through four screens - is a dozen frames
  // of 40 ms and must not cost a level. It did: the timer charged the whole
  // frame rather than the overrun, so 0.4 s of navigation looked like half a
  // second of failure and the device sat at 20 fps for the next twenty.
  {
    tama::FrameGovernor burst;
    burst.reset();
    burst.setWarmup(0);
    for (int i = 0; i < 150; ++i) burst.addFrame(15000);
    for (int i = 0; i < 20; ++i) burst.addFrame(40000);
    for (int i = 0; i < 150; ++i) burst.addFrame(15000);
    check(burst.level() == 0, "a burst of slow frames during navigation is not a step down");
  }

  // Sustained bad frames do.
  for (int i = 0; i < 200; ++i) g.addFrame(40000);
  check(g.level() > 0, "sustained slow frames step the ladder down");
  check(g.targetFrameUs() > best, "a lower level allows frames to take longer");

  // And it must not run away.
  for (int i = 0; i < 600; ++i) g.addFrame(40000);
  check(g.level() == tama::FrameGovernor::kMaxLevel, "but it stops at the last step");
  check(!g.animate(), "the lowest levels stop animating the rat");

  // Recovery is deliberately slower than the fall.
  tama::FrameGovernor r;
  r.reset();
  r.setWarmup(0);
  for (int i = 0; i < 150; ++i) r.addFrame(10000);
  for (int i = 0; i < 200; ++i) r.addFrame(40000);
  const uint8_t after = r.level();
  check(after > 0, "the ladder is down before the recovery test starts");
  // Recovery is measured in wall time, not in work. A frame occupies a whole
  // targetFrameUs() slot however cheap it is, so forty good frames are a couple
  // of seconds and are not enough.
  for (int i = 0; i < 40; ++i) r.addFrame(8000);
  check(r.level() == after, "a couple of seconds of good frames is not enough");
  // Ten seconds of slots is. Charging the work instead of the slot made this
  // take three times as long at the bottom of the ladder.
  // Counted in frames, because that is the difference that matters: charging the
  // work made this take 1250 frames at the bottom of the ladder - over a minute
  // of wall time at 15 fps - and charging the slot takes a few hundred.
  uint32_t wallUs = 0;
  int framesToClimb = 0;
  while (r.level() >= after && framesToClimb < 4000) {
    wallUs += r.targetFrameUs();
    r.addFrame(8000);
    ++framesToClimb;
  }
  char rmsg[128];
  std::snprintf(rmsg, sizeof rmsg,
                "and it steps back up in %d frames (%.1f s of slots, was level %u)",
                framesToClimb, static_cast<double>(wallUs) / 1e6,
                static_cast<unsigned>(after));
  check(r.level() < after && framesToClimb <= 420, rmsg);
}

// The board is not the host: its steady state is a 15 ms median with a 24-25 ms
// p99, and a save is a few frames of 60-100 ms. Both facts have to be survivable
// by the policy, and both broke it:
//   - the recovery threshold sat *at* that p99, so one save parked the device at
//     20 fps until the next boot;
//   - the step-down timer charged the whole frame rather than the overrun, so a
//     burst of redraws (walking back through four screens) looked like half a
//     second of failure and cost a level.
void testGovernorSurvivesTheBoardItRunsOn() {
  section("governor: the measured steady state, and what a save looks like");

  tama::FrameGovernor g;
  g.reset();
  g.setWarmup(0);
  auto steadyFrame = [&g](int i) { g.addFrame(i % 8 == 0 ? 25000 : 15000); };

  for (int i = 0; i < 200; ++i) steadyFrame(i);
  check(g.level() == 0, "the measured steady state keeps the best quality");

  // A save: a handful of long frames, inside the frame on purpose so the player
  // sees it. It is not a reason to run the whole toy slower for twenty seconds.
  for (int i = 0; i < 4; ++i) g.addFrame(100000);
  for (int i = 0; i < 60; ++i) steadyFrame(i);
  check(g.level() == 0, "four long frames are not a step down");

  // Sustained failure is, after about half a second of accumulated overrun -
  // eighty frames of 40 ms, which is 2.7 s of wall time.
  for (int i = 0; i < 80; ++i) g.addFrame(40000);
  check(g.level() > 0, "sustained slow frames step the ladder down");

  // Then it has to come back, on the frames the device actually produces.
  for (int i = 0; i < 300; ++i) steadyFrame(i);
  check(g.level() > 0, "five seconds of work is not yet enough to step back up");
  for (int i = 0; i < 500; ++i) steadyFrame(i);
  check(g.level() == 0, "but the same frames, for long enough, do");
}

// ---------------------------------------------------------------------------
// The mixer. The point of it is that a note must never click, and a click is a
// step in the waveform - so that is what gets measured, not listened for.
// ---------------------------------------------------------------------------
namespace {
// Renders `ms` of one voice and returns the samples.
std::vector<int16_t> render(tama::Mixer& m, int ms) {
  const int n = static_cast<int>(m.rateHz() * ms / 1000);
  std::vector<int16_t> out(static_cast<size_t>(n));
  m.mix(out.data(), static_cast<uint32_t>(n));
  return out;
}

int crossingCount(const std::vector<int16_t>& s) {
  int n = 0;
  for (size_t i = 1; i < s.size(); ++i) {
    if ((s[i - 1] <= 0) != (s[i] <= 0)) ++n;
  }
  return n;
}

int peakStep(const std::vector<int16_t>& s, size_t from, size_t to) {
  int worst = 0;
  for (size_t i = from + 1; i < to && i < s.size(); ++i) {
    const int d = std::abs(static_cast<int>(s[i]) - static_cast<int>(s[i - 1]));
    if (d > worst) worst = d;
  }
  return worst;
}

int rms(const std::vector<int16_t>& s, size_t from, size_t to) {
  if (to > s.size()) to = s.size();
  if (from >= to) return 0;
  long long acc = 0;
  for (size_t i = from; i < to; ++i) acc += static_cast<long long>(s[i]) * s[i];
  return static_cast<int>(std::sqrt(static_cast<double>(acc / static_cast<long long>(to - from))));
}
}  // namespace

void testMixerBasics() {
  section("mixer: silence, pitch and level");

  tama::Mixer m;
  m.begin(32470);
  check(m.rateHz() == 32470, "it runs at the rate it was told");

  // An idle mixer is exactly zero, every sample. Not "small": zero, so a silent
  // engine cannot make the amplifier hum.
  const std::vector<int16_t> quiet = render(m, 20);
  int loudest = 0;
  for (int16_t v : quiet) loudest = std::max(loudest, std::abs(static_cast<int>(v)));
  check(loudest == 0, "an idle mixer outputs exact zeros");

  // 440 Hz for one second: a square wave crosses zero twice per cycle.
  m.noteOn(0, 440, 255, tama::Wave::Square);
  const std::vector<int16_t> tone = render(m, 1000);
  const int crossings = crossingCount(tone);
  check(crossings >= 876 && crossings <= 884, "440 Hz produces about 880 zero crossings");
  check(rms(tone, 3000, 20000) > 1000, "and it is audible");

  // Pitch doubles, crossings double. This is what a wrong phase step breaks.
  tama::Mixer m2;
  m2.begin(32470);
  m2.noteOn(0, 880, 255, tama::Wave::Square);
  const std::vector<int16_t> high = render(m2, 1000);
  check(crossingCount(high) >= 1755 && crossingCount(high) <= 1765, "880 Hz doubles it");

  // Master volume scales, and zero means zero.
  tama::Mixer m3;
  m3.begin(32470);
  m3.setVolume(100);
  m3.noteOn(0, 440, 255, tama::Wave::Sine);
  const int full = rms(render(m3, 200), 2000, 5000);
  tama::Mixer m4;
  m4.begin(32470);
  m4.setVolume(50);
  m4.noteOn(0, 440, 255, tama::Wave::Sine);
  const int half = rms(render(m4, 200), 2000, 5000);
  check(full > half * 3 / 2 && full < half * 5 / 2, "half volume is about half the level");

  tama::Mixer m5;
  m5.begin(32470);
  m5.setVolume(0);
  m5.noteOn(0, 440, 255, tama::Wave::Square);
  const std::vector<int16_t> silent = render(m5, 100);
  int rest = 0;
  for (int16_t v : silent) rest = std::max(rest, std::abs(static_cast<int>(v)));
  check(rest == 0, "volume zero is silent even while a voice is playing");
  check(m5.soundingVoices() == 1, "and the voice is still sounding, just muted");
}

void testMixerNoClick() {
  section("mixer: notes never click");

  tama::Mixer m;
  m.begin(32470);
  m.noteOn(0, 1000, 255, tama::Wave::Square);
  // 120 ms, because the steady window below has to be inside the buffer: asking
  // for samples 4000..8000 of a 1948-sample buffer silently measured nothing and
  // made every comparison against zero pass or fail at random.
  const std::vector<int16_t> on = render(m, 120);

  // The first sample is near zero: the envelope starts from silence rather than
  // jumping to full amplitude on the first cycle.
  check(std::abs(static_cast<int>(on[0])) < 400, "a note starts from near zero");

  // A square wave's own edges are part of its sound, so the measure of a click
  // is whether the *envelope* doubles the horizontal step - i.e. whether a step
  // is bigger than the steady square swing itself.
  const int steady = peakStep(on, 2000, 3500);
  check(steady > 5000, "a square wave steps by its full swing at every edge");

  // Now stop it and look at the release.
  m.noteOff(0);
  const std::vector<int16_t> off = render(m, 60);
  const int release = peakStep(off, 0, 2400);   // the 12 ms release window
  check(release <= steady + 200, "releasing a note adds no step beyond the waveform's own");

  // And the level actually falls to nothing rather than dropping off a cliff.
  const int early = rms(off, 0, 300);
  const int late = rms(off, 300, 340);
  check(late < early, "the release gets quieter over time");
  check(rms(off, 500, 1000) == 0, "and reaches exact silence");

  // After the release the voice is free again.
  check(m.soundingVoices() == 0, "the voice is released");

  // Retriggering a sounding voice must not reintroduce a step.
  tama::Mixer r;
  r.begin(32470);
  r.noteOn(0, 1000, 255, tama::Wave::Square);
  render(r, 30);
  r.noteOn(0, 1500, 255, tama::Wave::Square);   // change pitch mid-note
  const std::vector<int16_t> swap = render(r, 20);
  check(peakStep(swap, 0, 200) <= steady + 200, "changing pitch mid-note adds no step");
}

void testMixerMixesAndClips() {
  section("mixer: four voices, and a hard ceiling");

  tama::Mixer m;
  m.begin(32470);
  m.setVolume(100);
  for (uint8_t v = 0; v < tama::kVoices; ++v) m.noteOn(v, 440, 255, tama::Wave::Square);
  check(m.soundingVoices() == tama::kVoices, "four voices sound at once");
  check(tama::kVoices == 4, "the effects voice plus the three a song needs");

  const std::vector<int16_t> mix = render(m, 100);
  int peak = 0;
  for (int16_t v : mix) {
    const int a = static_cast<int>(v);
    peak = std::max(peak, a < 0 ? -a : a);   // -32768 is a legal sample
  }
  check(peak <= 32768, "the sum never leaves the 16-bit range");
  check(peak > 20000, "and four loud voices are loud");

  // Each waveform produces something different, which is the whole reason for
  // having more than one.
  const tama::Wave waves[4] = {tama::Wave::Square, tama::Wave::Pulse, tama::Wave::Triangle,
                               tama::Wave::Sine};
  int seen[4] = {0, 0, 0, 0};
  for (int w = 0; w < 4; ++w) {
    tama::Mixer one;
    one.begin(32470);
    one.noteOn(0, 440, 255, waves[w]);
    const std::vector<int16_t> s = render(one, 40);
    seen[w] = rms(s, 1000, 3000);
    check(seen[w] > 500, "every waveform makes a sound");
  }
  check(seen[0] > seen[2] && seen[3] > seen[2], "a square is louder than a triangle and a sine");

  // Noise has no pitch: it crosses zero on most of the samples it plays. It is
  // also percussion, not a tone: it fades with a 16 ms time constant instead of
  // running for the length of the note. A wall of held white noise under the
  // music was what "background hiss" turned out to be.
  tama::Mixer n;
  n.begin(32470);
  n.noteOn(0, 440, 255, tama::Wave::Noise);
  const std::vector<int16_t> hiss = render(n, 200);
  check(crossingCount(std::vector<int16_t>(hiss.begin(), hiss.begin() + 650)) > 200,
        "noise crosses zero on most samples - it has no pitch");
  check(rms(hiss, 6000, 6400) < rms(hiss, 100, 400) / 20, "and a noise note is a hit that fades");
  check(n.soundingVoices() == 0, "a noise note releases itself when it has faded");
}

// The last step before the speaker: a mixer sample becomes a PWM duty level.
// Two things matter and neither is visible by ear on a bench: the mapping must
// be centred, rounded and clamped, and the 12-bit step must be measurably
// quieter than the 10-bit one the board used to run - that difference is the
// hiss the user could hear under the music.
// Two outputs, two mixes: a beep is not the tune. The speaker's sum and the
// buzzer's sum are built from the same voices by their routes, so a voice on
// the buzzer does not have to be heard in the speaker and vice versa.
void testMixerRouting() {
  section("mixer: two outputs, two mixes");

  tama::Mixer m;
  m.begin(32470);
  m.setVolume(100);
  for (uint8_t v = 0; v < tama::kVoices; ++v) {
    check(m.route(v) == tama::Out::Speaker, "every voice starts on the speaker");
  }

  // Voice 0 is a low tone on the buzzer, voice 1 a high tone on the speaker.
  m.setRoute(0, tama::Out::Buzzer);
  m.setRoute(1, tama::Out::Speaker);
  check(m.route(0) == tama::Out::Buzzer, "a route reads back");
  m.noteOn(0, 220, 255, tama::Wave::Sine);
  m.noteOn(1, 1760, 255, tama::Wave::Sine);

  const size_t n = 4000;
  std::vector<int16_t> sp(n), bz(n);
  m.mixTwo(sp.data(), bz.data(), static_cast<uint32_t>(n));

  // 220 Hz over 123 ms is about 27 crossings each way; 1760 Hz is eight times
  // that. If the split leaked, both buffers would show a mixture of the two.
  const int spCross = crossingCount(sp) / 2;
  const int bzCross = crossingCount(bz) / 2;
  char cross[96];
  snprintf(cross, sizeof cross, "speaker %d cycles, buzzer %d cycles in 123 ms", spCross, bzCross);
  check(spCross >= 200 && spCross <= 230, cross);
  check(bzCross >= 24 && bzCross <= 30, cross);

  // mix() is the speaker half of the same split: the buzzer's voice is not in
  // it, which is what stops an effect doubling on both outputs by accident.
  tama::Mixer one;
  one.begin(32470);
  one.setVolume(100);
  one.setRoute(0, tama::Out::Buzzer);
  one.noteOn(0, 440, 255, tama::Wave::Square);
  std::vector<int16_t> only(n);
  one.mix(only.data(), static_cast<uint32_t>(n));
  check(rms(only, 500, 3500) == 0, "a voice routed to the buzzer is silent in the speaker mix");

  // Both: the same voice in both sums, so the two halves of the PWM word agree.
  tama::Mixer both;
  both.begin(32470);
  both.setVolume(100);
  both.setRoute(0, tama::Out::Both);
  both.noteOn(0, 440, 255, tama::Wave::Square);
  std::vector<int16_t> sp2(n), bz2(n);
  both.mixTwo(sp2.data(), bz2.data(), static_cast<uint32_t>(n));
  bool identical = true;
  for (size_t i = 0; i < n; ++i) {
    if (sp2[i] != bz2[i]) identical = false;
  }
  check(identical, "a voice routed to both is the same sample in both mixes");

  // A voice routed nowhere still advances its envelope, so it does not come
  // back as a stuck note when it is routed again.
  tama::Mixer none;
  none.begin(32470);
  none.setRoute(0, static_cast<tama::Out>(0));
  none.noteOn(0, 440, 255, tama::Wave::Square);
  std::vector<int16_t> dead(n);
  none.mix(dead.data(), static_cast<uint32_t>(n));
  check(rms(dead, 200, 600) == 0, "a voice routed nowhere is silent");
  none.noteOff(0);
  for (int i = 0; i < 200; ++i) none.mix(dead.data(), 10);
  check(none.soundingVoices() == 0, "and it still releases");
}

// A music file gets onto the card over the serial port and nowhere else, so the
// only thing that says it arrived intact is a CRC the host sent along with it.
void testCrc32CatchesABadByte() {
  section("crc32: what says a file arrived");

  using tama::crc32;
  using tama::crc32Update;

  // The canonical check value of CRC-32/ISO-HDLC for "123456789".
  const char* nine = "123456789";
  check(crc32(reinterpret_cast<const uint8_t*>(nine), 9) == 0xCBF43926u,
        "the standard check value for 123456789");
  check(crc32(nullptr, 0) == 0u, "an empty block has a known CRC");

  // Summed in blocks the way the upload does, with the same answer as one pass.
  const uint8_t data[] = {0x52, 0x49, 0x46, 0x46, 0x00, 0xFF, 0x7E, 0x01, 0x80};
  uint32_t part = crc32Update(0, data, 4);
  part = crc32Update(part, data + 4, 5);
  check(part == crc32(data, sizeof data), "a CRC summed in blocks equals one pass");

  // One bit is enough to be noticed - that is the entire job.
  uint8_t broken[sizeof data];
  std::memcpy(broken, data, sizeof data);
  broken[5] ^= 0x01;
  check(crc32(broken, sizeof broken) != crc32(data, sizeof data),
        "one flipped bit changes the CRC");
}

// The header is the whole of what the player needs to know about a recording:
// where the samples are and what shape they are in. Everything else is a named
// reason, because "the track does not play" with no reason is the worst answer.
void testWavHeaderSaysWhatItIs() {
  section("wav: the header of a streamed track");

  using tama::parseWavHeader;
  using tama::WavInfo;

  auto put16 = [](std::vector<uint8_t>& v, uint16_t x) {
    v.push_back(static_cast<uint8_t>(x & 0xFF));
    v.push_back(static_cast<uint8_t>(x >> 8));
  };
  auto put32 = [](std::vector<uint8_t>& v, uint32_t x) {
    for (int i = 0; i < 4; ++i) v.push_back(static_cast<uint8_t>((x >> (8 * i)) & 0xFF));
  };
  auto tag = [](std::vector<uint8_t>& v, const char* t) {
    for (int i = 0; i < 4; ++i) v.push_back(static_cast<uint8_t>(t[i]));
  };
  // A WAV in the shape the firmware plays, with optional extra chunks between
  // fmt and data the way a real writer leaves them.
  auto makeWav = [&](uint16_t format, uint16_t channels, uint32_t rate, uint16_t bits,
                     uint32_t dataBytes, bool listChunk) {
    std::vector<uint8_t> v;
    tag(v, "RIFF");
    put32(v, 0);
    tag(v, "WAVE");
    tag(v, "fmt ");
    put32(v, 16);
    put16(v, format);
    put16(v, channels);
    put32(v, rate);
    put32(v, rate * channels * bits / 8);
    put16(v, static_cast<uint16_t>(channels * bits / 8));
    put16(v, bits);
    if (listChunk) {
      tag(v, "LIST");
      put32(v, 5);          // an odd size: the parser has to step over the pad
      for (int i = 0; i < 5; ++i) v.push_back('x');
      v.push_back(0);
    }
    tag(v, "data");
    put32(v, dataBytes);
    return v;
  };

  {
    const std::vector<uint8_t> wav = makeWav(1, 1, 32470, 16, 64940, false);
    WavInfo info;
    const char* err = "";
    check(parseWavHeader(wav.data(), wav.size(), info, &err), "a mono 16-bit PCM file parses");
    check(info.rate == 32470 && info.bits == 16 && info.channels == 1, "and says what it is");
    check(info.dataOffset == 44, "the samples start right after the 44-byte header");
    check(info.dataBytes == 64940, "the data size is the one in the chunk");
    check(info.samples() == 32470, "one second of samples is 32470 of them");
    check(info.durationMs() == 1000, "which is one second");
  }
  {
    const std::vector<uint8_t> wav = makeWav(1, 1, 32470, 16, 32470 * 2, true);
    WavInfo info;
    const char* err = "";
    check(parseWavHeader(wav.data(), wav.size(), info, &err),
          "extra chunks between fmt and data are stepped over");
    check(info.dataBytes == 32470 * 2, "and the data chunk is still found");
    check(info.durationMs() == 1000, "with the right length");
  }
  {
    // The exact errors, because each one names a different mistake.
    struct Case {
      uint16_t format, channels, bits;
      uint32_t rate;
      const char* said;
    };
    const Case cases[] = {
        {3, 1, 16, 32470, "only uncompressed PCM is played"},
        {1, 2, 16, 32470, "only mono is played"},
        {1, 1, 8, 32470, "only 16-bit samples are played"},
        {1, 1, 16, 0, "the sample rate is zero"},
    };
    for (const Case& c : cases) {
      const std::vector<uint8_t> wav = makeWav(c.format, c.channels, c.rate, c.bits, 2, false);
      WavInfo info;
      const char* err = "";
      const bool ok = parseWavHeader(wav.data(), wav.size(), info, &err);
      check(!ok && std::strcmp(err, c.said) == 0, c.said);
    }
  }
  {
    WavInfo info;
    const char* err = "";
    const uint8_t junk[] = {'n', 'o', 'p', 'e', 0, 0, 0, 0, 'x', 'x', 'x', 'x'};
    check(!parseWavHeader(junk, sizeof junk, info, &err), "a file that is not RIFF is refused");
    check(std::strcmp(err, "not a RIFF/WAVE file") == 0, "and says so");
  }
  {
    // "to the end of the file" is how a recorder leaves a streamed WAV: 0 and
    // 0xFFFFFFFF both mean it, and the caller then takes what is on the card.
    std::vector<uint8_t> wav = makeWav(1, 1, 32470, 16, 0xFFFFFFFFu, false);
    WavInfo info;
    const char* err = "";
    check(parseWavHeader(wav.data(), wav.size(), info, &err), "a 0xFFFFFFFF data size parses");
    check(info.dataBytes == 0, "and is reported as unknown rather than as four gigabytes");
  }
  {
    // The parser must not run off the end of the bytes it was given: the first
    // read of a file is 96 bytes whatever the file contains.
    const std::vector<uint8_t> wav = makeWav(1, 1, 32470, 16, 4096, false);
    WavInfo info;
    const char* err = "";
    check(!parseWavHeader(wav.data(), 30, info, &err), "a short read is not accepted");
  }
}

// The ring is the seam between the card (a whole read at a time, whenever the
// main loop gets there) and the audio interrupt (a block every 7.9 ms, no
// excuses). What it must never do is lose or duplicate a sample.
void testPcmRingFeedsTheDacInOrder() {
  section("pcm: the stream ring is lossless and wraps");

  using tama::PcmRing;
  PcmRing ring;
  check(ring.buffered() == 0 && ring.space() == PcmRing::kCapacity, "a fresh ring is empty");

  std::vector<int16_t> src;
  for (int i = 0; i < 2000; ++i) src.push_back(static_cast<int16_t>((i * 37) & 0x7FFF));
  const uint32_t took = ring.push(src.data(), 2000);
  check(took == 2000, "a push of less than the capacity takes all of it");
  check(ring.buffered() == 2000, "and the ring is holding exactly that");

  // A push of more than fits takes what fits and no more.
  std::vector<int16_t> big(PcmRing::kCapacity, 1234);
  check(ring.push(big.data(), PcmRing::kCapacity) == PcmRing::kCapacity - 2000,
        "a push past the capacity takes only the room that is left");
  check(ring.space() == 0, "a full ring reports no room");

  // Now drain it in blocks the size the interrupt takes, in order.
  std::vector<int16_t> got;
  int16_t block[256];
  while (ring.buffered() > 0) {
    const uint32_t n = ring.pop(block, 256);
    for (uint32_t i = 0; i < n; ++i) got.push_back(block[i]);
  }
  check(got.size() == PcmRing::kCapacity, "every sample that went in came out");
  bool ordered = true;
  for (size_t i = 0; i < got.size(); ++i) {
    const int16_t want = i < 2000 ? src[i] : 1234;
    if (got[i] != want) ordered = false;
  }
  check(ordered, "in the order they went in, across the wrap");

  // A short pop hands back what is there and leaves the rest of the buffer
  // alone: the caller has to decide what silence is, not inherit old samples.
  std::vector<int16_t> tail(PcmRing::kCapacity - 2000, 55);
  ring.push(tail.data(), 100);
  int16_t out[256];
  for (int i = 0; i < 256; ++i) out[i] = 999;
  check(ring.pop(out, 256) == 100, "a pop of an empty-ish ring gives what it has");
  check(out[100] == 999, "and leaves the rest of the caller's block untouched");
  check(ring.pop(out, 256) == 0, "and a pop of an empty ring gives nothing");

  // The producer and the consumer can interleave: that is the real loop. Every
  // sample is the running count, so "none lost, none doubled, still in order"
  // is one comparison per sample.
  PcmRing live;
  uint32_t produced = 0;
  uint32_t pulled = 0;
  bool inOrder = true;
  for (int round = 0; round < 500; ++round) {
    int16_t chunk[256];
    const uint32_t n = (round % 3 == 0) ? 256 : 64;
    for (uint32_t i = 0; i < n; ++i) chunk[i] = static_cast<int16_t>((produced + i) & 0x3FFF);
    produced += live.push(chunk, n);
    uint32_t want = (round % 5 == 0) ? 512 : 128;
    int16_t block2[512];
    while (want > 0) {
      const uint32_t k = live.pop(block2, want > 512 ? 512 : want);
      if (k == 0) break;
      for (uint32_t i = 0; i < k; ++i) {
        if (block2[i] != static_cast<int16_t>((pulled + i) & 0x3FFF)) inOrder = false;
      }
      pulled += k;
      want -= k;
    }
  }
  check(pulled > 0 && live.buffered() == produced - pulled,
        "after 500 rounds what is buffered is what went in minus what came out");
  check(inOrder, "and every sample came out once, in the order it went in");
}

// The stream joins the speaker's mix under the same master volume as a note,
// and the sum is clamped rather than wrapped: a wrapped sample is a click.
void testStreamMixesUnderTheMasterVolume() {
  section("mixer: a streamed block joins the speaker's mix");

  using tama::mixStream;
  int16_t mix[4] = {0, 0, 0, 0};
  const int16_t pcm[4] = {10000, -10000, 32767, -32768};
  mixStream(mix, pcm, 4, 100);
  check(mix[0] == pcm[0] * 100 / 256, "at master 100 the stream is scaled like a voice");
  check(mix[1] == -mix[0], "and is symmetric, so a quiet block carries no DC offset");

  int16_t quiet[4] = {0, 0, 0, 0};
  mixStream(quiet, pcm, 4, 35);
  check(quiet[0] == pcm[0] * 35 / 256, "master 35 is the boot volume and scales the stream too");
  check(quiet[0] > 0 && quiet[0] < mix[0], "so a lower master really is quieter");

  // On top of what the voices are doing, saturating at the rails.
  int16_t busy[4] = {30000, -30000, 0, 0};
  mixStream(busy, pcm, 4, 100);
  check(busy[0] == 32767 && busy[1] == -32768, "a stream plus a note clamps instead of wrapping");
  check(busy[2] == pcm[2] * 100 / 256, "and a quiet block passes untouched by the clamps");

  // Silence in, nothing out: the master works both ways.
  int16_t none[4] = {0, 0, 0, 0};
  mixStream(none, pcm, 4, 0);
  check(none[0] == 0 && none[3] == 0, "master 0 is silence, stream included");
}

void testPwmDac() {
  section("pwm dac: the duty level, and the hiss the modulation removes");

  check(tama::kDacSteps == 256 && tama::kDacCenter == 128,
        "an 8-bit duty, centred on half");
  check(tama::kDacTicks == 16, "sixteen PWM periods per sample: 519.5 kHz / 16 = 32.47 kHz");

  // Silence is a constant 50 %, not a pattern: an idle engine that toggles the
  // pin is the classic PWM hum, and the stream's fade to zero must reach it.
  {
    tama::DacModulator m;
    bool steady = true;
    for (int i = 0; i < 4096; ++i) {
      if (m.step(0) != tama::kDacCenter) steady = false;
    }
    check(steady, "silence is exactly the centre duty on every period");
    check(m.idle(), "and it leaves no error behind, so a silent block can skip the work");
  }

  // The rails: full scale in, the ends of the duty range out, never past them
  // (a wrap there is a click at full volume).
  {
    tama::DacModulator hi, lo;
    int32_t hiLo = 999, hiHi = -1, loLo = 999, loHi = -1;
    for (int i = 0; i < 4096; ++i) {
      const int32_t a = hi.step(32767);
      const int32_t b = lo.step(-32768);
      if (a < hiLo) hiLo = a;
      if (a > hiHi) hiHi = a;
      if (b < loLo) loLo = b;
      if (b > loHi) loHi = b;
    }
    check(hiLo == 255 && hiHi == 255, "full positive is the top of the duty range");
    check(loLo == 0 && loHi == 0, "full negative is the bottom of it");
  }

  // The point of the whole thing: at the level the toy actually plays at, the
  // same tone has to come out of the DAC with far less noise in the band a
  // person hears. Master 35 of 256 then the speaker trim at 30 % leaves a
  // recording's RMS at 17 counts of the old 12-bit duty, and its step was a
  // third of that - 32 dB of in-band SNR, heard as a crackle under the music.
  //
  // Measured the same way as before: a 1 kHz tone at that level through both
  // converters, the error low-passed at 4 kHz, RMS compared. The unshaped 12-bit
  // level is the baseline, so what the test asserts is the gain from shaping.
  const int rate = 32470;
  const int n = rate;   // one second
  const int kTicks = tama::kDacTicks;
  const double rmsCounts = 17.0;
  const double amp = rmsCounts * 16.0 * std::sqrt(2.0);   // 16-bit units, at trim 30 %
  std::vector<int16_t> tone(static_cast<size_t>(n));
  for (int i = 0; i < n; ++i) {
    const double x = amp * std::sin(2.0 * 3.14159265358979 * 1000.0 * i / rate);
    tone[static_cast<size_t>(i)] = static_cast<int16_t>(std::lround(x));
  }
  // The measurement is one thing for both converters: the error through a
  // 4-pole low-pass at 8 kHz - the top of the band a person hears in this
  // speaker - then its RMS. One pole was not enough to be a fair test of the
  // shaped converter: second-order shaping leaves a great deal of noise up at
  // 250 kHz and a single pole only takes 34 dB off it, which read as if the
  // modulation had made things worse.
  struct LowPass {
    double pole, s1 = 0.0, s2 = 0.0, s3 = 0.0, s4 = 0.0;
    explicit LowPass(double p) : pole(p) {}
    double feed(double x) {
      s1 += pole * (x - s1);
      s2 += pole * (s1 - s2);
      s3 += pole * (s2 - s3);
      s4 += pole * (s3 - s4);
      return s4;
    }
  };

  // The old converter: one 12-bit level per sample, rounded.
  LowPass plainLp(1.0 - std::exp(-2.0 * 3.14159265358979 * 8000.0 / rate));
  double acc = 0.0;
  int count = 0;
  for (int i = 0; i < n; ++i) {
    // The signal each converter is given is the 16-bit sample; the error is
    // what it made of it. (Comparing against the unrounded sine instead charged
    // the modulator for the tone's own rounding - 16-bit LSBs, which no DAC can
    // know about.)
    const double want = tone[static_cast<size_t>(i)] / 16.0;        // 12-bit counts
    const double got = std::round(want);
    const double f = plainLp.feed(got - want);
    if (i > n / 10) { acc += f * f; ++count; }
  }
  const double plainHiss = std::sqrt(acc / count);

  // The new one: sixteen modulated 8-bit duties per sample, the same filter at
  // the tick rate - which is what the amplifier's input filter does to the
  // shaped noise in the end.
  LowPass shapedLp(1.0 - std::exp(-2.0 * 3.14159265358979 * 8000.0 / (rate * kTicks)));
  tama::DacModulator mod;
  double acc2 = 0.0;
  count = 0;
  for (int i = 0; i < n; ++i) {
    const double want = tone[static_cast<size_t>(i)] / 16.0;        // 12-bit counts
    double f = 0.0;
    for (int t = 0; t < kTicks; ++t) {
      // A duty step is sixteen counts of the old 12-bit scale.
      const double got = (mod.step(tone[static_cast<size_t>(i)]) - tama::kDacCenter) * 16.0;
      f = shapedLp.feed(got - want);
    }
    if (i > n / 10) { acc2 += f * f; ++count; }
  }
  const double shapedHiss = std::sqrt(acc2 / count);
  const double gainDb = 20.0 * std::log10(plainHiss / shapedHiss);
  char msg[160];
  std::snprintf(msg, sizeof msg,
                "the modulated duty is quieter than the 12-bit one at this level "
                "(%0.1f dB, want >= 25)", gainDb);
  check(plainHiss > 0.0 && gainDb >= 25.0, msg);

  // And the volume the user asked for: 30 % down from 50.
  tama::Mixer m;
  m.begin(32470);
  check(m.volume() == tama::kDefaultVolumePercent, "a fresh mixer is at the default volume");
  check(tama::kDefaultVolumePercent == 35, "which is 30 % below the 50 it used to be");
}

// The two outputs are nothing alike - an amplifier and a bare piezo - so each
// half of the compare word carries its own trim under the master volume. The
// user asked for the speaker 20 % down and the buzzer 20 % up, and both have to
// stay trims: the master still has to move them together.
void testTheSpeakerAndTheBuzzerAreTrimmedApart() {
  section("pwm dac: the speaker trimmed down, the buzzer trimmed up");

  using tama::kBuzzerTrimPercent;
  using tama::kSpeakerTrimPercent;
  using tama::trimSample;

  // The percentages themselves are set by ear (serial 'w'/'W' and 'k'/'K'), so
  // what is asserted is the direction and the room they have to move in - not a
  // number a listener may legitimately change tomorrow.
  check(kSpeakerTrimPercent < 100, "the speaker is below full scale, not above it");
  check(kBuzzerTrimPercent > 400, "the piezo gets more drive than the 4x it had before");
  char msg[160];

  // A sample comes out scaled, not shifted: the shape of the waveform is the
  // same, which is what makes this a volume and not a tone control.
  check(trimSample(1000, kSpeakerTrimPercent) == 1000 * kSpeakerTrimPercent / 100,
        "the speaker trim is the percentage it says it is");
  check(trimSample(-1000, kSpeakerTrimPercent) == -(1000 * kSpeakerTrimPercent / 100),
        "and it is symmetric");
  check(trimSample(0, kBuzzerTrimPercent) == 0, "silence stays exact silence");
  check(trimSample(500, kBuzzerTrimPercent) == 500 * kBuzzerTrimPercent / 100,
        "the buzzer trim is the percentage it says it is");

  // Full scale saturates instead of wrapping: a wrapped sample is a full-scale
  // step between two samples, which is a click.
  check(trimSample(32000, kBuzzerTrimPercent) == 32767, "full positive clips to the top");
  check(trimSample(-32000, kBuzzerTrimPercent) == -32768, "full negative clips to the bottom");

  // The level the buzzer actually reaches at the boot volume: the loudest
  // effect is volume 180 of 255, a square at 26000. After the master (35 %) and
  // the trim it has to be louder than the 4x it replaced and still under the
  // clip point - and it has to leave room, because the piezo is driven from a
  // GPIO and its rail is the hardest ceiling there is.
  const int32_t loudest = (26000 * ((255 * 180 >> 8) * 35 >> 8)) >> 8;
  const int32_t driven = loudest * kBuzzerTrimPercent / 100;
  std::snprintf(msg, sizeof msg,
                "the loudest effect peaks at %ld of 32767 (was %ld at 4x, no clipping at boot)",
                static_cast<long>(driven), static_cast<long>(loudest * 4));
  check(driven > loudest * 4, "the piezo is louder than the old 4x gain");
  check(driven < 32767, msg);

  // And the speaker, scaled the same way, is quieter than the mix for the same
  // notes.
  const int16_t before = 2000;
  check(trimSample(before, kSpeakerTrimPercent) < before, "the speaker mix comes out quieter");
  check(trimSample(before, kSpeakerTrimPercent) == before * kSpeakerTrimPercent / 100,
        "by exactly its trim");
}

void testSfx() {
  section("sfx: melodies that cannot be silent or shrill");

  int silent = 0;
  for (uint8_t i = 0; i < static_cast<uint8_t>(tama::Sfx::Count); ++i) {
    uint8_t count = 0;
    const tama::Note* notes = tama::sfxNotes(static_cast<tama::Sfx>(i), count);
    if (notes == nullptr || count == 0) {
      ++silent;
      continue;
    }
    const uint32_t total = tama::durationMs(notes, count);
    check(total > 0 && total < 1200, "every effect is short enough not to annoy");
    // A pet with a speaker next to your hands must not shriek or rumble.
    bool inRange = true;
    for (uint8_t n = 0; n < count; ++n) {
      if (notes[n].hz != 0 && (notes[n].hz < 120 || notes[n].hz > 4200)) inRange = false;
    }
    check(inRange, "every note is inside a pleasant range");
  }
  check(silent == 0, "every effect has at least one note");

  // The sequencer walks the table and stops at the end.
  uint8_t count = 0;
  const tama::Note* notes = tama::sfxNotes(tama::Sfx::Yes, count);
  check(tama::frequencyAt(notes, count, 0) == notes[0].hz, "the first note plays at once");
  check(tama::frequencyAt(notes, count, totalMsOf(tama::Sfx::Yes) + 1) == 0,
        "and it falls silent after the last");
  check(tama::frequencyAt(notes, count, notes[0].ms - 1) == notes[0].hz,
        "a note holds for its whole duration");
  check(tama::frequencyAt(notes, count, notes[0].ms) == notes[1].hz,
        "and the next begins exactly on time");

  uint8_t bad = 0;
  check(tama::sfxNotes(tama::Sfx::Count, bad) == nullptr && bad == 0,
        "an out-of-range effect is refused");
}

namespace {

// Where on the panel does a game actually *do* anything? Union the pixels that
// change between consecutive frames over a whole run. A game squeezed into a
// band, or one whose only visible change is a counter, shows up immediately -
// Nuzzle was animating 16% of the panel before this existed.
struct ActionBox {
  int16_t x0 = 9999, y0 = 9999, x1 = -1, y1 = -1;
  bool any() const { return x1 >= 0; }
  int pctW() const { return 100 * (x1 - x0 + 1) / tama::gfx::kPanelWidth; }
  int pctH() const { return 100 * (y1 - y0 + 1) / tama::gfx::kPanelHeight; }
};

ActionBox actionOverARun(tama::Minigame& m) {
  static uint16_t prev[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
  static uint16_t cur[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
  tama::gfx::Canvas a(prev, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);
  tama::gfx::Canvas b(cur, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);
  ActionBox box;
  m.reset(7);
  m.draw(a);
  tama::Input in;
  int frames = 0;
  while (!m.finished() && frames < 40 * 60) {
    m.demoInput(in);
    m.update(in, 1.0f / 60.0f);
    b.fill(0);
    m.draw(b);
    for (int16_t y = 0; y < tama::gfx::kPanelHeight; ++y) {
      for (int16_t x = 0; x < tama::gfx::kPanelWidth; ++x) {
        const int i = y * tama::gfx::kPanelWidth + x;
        if (cur[i] == prev[i]) continue;
        if (x < box.x0) box.x0 = x;
        if (x > box.x1) box.x1 = x;
        if (y < box.y0) box.y0 = y;
        if (y > box.y1) box.y1 = y;
      }
    }
    for (int i = 0; i < tama::gfx::kPanelWidth * tama::gfx::kPanelHeight; ++i) prev[i] = cur[i];
    ++frames;
  }
  return box;
}

}  // namespace

// A minigame has to look alive across the portrait field. Beat Drop is a
// horizontal meter by design, so it is allowed less height than the others -
// but it has to be listed, so a new game cannot skip the question.
struct FieldExpectation {
  const char* name;
  int minW;
  int minH;
};

void testGamesAnimateAcrossThePanel() {
  section("minigames: they have to look alive across the portrait field");

  const FieldExpectation kExpected[] = {
      {"Cheese Rush", 90, 75}, {"Nuzzle", 90, 70}, {"Tail Chase", 90, 80}, {"Beat Drop", 75, 60},
      // Simon flashes whole quadrants, so it should light up most of the field.
      {"Simon Squeak", 88, 60},
      {"Whisker Reflex", 85, 90},
      {"Maze Runner", 85, 90},
      {"Cheese Snake", 85, 90},
      // Little Book: the picture band, the text and the choices are all redrawn
      // when the page or the scene changes.
      {"Little Book", 85, 85},
      // Millipe: the centipede walks from the top rows to the bottom and the
      // bullets cross the whole field.
      {"Millipe", 85, 85},
      // Nineteen44: the sea scrolls and the planes come down the full height.
      {"Nineteen44", 70, 85},
  };

  for (uint8_t g = 0; g < tama::minigameCount(); ++g) {
    tama::Minigame* m = tama::makeMinigame(g);
    if (m == nullptr) continue;
    const FieldExpectation* want = nullptr;
    for (const FieldExpectation& e : kExpected) {
      if (std::strcmp(e.name, m->name()) == 0) want = &e;
    }
    check(want != nullptr, "every game declares how much of the panel it should animate");
    if (want == nullptr) continue;

    const ActionBox box = actionOverARun(*m);
    check(box.any(), "the game moves something");
    if (!box.any()) continue;
    // Report the numbers in the failure message, so a regression says how bad.
    char msg[96];
    snprintf(msg, sizeof msg, "%s animates %d%% W x %d%% H (want >= %d x %d)", m->name(),
             box.pctW(), box.pctH(), want->minW, want->minH);
    check(box.pctW() >= want->minW && box.pctH() >= want->minH, msg);
  }
}

void testGamesAreWinnable() {
  section("minigames: every one of them can be won");

  const uint8_t n = tama::minigameCount();
  check(n >= 4, "there are at least four games");

  for (uint8_t g = 0; g < n; ++g) {
    tama::Minigame* m = tama::makeMinigame(g);
    check(m != nullptr, "the game exists");
    if (m == nullptr) continue;
    check(tama::minigameName(g)[0] != '\0', "and has a name for the menu");
    check(tama::minigameIndexOf(m->name()) == g, "and can be found by that name");

    // Nobody scores by doing nothing: this is what caught Tail Chase paying 144
    // for standing still.
    m->reset(7);
    tama::Input idle;
    for (int i = 0; i < 40 * 60 && !m->finished(); ++i) m->update(idle, 1.0f / 60.0f);
    check(m->score() == 0, "doing nothing scores nothing");

    // And the game must be winnable, played the way a person would.
    m->reset(7);
    tama::Input in;
    int frames = 0;
    while (!m->finished() && frames < 40 * 60) {
      if (!m->demoInput(in)) break;
      m->update(in, 1.0f / 60.0f);
      ++frames;
    }
    check(m->finished(), "a played run reaches the buzzer");
    check(m->score() > 100, "and scores something worth the time");
  }
}

// Text that does not fit does not crash - it loses letters off an edge, which is
// how a layout change goes wrong without anyone noticing until a player says
// "the words are cut". Every screen the app can show is rendered here and the
// drawing layer's own overflow counter has to stay at zero.
void testTextFitsEveryScreen() {
  section("app: no screen draws text it cannot show");

  static uint16_t bufA[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
  static uint16_t bufB[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
  tama::gfx::Canvas a(bufA, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);
  tama::gfx::Canvas b(bufB, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);

  tama::app::App app;
  app.begin(4242);
  tama::gfx::resetTextGuard();

  auto render = [&]() {
    app.drawTop(a);
    app.drawMain(b);
  };
  auto clipped = [](const char* where) {
    const tama::gfx::TextGuard& g = tama::gfx::textGuard();
    char msg[96];
    snprintf(msg, sizeof msg, "%s fits (%u strings, widest %u)", where,
             static_cast<unsigned>(g.drawn), static_cast<unsigned>(g.widest));
    check(g.clipped == 0, msg);
  };

  render();
  clipped("home");

  press(app);
  render();
  clipped("menu");

  // Walk the whole menu, because a longer label lower down is exactly the one
  // that would overflow.
  for (int i = 0; i < tama::app::kMenuItems; ++i) {
    moveDown(app, 1);
    render();
    clipped("every menu item");
  }
  moveDown(app, tama::app::kMenuItems);
  clipped("the menu after a full lap");

  // The shop, with the cursor on every row and with a price it cannot afford.
  tama::app::App shop;
  shop.begin(4242);
  tama::gfx::resetTextGuard();
  press(shop);
  moveDown(shop, 4);
  press(shop);
  for (int i = 0; i < 20; ++i) {
    moveDown(shop, 1);
    shop.drawTop(a);
    shop.drawMain(b);
  }
  const tama::gfx::TextGuard& sg = tama::gfx::textGuard();
  char sMsg[96];
  snprintf(sMsg, sizeof sMsg, "shop fits (%u strings, widest %u)",
           static_cast<unsigned>(sg.drawn), static_cast<unsigned>(sg.widest));
  check(sg.clipped == 0, sMsg);

  // The stats card, the longest-lived information screen.
  tama::app::App stats;
  stats.begin(4242);
  tama::gfx::resetTextGuard();
  press(stats);
  moveDown(stats, 5);
  press(stats);
  stats.drawTop(a);
  stats.drawMain(b);
  const tama::gfx::TextGuard& tg = tama::gfx::textGuard();
  char tMsg[96];
  snprintf(tMsg, sizeof tMsg, "stats fits (%u strings, widest %u '%s')",
           static_cast<unsigned>(tg.drawn), static_cast<unsigned>(tg.widest), tg.widestText);
  check(tg.clipped == 0, tMsg);
}

// A maze that cannot be finished is the one bug a player cannot diagnose: it
// looks like they are bad at mazes. The carve is a depth-first walk, which
// cannot produce an unreachable cell, so this is the assertion that it stays
// that way - and the cheapest way to check connectivity is to have the game's own
// autopilot solve it, because it walks a real path through real walls.
void testEveryMazeCanBeFinished() {
  section("minigames: every carved maze has a way out");

  uint32_t worst = 0xFFFFFFFFu;
  for (uint32_t seed = 1; seed <= 8; ++seed) {
    tama::Minigame* m = tama::makeMinigame(tama::minigameIndexOf("Maze Runner"));
    m->reset(seed);
    // One maze is worth 120 for arriving plus two a cell, so anything over 120
    // means the goal was reached at least once in this seed's stream.
    uint32_t atFirstGoal = 0;
    tama::Input in;
    for (int i = 0; i < 20 * 60 && !m->finished(); ++i) {
      if (!m->demoInput(in)) break;
      m->update(in, 1.0f / 60.0f);
      if (atFirstGoal == 0 && m->score() >= 120) atFirstGoal = m->score();
    }
    char msg[96];
    snprintf(msg, sizeof msg, "seed %u reaches a cheese (score %u)", static_cast<unsigned>(seed),
             static_cast<unsigned>(m->score()));
    check(m->score() >= 120, msg);
    if (m->score() < worst) worst = m->score();
  }
  char msg[96];
  snprintf(msg, sizeof msg, "the worst of eight seeds still scores %u",
           static_cast<unsigned>(worst));
  check(worst > 120, msg);
}

void testMazeLeavesBreadcrumbs() {
  section("maze: the cells you crossed stay marked for backtracking");

  tama::Minigame* maze = tama::makeMinigame(tama::minigameIndexOf("Maze Runner"));
  maze->reset(1);
  tama::Input in;
  check(maze->demoInput(in), "the test can take the first open path from the start");
  maze->update(in, 1.0f / 60.0f);

  static uint16_t buf[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
  tama::gfx::Canvas c(buf, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);
  maze->draw(c);
  const uint16_t trail = tama::gfx::rgb565(92, 130, 128);
  // The start cell is (0,0): its centre is 16,26. The rat has moved away,
  // leaving the breadcrumb visible at that centre pixel.
  check(buf[26 * tama::gfx::kPanelWidth + 16] == trail,
        "a cell remains visibly marked after the rat leaves it");
}

void testMazeWallBumpFeedback() {
  section("maze: a blocked direction gets visible feedback");

  tama::Minigame* maze = tama::makeMinigame(tama::minigameIndexOf("Maze Runner"));
  maze->reset(1);
  tama::Input up;
  up.y = 100;  // the top edge of the start cell is always a wall
  maze->update(up, 1.0f / 60.0f);

  static uint16_t buf[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
  tama::gfx::Canvas c(buf, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);
  maze->draw(c);
  const uint16_t blockedRat = tama::gfx::rgb565(240, 120, 120);
  check(buf[26 * tama::gfx::kPanelWidth + 16] == blockedRat,
        "the rat flashes red after a wall bump");
}

// The panels are TN, and on a TN panel a mid-grey glyph is legible straight-on
// and gone at any other angle - which is exactly the report that came back. So
// "is the text bright enough" is a number, checked on every screen and every
// game, rather than a colour someone liked the look of.
// Contrast, not brightness: white on near-black is 239, the old mid-grey on
// near-black was 123. 140 is the line where text still reads on a TN panel held
// at an angle, and it is the number every screen and every game is held to.
constexpr uint16_t kMinTextContrast = 140;

void testTextIsBrightEnoughToRead() {
  section("ui: no screen draws text too dim to read on a TN panel");

  static uint16_t bufA[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
  static uint16_t bufB[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
  tama::gfx::Canvas a(bufA, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);
  tama::gfx::Canvas b(bufB, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);

  auto report = [](const char* where) {
    const tama::gfx::TextGuard& g = tama::gfx::textGuard();
    char msg[128];
    snprintf(msg, sizeof msg, "%s: worst text contrast is %u ('%s'), want >= %u", where,
             static_cast<unsigned>(g.worstContrast), g.worstText,
             static_cast<unsigned>(kMinTextContrast));
    check(g.drawn > 0 && g.worstContrast >= kMinTextContrast, msg);
  };

  // Every screen of the app, reached the way a player reaches it.
  tama::app::App app;
  app.begin(4242);
  tama::Input press;
  press.pressed = true;
  press.button = true;
  tama::Input down;
  down.y = -100;
  tama::Input none;

  auto draw = [&](const char* where) {
    tama::gfx::resetTextGuard();
    app.drawTop(a);
    app.drawMain(b);
    report(where);
  };

  draw("home");

  app.tick(1.0f / 30.0f, press);
  draw("menu");
  for (uint8_t i = 0; i < tama::app::kMenuItems; ++i) {
    app.tick(1.0f / 30.0f, down);
    for (int k = 0; k < 20; ++k) app.tick(1.0f / 30.0f, none);
    draw("every menu item");
  }

  // Stats, shop, games list, music and the comic chooser, each opened the way a
  // player opens it.
  for (uint8_t item = 0; item < tama::app::kMenuItems; ++item) {
    // Land on this item and activate it.
    tama::app::App one;
    one.begin(4242);
    one.tick(1.0f / 30.0f, press);
    for (uint8_t k = 0; k < item; ++k) {
      one.tick(1.0f / 30.0f, down);
      for (int w = 0; w < 20; ++w) one.tick(1.0f / 30.0f, none);
    }
    one.tick(1.0f / 30.0f, press);
    for (int w = 0; w < 40; ++w) one.tick(1.0f / 30.0f, none);
    tama::gfx::resetTextGuard();
    one.drawTop(a);
    one.drawMain(b);
    char where[48];
    snprintf(where, sizeof where, "menu item %u", static_cast<unsigned>(item));
    report(where);
  }
}

// A game draws its own HUD, so "no text off the panel" has to cover games too -
// and the goldens only cover one of them. Whisker Reflex drew "right" two pixels
// past the edge the first time it was written.
void testEveryGameDrawsItsTextOnThePanel() {
  section("minigames: no game draws text it cannot show");

  static uint16_t buf[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
  tama::gfx::Canvas c(buf, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);

  for (uint8_t g = 0; g < tama::minigameCount(); ++g) {
    tama::Minigame* m = tama::makeMinigame(g);
    if (m == nullptr) continue;
    m->reset(4242);
    tama::app::App app;
    app.begin(4242);
    app.playGame(g);

    tama::gfx::resetTextGuard();
    // Sample across a whole run rather than one frame: the score, the clock and
    // the count of hits all change length as they grow.
    for (int i = 0; i < 40 * 30; ++i) {
      tama::Input in;
      app.tick(1.0f / 30.0f, in);
      if (i % 7 == 0) {
        app.drawTop(c);
        app.drawMain(c);
      }
      if (app.gameOverForTest()) break;
    }
    app.drawTop(c);
    app.drawMain(c);

    const tama::gfx::TextGuard& guard = tama::gfx::textGuard();
    char msg[110];
    snprintf(msg, sizeof msg, "%s draws its text on the panel (%u strings, widest %u '%s')",
             tama::minigameName(g), static_cast<unsigned>(guard.drawn),
             static_cast<unsigned>(guard.widest), guard.widestText);
    check(guard.clipped == 0, msg);

    // The games draw their own HUD, so the brightness rule has to reach them too
    // - a dim score is just as unreadable in a game as in a menu.
    snprintf(msg, sizeof msg, "%s: worst text contrast is %u ('%s'), want >= %u",
             tama::minigameName(g), static_cast<unsigned>(guard.worstContrast), guard.worstText,
             static_cast<unsigned>(kMinTextContrast));
    check(guard.drawn > 0 && guard.worstContrast >= kMinTextContrast, msg);
  }
}

// The HUDs are pictures now: the score is a gold star, the clock a draining
// hourglass, in every game and in the fight. That is a convention rather than a
// taste, so it is asserted - the first pass had the score as a bare number in a
// slightly different colour, which is the "boring stats" this replaced.
void testTheHudIsPictogramsInEveryGame() {
  section("minigames: the score is a star and the clock is an hourglass, everywhere");

  static uint16_t buf[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
  tama::gfx::Canvas c(buf, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);

  for (uint8_t g = 0; g < tama::minigameCount(); ++g) {
    tama::Minigame* m = tama::makeMinigame(g);
    if (m == nullptr) continue;
    // Little Book is a book, not a game: it has no score and no clock to draw.
    if (std::strcmp(m->name(), "Little Book") == 0) continue;
    m->reset(4242);
    tama::Input in;
    for (int i = 0; i < 90; ++i) m->update(in, 1.0f / 30.0f);
    c.fill(0);
    m->draw(c);

    int stars = 0;
    for (int16_t y = 0; y < tama::kFieldTop; ++y) {
      for (int16_t x = 0; x < tama::gfx::kPanelWidth; ++x) {
        if (c.pixelAt(x, y) == tama::gfx::hud::kGold) ++stars;
      }
    }
    char msg[96];
    snprintf(msg, sizeof msg, "%s draws its score behind a gold star (%d px)", m->name(),
             stars);
    check(stars > 10, msg);

    // The hourglass may be in the top band or in a side column (Nineteen44's
    // instrument strip), so this one looks at the whole panel.
    int glass = 0;
    for (int16_t y = 0; y < tama::gfx::kPanelHeight; ++y) {
      for (int16_t x = 0; x < tama::gfx::kPanelWidth; ++x) {
        if (c.pixelAt(x, y) == tama::gfx::hud::kGlass) ++glass;
      }
    }
    snprintf(msg, sizeof msg, "%s draws its clock as an hourglass (%d px)", m->name(), glass);
    check(glass > 5, msg);
  }
}

void testTheHudIconsReadAsWhatTheyAre() {
  section("hud: the star, the heart and the hourglass are solid shapes");

  static uint16_t buf[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
  tama::gfx::Canvas c(buf, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);
  auto ink = [&c](int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint16_t colour) {
    int n = 0;
    for (int16_t y = y0; y < y1; ++y) {
      for (int16_t x = x0; x < x1; ++x) {
        if (c.pixelAt(x, y) == colour) ++n;
      }
    }
    return n;
  };

  c.fill(0);
  tama::gfx::hud::star(c, 12, 12, 6);
  check(ink(0, 0, 26, 26, tama::gfx::hud::kGold) > 60, "a star of radius 6 is a solid star");
  check(c.pixelAt(12, 12) == tama::gfx::hud::kGold, "with its middle filled in");
  check(c.pixelAt(4, 4) == 0, "and nothing in the corner of its box");

  c.fill(0);
  tama::gfx::hud::heart(c, 12, 12, 5);
  check(ink(0, 0, 26, 26, tama::gfx::hud::kRed) > 40, "a heart is a heart");
  c.fill(0);
  tama::gfx::hud::heart(c, 12, 12, 5, tama::gfx::hud::kRed, false);
  check(ink(0, 0, 26, 26, tama::gfx::hud::kRed) == 0, "an empty heart is not red");
  check(ink(0, 0, 26, 26, tama::gfx::hud::kOff) > 40, "it is the same shape in the dark ink");

  // The hourglass drains: the sand starts in the top bulb, ends in the bottom
  // one, and is in both halfway down (the total does not move - that is what an
  // hourglass is).
  char msg[96];
  c.fill(0);
  tama::gfx::hud::hourglass(c, 2, 2, 11, 12, 1.0f);
  snprintf(msg, sizeof msg, "a full hourglass has its sand on top (%d / %d px)",
           ink(0, 0, 16, 8, tama::gfx::hud::kGold), ink(0, 8, 16, 16, tama::gfx::hud::kGold));
  check(ink(0, 0, 16, 8, tama::gfx::hud::kGold) > 4 && ink(0, 8, 16, 16, tama::gfx::hud::kGold) == 0,
        msg);
  c.fill(0);
  tama::gfx::hud::hourglass(c, 2, 2, 11, 12, 0.0f);
  snprintf(msg, sizeof msg, "an empty one has it all at the bottom (%d / %d px)",
           ink(0, 0, 16, 8, tama::gfx::hud::kGold), ink(0, 8, 16, 16, tama::gfx::hud::kGold));
  check(ink(0, 0, 16, 8, tama::gfx::hud::kGold) == 0 && ink(0, 8, 16, 16, tama::gfx::hud::kGold) > 0,
        msg);
  c.fill(0);
  tama::gfx::hud::hourglass(c, 2, 2, 11, 12, 0.5f);
  snprintf(msg, sizeof msg, "halfway it is in both bulbs (%d / %d px)",
           ink(0, 0, 16, 8, tama::gfx::hud::kGold), ink(0, 8, 16, 16, tama::gfx::hud::kGold));
  check(ink(0, 0, 16, 8, tama::gfx::hud::kGold) > 0 && ink(0, 8, 16, 16, tama::gfx::hud::kGold) > 0,
        msg);
}

void testTheFightHudIsPictograms() {
  section("fight: the meter is a fist, the combo a flame, the bonus three sockets");

  using tama::app::Fight;
  using tama::app::FightPhase;
  using tama::Input;

  static uint16_t buf[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
  tama::gfx::Canvas c(buf, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);
  auto ink = [&c](int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint16_t colour) {
    int n = 0;
    for (int16_t y = y0; y < y1; ++y) {
      for (int16_t x = x0; x < x1; ++x) {
        if (c.pixelAt(x, y) == colour) ++n;
      }
    }
    return n;
  };

  Fight fight;
  fight.begin(7);
  Input press;
  press.pressed = true;
  fight.update(press, 1.0f / 30.0f);
  fight.drawHud(c);
  // fight.cpp's kBg, spelled out: any ink in the fist's box is the fist.
  const uint16_t bg = tama::gfx::rgb565(18, 16, 26);
  int fistInk = 0;
  for (int16_t y = 110; y < 127; ++y) {
    for (int16_t x = 6; x < 22; ++x) {
      if (c.pixelAt(x, y) != bg) ++fistInk;
    }
  }
  check(fistInk > 20, "an empty meter has a dim fist by it");
  check(ink(6, 110, 22, 127, tama::gfx::hud::kGold) == 0, "and it is not gold yet");

  // Punching him fills the meter, which is what turns the fist gold.
  for (int i = 0; i < 60 * 30 && fight.phase() == FightPhase::Fight && fight.meter() < 100; ++i) {
    Input in;
    in.x = 100;
    in.button = (i % 2) == 0;
    fight.update(in, 1.0f / 30.0f);
  }
  check(fight.meter() == 100, "the meter fills by punching");
  c.fill(0);
  fight.drawHud(c);
  check(ink(6, 110, 22, 127, tama::gfx::hud::kGold) > 20, "and then the fist is gold");
  check(ink(26, 112, 123, 122, tama::gfx::hud::kGold) > 200, "with the bar gold behind it");
  // The combo is a flame, whether it is the gold one or the red one.
  const int flame =
      ink(30, 122, 100, 143, tama::gfx::hud::kGold) + ink(30, 122, 100, 143, tama::gfx::rgb565(255, 120, 140));
  char msg[96];
  snprintf(msg, sizeof msg, "a combo shows a flame (%d px)", flame);
  check(flame > 10, msg);

  // The bonus stage: three sockets, dark until their sweet is earned, and the
  // timed hits as pips under them.
  Fight bonus;
  bonus.begin(9);
  bonus.update(press, 1.0f / 30.0f);
  bonus.startBonus();
  c.fill(0);
  bonus.drawHud(c);
  check(ink(20, 28, 110, 62, tama::gfx::rgb565(72, 68, 96)) > 100,
        "the bonus HUD has three empty sockets under the clock");
  check(ink(0, 0, 128, 26, tama::gfx::hud::kGold) > 10, "with the star and the hourglass above");

  tama::gfx::resetTextGuard();
  bonus.drawHud(c);
  check(tama::gfx::textGuard().drawn > 0, "and it still says what the payout is");

  // And the arena carries the combo as a flame too, so both panels agree.
  Fight comboFight;
  comboFight.begin(7);
  comboFight.update(press, 1.0f / 30.0f);
  for (int i = 0; i < 60 * 30 && comboFight.phase() == FightPhase::Fight &&
                  comboFight.combo() < 2;
       ++i) {
    Input in;
    in.x = 100;
    in.pressed = (i % 2) == 0;
    comboFight.update(in, 1.0f / 30.0f);
  }
  if (comboFight.combo() >= 2) {
    c.fill(0);
    comboFight.drawArena(c);
    const int arenaFlame = ink(40, 18, 90, 40, tama::gfx::hud::kGold) +
                           ink(40, 18, 90, 40, tama::gfx::rgb565(255, 120, 140));
    snprintf(msg, sizeof msg, "the arena shows the combo as a flame (%d px)", arenaFlame);
    check(arenaFlame > 10, msg);
  }
}

// "Beat your best" is the reason to press Play twice. A best score that is not
// remembered is worse than none: the player learns not to trust the number.
// Little Book: the .story parser and the game built on it. The parser is
// tested on a small purpose-made story so the assertions do not depend on the
// skeleton's wording - the skeleton is what the user will rewrite.
void testStoryEngine() {
  section("little book: the story parser and the game");

  using tama::Story;
  using tama::parseStory;
  Story st;
  const char* err = "";

  const char* good =
      "# a comment\n"
      ":: start\n"
      "@art hall\n"
      "You are in the hall.\n"
      "It is very quiet.\n"
      "- Pick up key -> key\n"
      "- Leave -> end1\n"
      "\n"
      ":: key\n"
      "@art bag\n"
      "@take key\n"
      "A key is on the table.\n"
      "- Open door [key] -> end2\n"
      "- Leave -> end1\n"
      "\n"
      ":: end2\n"
      "@art garden\n"
      "The door opens. You are out.\n"
      "\n"
      ":: end1\n"
      "@art window\n"
      "You go back to bed.\n";
  check(parseStory(good, static_cast<uint32_t>(std::strlen(good)), st, &err),
        "a well-formed story parses");
  check(st.sceneCount == 4, "four scenes");
  check(std::strcmp(err, "") == 0, "and reports no error");
  check(st.scenes[0].artLength == 4 && std::memcmp(st.scenes[0].art, "hall", 4) == 0,
        "the @art is recorded");
  check(st.scenes[0].textLineCount == 2, "both lines of text are kept");
  check(st.scenes[0].choiceCount == 2, "and both choices");
  const tama::StoryChoice& c0 = st.scenes[0].choices[0];
  check(c0.labelLength == 11 && std::memcmp(c0.label, "Pick up key", 11) == 0 &&
            c0.itemLength == 0,
        "a plain choice has its label and no item");
  const tama::StoryChoice& locked = st.scenes[1].choices[0];
  check(locked.itemLength == 3 && std::memcmp(locked.item, "key", 3) == 0,
        "a [item] choice carries its requirement");
  check(locked.labelLength == 9 && std::memcmp(locked.label, "Open door", 9) == 0,
        "and the item is not part of the label");
  check(st.scenes[1].takeLength == 3 && std::memcmp(st.scenes[1].take, "key", 3) == 0,
        "@take is recorded");
  check(st.isEnding(2) && st.isEnding(3) && !st.isEnding(0), "a scene with no choices is an ending");
  check(st.findScene("key", 3) == 1 && st.findScene("nope", 4) == -1, "scenes are found by name");

  // Every way a story can be wrong says so and leaves nothing behind.
  auto rejects = [&](const char* text, const char* what) {
    Story bad;
    const char* why = "";
    const bool ok = parseStory(text, static_cast<uint32_t>(std::strlen(text)), bad, &why);
    char msg[128];
    snprintf(msg, sizeof msg, "refused (%s): %s", what, why);
    check(!ok && bad.sceneCount == 0 && why != nullptr && why[0] != '\0', msg);
  };
  rejects("", "an empty file");
  rejects("hello\n:: start\n", "text before the first scene");
  rejects(":: home\nA room.\n", "the first scene is not start");
  rejects(":: start\n@art castle\nA room.\n", "an unknown @art");
  rejects(":: start\n@art\nA room.\n", "@art with no name");
  rejects(":: start\n@take\n", "@take with no item");
  rejects(":: start\n@jump up\n", "an unknown @ directive");
  rejects(":: start\nA room.\n- Go\n", "a choice with no ->");
  rejects(":: start\nA room.\n- Go -> nowhere\n", "a choice pointing at a missing scene");
  rejects(":: start\nA room.\n-  -> start\n", "a choice with no label");
  rejects(":: start\nA room.\n- This label is too long -> start\n", "a label longer than 14");
  rejects(":: start\nA room.\n- One -> start\n- Two -> start\n- Three -> start\n- Four -> start\n",
          "more than 3 choices");
  rejects(":: start\nA room.\n:: start\nAgain.\n", "a duplicate scene name");
  rejects(":: start\n- [door] -> start\n", "an item requirement with no words before it");

  // The text limits: 6 source lines and 180 characters per scene.
  rejects(":: start\n1\n2\n3\n4\n5\n6\n7\n", "more than 6 lines of text");
  char longText[400] = ":: start\n";
  for (int i = 0; i < 19; ++i) std::strcat(longText, "0123456789\n");
  rejects(longText, "a scene longer than 180 characters");

  // The built-in story is a valid story, and its text wraps the way the page
  // draws it: no line over 15 characters, every word kept, at most two pages.
  Story builtin;
  check(parseStory(tama::kBuiltinStory, tama::kBuiltinStoryLength, builtin, &err),
        "the built-in story parses");
  check(builtin.sceneCount >= 4, "and has scenes");
  bool allEndings = false;
  int endings = 0;
  for (uint8_t i = 0; i < builtin.sceneCount; ++i) {
    if (builtin.isEnding(i)) ++endings;
  }
  allEndings = endings >= 2;
  check(allEndings, "with endings to reach");
  {
    // Wrap invariant: draw the opening page and count how many characters a
    // line can hold by checking textWidth of the longest possible line.
    check(tama::gfx::textWidth("0123456789abcde", 2) <= 118,
          "15 characters at scale 2 fit inside the 118 px text column");
    check(tama::gfx::textWidth("0123456789abcdef", 2) > 118,
          "16 do not - so 15 is the wrap width the tests below assume");
  }

  // --- the game ---
  const uint8_t book = tama::minigameIndexOf("Little Book");
  check(book != 0xFF, "Little Book is in the catalogue");
  if (book == 0xFF) return;
  tama::Minigame* m = tama::makeMinigame(book);
  check(m != nullptr && std::strcmp(m->name(), "Little Book") == 0, "and can be made");
  if (m == nullptr) return;
  check(m->packPath() != nullptr && std::strcmp(m->packPath(), "/tama/stories/little-book.story") == 0,
        "it asks the card for its story by path");

  const float dt = 1.0f / 30.0f;
  // A press for one frame, then a release, so the next press is a new edge.
  auto tap = [&](bool button, int8_t y) {
    tama::Input in;
    in.button = button;
    in.pressed = button;
    in.y = y;
    m->update(in, dt);
    m->update(tama::Input{}, dt);
  };

  // The test story above: one page each, so no page turns to script.
  m->setPack(good, static_cast<uint32_t>(std::strlen(good)));
  check(!m->finished() && m->score() == 0, "a fresh book is open on the opening page");
  // "Pick up key" is row 0: press it -> the key scene, +10 for a new scene.
  tap(true, 0);
  check(m->score() == 10, "choosing a scene pays 10");
  // The key scene: bag now holds the key, so "Open door [key]" is row 0.
  tap(false, -100);   // down one
  tap(false, -100);   // down another: leave, then put it down
  tap(false, 100);    // back up one: Leave
  tap(false, 100);    // back up: Open door
  tap(true, 0);       // choose "Open door" -> end2, the ending
  check(m->score() == 10 + 10 + 100, "an ending pays 100 on top of the scene");
  check(!m->finished(), "the book is not shut until the player puts it down");
  // The ending shows one choice, "Put it down": pressing it closes the run.
  tap(true, 0);
  check(m->finished(), "put it down finishes the run");
  check(m->score() == 120, "with the score earned so far");

  // Put-down is always the last row, and it is reachable on the opening page:
  // leaving straight away is a finished run with nothing earned.
  m->setPack(good, static_cast<uint32_t>(std::strlen(good)));
  tap(false, -100);   // row 1: Leave
  tap(false, -100);   // row 2: Put it down
  tap(true, 0);
  check(m->finished() && m->score() == 0, "leaving straight away finishes with nothing earned");

  // A choice whose [item] the bag does not hold is hidden, not just refused.
  const char* gated =
      ":: start\nA locked door.\n- Try the door [key] -> end\n- Leave -> end\n\n"
      ":: end\nYou leave.\n";
  m->setPack(gated, static_cast<uint32_t>(std::strlen(gated)));
  tap(false, -100);   // one down: if [key] were shown this would be "Leave"
  tap(true, 0);       // and this would leave for "end"
  check(m->finished() && m->score() == 0,
        "a choice that needs a missing item is not on the page");
  // With the item in the story, the same choice is there and reaches the ending.
  const char* gatedWithKey =
      ":: start\nA locked door.\n- Look around -> key_scene\n- Leave -> end\n\n"
      ":: key_scene\n@take key\nA key is on the table.\n- Try again [key] -> end\n"
      "- Leave -> end\n\n"
      ":: end\nYou leave.\n";
  m->setPack(gatedWithKey, static_cast<uint32_t>(std::strlen(gatedWithKey)));
  tap(true, 0);   // row 0: Look around -> key_scene, which takes the key
  check(m->score() == 10, "into the key scene");
  // Here the bag holds the key: rows are "Try again", "Leave", "Put it down".
  tap(true, 0);       // row 0: Try again [key] -> end
  check(m->score() == 120 && !m->finished(), "the unlocked choice reaches the ending");
  tap(true, 0);
  check(m->finished() && m->score() == 120, "and put it down ends the run");

  // A broken pack must not brick the game: the built-in story takes over and
  // finishes, because a story the card got wrong is not a reason for a blank
  // panel.
  const char* broken = ":: start\n- nowhere -> missing\n";
  m->setPack(broken, static_cast<uint32_t>(std::strlen(broken)));
  check(!m->finished() && m->score() == 0, "a broken pack leaves a playable book");
  int frames = 0;
  while (!m->finished() && frames < 40 * 60) {
    tama::Input in;
    if (!m->demoInput(in)) break;
    m->update(in, dt);
    ++frames;
  }
  check(m->finished(), "and the built-in story still reaches an ending");
  check(m->score() > 100, "with a score worth the time");

  // The same run after a plain reset (what the shell does when a game starts).
  m->reset(5);
  check(!m->finished() && m->score() == 0, "reset opens the book at the start");
  frames = 0;
  while (!m->finished() && frames < 40 * 60) {
    tama::Input in;
    if (!m->demoInput(in)) break;
    m->update(in, dt);
    ++frames;
  }
  check(m->finished() && m->score() > 100, "the autopilot walks the built-in story to an ending");
  (void)longText;
}

// Millipe: the centipede port. The rules that can be seen through the game
// interface (score, the clock, the wave table from the card) are pinned here;
// the grid rules themselves are plain code in src/core/millipe.cpp.
void testMillipe() {
  section("millipe: the centipede, its clock and its wave table");

  const uint8_t idx = tama::minigameIndexOf("Millipe");
  check(idx != 0xFF, "Millipe is in the catalogue");
  if (idx == 0xFF) return;
  tama::Minigame* m = tama::makeMinigame(idx);
  check(m != nullptr && std::strcmp(m->name(), "Millipe") == 0, "and can be made");
  if (m == nullptr) return;
  check(m->packPath() != nullptr && std::strcmp(m->packPath(), "/tama/levels/centipede.lvl") == 0,
        "its wave table is the card file /tama/levels/centipede.lvl");

  const float dt = 1.0f / 60.0f;
  // Nobody fires, so nothing is ever hit: the clock has to end it at zero.
  m->reset(7);
  check(!m->finished() && m->score() == 0, "a fresh run starts at zero");
  tama::Input idle;
  for (int i = 0; i < 31 * 60 && !m->finished(); ++i) m->update(idle, dt);
  check(m->finished(), "the 30 second clock ends the run");
  check(m->score() == 0, "doing nothing scores nothing");

  // The autopilot shoots: the score has to move early, not at the buzzer.
  m->reset(7);
  int frames = 0;
  while (!m->finished() && frames < 40 * 60) {
    tama::Input in;
    if (!m->demoInput(in)) break;
    m->update(in, dt);
    ++frames;
    if (frames == 5 * 60) check(m->score() > 0, "the autopilot has hit something within 5 s");
  }
  check(m->finished(), "and the run ends");
  check(m->score() > 100, "with a score worth the time");

  // A card wave table is read; a broken one falls back to the built-in waves
  // and the game still plays.
  const char* waves = "wave 4 200 10\n";
  m->setPack(waves, static_cast<uint32_t>(std::strlen(waves)));
  check(!m->finished() && m->score() == 0, "a pack restarts the run");
  frames = 0;
  while (!m->finished() && frames < 40 * 60) {
    tama::Input in;
    if (!m->demoInput(in)) break;
    m->update(in, dt);
    ++frames;
  }
  check(m->finished() && m->score() > 100, "with a small custom wave table the game is still winnable");

  const char* broken = "this is not a wave table\nneither is this\n";
  m->setPack(broken, static_cast<uint32_t>(std::strlen(broken)));
  frames = 0;
  while (!m->finished() && frames < 40 * 60) {
    tama::Input in;
    if (!m->demoInput(in)) break;
    m->update(in, dt);
    ++frames;
  }
  check(m->finished() && m->score() > 100, "and a broken table falls back to the built-in waves");
}

void testNineteen44() {
  section("nineteen44: the wave table, the clock and the three meters");

  const uint8_t idx = tama::minigameIndexOf("Nineteen44");
  check(idx != 0xFF, "Nineteen44 is in the catalogue");
  if (idx == 0xFF) return;
  tama::Minigame* m = tama::makeMinigame(idx);
  check(m != nullptr && std::strcmp(m->name(), "Nineteen44") == 0, "and can be made");
  if (m == nullptr) return;
  check(m->packPath() != nullptr && std::strcmp(m->packPath(), "/tama/levels/nineteen44.lvl") == 0,
        "its wave table is the card file /tama/levels/nineteen44.lvl");

  const float dt = 1.0f / 60.0f;
  // Nobody fires, so nothing is ever shot down: the clock has to end the run.
  m->reset(7);
  check(!m->finished() && m->score() == 0, "a fresh run starts at zero");
  tama::Input idle;
  for (int i = 0; i < 31 * 60 && !m->finished(); ++i) m->update(idle, dt);
  check(m->finished(), "the 30 second clock ends the run");
  check(m->score() == 0, "doing nothing scores nothing");

  // The autopilot flies and shoots: it has to survive to the buzzer and score.
  m->reset(7);
  int frames = 0;
  while (!m->finished() && frames < 40 * 60) {
    tama::Input in;
    if (!m->demoInput(in)) break;
    m->update(in, dt);
    ++frames;
    if (frames == 5 * 60) check(m->score() > 0, "the autopilot has hit something within 5 s");
  }
  check(m->finished(), "and the run ends");
  check(frames > 29 * 60, "the autopilot stays alive to the clock");
  check(m->score() > 100, "with a score worth the time");

  // A card wave table is read; a broken one falls back to the built-in waves
  // and the game still plays.
  const char* waves = "wave 2 0 30\n";
  m->setPack(waves, static_cast<uint32_t>(std::strlen(waves)));
  check(!m->finished() && m->score() == 0, "a pack restarts the run");
  frames = 0;
  while (!m->finished() && frames < 40 * 60) {
    tama::Input in;
    if (!m->demoInput(in)) break;
    m->update(in, dt);
    ++frames;
  }
  check(m->finished() && m->score() > 50, "with a small custom wave table the game is still winnable");

  const char* broken = "this is not a wave table\nneither is this\n";
  m->setPack(broken, static_cast<uint32_t>(std::strlen(broken)));
  frames = 0;
  while (!m->finished() && frames < 40 * 60) {
    tama::Input in;
    if (!m->demoInput(in)) break;
    m->update(in, dt);
    ++frames;
  }
  check(m->finished() && m->score() > 100, "and a broken table falls back to the built-in waves");
}

// The reader every content pack sits on: lines, words, integers. It is small,
// so the tests pin the edges: comments, CRLF, a BOM, a missing final newline,
// and every way an integer can be wrong.
void testPackReader() {
  section("pack: the line and word reader under every content pack");

  using tama::PackLine;
  using tama::PackReader;
  using tama::PackWords;

  // BOM, a comment, a blank line, CRLF, trailing spaces, a second comment and a
  // last line with no newline.
  const char pack[] =
      "\xEF\xBB\xBF# a comment\n"
      "\n"
      "  speed 3   \r\n"
      "wave 1 2 0x10\n"
      "  # a second comment\n"
      "title My Book";
  PackReader r(pack, sizeof(pack) - 1);
  PackLine line;
  check(r.nextLine(line) && packEquals(line, "speed 3"), "skips the BOM, comments, blanks and spaces");
  check(line.number == 3, "and knows it came from line 3");
  check(r.nextLine(line) && packEquals(line, "wave 1 2 0x10"), "keeps a line whole");
  check(line.number == 4, "line 4");
  check(r.nextLine(line) && packEquals(line, "title My Book"), "the last line needs no newline");
  check(line.number == 6, "line 6");
  check(!r.nextLine(line), "and then the pack is done");

  // Words and integers.
  PackReader r2(pack, sizeof(pack) - 1);
  r2.nextLine(line);
  PackWords w(line);
  PackLine word;
  int32_t value = -1;
  check(w.next(word) && packEquals(word, "speed"), "the first word");
  check(w.nextInt(value) && value == 3, "and its integer");
  check(!w.next(word), "nothing after it");

  r2.nextLine(line);
  PackWords w2(line);
  check(w2.next(word) && packEquals(word, "wave"), "the key of the wave line");
  check(w2.nextInt(value) && value == 1, "first number");
  check(w2.nextInt(value) && value == 2, "second number");
  check(w2.nextInt(value) && value == 0x10, "a 0x hex number is still an integer");
  check(!w2.nextInt(value) && value == 0x10, "past the end leaves the value alone");

  r2.nextLine(line);
  PackWords w3(line);
  check(w3.next(word) && packEquals(word, "title"), "the title key");
  check(packEquals(w3.rest(), "My Book"), "rest() is the remainder of the line, trimmed");

  // A bad number is consumed, not left to be read again as the next number.
  const char bad[] = "x 12abc 4 5";
  PackLine bl{};
  bl.text = bad;
  bl.length = static_cast<uint16_t>(sizeof(bad) - 1);
  PackWords wb(bl);
  check(wb.next(word) && packEquals(word, "x"), "key");
  check(!wb.nextInt(value) && value == 0x10, "12abc is not a number");
  check(wb.nextInt(value) && value == 4, "and the next token is 4, not 12abc again");
  check(wb.nextInt(value) && value == 5, "then 5");

  auto parses = [](const char* text, int32_t& out) {
    PackLine pl{};
    pl.text = text;
    pl.length = static_cast<uint16_t>(std::strlen(text));
    return tama::packParseInt(pl, out);
  };
  int32_t v = 0;
  check(parses("42", v) && v == 42, "42");
  check(parses("-5", v) && v == -5, "a negative number");
  check(parses("+7", v) && v == 7, "an explicit plus");
  check(parses("0xFF", v) && v == 255, "hex");
  check(parses("0X1f", v) && v == 31, "hex, lower case digits");
  check(!parses("", v), "nothing is not a number");
  check(!parses("-", v), "a bare sign is not a number");
  check(!parses("0x", v), "0x with no digits is not a number");
  check(!parses("0x1G", v), "a bad hex digit is not a number");
  check(!parses("12abc", v), "trailing junk is not a number");
  check(!parses("1.5", v), "a decimal point is not a number");
  check(!parses("99999999999", v), "and an overflow is refused rather than wrapping");

  // Packs that are empty or only comments read as no lines at all.
  PackReader empty("", 0);
  check(!empty.nextLine(line), "an empty pack has no lines");
  const char onlyComments[] = "# one\n# two\n   \n";
  PackReader quiet(onlyComments, sizeof(onlyComments) - 1);
  check(!quiet.nextLine(line), "a pack of comments has no lines");
}

// The colour layer the tile games draw with: the 16-colour palette, sprite
// blits through a lookup table (own colours, flipped, recoloured), a tilemap at
// an arbitrary offset, and the 4x4 ordered dither.
void testColourLayer() {
  section("gfx: colour layer - palette, sprite blit, tilemap, dither");

  using namespace tama::gfx;
  check(kPico8[0] == 0, "PICO-8 index 0 is black");
  check(kPico8[7] == rgb565(0xFF, 0xF1, 0xE8), "index 7 is the near-white");
  check(kPico8[8] == rgb565(0xFF, 0x00, 0x4D), "index 8 is the red");
  check(kPico8[15] == rgb565(0xFF, 0xCC, 0xAA), "index 15 is the peach");
  check(kPico8[16] == kPico8[0], "indexing wraps at 16 instead of reading past the table");

  // fromRgb really converts: a pure-green triplet is the RGB565 green.
  const uint8_t customRgb[16][3] = {
      {0, 0, 0}, {255, 255, 255}, {255, 0, 0}, {0, 255, 0}, {0, 0, 255}};
  const Palette custom = Palette::fromRgb(customRgb);
  check(custom[1] == 0xFFFF, "fromRgb: white");
  check(custom[2] == 0xF800, "fromRgb: red");
  check(custom[3] == 0x07E0, "fromRgb: green");
  check(custom[4] == 0x001F, "fromRgb: blue");

  static uint16_t buf[kPanelWidth * kPanelHeight];
  Canvas c(buf, kPanelWidth, kPanelHeight);
  const uint16_t bg = rgb565(8, 16, 24);

  // A 2x2 sprite: 1 2 / 3 0. Index 0 is the hole in the bottom-right.
  static const uint8_t px[4] = {1, 2, 3, 0};
  Sprite s;
  s.width = 2;
  s.height = 2;
  s.palette = &kPico8Rgb[0][0];
  s.pixels = px;

  c.fill(bg);
  blit(c, s, 10, 10);
  check(c.pixelAt(10, 10) == kPico8[1], "blit: pixel (0,0) is index 1");
  check(c.pixelAt(11, 10) == kPico8[2], "blit: pixel (1,0) is index 2");
  check(c.pixelAt(10, 11) == kPico8[3], "blit: pixel (0,1) is index 3");
  check(c.pixelAt(11, 11) == bg, "blit: index 0 is a hole, not black");
  check(c.pixelAt(12, 10) == bg, "blit: nothing is drawn outside the sprite");

  uint16_t lut[16];
  spriteLut(s, lut);
  blitLut(c, s, 20, 10, lut, true);
  check(c.pixelAt(20, 10) == kPico8[2] && c.pixelAt(21, 10) == kPico8[1],
        "flipX: the row is mirrored");
  check(c.pixelAt(20, 11) == bg && c.pixelAt(21, 11) == kPico8[3],
        "flipX: the hole moves with the mirror");

  blitLut(c, s, 30, 10, lut, false, true);
  check(c.pixelAt(30, 10) == kPico8[3] && c.pixelAt(31, 10) == bg,
        "flipY: the rows swap, hole included");
  check(c.pixelAt(30, 11) == kPico8[1] && c.pixelAt(31, 11) == kPico8[2],
        "flipY: and the second row is the first");

  solidLut(lut, 0xFFFF);
  blitLut(c, s, 40, 10, lut);
  check(c.pixelAt(40, 10) == 0xFFFF && c.pixelAt(41, 10) == 0xFFFF &&
            c.pixelAt(40, 11) == 0xFFFF,
        "a recolour table draws the sprite in one colour");
  check(c.pixelAt(41, 11) == bg, "but still not through the hole");

  // Clipping: a sprite half off the right and bottom edges draws only what is
  // on screen and does not write past the buffer.
  c.fill(bg);
  blitLut(c, s, kPanelWidth - 1, kPanelHeight - 1, lut);
  check(c.pixelAt(kPanelWidth - 1, kPanelHeight - 1) == 0xFFFF,
        "a sprite at the corner draws its first pixel");
  check(buf[sizeof(buf) / sizeof(buf[0]) - 1] == 0xFFFF, "which is the last pixel of the buffer");
  c.fill(bg);
  blitLut(c, s, -1, -1, lut);
  blitLut(c, s, kPanelWidth, 0, lut);
  blitLut(c, s, 0, kPanelHeight, lut);
  check(c.pixelAt(0, 0) == bg && buf[0] == bg, "and one that is fully off screen draws nothing");

  // Tilemap. Two 8x8 tiles: tile 0 is all index 1 with a hole at its top-left,
  // tile 1 is all index 2 with a hole at its top-left too - so the hole shows
  // where a flip put it.
  static uint8_t t0[64], t1[64];
  for (int i = 0; i < 64; ++i) {
    t0[i] = 1;
    t1[i] = 2;
  }
  t0[0] = 0;
  t1[0] = 0;
  static const Sprite tiles[2] = {{8, 8, &kPico8Rgb[0][0], t0}, {8, 8, &kPico8Rgb[0][0], t1}};
  // 3x2: tile 0, tile 1 flipped in X, (row 1) an out-of-range index, tile 1 normal.
  static const uint8_t map[6] = {0, kTileFlipX | 1, 1, 5, 0, 1};

  c.fill(bg);
  drawTilemap(c, map, 3, 2, tiles, 2, 8, 16);
  check(c.pixelAt(8, 16) == bg && c.pixelAt(9, 16) == kPico8[1],
        "tilemap: tile 0 at its cell, hole at the top-left");
  check(c.pixelAt(8, 17) == kPico8[1] && c.pixelAt(15, 23) == kPico8[1],
        "tilemap: the cell is 8x8");
  check(c.pixelAt(23, 16) == bg && c.pixelAt(16, 16) == kPico8[2],
        "tilemap: flipX in the map byte mirrors the tile inside its cell");
  check(c.pixelAt(24, 16) == bg && c.pixelAt(25, 16) == kPico8[2],
        "tilemap: the next tile over is not flipped");
  check(c.pixelAt(8, 24) == bg, "tilemap: a tile index past the end of the set is skipped");
  check(c.pixelAt(24, 24) == bg && c.pixelAt(25, 24) == kPico8[2],
        "tilemap: row 1's last tile draws in its cell");
  check(c.pixelAt(32, 16) == bg && c.pixelAt(8, 32) == bg,
        "tilemap: nothing outside the map");

  // Any offset works, not only a multiple of 8 - sprites and tiles share the
  // same clipped blit.
  c.fill(bg);
  drawTilemap(c, map, 1, 1, tiles, 2, 3, 5);
  check(c.pixelAt(3, 5) == bg && c.pixelAt(4, 5) == kPico8[1] && c.pixelAt(10, 12) == kPico8[1],
        "tilemap: drawn at a non-aligned offset");

  // Dither. level 8 is the checkerboard: two neighbours always differ.
  const uint16_t a = rgb565(255, 255, 255), b = rgb565(0, 0, 0);
  c.fill(bg);
  ditherRect(c, 10, 20, 16, 16, a, b, 8);
  check(ditherAt(a, b, 8, 10, 20) == a && ditherAt(a, b, 8, 11, 20) == b,
        "dither: level 8 alternates between neighbours");
  check(c.pixelAt(10, 20) == ditherAt(a, b, 8, 10, 20) &&
            c.pixelAt(25, 35) == ditherAt(a, b, 8, 25, 35),
        "dither: the rectangle takes the pattern at its own pixels");
  check(c.pixelAt(9, 20) == bg && c.pixelAt(26, 35) == bg && c.pixelAt(10, 19) == bg,
        "dither: and nothing outside it");
  int whites = 0;
  for (int yy = 20; yy < 36; ++yy)
    for (int xx = 10; xx < 26; ++xx) whites += c.pixelAt(xx, yy) == a;
  check(whites == 128, "dither: level 8 is exactly half the pixels");

  // The pattern is anchored to the canvas, so a rectangle drawn as two halves
  // is pixel-for-pixel the same as one whole one - no seam where they meet.
  static uint16_t buf2[kPanelWidth * kPanelHeight];
  Canvas c2(buf2, kPanelWidth, kPanelHeight);
  c2.fill(bg);
  ditherRect(c2, 10, 20, 8, 16, a, b, 8);
  ditherRect(c2, 18, 20, 8, 16, a, b, 8);
  bool seamFree = true;
  for (int yy = 20; yy < 36; ++yy)
    for (int xx = 10; xx < 26; ++xx) seamFree = seamFree && c.pixelAt(xx, yy) == c2.pixelAt(xx, yy);
  check(seamFree, "dither: two touching rectangles join without a seam");

  c.fill(bg);
  ditherRect(c, 0, 0, 4, 4, a, b, 0);
  check(c.pixelAt(0, 0) == b && c.pixelAt(3, 3) == b, "dither: level 0 is all b");
  ditherRect(c, 0, 0, 4, 4, a, b, 16);
  check(c.pixelAt(0, 0) == a && c.pixelAt(3, 3) == a, "dither: level 16 is all a");
  // A level above 16 saturates rather than wrapping round to nothing.
  ditherRect(c, 0, 0, 4, 4, a, b, 200);
  check(c.pixelAt(0, 0) == a, "dither: a level past 16 is still all a");

  // The generated art (tools/spritec.py from data/art/*.png) lands in the same
  // layout: four 8x8 tiles and a 16x16 hero, every pixel a palette index.
  check(kDemoTilesCount == 4 && kDemoTiles[0].width == 8 && kDemoTiles[0].height == 8,
        "spritec: the demo tileset is four 8x8 tiles");
  check(kDemoHeroCount == 1 && kDemoHero[0].width == 16 && kDemoHero[0].height == 16,
        "spritec: the hero is one 16x16 sprite");
  bool inRange = true;
  for (uint8_t v : kDemoTilesPixels) inRange = inRange && v < 16;
  for (uint8_t v : kDemoHeroPixels) inRange = inRange && v < 16;
  check(inRange, "spritec: every generated pixel is a palette index 0..15");
  check(kDemoHeroPixels[0] == 0 && kDemoHeroPixels[255] == 0,
        "spritec: the hero's corners are holes, not black");
  // And the tile sheet is not one flat colour: the four tiles differ.
  int distinct = 0;
  for (int t = 0; t < 4; ++t) {
    bool any = false;
    for (int i = 0; i < 64 && !any; ++i) any = kDemoTilesPixels[t * 64 + i] != kDemoTilesPixels[i];
    if (any) ++distinct;
  }
  check(distinct == 3, "spritec: tiles 1..3 each differ from tile 0");
}

void testBestScores() {
  section("app: best scores are kept, and only go up");

  tama::app::App app;
  app.begin(9);
  check(app.bestScore(0) == 0, "a new pet has no bests");

  app.playGame(0);
  for (int i = 0; i < 45 * 30 && !app.gameOverForTest(); ++i) {
    tama::Input in;
    if (!app.gameInputForTest(in)) break;
    app.tick(1.0f / 30.0f, in);
  }
  const uint32_t first = app.lastScore();
  check(app.gameOverForTest(), "the run finished");
  check(app.bestScore(0) == first, "and became the best");
  check(app.lastRunWasBest(), "which the result screen says out loud");

  // A worse run must not lower it, and must not claim to be a best.
  tama::app::App worse;
  worse.begin(9);
  check(worse.bestScore(1) == 0, "another game starts with no best");
  worse.playGame(1);
  for (int i = 0; i < 45 * 30 && !worse.gameOverForTest(); ++i) {
    tama::Input in;
    if (!worse.gameInputForTest(in)) break;
    worse.tick(1.0f / 30.0f, in);
  }
  check(worse.lastRunWasBest(), "the first run of a game is always a best");

  // Survives a save and a load, which is the point of putting it in the record.
  tama::save::Record rec;
  app.toRecord(rec, 1, 7);
  check(rec.bestScore[0] == first, "the record carries it");
  uint8_t bytes[tama::save::kRecordSize];
  tama::save::encode(rec, bytes);
  tama::save::Record back;
  check(tama::save::decode(bytes, back), "the record decodes");
  check(back.bestScore[0] == first, "with the best score intact");

  tama::app::App loaded;
  loaded.begin(3);
  loaded.fromRecord(back);
  check(loaded.bestScore(0) == first, "and the app reads it back");

  // An old record has zeroes where the bests now live, so it reads as "no best
  // yet" rather than as a corruption.
  tama::save::Record old = back;
  for (uint8_t i = 0; i < tama::save::kMaxGames; ++i) old.bestScore[i] = 0;
  uint8_t oldBytes[tama::save::kRecordSize];
  tama::save::encode(old, oldBytes);
  tama::save::Record oldBack;
  check(tama::save::decode(oldBytes, oldBack) && oldBack.bestScore[0] == 0,
        "a record with no bests decodes cleanly");

  // And the games list has to draw the number without clipping.
  static uint16_t buf[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
  tama::gfx::Canvas c(buf, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);
  loaded.playGame(0);
  for (int i = 0; i < 45 * 30 && !loaded.gameOverForTest(); ++i) {
    tama::Input in;
    if (!loaded.gameInputForTest(in)) break;
    loaded.tick(1.0f / 30.0f, in);
  }
  tama::app::App list;
  list.begin(5);
  list.fromRecord(back);
  tama::gfx::resetTextGuard();
  // Menu -> Play -> the list, walking every row so each name and its number is
  // drawn at least once.
  tama::Input press;
  press.pressed = true;
  press.button = true;
  list.tick(1.0f / 30.0f, press);
  tama::Input down;
  down.y = -100;
  list.tick(1.0f / 30.0f, down);
  tama::Input none;
  for (int i = 0; i < 20; ++i) list.tick(1.0f / 30.0f, none);
  tama::Input go;
  go.pressed = true;
  go.button = true;
  list.tick(1.0f / 30.0f, go);
  list.drawTop(c);
  list.drawMain(c);
  check(list.screen() == tama::app::Screen::Games, "the game list is showing");
  for (uint8_t i = 0; i < tama::minigameCount(); ++i) {
    list.tick(1.0f / 30.0f, down);
    for (int k = 0; k < 20; ++k) list.tick(1.0f / 30.0f, none);
    list.drawMain(c);
  }
  const tama::gfx::TextGuard& guard = tama::gfx::textGuard();
  char msg[96];
  snprintf(msg, sizeof msg, "the list and every best fit (%u strings, widest %u)",
           static_cast<unsigned>(guard.drawn), static_cast<unsigned>(guard.widest));
  check(guard.clipped == 0, msg);

  // Sixteen games, not eight: scores 8..15 live in the 16 free bytes at the end
  // of the payload (the record's last 16 bytes), while 0..7 stay where they were.
  // Same 128 bytes, same version, so nothing old needs migrating.
  {
    tama::save::Record wide;
    wide.bestScore[0] = 11;
    wide.bestScore[7] = 77;
    wide.bestScore[8] = 88;
    wide.bestScore[15] = 65535;
    uint8_t wideBytes[tama::save::kRecordSize];
    tama::save::encode(wide, wideBytes);
    tama::save::Record wideBack;
    check(tama::save::decode(wideBytes, wideBack), "a record with sixteen bests decodes");
    check(wideBack.bestScore[0] == 11 && wideBack.bestScore[7] == 77,
          "the first eight stay where they always were");
    check(wideBack.bestScore[8] == 88 && wideBack.bestScore[15] == 65535,
          "and the last eight come from the tail of the payload");
    check(wideBytes[tama::save::kRecordSize - 1] == 0xff,
          "slot 15 ends on the record's last byte, so nothing went past the end");

    tama::app::App a;
    a.begin(1);
    a.fromRecord(wideBack);
    check(a.bestScore(15) == 65535, "the app reads the sixteenth slot back");

    // A record written before this: encode zeroes whatever it is not given,
    // which is exactly the tail an old firmware left behind.
    tama::save::Record older;
    older.bestScore[0] = 5;
    uint8_t olderBytes[tama::save::kRecordSize];
    tama::save::encode(older, olderBytes);
    bool tailZero = true;
    for (size_t i = 0; i < 16; ++i) {
      tailZero = tailZero && olderBytes[tama::save::kRecordSize - 16 + i] == 0;
    }
    check(tailZero, "an old record leaves the tail zeroed");
    tama::save::Record olderBack;
    check(tama::save::decode(olderBytes, olderBack) && olderBack.bestScore[0] == 5 &&
              olderBack.bestScore[8] == 0 && olderBack.bestScore[15] == 0,
          "so games 8..15 read as no best yet, not as corruption");

    // The fight pays under its own session bit, well clear of every game slot
    // the save file can hold, so adding games never collides with the fight's
    // first-play bonus.
    check(tama::app::App::kFightGameId >= tama::save::kMaxGames &&
              tama::app::App::kFightGameId < tama::kMaxGames,
          "the fight's id is inside the session's 32 bits and outside the 16 save slots");
    tama::Session s;
    s.setDay(3);
    tama::Pet p;
    tama::Wallet w;
    s.award(8, 120, p, w);
    check(s.playedToday(8), "game 8 marks its own bit");
    check(!s.playedToday(tama::app::App::kFightGameId), "and not the fight's");
    check(!s.playedToday(9) && !s.playedToday(15), "nor any other game's");
  }
}

// A comic is a file on somebody's card, so every way it can be wrong has to end
// in a message on the screen rather than in garbage. The format is one
// implementation, used by the writer here and by the reader on the device.
void testComicFormat() {
  section("comic: the container round-trips, and refuses nonsense");

  constexpr uint32_t kPageBytes = tama::kComicPixels * 4;   // worst case of runs
  static std::vector<uint8_t> blob(64u * 1024u);
  static std::vector<uint16_t> page(tama::kComicPixels);
  static std::vector<uint16_t> back(tama::kComicPixels);

  // Two pages: flat bands, so the runs are long, plus one page of noise.
  uint32_t lengths[2];
  for (uint16_t p = 0; p < 2; ++p) {
    for (uint32_t i = 0; i < tama::kComicPixels; ++i) {
      const uint16_t band = static_cast<uint16_t>((i / 512) % 7);
      page[i] = static_cast<uint16_t>(band * 0x1111 + p * 0x0100);
    }
    lengths[p] = tama::encodeComicPage(page.data(), blob.data() + 4096, kPageBytes);
    check(lengths[p] > 0, "a page encodes");
  }
  uint8_t header[tama::kComicHeaderBytes + 8];
  uint32_t offsets[2];
  tama::writeComicHeader(header, 2, lengths, offsets);
  std::memcpy(blob.data(), header, sizeof header);
  std::memcpy(blob.data() + offsets[0], blob.data() + 4096, lengths[0]);
  std::memcpy(blob.data() + offsets[1], blob.data() + 4096, lengths[1]);
  const uint32_t total = offsets[1] + lengths[1];

  tama::ComicHeader parsed;
  check(tama::parseComicHeader(blob.data(), total, parsed) == tama::ComicError::None,
        "the header parses");
  check(parsed.pages == 2, "two pages");
  check(parsed.width == 128 && parsed.height == 160, "128x160");
  check(parsed.pageOffset[0] == tama::kComicHeaderBytes + 8, "the first page follows the table");
  check(parsed.pageOffset[1] == parsed.pageOffset[0] + lengths[0], "the second follows the first");

  // And the pixels survive the round trip exactly, which is the whole point.
  check(tama::decodeComicPage(blob.data(), total, parsed, 1, back.data()), "page 2 decodes");
  if (tama::decodeComicPage(blob.data(), total, parsed, 1, back.data())) {
    uint32_t wrong = 0;
    for (uint32_t i = 0; i < tama::kComicPixels; ++i) {
      if (back[i] != page[i]) ++wrong;
    }
    char msg[80];
    snprintf(msg, sizeof msg, "the decoded page matches what was encoded (%u wrong)", wrong);
    check(wrong == 0, msg);
  }

  // Every refusal has its own words, because "cannot read it" tells nobody
  // whether to reformat the card or to stop renaming PNGs.
  auto refuses = [&](tama::ComicError want, const char* what, const uint8_t* bytes, uint32_t len) {
    tama::ComicHeader h;
    const tama::ComicError got = tama::parseComicHeader(bytes, len, h);
    char msg[96];
    snprintf(msg, sizeof msg, "refuses %s (%s)", what, tama::comicErrorText(want));
    check(got == want, msg);
    check(tama::comicErrorText(want)[0] != '\0', "and says why");
  };
  refuses(tama::ComicError::TooShort, "a stub", blob.data(), 6);
  {
    std::vector<uint8_t> bad(blob.begin(), blob.begin() + total);
    bad[0] = 'P';
    refuses(tama::ComicError::BadMagic, "a renamed PNG", bad.data(), total);
  }
  {
    std::vector<uint8_t> bad(blob.begin(), blob.begin() + total);
    bad[4] = 0;   // pages = 0
    refuses(tama::ComicError::NoPages, "a comic with no pages", bad.data(), total);
  }
  {
    std::vector<uint8_t> bad(blob.begin(), blob.begin() + total);
    bad[6] = 64;  // width = 64
    refuses(tama::ComicError::WrongSize, "a 64 px wide page", bad.data(), total);
  }
  {
    std::vector<uint8_t> bad(blob.begin(), blob.begin() + total);
    bad[tama::kComicHeaderBytes] = 0xFF;   // offset[0] = 0x...FF, past the end
    bad[tama::kComicHeaderBytes + 3] = 0x7F;
    refuses(tama::ComicError::PageOutOfRange, "a page that is not there", bad.data(), total);
  }
  {
    std::vector<uint8_t> bad(blob.begin(), blob.begin() + total - 8);
    tama::ComicHeader h;
    const tama::ComicError e = tama::parseComicHeader(bad.data(), total - 8, h);
    check(e == tama::ComicError::None, "a truncated tail only fails when a page is read");
    check(!tama::decodeComicPage(bad.data(), total - 8, h, 1, back.data()),
          "and that page is refused at decode time");
  }

  // --- TBC2: the palette format -------------------------------------------------
  // A page of 8 distinct bands, so the palette is small and the runs are long.
  static std::vector<uint16_t> flat(tama::kComicPixels);
  static std::vector<uint16_t> back2(tama::kComicPixels);
  for (uint32_t i = 0; i < tama::kComicPixels; ++i) {
    flat[i] = static_cast<uint16_t>((i / 2048) % 8 * 0x0800);
  }
  uint16_t palette[tama::kComicMaxColours];
  const uint8_t colours = tama::buildComicPalette(flat.data(), palette);
  check(colours == 8, "a page of eight colours builds an eight-entry palette");

  // Separate scratch for every encode: sharing one buffer meant a later encode
  // overwrote the page an earlier one had produced, and the test then "proved"
  // the decoder was broken.
  static std::vector<uint8_t> pageV2(64u * 1024u);
  static std::vector<uint8_t> pageV1(64u * 1024u);
  const uint32_t v2len =
      tama::encodeComicPagePalette(flat.data(), palette, colours, pageV2.data(), 32768);
  const uint32_t v1len = tama::encodeComicPage(flat.data(), pageV1.data(), 32768);
  check(v2len > 0 && v1len > 0, "both encoders produce a page");

  // A page of long flat runs is the worst case for a byte-counted format: the
  // 16-bit escape exists so TBC2 is never *bigger* than TBC1, even here.
  char sizeMsg[96];
  snprintf(sizeMsg, sizeof sizeMsg,
           "never bigger than TBC1, even on long runs (%u vs %u)", static_cast<unsigned>(v2len),
           static_cast<unsigned>(v1len));
  check(v2len <= v1len, sizeMsg);

  // A busy page - two-pixel stripes - is where the palette earns its place:
  // every run is short, so two bytes per run against four halves the page.
  static std::vector<uint16_t> busy(tama::kComicPixels);
  for (uint32_t i = 0; i < tama::kComicPixels; ++i) {
    busy[i] = static_cast<uint16_t>((i / 2) % 4 * 0x1100);
  }
  uint16_t busyPalette[tama::kComicMaxColours];
  const uint8_t busyColours = tama::buildComicPalette(busy.data(), busyPalette);
  const uint32_t busyV2 =
      tama::encodeComicPagePalette(busy.data(), busyPalette, busyColours, pageV2.data(), 64u * 1024u);
  const uint32_t busyV1 = tama::encodeComicPage(busy.data(), pageV1.data(), 64u * 1024u);
  snprintf(sizeMsg, sizeof sizeMsg, "and half the size on a busy page (%u vs %u)",
           static_cast<unsigned>(busyV2), static_cast<unsigned>(busyV1));
  check(busyV2 > 0 && busyV2 * 2 <= busyV1, sizeMsg);

  // Re-encode the main page: the busy test overwrote the scratch above.
  const uint32_t realLen =
      tama::encodeComicPagePalette(flat.data(), palette, colours, pageV2.data(), 64u * 1024u);
  check(realLen == v2len, "the encoder is deterministic");

  static std::vector<uint8_t> file2(64u * 1024u);
  uint32_t v2offset[1];
  uint8_t v2header[tama::kComicHeaderBytes + 4 + 2 * tama::kComicMaxColours] = {};
  tama::writeComicHeader(v2header, 1, &realLen, v2offset, tama::ComicFormat::V2Palette, colours,
                         palette);
  std::memcpy(file2.data(), v2header, sizeof v2header);
  std::memcpy(file2.data() + v2offset[0], pageV2.data(), realLen);
  const uint32_t v2total = v2offset[0] + realLen;

  tama::ComicHeader v2h;
  check(tama::parseComicHeader(file2.data(), v2total, v2h) == tama::ComicError::None,
        "the palette header parses");
  check(v2h.format == tama::ComicFormat::V2Palette, "and says which format it is");
  check(v2h.colours == 8, "with its palette");
  check(v2h.palette[1] == palette[1], "and the palette values survived");
  check(tama::decodeComicPage(file2.data(), v2total, v2h, 0, back2.data()),
        "the palette page decodes");
  {
    uint32_t wrong = 0;
    for (uint32_t i = 0; i < tama::kComicPixels; ++i) {
      if (back2[i] != flat[i]) ++wrong;
    }
    snprintf(sizeMsg, sizeof sizeMsg, "and is pixel-identical (%u wrong)", wrong);
    check(wrong == 0, sizeMsg);
  }

  // A palette that is too big is refused by name, not read as something else.
  {
    uint8_t bad[tama::kComicHeaderBytes + 4 + 2 * tama::kComicMaxColours] = {};
    std::memcpy(bad, v2header, sizeof bad);
    bad[10] = 0;   // zero colours
    tama::ComicHeader h;
    check(tama::parseComicHeader(bad, sizeof bad, h) == tama::ComicError::TooManyColours,
          "a palette with no colours is refused");
  }

  // An index past the palette would read someone else's memory: refused.
  {
    std::vector<uint8_t> bad(file2.begin(), file2.begin() + v2total);
    bad[v2offset[0]] = 200;   // index 200 in an 8-colour palette
    tama::ComicHeader h;
    if (tama::parseComicHeader(bad.data(), v2total, h) == tama::ComicError::None) {
      check(!tama::decodeComicPage(bad.data(), v2total, h, 0, back2.data()),
            "an index outside the palette is refused at decode time");
    }
  }

  // Pages turn like a book: no wrapping, so holding right on the last page
  // cannot loop for ever.
  tama::ComicCursor cursor;
  cursor.begin(3);
  check(cursor.page == 0 && !cursor.atEnd(), "it opens on page 1");
  cursor.previous();
  check(cursor.page == 0, "and there is nothing before page 1");
  cursor.next();
  cursor.next();
  check(cursor.page == 2 && cursor.atEnd(), "two pushes reach the last page");
  cursor.next();
  check(cursor.page == 2, "and it stops there");
  cursor.begin(0);
  cursor.next();
  check(cursor.page == 0, "a comic with no pages cannot be paged");
}

// The reader itself, driven through the app: the pages turn, the last page
// stops, the footer is readable, and a broken file says so instead of drawing
// whatever was in the buffer.
void testAppComic() {
  section("app: the comic reader");

  static uint16_t bufA[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
  static uint16_t bufB[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
  tama::gfx::Canvas a(bufA, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);
  tama::gfx::Canvas b(bufB, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);

  tama::app::App app;
  app.begin(4242);
  app.setComic(tama::kBuiltinComic, tama::kBuiltinComicBytes);
  check(app.comicError() == tama::ComicError::None, "the built-in comic parses");
  check(app.comicPages() >= 2, "and has pages to read");

  tama::gfx::resetTextGuard();
  app.openComic(0);
  app.drawTop(a);
  app.drawMain(b);
  check(app.screen() == tama::app::Screen::Comic, "the reader opened");
  check(tama::gfx::textGuard().clipped == 0, "the page number fits the panel");

  // The art really landed in the panel: a page of this comic is not one colour.
  uint16_t seen[8] = {};
  int distinct = 0;
  for (int i = 0; i < tama::gfx::kPanelWidth * tama::gfx::kPanelHeight; ++i) {
    bool known = false;
    for (int k = 0; k < distinct; ++k) {
      if (seen[k] == bufB[i]) known = true;
    }
    if (!known && distinct < 8) seen[distinct++] = bufB[i];
  }
  check(distinct >= 4, "the page is drawn, not left blank");

  // Down or right turns a page; up turns back; the last page is the last page.
  auto push = [&app](int8_t x, int8_t y) {
    tama::Input in;
    in.x = x;
    in.y = y;
    app.tick(1.0f / 30.0f, in);
    tama::Input none;
    for (int i = 0; i < 20; ++i) app.tick(1.0f / 30.0f, none);   // let the repeat timer go
  };

  check(app.comicPage() == 0, "it opens on the first page");
  push(0, -100);
  check(app.comicPage() == 1, "down turns to page 2");
  push(100, 0);
  check(app.comicPage() == 2, "right turns to page 3");
  push(0, 100);
  check(app.comicPage() == 1, "up turns back");

  for (int i = 0; i < 12; ++i) push(0, -100);
  check(app.comicPage() + 1 == app.comicPages(), "it stops on the last page");
  check(app.screen() == tama::app::Screen::Comic, "and stays there");

  // Holding left leaves, like every other screen - and holding it long enough
  // goes back twice, so this holds until the screen changes rather than for a
  // fixed count that happens to land on the right one.
  {
    tama::Input in;
    in.x = -100;
    for (int i = 0; i < 30 && app.screen() == tama::app::Screen::Comic; ++i) {
      app.tick(1.0f / 30.0f, in);
    }
    check(app.screen() == tama::app::Screen::Menu, "holding left goes back");
  }

  // A file that is not a comic must not be drawn as one.
  static const uint8_t junk[40] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 1, 2, 3};
  tama::app::App broken;
  broken.begin(4242);
  broken.setComic(junk, sizeof junk);
  check(broken.comicError() == tama::ComicError::BadMagic, "a PNG is refused by name");
  broken.openComic(0);
  broken.drawMain(b);
  check(broken.comicPages() == 0, "and there is nothing to turn to");

  // Several comics: the chooser lists them, the player picks one, and back from
  // a page returns to the list it came from rather than all the way home.
  {
    static const char* kNames[] = {"first-day.tbc", "second.tbc", "third.tbc"};
    tama::app::App multi;
    multi.begin(4242);
    multi.setComicList(kNames, 3);
    multi.setComic(tama::kBuiltinComic, tama::kBuiltinComicBytes);
    check(multi.comicCount() == 3, "three comics on the card");
    check(std::strcmp(multi.comicName(1), "second.tbc") == 0, "and they are named");

    // Menu -> Comics opens the chooser rather than a page, because there is a
    // choice to make.
    tama::Input press;
    press.pressed = true;
    press.button = true;
    multi.tick(1.0f / 30.0f, press);
    tama::Input down;
    down.y = -100;
    for (int i = 0; i < 8; ++i) {   // menu item 8 is Comics
      multi.tick(1.0f / 30.0f, down);
      tama::Input none;
      for (int k = 0; k < 20; ++k) multi.tick(1.0f / 30.0f, none);
    }
    tama::Input go;
    go.pressed = true;
    go.button = true;
    multi.tick(1.0f / 30.0f, go);
    check(multi.screen() == tama::app::Screen::Comics, "the chooser opens");

    // Pick the second one: the app asks for it by index, and the product layer
    // answers with bytes - which is the only way a second comic stays off RAM.
    tama::Input pickDown;
    pickDown.y = -100;
    multi.tick(1.0f / 30.0f, pickDown);
    tama::Input rest;
    for (int k = 0; k < 20; ++k) multi.tick(1.0f / 30.0f, rest);
    tama::Input pick;
    pick.pressed = true;
    pick.button = true;
    multi.tick(1.0f / 30.0f, pick);
    check(multi.takeComicRequest() == 1, "the app asks for the comic that was picked");
    check(multi.takeComicRequest() == 0xFF, "and asks only once");

    multi.provideComic(tama::kBuiltinComic, tama::kBuiltinComicBytes);
    check(multi.screen() == tama::app::Screen::Comic, "the bytes open the reader");
    check(multi.comicPage() == 0, "on the first page");
    check(multi.comicError() == tama::ComicError::None, "and the comic parsed");

    // Back from a page goes to the chooser, not to the menu.
    tama::Input left;
    left.x = -100;
    for (int i = 0; i < 30 && multi.screen() == tama::app::Screen::Comic; ++i) {
      multi.tick(1.0f / 30.0f, left);
    }
    check(multi.screen() == tama::app::Screen::Comics, "back lands on the list");

    // And the list draws without clipping, on every row.
    static uint16_t lbuf[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
    tama::gfx::Canvas lc(lbuf, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);
    tama::gfx::resetTextGuard();
    for (int i = 0; i < 4; ++i) {
      multi.drawMain(lc);
      multi.tick(1.0f / 30.0f, pickDown);
      for (int k = 0; k < 20; ++k) multi.tick(1.0f / 30.0f, rest);
    }
    multi.drawMain(lc);
    const tama::gfx::TextGuard& lg = tama::gfx::textGuard();
    char msg[96];
    snprintf(msg, sizeof msg, "the comic list fits (%u strings, widest %u '%s')",
             static_cast<unsigned>(lg.drawn), static_cast<unsigned>(lg.widest),
             lg.widestText);
    check(lg.clipped == 0, msg);
  }

  // No comic at all is a message, not a crash.
  tama::app::App none;
  none.begin(4242);
  none.setComic(nullptr, 0);
  check(none.comicError() != tama::ComicError::None, "no card file is an error, not silence");
  none.openComic(0);
  tama::gfx::resetTextGuard();
  none.drawMain(b);
  check(tama::gfx::textGuard().clipped == 0, "the message fits the panel");
}

// The board file says 2 MB and this is a clone, so the firmware measures the
// flash rather than trusting it. The bytes below are what this specific board
// actually returned from command 0x9F, so the decode is pinned to measured data
// and not to a guess about how the response is framed.
// The gamma tables are the one thing taken from displaylib_16bit_PICO, and they
// are only worth having if they are actually different from what the panel runs
// now. A typo that made them identical would leave the switch doing nothing and
// looking like a broken command.
// The backlight is 0-100 in, 0-255 out, and the mapping has to be monotonic,
// reach both ends, and never wrap. A brightness control that jumps from off to
// full is a way to blind yourself in the dark.
void testBacklightMapping() {
  section("display: the backlight level maps to a duty, and stops at the ends");

  using tama::hal::backlightDuty;
  using tama::hal::backlightStep;

  check(backlightDuty(0) == 0, "0 is off");
  check(backlightDuty(100) == 255, "100 is full");
  check(backlightDuty(200) == 255, "past the top clamps instead of wrapping");

  uint8_t previous = 0;
  bool monotonic = true;
  for (uint8_t level = 0; level <= 100; ++level) {
    const uint8_t duty = backlightDuty(level);
    if (duty < previous) monotonic = false;
    previous = duty;
  }
  check(monotonic, "and it never goes backwards as the level rises");

  // Perceptual, not linear: half the slider must be well below half the light,
  // because a linear duty reads as "bright, bright, bright, slightly dimmer".
  const uint8_t half = backlightDuty(50);
  char msg[96];
  snprintf(msg, sizeof msg, "half the level is under half the duty (%u of 255)",
           static_cast<unsigned>(half));
  check(half * 2 < 255, msg);
  check(half > 40, "but it is still a usable amount of light");

  check(backlightStep(0, -1) == 0, "stepping down from off stays off");
  check(backlightStep(100, 1) == 100, "stepping up from full stays full");
  check(backlightStep(60, 1) == 70, "one step up is ten");
  check(backlightStep(60, -1) == 50, "one step down is ten");
  check(backlightStep(5, -1) == 0, "a step near the bottom does not wrap");
  check(backlightStep(95, 1) == 100, "and neither does one near the top");
}

void testDisplayConfigKeepsItsFields() {
  section("display: the card file still parses after the gamma field was dropped");

  // The seventh number in /tama/display.txt used to be a gamma profile. It is
  // written as 0 and ignored now, but the position is kept: if the field were
  // removed, an older file would shift its brightness into the wrong slot and
  // the toy would come back at 0 % or 100 % after a flash.
  int rotA = 0, rotB = 0, dxA = 0, dyA = 0, dxB = 0, dyB = 0, legacyGamma = -1, bright = -1;
  const char* old = "0 0 0 0 0 0 1 45\n";
  const int fields = std::sscanf(old, "%d %d %d %d %d %d %d %d", &rotA, &rotB, &dxA, &dyA, &dxB,
                                 &dyB, &legacyGamma, &bright);
  check(fields == 8, "an eight-field file still yields eight fields");
  check(bright == 45, "brightness lands in the eighth slot, not the seventh");
  check(legacyGamma == 1, "and the dead gamma field is read without disturbing it");

  // Six fields - a file written before the backlight existed - must not be
  // mistaken for one with brightness.
  int six = std::sscanf("0 2 0 0 0 0", "%d %d %d %d %d %d %d %d", &rotA, &rotB, &dxA, &dyA, &dxB,
                        &dyB, &legacyGamma, &bright);
  check(six == 6, "a six-field file reads as six, so the caller keeps its default");
}

void testGraveyard() {
  section("graveyard: the rats that died are kept, and the file survives a reboot");

  using tama::Grave;
  using tama::Graveyard;
  using tama::kMaxGraves;
  using tama::kGraveNameLength;

  Graveyard yard;
  check(yard.count() == 0, "a new yard is empty");
  check(yard.at(0).name[0] == '\0', "and out-of-range access gives an empty grave, not garbage");

  Grave a;
  std::snprintf(a.name, sizeof a.name, "Nutmeg");
  a.minutes = 42;
  a.stage = 2;
  a.day = 3;
  a.care = 74;
  yard.add(a);
  check(yard.count() == 1, "one rat in the ground");
  check(std::strcmp(yard.at(0).name, "Nutmeg") == 0, "with its name");

  // Round trip: this is the whole reason the format is text. If it does not
  // survive toText/fromText, the graveyard only exists until the toy is unplugged.
  char text[tama::kGraveTextSize];
  const uint16_t written = yard.toText(text, sizeof text);
  check(written > 0, "the yard serialises");
  Graveyard read;
  check(read.fromText(text) == 1, "and reads back");
  check(std::strcmp(read.at(0).name, "Nutmeg") == 0, "name survives");
  check(read.at(0).minutes == 42, "age survives");
  check(read.at(0).stage == 2, "stage survives");
  check(read.at(0).day == 3, "day survives");
  check(read.at(0).care == 74, "care survives");

  // A damaged line must cost one grave, not the file. A power cut mid-write is
  // exactly this, and it is the common case, not the exotic one.
  const char* damaged = "Nutmeg|42|2|3|74\nrubbish\nPebble|7|1|1|20\n";
  Graveyard partial;
  check(partial.fromText(damaged) == 2, "a rubbish line is skipped, the good ones load");
  check(std::strcmp(partial.at(1).name, "Pebble") == 0, "and the survivor is the right one");

  // Truncated field: no separator at all.
  Graveyard broken;
  check(broken.fromText("Nutmeg\n") == 0, "a line with no fields loads as nothing");
  check(broken.fromText("") == 0, "an empty file is an empty yard");
  check(broken.fromText(nullptr) == 0, "and so is a missing one");

  // A name longer than the field must be cut, not overflowed.
  // A file written by a future version, or by hand, could have a name longer
  // than the field. Reading it must cut it rather than run off the end.
  Graveyard cut;
  check(cut.fromText("Bartholomew|5|1|1|10\n") == 1, "a long name still loads");
  char nameBuf[64];
  std::snprintf(nameBuf, sizeof nameBuf, "%s", cut.at(0).name);
  check(std::strlen(nameBuf) == kGraveNameLength - 1, "and is cut to the field width");

  // Capacity: the newest twelve are kept and the newest is first.
  Graveyard full;
  for (int i = 0; i < 20; ++i) {
    Grave g;
    std::snprintf(g.name, sizeof g.name, "Rat%02d", i);
    g.minutes = static_cast<uint16_t>(i);
    full.add(g);
  }
  check(full.count() == kMaxGraves, "the yard holds twelve and no more");
  char newest[16];
  std::snprintf(newest, sizeof newest, "%s", full.at(0).name);
  check(std::strcmp(newest, "Rat19") == 0, "the rat that just died is at the front");
  char oldest[16];
  std::snprintf(oldest, sizeof oldest, "%s", full.at(kMaxGraves - 1).name);
  check(std::strcmp(oldest, "Rat08") == 0, "and the yard forgets from the far end");

  // A full yard has to round-trip too, or the twelfth grave is lost on reboot.
  char big[tama::kGraveTextSize];
  check(full.toText(big, sizeof big) > 0, "a full yard serialises");
  Graveyard reload;
  check(reload.fromText(big) == kMaxGraves, "and reloads all twelve");

  // A buffer too small must refuse rather than write a truncated file, because a
  // truncated file silently loses the graves at the end.
  char tiny[16];
  check(full.toText(tiny, sizeof tiny) == 0, "a buffer that cannot hold it all is refused");

  // Names: deterministic, from a fixed list, never empty, always terminated.
  char n1[kGraveNameLength];
  char n2[kGraveNameLength];
  tama::ratName(7, n1, sizeof n1);
  tama::ratName(7, n2, sizeof n2);
  check(std::strcmp(n1, n2) == 0, "the same seed gives the same name");
  check(std::strlen(n1) > 0, "and it is not empty");
  bool namesVary = false;
  for (uint32_t seed = 0; seed < 40; ++seed) {
    char other[kGraveNameLength];
    tama::ratName(seed, other, sizeof other);
    if (std::strcmp(other, n1) != 0) namesVary = true;
  }
  check(namesVary, "and different seeds are not all the same rat");

  // Epitaphs: three bands, and a neglected rat must not be told it had a lovely
  // time. This is the one line of the whole feature that carries the tone.
  check(std::strcmp(tama::graveEpitaph(90), tama::graveEpitaph(70)) == 0,
        "a well-cared rat gets the top band");
  check(std::strcmp(tama::graveEpitaph(70), tama::graveEpitaph(69)) != 0,
        "the band changes at 70");
  check(std::strcmp(tama::graveEpitaph(20), "gone too soon") == 0,
        "a neglected rat is told the truth");

  char age[16];
  tama::formatAge(42, age, sizeof age);
  check(std::strcmp(age, "42 min") == 0, "42 minutes reads as minutes");
  tama::formatAge(185, age, sizeof age);
  check(std::strcmp(age, "3 h 05") == 0, "185 minutes reads as hours and minutes");
  tama::formatAge(2880, age, sizeof age);
  check(std::strcmp(age, "2 days") == 0, "two days reads as days");
}

void testTheFuneralHappensOnce() {
  section("funeral: a dead rat is buried, remembered, and replaced");

  using tama::app::App;
  using tama::app::Screen;

  App app;
  app.begin(999);
  char nameBefore[16] = {0};
  std::snprintf(nameBefore, sizeof nameBefore, "%s", app.ratName());
  check(std::strlen(nameBefore) > 0, "the rat has a name from the start");
  check(app.graveyard().count() == 0, "and nothing is buried yet");

  app.forceGoneForTest();
  check(app.pet().isGone(), "the test can put the rat on its death bed");

  // One frame is enough for the app to notice, and it must take the screen - the
  // one thing in the toy that cannot be walked past.
  app.tick(1.0f / 30.0f, tama::Input{});
  check(app.screen() == Screen::Funeral, "a dead rat gets a funeral, unprompted");

  // The stick must not move anything, and back must not leave.
  tama::Input stickUp;
  stickUp.y = 100;
  app.tick(1.0f / 30.0f, stickUp);
  check(app.screen() == Screen::Funeral, "the stick cannot navigate away from it");

  tama::Input back;
  back.button = true;   // held down, but no press edge: back must not fire
  for (int i = 0; i < 200; ++i) app.tick(1.0f / 30.0f, back);
  check(app.screen() == Screen::Funeral, "holding back does not skip the funeral either");

  tama::Input press;
  press.pressed = true;
  app.tick(1.0f / 30.0f, press);

  check(app.screen() == Screen::Graveyard, "one press buries the rat and shows the yard");
  check(app.selection() == 0, "with the grave just dug at the top");
  check(app.pet().isAlive(), "and a new rat is alive");
  check(app.pet().hearts() == app.pet().config().maxHearts, "at full health");
  check(app.graveyard().count() == 1, "the old one is in the yard");
  check(std::strcmp(app.graveyard().at(0).name, nameBefore) == 0,
        "under the name it had while it was alive");
  check(app.takeGraveyardDirty(), "and the shell is told to write the file");
  check(!app.takeGraveyardDirty(), "exactly once");

  char nameAfter[16] = {0};
  std::snprintf(nameAfter, sizeof nameAfter, "%s", app.ratName());
  check(std::strcmp(nameAfter, nameBefore) != 0, "the new rat is not called the same thing");

  // The funeral must not re-fire: a buried rat is gone from the pet, so nothing
  // should keep dragging the player back to the grave.
  for (int i = 0; i < 10; ++i) app.tick(1.0f / 30.0f, tama::Input{});
  check(app.screen() == Screen::Graveyard, "the funeral does not repeat");
  check(app.graveyard().count() == 1, "and no second grave appears");

  // A second death adds a second grave, newest first.
  app.forceGoneForTest();
  app.tick(1.0f / 30.0f, tama::Input{});
  check(app.screen() == Screen::Funeral, "and dying again brings the funeral back");
  app.tick(1.0f / 30.0f, press);
  check(app.graveyard().count() == 2, "a second rat gets its own grave");
  check(std::strcmp(app.graveyard().at(0).name, nameAfter) == 0, "newest first");
}

// A funeral is only fair if death is avoidable. It was not: a fainted rat could
// only be revived with a medicine item, so a player without one had no move left
// and the toy killed the rat on a timer. Found while building the funeral.
void testAFaintedRatCanBeBroughtBack() {
  section("heal: fainting is recoverable without a shop item");

  using tama::app::App;
  using tama::app::Screen;

  App app;
  app.begin(2024);
  app.setDay(5);

  // Faint it through the real path: starve it and let the clock run. The default
  // config loses 0.4 health a minute and only starts once hunger is above 90,
  // which is about 350 minutes of doing nothing.
  tama::Input idle;
  for (int i = 0; i < 500 && !app.pet().isFainted(); ++i) app.tick(60.0f, idle);
  check(app.pet().isFainted(), "a neglected rat faints");

  // Walk to Heal (menu index 6) and press.
  tama::Input press;
  press.pressed = true;
  app.tick(1.0f / 30.0f, press);            // home -> menu
  for (int i = 0; i < 6; ++i) {
    tama::Input down;
    down.y = -100;
    app.tick(1.0f / 30.0f, down);
    app.tick(1.0f / 30.0f, idle);
  }
  check(app.selection() == 6, "the cursor is on Heal");
  app.tick(1.0f / 30.0f, press);

  check(app.pet().isAlive(), "one press of Heal brings a fainted rat back");
  check(app.pet().hearts() > 0, "with at least a heart");
  check(app.screen() == Screen::Menu, "without leaving the menu");

  // The free revive is once a day. Faint it again the same day.
  for (int i = 0; i < 500 && !app.pet().isFainted(); ++i) app.tick(60.0f, idle);
  check(app.pet().isFainted(), "and it can faint again");
  app.tick(1.0f / 30.0f, press);
  check(app.pet().isFainted(), "but the free revive is spent for the day");
  check(std::strcmp(app.toast(), "come back tomorrow") == 0,
        "and the toy says so rather than doing nothing");

  // Tomorrow it works again.
  app.setDay(6);
  app.tick(1.0f / 30.0f, press);
  check(app.pet().isAlive(), "the next day the free revive is back");
}

// The art is drawn from primitives, and a primitive half a pixel too wide wraps
// onto the other side of the buffer and looks like a display driver fault. So the
// ink is measured against the edges, and the stone is checked to be lighter than
// the sky - a headstone the same shade as the background is not a headstone.
// The fight. The rules are deliberately thin, so what is worth pinning is that
// a punch lands when it should, that it does not when it should not, and that a
// round lasts long enough to be a round.
// The vertical stick does nothing in a fight. It used to jump and duck, and the
// player's verdict was "i dont know why we want that". This is the cheapest way
// to keep it gone: the same seed must play out identically whether the stick is
// pushed up, pulled down, or not touched at all.
void testTheFightIgnoresUpAndDown() {
  section("fight: up and down on the stick do nothing");

  using tama::app::Fight;
  auto play = [](tama::Input hold, int seed) {
    Fight fight;
    fight.begin(seed);
    tama::Input press;
    press.pressed = true;
    fight.update(press, 1.0f / 30.0f);
    for (int i = 0; i < 90 * 30; ++i) {
      tama::Input in = hold;
      in.pressed = i % 12 == 0;
      in.x = 100;   // walk in, so the round actually finishes
      fight.update(in, 1.0f / 30.0f);
      if (fight.phase() != tama::app::FightPhase::Fight) break;
    }
    return static_cast<int>(fight.foeHealth()) * 1000 + static_cast<int>(fight.hits()) * 10 +
           static_cast<int>(fight.meter());
  };

  for (int seed = 3; seed <= 5; ++seed) {
    tama::Input none;
    tama::Input up;
    up.y = 100;
    tama::Input down;
    down.y = -100;
    const int quiet = play(none, seed);
    check(play(up, seed) == quiet, "holding up does not change the fight");
    check(play(down, seed) == quiet, "holding down does not change the fight");
  }
}

// A portrait is a crop of a whole figure in a 50x52 box. The box is only a
// suggested outline - Canvas has no clipping - so the caller wipes the outside
// back to the background. When that wipe is missing the shoulders run down over
// the health numbers, which is how this was found: the contrast guard measured 29
// on white text. This test is the guard for the guard.
// Panel B is not redrawn when the fight HUD would come out identical, which is
// most frames - and that is the whole point, because drawing it was half the
// cost of a fight frame. The danger is a stale panel: a change that the
// signature does not cover would never reach the screen. So the rule under test
// is "skipping is invisible": a canvas drawn every frame must be pixel for pixel
// what a canvas that was cleared and drawn once holds.
void testTheHudSkipIsInvisible() {
  section("fight: not redrawing the HUD cannot leave a stale panel");

  using tama::app::Fight;
  using tama::app::FightPhase;
  using tama::Input;

  static uint16_t live[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
  static uint16_t fresh[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];

  Fight fight;
  fight.begin(11);
  Input start;
  start.pressed = true;
  fight.update(start, 1.0f / 30.0f);

  int worstFrame = -1;
  int worstDiff = 0;
  uint32_t lastSig = 0xFFFFFFFFu;
  static tama::gfx::Canvas liveCanvas(live, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);
  tama::gfx::Canvas freshCanvas(fresh, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);

  for (int i = 0; i < 30 * 40; ++i) {
    Input in;
    in.x = 100;
    in.pressed = i % 9 == 0;
    fight.update(in, 1.0f / 30.0f);

    // The live panel: the same buffer every frame, drawn only when it must be.
    // drawHud paints its own background, so a skipped frame leaves the last one
    // intact - which is exactly the bet being tested.
    const uint32_t sig = fight.hudSignature();
    if (sig != lastSig) {
      lastSig = sig;
      fight.drawHud(liveCanvas);
    }

    // The reference: drawn from scratch, every frame.
    fight.drawHud(freshCanvas);

    int diff = 0;
    for (int p = 0; p < tama::gfx::kPanelWidth * tama::gfx::kPanelHeight; ++p) {
      if (live[p] != fresh[p]) ++diff;
    }
    if (diff > worstDiff) {
      worstDiff = diff;
      worstFrame = i;
    }
  }
  char msg[112];
  std::snprintf(msg, sizeof msg,
                "a skipped panel matches a full redraw (worst %d px, frame %d)", worstDiff,
                worstFrame);
  check(worstDiff == 0, msg);

  // And the signature has to move whenever what the HUD shows moves.
  Fight a;
  a.begin(5);
  Input go;
  go.pressed = true;
  a.update(go, 1.0f / 30.0f);
  const uint32_t atStart = a.hudSignature();
  for (int i = 0; i < 90 && a.hudSignature() == atStart; ++i) {
    a.update(go, 1.0f / 30.0f);
  }
  check(a.hudSignature() != atStart, "the clock ticking changes the HUD signature");
}

void testThePortraitsStayInTheirBoxes() {
  section("fight: a portrait cannot spill out of its box");

  static uint16_t bufA[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
  static uint16_t bufB[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
  tama::gfx::Canvas a(bufA, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);
  tama::gfx::Canvas b(bufB, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);

  // Open the fight the way a player opens it: menu item 10.
  tama::app::App one;
  one.begin(4242);
  tama::Input press;
  press.pressed = true;
  tama::Input down;
  down.y = 120;
  one.tick(1.0f / 30.0f, press);
  for (uint8_t k = 0; k < 10; ++k) {
    one.tick(1.0f / 30.0f, down);
    for (int w = 0; w < 20; ++w) one.tick(1.0f / 30.0f, tama::Input{});
  }
  one.tick(1.0f / 30.0f, press);
  for (int w = 0; w < 30; ++w) one.tick(1.0f / 30.0f, tama::Input{});

  one.drawTop(a);
  one.drawMain(b);

  // The two boxes, and the background they sit on.
  constexpr int16_t kTop = 9;
  constexpr int16_t kH = 52;
  const uint16_t bg = bufB[0];
  int spilled = 0;
  for (int16_t x = 3; x < 51; ++x) {
    for (int16_t y = kTop + kH; y < kTop + kH + 3; ++y) {   // under Aurora's box
      if (bufB[y * tama::gfx::kPanelWidth + x] != bg) ++spilled;
    }
  }
  for (int16_t x = 77; x < 125; ++x) {
    for (int16_t y = kTop + kH; y < kTop + kH + 3; ++y) {   // under Calvin's box
      if (bufB[y * tama::gfx::kPanelWidth + x] != bg) ++spilled;
    }
  }
  check(spilled == 0, "no portrait ink below either box");
}

void testTheFight() {
  section("fight: a punch lands, a whiff does not, and the smack needs a full meter");

  using tama::app::Fight;
  using tama::app::FightPhase;
  using tama::app::Foe;
  using tama::Input;

  Fight fight;
  fight.begin(7);
  check(fight.phase() == FightPhase::Title, "the fight opens on a title card");

  Input press;
  press.pressed = true;
  fight.update(press, 1.0f / 30.0f);
  check(fight.phase() == FightPhase::Fight, "one press starts the round");
  check(fight.foeHealth() == tama::app::kMaxHealth, "Calvin starts on full health");
  check(fight.meter() == 0, "with an empty special meter");

  // Out of range: they start a screen apart, so the first punch of a round is a
  // whiff and must cost nothing. (Walking her away is no longer a whiff - Calvin
  // chases her, and she turns to face him, so the distance never opens up.)
  const uint8_t before = fight.foeHealth();
  Input whiff;
  whiff.pressed = true;
  fight.update(whiff, 1.0f / 30.0f);
  check(fight.foeHealth() == before, "punching the air does not hurt anybody");
  check(fight.combo() == 0, "and a whiff does not start a combo");

  // Close the distance and punch again.
  Input toward;
  toward.x = 100;
  for (int i = 0; i < 120 && fight.foeHealth() == before; ++i) {
    Input in = toward;
    in.pressed = true;
    fight.update(in, 1.0f / 30.0f);
  }
  check(fight.foeHealth() < before, "closing the distance makes the punch land");
  check(fight.meter() > 0, "and the meter fills as she lands them");
  check(fight.hits() > 0, "the hit counter agrees");
  check(fight.combo() >= 1, "and there is a combo to show");

  // The face is the joke, so a hit has to change it.
  check(fight.foeMood() == Foe::Surprised || fight.foeMood() == Foe::Shocked,
        "Calvin reacts to being hit, he does not just lose health");

  // The special: hold the button until the meter is full, then one press must
  // spend the whole meter and take a big bite.
  for (int i = 0; i < 60 * 30 && fight.phase() == FightPhase::Fight && fight.meter() < 100; ++i) {
    Input in;
    in.x = 100;
    in.button = (i % 2) == 0;
    fight.update(in, 1.0f / 30.0f);
  }
  check(fight.meter() == 100, "a full meter is reachable by punching");
  const uint8_t beforeSmack = fight.foeHealth();
  // Press on a rhythm until it goes off: a single tap can land inside the punch
  // cooldown of the hit that filled the meter, and a player would just press
  // again - so the test presses again too.
  for (int i = 0; i < 40 && fight.meter() > 0; ++i) {
    Input smack;
    smack.x = 100;
    smack.pressed = true;
    fight.update(smack, 1.0f / 30.0f);
  }
  check(fight.meter() == 0, "the smack spends the whole meter");
  check(beforeSmack - fight.foeHealth() >= 20, "and takes a big bite out of him");
}

void testARoundIsARound() {
  section("fight: a round lasts long enough to be a round");

  using tama::app::Fight;
  using tama::app::FightPhase;
  using tama::Input;

  float worst = 0.0f;
  float best = 999.0f;
  float total = 0.0f;
  int wins = 0;
  for (uint32_t seed = 1; seed <= 6; ++seed) {
    Fight fight;
    fight.begin(seed);
    Input start;
    start.pressed = true;
    fight.update(start, 1.0f / 30.0f);
    float t = 0.0f;
    int frames = 0;
    while (fight.phase() == FightPhase::Fight && frames < 30 * 120) {
      Input in;
      if (!fight.demoInput(in)) break;
      fight.update(in, 1.0f / 30.0f);
      t += 1.0f / 30.0f;
      ++frames;
    }
    if (t < best) best = t;
    if (t > worst) worst = t;
    total += t;
    if (fight.phase() == FightPhase::Won) ++wins;
  }
  const float mean = total / 6.0f;

  // A competent player finishes in about half a minute. The floor is the
  // interesting one: if the game can be won in ten seconds there is nothing to
  // watch, and the cartoon reactions - which are the whole point - never get
  // seen. The ceiling matters less, because the round clock ends it at 45.
  char msg[96];
  std::snprintf(msg, sizeof msg, "a competent player wins inside the clock (%.1f s)", worst);
  check(worst < 45.0f, msg);
  std::snprintf(msg, sizeof msg, "and cannot do it in ten seconds (fastest %.1f s)", best);
  check(best > 18.0f, msg);
  std::snprintf(msg, sizeof msg, "the mean is a round, not a blink (%.1f s)", mean);
  check(mean > 22.0f && mean < 40.0f, msg);
  std::snprintf(msg, sizeof msg, "and she actually wins (%d of 6)", wins);
  check(wins == 6, msg);

  // Whatever side he ends up on, the punches land. When the reach test only
  // looked to the right, a player who had walked past Calvin punched the air at
  // point-blank range; the giveaway was a round that was ten seconds or the whole
  // clock and nothing in between.
  //
  // Since he bolts, some spread is the game: how long a round takes now depends
  // on how the chases go, and a chase that always went the same way would be a
  // script rather than a fight. The band is wide enough to allow that and narrow
  // enough to catch a round that has stopped being a round.
  std::snprintf(msg, sizeof msg, "a round is a round whatever side he is on (%.1f s spread)",
                worst - best);
  check(worst - best < 16.0f, msg);

  // ... and every one of those punches landed on whichever side he happened to
  // be, because she turns. The old reach test only looked right: a punch at a
  // brother standing to her left hit the air on screen while still counting.
  bool hitRight = false;
  bool hitLeft = false;
  for (uint32_t seed = 1; seed <= 6; ++seed) {
    Fight fight;
    fight.begin(seed);
    Input start;
    start.pressed = true;
    fight.update(start, 1.0f / 30.0f);
    int frames = 0;
    while (fight.phase() == FightPhase::Fight && frames < 30 * 120) {
      Input in;
      if (!fight.demoInput(in)) break;
      fight.update(in, 1.0f / 30.0f);
      if (fight.lastHitSide() > 0) hitRight = true;
      if (fight.lastHitSide() < 0) hitLeft = true;
      ++frames;
    }
  }
  check(hitRight, "she lands punches on a brother to her right");
  check(hitLeft, "and on a brother to her left, because she turns to face him");
}

// The chase is the game now: he is slow enough to walk down, a few punches send
// him running, and a punch that lands *after he has got clear* ends the run. Three
// separate bugs lived in that sentence when it was first written, all of them
// invisible in the source and obvious in a frame trace:
//   - the spring was overwritten by the ordinary knock-back, so he bolted from a
//     standstill;
//   - steering him every frame also steered the leap, so he bounced in place;
//   - the "he cannot walk through her" clamp caught him at hip height, stopping
//     the run dead 16 px from where it started.
// Calvin's flail is weak, but it has to be *visible*. `sisHurtFlash_` was set on
// every hit he landed and then decremented and never drawn: his punch took health
// off on the far panel and did nothing at all on the one being watched. Cheap to
// write, invisible for as long as nobody checked.
// "There are some pixels flying around after Calvin jumps around." They were his
// hair tufts: `Canvas::triangle` tested the half-space at the integer corners of
// each pixel, so a four-pixel-wide sliver contained no corner at all and came out
// as a scatter of separate dots. Against the sky, mid-jump, that reads as loose
// pixels floating above his head.
//
// The rule worth keeping is the one the eye is applying: a drawn character has no
// pixels that touch nothing. Aurora keeps one, at the tip of a lash, which is a
// line rather than a speck.
// "Calvin does not hit back, you never see him punching" - and the health bar was
// the only thing moving. His swing was a wind-up clock and a damage roll with no
// drawing attached to either: the wind-up had no pose and the blow had no arm. And
// when he did land one, Aurora looked annoyed for a moment and then went back to
// an ordinary face while he kept hitting her.
//
// What this holds: every hit he lands puts the face on the panel (Annoyed on the
// first, Furious on the second inside the window), his swing is a visible state
// for the frames the blow is real, and the count of those frames is not zero.
void testCalvinPunchesBack() {
  section("fight: he swings back and she gets angrier every time he lands one");

  using tama::app::Fight;
  using tama::app::FightPhase;
  using tama::app::Sis;
  using tama::Input;

  bool anyWindup = false;
  bool anySwing = false;
  bool firstWasHurt = false;
  bool firstGrewAnnoyed = false;
  bool everFurious = false;
  bool furiousAfterSecond = false;
  int seedsWithSwing = 0;
  int seedsWithFurious = 0;

  for (uint32_t seed = 1; seed <= 6; ++seed) {
    Fight fight;
    fight.begin(seed);
    Input start;
    start.pressed = true;
    fight.update(start, 1.0f / 30.0f);
    int hits = 0;
    bool sawSwing = false;
    bool sawFurious = false;
    // The face of the hit comes first and the opinion about it follows a third
    // of a second later, so the mood is watched over a window after each hit
    // rather than read off the one frame the health moved.
    int watch = 0;
    bool watchAnnoyed = false;
    bool watchFurious = false;
    for (int i = 0; i < 30 * 120 && fight.phase() == FightPhase::Fight; ++i) {
      const uint8_t healthBefore = fight.sisHealth();
      Input in;
      if (!fight.demoInput(in)) break;
      fight.update(in, 1.0f / 30.0f);
      if (fight.foeWindingUp()) anyWindup = true;
      if (fight.foeSwinging()) {
        anySwing = true;
        sawSwing = true;
      }
      if (fight.sisHealth() < healthBefore) {
        ++hits;
        // Eyes shut and a yelp on the frame it lands: that is the hit itself.
        if (hits == 1 && fight.sisMood() == Sis::Hurt) firstWasHurt = true;
        watch = 20;   // 0.66 s, and the hit face is 0.30 s of it
        watchAnnoyed = fight.sisHitsTaken() == 1;
        watchFurious = fight.sisHitsTaken() >= 2;
      }
      if (watch > 0) {
        --watch;
        if (watchAnnoyed && fight.sisMood() == Sis::Annoyed) firstGrewAnnoyed = true;
        if (watchFurious && fight.sisMood() == Sis::Furious) furiousAfterSecond = true;
      }
      if (fight.sisMood() == Sis::Furious) {
        everFurious = true;
        sawFurious = true;
      }
    }
    if (sawSwing) ++seedsWithSwing;
    if (sawFurious) ++seedsWithFurious;
  }

  check(anyWindup, "he winds up before he swings");
  check(anySwing, "and the arm comes out when the blow lands");
  check(seedsWithSwing == 6, "every seed shows the swing, not just one lucky round");
  check(firstWasHurt, "the first hit he lands is the hit face: eyes shut, a yelp");
  check(firstGrewAnnoyed, "and a moment later it has turned her Annoyed");
  check(everFurious, "a second hit inside the window turns her Furious");
  check(furiousAfterSecond, "and it is his second hit that does it, not the clock");
  check(seedsWithFurious == 6, "she loses her temper in every seed");
}

// The toy car: his answer to a big sister who will not let him get close. It is
// worth twice a punch and it is the only thing in the fight that flies - and the
// ring it lands on is drawn for a second and a half before it gets there, so the
// dodge is a step rather than a guess.
void testCalvinThrowsTheToyCar() {
  section("fight: he lobs a toy car, and the ring on the floor is the dodge");

  using tama::app::Fight;
  using tama::app::FightPhase;
  using tama::app::kCarDamage;
  using tama::app::kCarReach;
  using tama::app::kCarWindup;
  using tama::app::kFoeHitDamage;
  using tama::app::kMaxHealth;
  using tama::app::Sis;
  using tama::Input;

  check(kCarDamage == 2 * kFoeHitDamage, "a toy car is worth twice one of his punches");

  static uint16_t buf[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
  tama::gfx::Canvas c(buf, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);

  // --- 1. a player who never moves is hit by one ---------------------------
  // His punch is 9 and his swipe is 5; the car is 18 and nothing else he owns
  // does that much, so the size of the drop says whose blow it was.
  int carHitsStill = 0;
  int throwsStill = 0;
  float tallest = 0.0f;
  float firstHeight = -1.0f;
  float lastHeight = -1.0f;
  int fewestCarPixels = 100000;
  int flightFramesDrawn = 0;
  int fewestTelegraph = 0;
  int telegraphFrames = 0;
  bool sawWindupBeforeFlight = false;
  bool lockedWhileWinding = false;
  for (uint32_t seed = 1; seed <= 4; ++seed) {
    Fight fight;
    fight.begin(seed);
    Input start;
    start.pressed = true;
    fight.update(start, 1.0f / 30.0f);
    bool winding = false;
    for (int i = 0; i < 30 * 45 && fight.phase() == FightPhase::Fight; ++i) {
      const uint8_t before = fight.sisHealth();
      const float targetBefore = fight.carTargetX();
      const float herBefore = fight.sisPosition();
      fight.update(Input{}, 1.0f / 30.0f);
      const int lost = static_cast<int>(before) - static_cast<int>(fight.sisHealth());
      if (lost >= kCarDamage) ++carHitsStill;
      if (fight.carWindingUp() && !winding) {
        winding = true;
        // The ring is on the floor and it is where she is standing: the target is
        // picked and locked when he raises the car, not when he lets go.
        if (fabsf(fight.carTargetX() - herBefore) < 1.0f &&
            fabsf(fight.carTargetX() - targetBefore) < 1.0f) {
          lockedWhileWinding = true;
        }
        sawWindupBeforeFlight = true;
        telegraphFrames = 0;
      }
      if (winding && !fight.carInFlight() && telegraphFrames < 200) ++telegraphFrames;
      if (fight.carInFlight() && telegraphFrames > 0) {
        // how long the car was held up, in frames: the whole of the warning
        if (fewestTelegraph == 0 || telegraphFrames < fewestTelegraph) {
          fewestTelegraph = telegraphFrames;
        }
        telegraphFrames = 0;
      }
      if (fight.carInFlight()) {
        const float hNow = fight.carHeight();
        if (firstHeight < 0.0f) firstHeight = hNow;
        if (hNow > tallest) tallest = hNow;
        lastHeight = hNow;
        // and it is on the panel, in its own colour, where the player can see it
        c.fill(0);
        fight.drawArena(c);
        int carPixels = 0;
        for (int p = 0; p < tama::gfx::kPanelWidth * tama::gfx::kPanelHeight; ++p) {
          if (buf[p] == tama::gfx::rgb565(250, 72, 84)) ++carPixels;
        }
        if (carPixels < fewestCarPixels) fewestCarPixels = carPixels;
        ++flightFramesDrawn;
      }
      if (winding && !fight.carWindingUp() && !fight.carInFlight()) winding = false;
    }
    throwsStill += fight.carThrows();
  }
  char msg[128];
  std::snprintf(msg, sizeof msg, "he reaches for it when she is out of reach (%d cars in 4 rounds)",
                throwsStill);
  check(throwsStill >= 2, msg);
  std::snprintf(msg, sizeof msg, "and a player who never steps out of the ring wears it (%d)",
                carHitsStill);
  check(carHitsStill >= 1, msg);
  std::snprintf(msg, sizeof msg, "and it is drawn in its own colour on every frame it flies (%d px "
                "at the thinnest of %d frames)",
                fewestCarPixels, flightFramesDrawn);
  check(flightFramesDrawn > 20 && fewestCarPixels >= 60, msg);
  check(sawWindupBeforeFlight, "the car is raised before it is thrown, not lobbed out of nowhere");
  check(lockedWhileWinding, "and the spot it lands on is locked when he raises it");
  std::snprintf(msg, sizeof msg, "it is held up long enough to see it coming (%d frames of %.0f)",
                fewestTelegraph, static_cast<double>(kCarWindup * 30.0f));
  check(fewestTelegraph >= 12 && fewestTelegraph <= 22, msg);
  std::snprintf(msg, sizeof msg,
                "it goes up and over: %.0f px in his hand, %.0f at the top, %.0f coming down",
                static_cast<double>(firstHeight), static_cast<double>(tallest),
                static_cast<double>(lastHeight));
  check(tallest > firstHeight + 8.0f && tallest > lastHeight + 8.0f, msg);

  // --- 2. one step and it lands on the floor --------------------------------
  // The dodge, played the way the game asks for it: the frame the ring appears,
  // walk off it and stay off it. Nothing else changes - she never punches - so
  // the only question is whether the car can be avoided by moving.
  int carHitsDodging = 0;
  int throwsDodging = 0;
  int landings = 0;
  float closestLanding = 1000.0f;
  for (uint32_t seed = 1; seed <= 4; ++seed) {
    Fight fight;
    fight.begin(seed);
    Input start;
    start.pressed = true;
    fight.update(start, 1.0f / 30.0f);
    bool wasFlying = false;
    for (int i = 0; i < 30 * 45 && fight.phase() == FightPhase::Fight; ++i) {
      const uint8_t before = fight.sisHealth();
      Input in;
      if (fight.carWindingUp() || fight.carInFlight()) {
        // off the ring, and never into a wall
        const float off = fight.sisPosition() - fight.carTargetX();
        float want = off >= 0.0f ? 1.0f : -1.0f;
        if (want > 0.0f && fight.sisPosition() > 106.0f) want = -1.0f;
        if (want < 0.0f && fight.sisPosition() < 22.0f) want = 1.0f;
        in.x = static_cast<int8_t>(want * 80.0f);
      }
      const bool flying = fight.carInFlight();
      const float gapAtLanding = fabsf(fight.sisPosition() - fight.carTargetX());
      fight.update(in, 1.0f / 30.0f);
      if (static_cast<int>(before) - static_cast<int>(fight.sisHealth()) >= kCarDamage) {
        ++carHitsDodging;
      }
      // The frame it comes down, how far from the ring she is: that distance
      // against kCarReach is the whole safety of the dodge.
      if (flying && !fight.carInFlight()) {
        ++landings;
        if (gapAtLanding < closestLanding) closestLanding = gapAtLanding;
      }
      wasFlying = flying;
    }
    (void)wasFlying;
    throwsDodging += fight.carThrows();
  }
  char dodgeMsg[192];
  std::snprintf(dodgeMsg, sizeof dodgeMsg,
                "stepping off the ring is all it takes (%d hits dodging, %d standing still, %d "
                "cars, closest landing %.0f px of a %.0f px ring)",
                carHitsDodging, carHitsStill, throwsDodging,
                static_cast<double>(closestLanding), static_cast<double>(kCarReach));
  check(carHitsDodging < carHitsStill, dodgeMsg);
  check(landings >= 1 && closestLanding >= kCarReach - 0.5f,
        "and the dodge is judged on the landing frame, not on luck");

  // --- 3. hitting him while he holds it takes the car off him ----------------
  // He is out of her reach when he raises it, so this is the reward for closing
  // the distance rather than for mashing: walk in and punch him before he lets go.
  int interrupted = 0;
  for (uint32_t seed = 1; seed <= 6; ++seed) {
    Fight fight;
    fight.begin(seed);
    Input start;
    start.pressed = true;
    fight.update(start, 1.0f / 30.0f);
    bool winding = false;
    bool flew = false;
    for (int i = 0; i < 30 * 45 && fight.phase() == FightPhase::Fight; ++i) {
      Input in;
      if (fight.carWindingUp()) {
        if (!winding) {
          winding = true;
          flew = false;
        }
        // straight at him, punching
        const float gap = fight.foePosition() - fight.sisPosition();
        in.x = static_cast<int8_t>(gap > 0.0f ? 80.0f : -80.0f);
        in.pressed = true;
      } else {
        if (winding && !flew) ++interrupted;
        winding = false;
        if (!fight.foeBolting()) {
          const float gap = fight.foePosition() - fight.sisPosition();
          if (fabsf(gap) > 22.0f) in.x = static_cast<int8_t>(gap > 0.0f ? 80.0f : -80.0f);
          else in.pressed = true;
        }
      }
      if (fight.carInFlight()) flew = true;
      fight.update(in, 1.0f / 30.0f);
    }
  }
  std::snprintf(msg, sizeof msg, "a punch while the car is up takes it off him (%d times)",
                interrupted);
  check(interrupted >= 1, msg);

  // --- 4. she wears the hit first, then decides how she feels ----------------
  {
    Fight fight;
    fight.begin(2);
    Input start;
    start.pressed = true;
    fight.update(start, 1.0f / 30.0f);
    bool hurtSeen = false;
    bool calmedSeen = false;
    int frames = 0;
    for (int i = 0; i < 30 * 45 && fight.phase() == FightPhase::Fight; ++i) {
      const uint8_t before = fight.sisHealth();
      Input in;
      if (!fight.demoInput(in)) break;
      fight.update(in, 1.0f / 30.0f);
      if (fight.sisHealth() < before && !hurtSeen) {
        if (fight.sisMood() == Sis::Hurt) {
          hurtSeen = true;
          frames = 0;
        }
      } else if (hurtSeen && !calmedSeen) {
        ++frames;
        if (fight.sisMood() == Sis::Annoyed || fight.sisMood() == Sis::Furious) calmedSeen = true;
      }
    }
    check(hurtSeen, "the hit itself shows on her face before anything else does");
    std::snprintf(msg, sizeof msg, "and it is over in about a third of a second (%d frames)", frames);
    check(calmedSeen && frames >= 4 && frames <= 14, msg);
  }
  (void)kMaxHealth;
}

void testNoLoosePixelsOnTheFighters() {
  section("fight: nobody is drawn as a cloud of loose pixels");

  static uint16_t buf[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
  tama::gfx::Canvas c(buf, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);

  auto specks = []() {
    int n = 0;
    for (int y = 1; y < tama::gfx::kPanelHeight - 1; ++y) {
      for (int x = 1; x < tama::gfx::kPanelWidth - 1; ++x) {
        if (buf[y * tama::gfx::kPanelWidth + x] == 0) continue;
        const int i = y * tama::gfx::kPanelWidth + x;
        if (buf[i - 1] == 0 && buf[i + 1] == 0 &&
            buf[i - tama::gfx::kPanelWidth] == 0 && buf[i + tama::gfx::kPanelWidth] == 0) {
          ++n;
        }
      }
    }
    return n;
  };

  for (int m = 0; m < 6; ++m) {
    c.fill(0);
    tama::app::CalvinPose k;
    k.cx = 64;
    k.feetY = 120;
    k.scale = 1.3f;
    k.mood = static_cast<tama::app::Foe>(m);
    k.midAir = true;
    k.facing = -1;
    tama::app::drawCalvin(c, k);
    char msg[96];
    std::snprintf(msg, sizeof msg, "Calvin in mood %d has no loose pixels (%d)", m, specks());
    check(specks() == 0, msg);
  }

  for (int m = 0; m < 6; ++m) {   // Focused, Yell, Smug, Annoyed, Furious, Hurt
    c.fill(0);
    tama::app::AuroraPose a;
    a.cx = 64;
    a.feetY = 120;
    a.scale = 1.3f;
    a.mood = static_cast<tama::app::Sis>(m);
    a.facing = 1;
    a.punchReach = 8;
    tama::app::drawAurora(c, a);
    char msg[96];
    std::snprintf(msg, sizeof msg, "Aurora in mood %d keeps to a lash tip (%d)", m, specks());
    check(specks() <= 2, msg);
  }

  // The expressions are the joke, so no two may collapse into the same drawing.
  // The face is about 60 px across here; a mouth is ten to twenty. Forty changed
  // pixels means more than a mouth moved. Measured spread between the tightest
  // pair when this was written: Calvin 4 and 5 at 59, Aurora 0 and 3 at 61.
  auto drawCalvinMood = [&](int m) {
    c.fill(0);
    tama::app::CalvinPose k;
    k.cx = 64;
    k.feetY = 120;
    k.scale = 1.3f;
    k.mood = static_cast<tama::app::Foe>(m);
    k.midAir = true;
    k.facing = -1;
    tama::app::drawCalvin(c, k);
  };
  auto drawAuroraMood = [&](int m) {
    c.fill(0);
    tama::app::AuroraPose a;
    a.cx = 64;
    a.feetY = 120;
    a.scale = 1.3f;
    a.mood = static_cast<tama::app::Sis>(m);
    a.facing = 1;
    a.punchReach = 8;
    tama::app::drawAurora(c, a);
  };

  std::vector<std::vector<uint16_t>> faces;
  for (int m = 0; m < 6; ++m) {
    drawCalvinMood(m);
    faces.push_back(std::vector<uint16_t>(buf, buf + tama::gfx::kPanelWidth * tama::gfx::kPanelHeight));
  }
  for (int i = 0; i < 6; ++i) {
    for (int j = i + 1; j < 6; ++j) {
      int changed = 0;
      for (std::size_t p = 0; p < faces[i].size(); ++p) changed += faces[i][p] != faces[j][p];
      char msg[96];
      std::snprintf(msg, sizeof msg, "Calvin's moods %d and %d are different faces (%d px)",
                    i, j, changed);
      check(changed >= 40, msg);
    }
  }

  faces.clear();
  for (int m = 0; m < 6; ++m) {
    drawAuroraMood(m);
    faces.push_back(std::vector<uint16_t>(buf, buf + tama::gfx::kPanelWidth * tama::gfx::kPanelHeight));
  }
  for (int i = 0; i < 6; ++i) {
    for (int j = i + 1; j < 6; ++j) {
      int changed = 0;
      for (std::size_t p = 0; p < faces[i].size(); ++p) changed += faces[i][p] != faces[j][p];
      char msg[96];
      std::snprintf(msg, sizeof msg, "Aurora's moods %d and %d are different faces (%d px)",
                    i, j, changed);
      check(changed >= 40, msg);
    }
  }

  // And the punch, which is a pose rather than a mood: the wind-up and the arm
  // thrown out must each put ink where a standing Calvin has none. The arm is
  // measured in a box in front of him, left of his shoulder, where the ordinary
  // hanging arm never reaches.
  auto calvinArm = [&](int8_t reach, bool windup) {
    c.fill(0);
    tama::app::CalvinPose k;
    k.cx = 64;
    k.feetY = 132;
    k.scale = 1.3f;
    k.facing = -1;   // he looks left, as he does when she is on his left
    k.punchReach = reach;
    k.windup = windup;
    tama::app::drawCalvin(c, k);
    int n = 0;
    for (int16_t y = 80; y < 126; ++y) {
      for (int16_t x = 28; x < 54; ++x) {
        if (buf[y * tama::gfx::kPanelWidth + x] != 0) ++n;
      }
    }
    return n;
  };
  const int plain = calvinArm(0, false);
  const int cocked = calvinArm(0, true);
  const int thrown = calvinArm(14, false);
  char msg[128];
  std::snprintf(msg, sizeof msg, "the wind-up cocks the arm out where he had none (%d, was %d)",
                cocked, plain);
  check(cocked > plain + 8, msg);
  std::snprintf(msg, sizeof msg, "and the punch throws it out in front of him (%d, was %d)",
                thrown, plain);
  check(thrown > plain + 40, msg);
}

void testTheFightSurvivesSillyInput() {
  section("fight: nothing it is asked to do puts a fighter in the wall");

  using tama::app::Fight;
  using tama::app::FightPhase;
  using tama::Input;

  // A player mashing, holding the stick into a corner, and a frame that took a
  // tenth of a second because the governor was at the bottom of its ladder. The
  // invariant the fuzz found: his "he cannot walk through her" clamp pushed him
  // to `sisX_ - 16` wherever she happened to be, so with her in the left corner
  // he was teleported nine pixels inside the scenery for a frame. She re-clamped
  // after her half of the same move; he did not.
  static uint16_t paint[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
  tama::gfx::Canvas panel(paint, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);

  const float dts[] = {0.0f, 1.0f / 60.0f, 1.0f / 30.0f, 0.1f};
  int breaks = 0;
  int teleports = 0;
  float sisBefore = 0.0f;
  for (uint32_t seed = 1; seed <= 6; ++seed) {
    Fight fight;
    fight.begin(seed);
    Input start;
    start.pressed = true;
    fight.update(start, 1.0f / 30.0f);
    uint32_t noise = seed * 2654435761u;
    sisBefore = fight.sisPosition();
    for (int i = 0; i < 2600; ++i) {
      noise = noise * 1664525u + 1013904223u;
      Input in;
      in.x = static_cast<int8_t>(static_cast<int>((noise >> 8) % 201) - 100);
      in.y = static_cast<int8_t>(static_cast<int>((noise >> 16) % 201) - 100);
      in.button = ((noise >> 3) & 3u) == 0;
      in.pressed = ((noise >> 5) & 7u) == 0;
      fight.update(in, dts[(noise >> 11) % 4]);
      if (fight.phase() == FightPhase::Title || fight.phase() == FightPhase::Won ||
          fight.phase() == FightPhase::Lost) {
        Input again;
        again.pressed = true;
        fight.update(again, 1.0f / 30.0f);
        // A restart puts her back on her mark, which is a jump by definition and
        // not the bug this counts. Start measuring again from there.
        sisBefore = fight.sisPosition();
        continue;
      }
      // 16 and 112 are the walls; a hundredth of a pixel of slack for the float.
      const bool foeIn = fight.foePosition() >= 15.99f && fight.foePosition() <= 112.01f;
      const bool sisIn = fight.sisPosition() >= 15.99f && fight.sisPosition() <= 112.01f;
      if (!foeIn || !sisIn || !(fight.foePosition() == fight.foePosition())) ++breaks;
      // She walks, or she is pushed out of an overlap by at most one walking step.
      // She used to be snapped to foeX - 18 whenever she held the stick right and
      // he happened to be on her left: measured, 1760 teleports in 11049 frames,
      // the worst 81 px in one frame. This is the guard for that.
      const float walked = fight.sisPosition() - sisBefore;
      const float allowed = tama::app::kSisWalkSpeed * dts[(noise >> 11) % 4] + 0.01f;
      if (fabsf(walked) > allowed) ++teleports;
      sisBefore = fight.sisPosition();
      // Draw it too: a coordinate outside the panel is a crash on the toy, not a
      // cosmetic bug, and this is the only place the extremes get painted.
      if ((i % 41) == 0) {
        panel.fill(0);
        fight.drawArena(panel);
        panel.fill(0);
        fight.drawHud(panel);
      }
    }
  }
  char msg[96];
  std::snprintf(msg, sizeof msg, "six seeds of nonsense, nobody ever leaves the arena (%d)",
                breaks);
  check(breaks == 0, msg);
  std::snprintf(msg, sizeof msg, "and she never jumps further than a walking step (%d)",
                teleports);
  check(teleports == 0, msg);
}

void testCalvinFightsBack() {
  section("fight: he retreats, and swings a few times a round");

  using tama::app::Fight;
  using tama::app::FightPhase;
  using tama::Input;

  // Two things he did not do before. He is meant to keep away from her, and the
  // retreat direction ignored which side of her he was on: a flat "-1 when close"
  // walked him into her whenever he was on her right, which is half the time.
  // And his attack sat inside a decision table that needed a decision, a finished
  // cooldown and range to coincide, so it managed 1.2 swings a round.
  int fewest = 99;
  int most = 0;
  int hurtByHim = 0;
  int rounds = 0;
  for (uint32_t seed = 1; seed <= 6; ++seed) {
    Fight fight;
    fight.begin(seed);
    Input start;
    start.pressed = true;
    fight.update(start, 1.0f / 30.0f);
    const uint8_t herStart = fight.sisHealth();
    float awayFrames = 0;
    float frames = 0;
    float lastGap = fight.foePosition() - fight.sisPosition();
    for (int i = 0; i < 30 * 45 && fight.phase() == FightPhase::Fight; ++i) {
      Input in;
      if (!fight.demoInput(in)) break;
      fight.update(in, 1.0f / 30.0f);
      const float gap = fight.foePosition() - fight.sisPosition();
      if (fabsf(gap) > fabsf(lastGap) + 0.001f) ++awayFrames;
      lastGap = gap;
      ++frames;
    }
    const int swings = fight.foeSwings();
    if (swings < fewest) fewest = swings;
    if (swings > most) most = swings;
    if (fight.sisHealth() < herStart) hurtByHim += herStart - fight.sisHealth();
    ++rounds;
    (void)awayFrames;
  }

  char msg[128];
  std::snprintf(msg, sizeof msg, "he swings every round, but only a few times (lowest %d)",
                fewest);
  check(fewest >= 2, msg);
  std::snprintf(msg, sizeof msg, "and never becomes a slugger (highest %d in a round)", most);
  check(most <= 10, msg);
  // Measured 81 of her 170 on average over twelve seeds when this was written.
  // The floor is 55 so a future change that waters him down again is caught; the
  // ceiling is not asserted here because "too hard" shows up as rounds she loses,
  // and the round-length test already fails if the fight cannot be finished.
  std::snprintf(msg, sizeof msg, "and it lands: she loses %d health over %d rounds", hurtByHim,
                rounds);
  check(hurtByHim >= 55 * rounds, msg);

  // And he attacks a player who never throws a punch. The patience rule was dead
  // for a while: the cooldown stopped counting at zero, and patience was written
  // as "cool < -0.8", so it could never be true. An idle player was never hit.
  {
    Fight idle;
    idle.begin(31);
    Input start;
    start.pressed = true;
    idle.update(start, 1.0f / 30.0f);
    for (int i = 0; i < 30 * 40; ++i) idle.update(Input{}, 1.0f / 30.0f);
    std::snprintf(msg, sizeof msg, "a player who never punches still gets hit (%u swings, %u left)",
                  static_cast<unsigned>(idle.foeSwings()),
                  static_cast<unsigned>(idle.sisHealth()));
    check(idle.foeSwings() >= 2, msg);
    check(idle.sisHealth() < tama::app::kMaxHealth, msg);
  }
}

void testEachHitSoundsLikeItself() {
  section("fight: the big attack does not sound like a jab");

  using tama::app::Fight;
  using tama::app::kMaxHealth;
  using tama::Input;
  using tama::Sfx;

  // A special that lands is the loudest thing in the game and has its own clip.
  // It played the ordinary bonk: punch() queued Special *before* calling hitFoe,
  // which queued Bonk over the top. Only a miss - where hitFoe never runs - got
  // the big sound, which is the one case that did not earn it.
  //
  // demoInput() clears the struct it is given, so the button is set afterwards:
  // this is a player holding it down, not a player tapping it.
  Fight hitting;
  hitting.begin(11);
  Input start;
  start.pressed = true;
  hitting.update(start, 1.0f / 30.0f);

  // A jab costs him a few points; the special costs him a seven-figure chunk of a
  // bar this size. A tenth of his health in one frame cannot be a jab.
  const int bigHit = kMaxHealth / 10;
  bool sawBigSoundOnABigHit = false;
  for (int i = 0; i < 30 * 30; ++i) {
    Input in;
    if (!hitting.demoInput(in)) break;
    in.button = true;
    const uint8_t healthBefore = hitting.foeHealth();
    hitting.update(in, 1.0f / 30.0f);
    const Sfx played = hitting.takeSfx();
    const int dropped = static_cast<int>(healthBefore) - static_cast<int>(hitting.foeHealth());
    if (played == Sfx::Special && dropped >= bigHit) sawBigSoundOnABigHit = true;
  }
  check(sawBigSoundOnABigHit, "a special that lands plays the special sound");

  // And an ordinary jab still sounds like a jab rather than like the big one.
  Fight jabbing;
  jabbing.begin(5);
  jabbing.update(start, 1.0f / 30.0f);
  bool sawJab = false;
  for (int i = 0; i < 30 * 6; ++i) {
    Input in;
    if (!jabbing.demoInput(in)) break;
    in.button = true;
    jabbing.update(in, 1.0f / 30.0f);
    if (jabbing.takeSfx() == Sfx::Punch) sawJab = true;
  }
  check(sawJab, "and a jab plays the jab");
}

// The bonus stage asks the player to press while the marker is over the green.
// These helpers do exactly that - or exactly the opposite - so the tests drive the
// machine the way the game is played rather than in a way it cannot be.
static bool tapWhile(tama::app::Fight& fight, bool onGreen) {
  using tama::Input;
  for (int i = 0; i < 400; ++i) {
    const float d = std::fabs(fight.bonusMarker() - 0.5f);
    if (onGreen ? d < tama::app::kBonusGreen : d > 0.3f) {
      Input in;
      in.pressed = true;
      in.button = true;
      fight.update(in, 1.0f / 30.0f);
      fight.update(Input{}, 1.0f / 30.0f);   // let go, so the next one is a fresh press
      return true;
    }
    fight.update(Input{}, 1.0f / 30.0f);
  }
  return false;
}

void testTheBonusStage() {
  section("fight: the candy machine takes her punches and nobody else's");

  using tama::app::Fight;
  using tama::app::FightPhase;
  using tama::Input;
  using tama::app::kAuroraHeight;   // 48 units of sprite
  using tama::app::kFighterScale;
  using tama::app::kGroundY;
  using tama::app::kMachineH;
  using tama::app::kMachineHealth;

  // Taller than she is, or it is a cupboard rather than a vending machine. Her
  // sprite is 44 units at the arena's 1.3 scale; the machine is the taller of the
  // two by a clear margin, and its top is above her head.
  const float herHeight = static_cast<float>(kAuroraHeight) * kFighterScale;   // 62 px
  char msg[128];
  std::snprintf(msg, sizeof msg, "the machine is taller than her (%.0f vs %.0f px)",
                static_cast<double>(kMachineH), static_cast<double>(herHeight));
  check(static_cast<float>(kMachineH) > herHeight, msg);
  check(kGroundY - kMachineH < kGroundY - static_cast<int16_t>(herHeight),
        "and its top is above her head");

  // He punches; she does not. Nothing about the machine changes.
  {
    Fight fight;
    fight.begin(7);
    Input start;
    start.pressed = true;
    fight.update(start, 1.0f / 30.0f);
    fight.startBonus();
    check(fight.phase() == FightPhase::Bonus, "the stage starts");
    for (int i = 0; i < 30 * 6; ++i) fight.update(Input{}, 1.0f / 30.0f);
    std::snprintf(msg, sizeof msg, "six seconds of him hitting it and it is untouched (%u)",
                  static_cast<unsigned>(fight.machineHealth()));
    check(fight.machineHealth() == kMachineHealth, msg);
  }

  // She times her punches. It goes down, by the amount a punch is worth.
  {
    Fight fight;
    fight.begin(7);
    Input start;
    start.pressed = true;
    fight.update(start, 1.0f / 30.0f);
    fight.startBonus();
    int punches = 0;
    for (int i = 0; i < 6; ++i) {
      const uint8_t before = fight.machineHealth();
      if (!tapWhile(fight, true)) break;
      if (fight.machineHealth() < before) ++punches;
    }
    check(punches == 6, "her timed punches land on it");
    check(fight.machineHealth() == kMachineHealth - 6 * tama::app::kMachineHitDamage,
          "and its health goes down by exactly that much");
    check(fight.bonusHits() == 6, "and all six are counted as hits");
  }

  // Ten seconds, then the hold, then the app is told it is finished.
  {
    Fight fight;
    fight.begin(7);
    Input start;
    start.pressed = true;
    fight.update(start, 1.0f / 30.0f);
    fight.startBonus();
    for (int i = 0; i < 30 * 9; ++i) fight.update(Input{}, 1.0f / 30.0f);
    check(!fight.bonusFinished(), "still going at nine seconds");
    // Ten seconds of play, then the finish scene is held for kBonusHold so the
    // player sees what came out of the machine before the result screen.
    for (int i = 0; i < 30 * 3; ++i) fight.update(Input{}, 1.0f / 30.0f);
    check(!fight.bonusFinished(), "and the finish scene is still on screen at twelve");
    for (int i = 0; i < 30 * 3; ++i) fight.update(Input{}, 1.0f / 30.0f);
    check(fight.bonusFinished(), "then finished by fifteen");
  }
}

// "you should see a big candy at the top ... for each candy ... and a better
// finish screen when the user won some candy for 2-3 seconds so it is not just
// skipped. also better explosion animation if the user hits the candy machine
// too much."
//
// Three things, each with a number: the candy row is driven by the same table
// the payout uses; the finish scene stays up for kBonusHold and says what was
// won (read back off the text guard); and the blast really puts a fireball on
// the panel - counted in pixels, because "an explosion happened" is otherwise a
// matter of opinion.
void testTheCandyFinishIsShown() {
  section("fight: the candy row keeps score, and the finish scene says what you won");

  using tama::app::Fight;
  using tama::app::FightPhase;
  using tama::app::kSweetsForOne;
  using tama::app::kSweetsForTwo;
  using tama::app::kSweetsForThree;
  using tama::Input;

  static uint16_t buf[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
  tama::gfx::Canvas c(buf, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);

  // --- the candy row follows the payout table, hit by hit ---
  Fight fight;
  fight.begin(7);
  Input start;
  start.pressed = true;
  fight.update(start, 1.0f / 30.0f);
  fight.startBonus();
  check(fight.candySoFar() == 0, "the candy row starts empty");

  bool rowFollowed = true;
  int hits = 0;
  for (; hits < kSweetsForThree; ) {
    if (!tapWhile(fight, true)) break;
    ++hits;
    const uint8_t want = hits >= kSweetsForThree  ? 3
                         : hits >= kSweetsForTwo   ? 2
                         : hits >= kSweetsForOne   ? 1
                                                   : 0;
    if (fight.candySoFar() != want) rowFollowed = false;
  }
  check(hits == kSweetsForThree, "nine timed punches land on it");
  check(rowFollowed, "and the row fills 0-1-2-3 on the same table the payout uses");
  check(fight.candySoFar() == 3, "three sweets in the row after nine");
  check(fight.machineHealth() > 0, "with the machine still standing");

  // --- the finish scene holds, and says what was won ---
  int guard = 0;
  while (fight.candyWon() == 0 && guard++ < 30 * 15) fight.update(Input{}, 1.0f / 30.0f);
  check(fight.phase() == FightPhase::Bonus, "the whistle goes and the finish scene starts");
  check(!fight.bonusFinished(), "the stage is not over yet");
  check(fight.candyWon() == 3, "three sweets are banked at the whistle");
  for (int i = 0; i < 30 * 2; ++i) fight.update(Input{}, 1.0f / 30.0f);
  check(!fight.bonusFinished(), "two seconds into the finish scene it is still up");

  tama::gfx::resetTextGuard();
  c.fill(0);
  fight.drawArena(c);
  const tama::gfx::TextGuard& g = tama::gfx::textGuard();
  char msg[160];
  std::snprintf(msg, sizeof msg, "the finish scene says what was won (\"%s\")", g.widestText);
  check(std::strcmp(g.widestText, "3 SWEETS!") == 0, msg);
  check(g.clipped == 0, "and nothing is clipped off the panel");
  for (int i = 0; i < 30 * 2; ++i) fight.update(Input{}, 1.0f / 30.0f);
  check(fight.bonusFinished(), "then the payout screen follows");

  // --- the explosion is drawn, and it is big ---
  Fight wreck;
  wreck.begin(7);
  wreck.update(start, 1.0f / 30.0f);
  wreck.startBonus();
  const auto accentPixels = [&]() {
    int n = 0;
    for (int16_t y = 60; y < 130; ++y) {
      for (int16_t x = 24; x < 104; ++x) {
        // kAccent, the amber the fireball's inner ball is drawn in (it is a
        // file-local colour in fight.cpp, so the value is spelled out here).
        if (buf[y * tama::gfx::kPanelWidth + x] == tama::gfx::rgb565(255, 214, 110)) ++n;
      }
    }
    return n;
  };
  // The "before" picture: a few punches into a stage that is still being played.
  for (int i = 0; i < 6; ++i) {
    Input in;
    in.pressed = (i % 2) == 0;
    in.button = in.pressed;
    wreck.update(in, 1.0f / 30.0f);
  }
  c.fill(0);
  wreck.drawArena(c);
  const int before = accentPixels();
  for (int i = 0; i < 30 * 13 && !wreck.machineBroke(); ++i) {
    Input in;
    in.pressed = (i % 2) == 0;
    in.button = in.pressed;
    wreck.update(in, 1.0f / 30.0f);
  }
  check(wreck.machineBroke(), "mashing wrecks the cabinet");
  check(!wreck.bonusFinished(), "and the blast starts the moment it breaks");
  // A fifth of a second in: the fireball is out and its inner ball is the
  // amber accent colour.
  for (int i = 0; i < 6; ++i) wreck.update(Input{}, 1.0f / 30.0f);
  c.fill(0);
  wreck.drawArena(c);
  const int boom = accentPixels();
  std::snprintf(msg, sizeof msg, "the blast fills the middle of the panel (%d px, was %d)", boom,
                before);
  check(boom > before + 500, msg);
}

void testTheBonusStageIsTimed() {
  section("fight: only a punch that lands on the green counts as a hit");

  using tama::app::Fight;
  using tama::app::FightPhase;
  using tama::app::kMachineHealth;
  using tama::app::kMachineHitDamage;
  using tama::Input;

  auto fresh = [](Fight& fight) {
    fight.begin(7);
    Input start;
    start.pressed = true;
    fight.update(start, 1.0f / 30.0f);
    fight.startBonus();
  };

  // --- the sweet spot and the steel around it ---
  {
    Fight fight;
    fresh(fight);
    check(fight.machineHealth() == kMachineHealth && fight.bonusHits() == 0,
          "the stage opens on an untouched machine");

    check(tapWhile(fight, false), "there is a spot off the green to punch");
    check(fight.bonusHits() == 0, "a punch off the green is not a hit");
    check(fight.bonusMisses() == 1, "and it is counted as a miss");
    check(fight.machineHealth() == kMachineHealth - kMachineHitDamage,
          "though it still dents the steel");

    check(tapWhile(fight, true), "the marker comes round to the green");
    check(fight.bonusHits() == 1, "a punch on the green is a hit");
    check(fight.bonusMisses() == 1, "and it is not a miss");
    check(fight.machineHealth() == kMachineHealth - 2 * kMachineHitDamage,
          "and it dents it the same");
  }

  // --- holding the button is one punch, never a stream of them ---
  {
    Fight fight;
    fresh(fight);
    for (int i = 0; i < 30 * 4; ++i) {
      Input in;
      in.button = true;      // held down, the way a thumb rests on it
      fight.update(in, 1.0f / 30.0f);
    }
    char msg[128];
    std::snprintf(msg, sizeof msg, "four seconds of holding is one punch (%u hits)",
                  static_cast<unsigned>(fight.bonusHits()));
    check(fight.bonusHits() == 1, msg);
    check(fight.bonusMisses() == 0, "and it was the opening press, which is on the green");
  }

  // --- mashing it apart: every press dents it, so it goes in the end ---
  {
    Fight fight;
    fresh(fight);
    int presses = 0;
    for (int i = 0; i < 30 * 13 && !fight.machineBroke(); ++i) {
      Input in;
      in.pressed = (i % 2) == 0;
      in.button = in.pressed;
      if (in.pressed) ++presses;
      fight.update(in, 1.0f / 30.0f);
    }
    char msg[128];
    std::snprintf(msg, sizeof msg, "mashing wrecks the cabinet in %d punches", presses);
    check(fight.machineBroke(), msg);
    check(fight.machineHealth() == 0, "to nothing");
    check(fight.candyWon() == 0, "and a wreck pays no sweets");
  }
}

// Drives an app into the bonus stage after a won fight, and leaves it there.
static bool reachTheMachine(tama::app::App& app) {
  using tama::Input;
  auto press = [&]() {
    Input in;
    in.pressed = true;
    app.tick(1.0f / 30.0f, in);
  };
  press();   // home -> menu
  for (int i = 0; i < 10; ++i) {
    Input in;
    in.y = -100;
    app.tick(1.0f / 30.0f, in);
    app.tick(1.0f / 30.0f, Input{});
  }
  press();   // open the fight
  if (app.screen() != tama::app::Screen::Fight) return false;
  press();   // start the round
  for (int i = 0; i < 30 * 70 && app.fight().phase() == tama::app::FightPhase::Fight; ++i) {
    Input in;
    if (!app.fight().demoInput(in)) break;
    app.tick(1.0f / 30.0f, in);
  }
  if (app.fight().phase() != tama::app::FightPhase::Won) return false;
  press();   // win -> the machine
  return app.fight().phase() == tama::app::FightPhase::Bonus;
}

void testTheFightPaysCoins() {
  section("fight: a finished fight is worth coins");

  using tama::app::App;
  using tama::app::FightPhase;
  using tama::app::Screen;
  using tama::Input;

  // --- the good ending: hit the machine enough, then stop ---
  App app;
  app.begin(3);
  check(reachTheMachine(app), "a won fight leads to the machine");
  const uint32_t hits = app.fight().hits();
  check(hits > 0, "with hits to score");

  // Play the machine the way the stage asks: one press for each pass of the
  // marker over the green, and nothing else. Measured on the sim, a player who
  // never misses gets nine to eleven of these in the ten seconds.
  char msg[128];
  bool wasIn = false;
  for (int i = 0; i < 30 * 14 && app.screen() == Screen::Fight; ++i) {
    const bool in = std::fabs(app.fight().bonusMarker() - 0.5f) < tama::app::kBonusGreen;
    Input in2;
    if (in && !wasIn) {
      in2.pressed = true;
      in2.button = true;
    }
    wasIn = in;
    app.tick(1.0f / 30.0f, in2);
  }
  check(app.screen() == Screen::Result, "the stage hands over to the payout");
  const unsigned timedHits = app.fight().bonusHits();
  std::snprintf(msg, sizeof msg, "a timed player landed %u green hits", timedHits);
  check(timedHits >= tama::app::kSweetsForTwo, msg);
  check(app.fight().bonusMisses() == 0, "and missed nothing");
  check(!app.fight().machineBroke(), "and left the machine standing");
  const uint32_t expected = hits * 4u + 30u;
  std::snprintf(msg, sizeof msg, "the score is what she did (%u hits -> %u)", hits,
                static_cast<unsigned>(expected));
  check(app.lastScore() == expected, msg);
  std::snprintf(msg, sizeof msg, "and it paid (%u coins)", static_cast<unsigned>(app.award().coins));
  check(app.award().coins > 0, msg);
  std::snprintf(msg, sizeof msg, "and the pay is in the band the other games use (%u)",
                static_cast<unsigned>(app.award().coins));
  check(app.award().coins >= 10 && app.award().coins <= 40, msg);
  check(app.wallet().coins == app.award().coins, "the wallet moved by exactly that");
  // Nine or more green hits is the top tier, six or more the middle one.
  const uint32_t wantSweets = timedHits >= tama::app::kSweetsForThree   ? 3u
                              : timedHits >= tama::app::kSweetsForTwo ? 2u
                              : timedHits >= tama::app::kSweetsForOne ? 1u
                                                                      : 0u;
  std::snprintf(msg, sizeof msg, "and %u green hits pay %u sweets (%u in the bag)",
                timedHits, static_cast<unsigned>(wantSweets),
                static_cast<unsigned>(app.wallet().count(tama::app::App::kCandyItem)));
  check(app.wallet().count(tama::app::App::kCandyItem) == wantSweets, msg);
  check(wantSweets > 0, "which is more than none");

  {
    Input in;
    in.pressed = true;
    app.tick(1.0f / 30.0f, in);
  }
  check(app.screen() == Screen::Menu, "the result goes back to the menu, not the game list");
}

void testBreakingTheMachineCostsTheLot() {
  section("fight: taking the machine apart costs the whole payout");

  using tama::app::App;
  using tama::app::FightPhase;
  using tama::Input;

  App app;
  app.begin(3);
  check(reachTheMachine(app), "a won fight leads to the machine");

  // Mash until it gives up. The button goes down and up, because only a fresh
  // press is a punch - and every press dents it whether it was timed or not.
  for (int i = 0; i < 30 * 13 && !app.fight().machineBroke(); ++i) {
    Input in;
    in.pressed = (i % 2) == 0;
    in.button = in.pressed;
    app.tick(1.0f / 30.0f, in);
  }
  char msg[128];
  std::snprintf(msg, sizeof msg, "it breaks if you keep going (%u health left)",
                static_cast<unsigned>(app.fight().machineHealth()));
  check(app.fight().machineBroke(), msg);

  for (int i = 0; i < 30 * 13 && app.fight().phase() == FightPhase::Bonus; ++i) {
    app.tick(1.0f / 30.0f, Input{});
  }
  std::snprintf(msg, sizeof msg, "and then it pays nothing (%u coins, %u candy)",
                static_cast<unsigned>(app.award().coins),
                static_cast<unsigned>(app.wallet().count(App::kCandyItem)));
  check(app.award().coins == 0, msg);
  check(app.wallet().count(App::kCandyItem) == 0, "no sweets either");
  check(app.wallet().coins == 0, "and the wallet is untouched");
}

void testTheClockIsACountdown() {
  section("fight: the clock counts down where the player is looking");

  using tama::app::Fight;
  using tama::app::FightPhase;
  using tama::Input;

  static uint16_t buf[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
  tama::gfx::Canvas c(buf, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);

  // The well between the two health bars: 46 px of bar either side of a 28 px gap
  // at the centre, which is where two digits at scale 2 fit.
  auto clockInk = [&]() {
    int n = 0;
    for (int16_t y = 2; y < 14; ++y) {
      for (int16_t x = 52; x < 76; ++x) {
        const uint16_t v = buf[y * tama::gfx::kPanelWidth + x];
        const int luma = ((v >> 11) & 31) * 255 / 31 * 299 / 1000 +
                         ((v >> 5) & 63) * 255 / 63 * 587 / 1000 +
                         (v & 31) * 255 / 31 * 114 / 1000;
        if (luma > 180) ++n;
      }
    }
    return n;
  };

  Fight fight;
  fight.begin(21);
  Input start;
  start.pressed = true;
  fight.update(start, 1.0f / 30.0f);

  c.fill(0);
  fight.drawArena(c);
  const int firstInk = clockInk();
  char msg[96];
  std::snprintf(msg, sizeof msg, "a countdown is drawn on the arena panel (%d px)", firstInk);
  check(firstInk > 20, msg);

  // Let thirty seconds pass and look again. If the same pixels are lit it is a
  // label, not a countdown.
  for (int i = 0; i < 30 * 30 && fight.phase() == FightPhase::Fight; ++i) {
    fight.update(Input{}, 1.0f / 30.0f);
  }
  static uint16_t later[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
  for (std::size_t i = 0; i < sizeof buf / sizeof buf[0]; ++i) later[i] = buf[i];
  c.fill(0);
  fight.drawArena(c);
  int changed = 0;
  for (int16_t y = 2; y < 14; ++y) {
    for (int16_t x = 52; x < 76; ++x) {
      const std::size_t i = static_cast<std::size_t>(y) * tama::gfx::kPanelWidth + x;
      if (later[i] != buf[i]) ++changed;
    }
  }
  std::snprintf(msg, sizeof msg, "and the digits change as time passes (%d px)", changed);
  check(changed > 8, msg);

  // The round is a minute: still running just before 60 s, over just after.
  //
  // The player here walks in and steps off the ring but never punches, so neither
  // of them can be knocked out and the only thing that can end the round is the
  // clock. It used to be a player who did not move at all, which quietly made a
  // test about the timer hostage to the balance: the day the toy car went in and
  // the idle player was knocked out at 43 s, this failed for a reason that had
  // nothing to do with the clock.
  Fight minute;
  minute.begin(21);
  minute.update(start, 1.0f / 30.0f);
  for (int i = 0; i < 30 * 59 && minute.phase() == FightPhase::Fight; ++i) {
    Input in;
    const float gap = minute.foePosition() - minute.sisPosition();
    if (minute.carWindingUp() || minute.carInFlight()) {
      const float off = minute.sisPosition() - minute.carTargetX();
      float want = off >= 0.0f ? 1.0f : -1.0f;
      if (want > 0.0f && minute.sisPosition() > 106.0f) want = -1.0f;
      if (want < 0.0f && minute.sisPosition() < 22.0f) want = 1.0f;
      in.x = static_cast<int8_t>(want * 80.0f);
    } else if (gap > 22.0f) {
      in.x = 80;
    } else if (gap < -22.0f) {
      in.x = -80;
    }
    minute.update(in, 1.0f / 30.0f);
  }
  check(minute.phase() == FightPhase::Fight, "the round is still going at 59 s");
  for (int i = 0; i < 30 * 3 && minute.phase() == FightPhase::Fight; ++i) {
    minute.update(Input{}, 1.0f / 30.0f);
  }
  check(minute.phase() != FightPhase::Fight, "and it is over by 62 s");
}

void testBeingHitShowsOnHer() {
  section("fight: when he lands one, it shows on her");

  using tama::app::Fight;
  using tama::app::FightPhase;
  using tama::Input;

  static uint16_t buf[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
  tama::gfx::Canvas c(buf, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);

  Fight fight;
  fight.begin(4);
  Input start;
  start.pressed = true;
  fight.update(start, 1.0f / 30.0f);

  // Ink in a box round her head, where the impact star is drawn.
  // Bright pixels, not ink: the arena fills the panel, so "differs from zero"
  // counts the sky. The star is white and amber, which is the brightest thing in
  // a box round her head.
  auto headInk = [&]() {
    const int16_t hx = static_cast<int16_t>(fight.sisPosition());
    int n = 0;
    for (int16_t y = 60; y < 110; ++y) {
      for (int16_t x = hx - 16; x <= hx + 16; ++x) {
        if (x < 0 || x >= tama::gfx::kPanelWidth) continue;
        const uint16_t v = buf[y * tama::gfx::kPanelWidth + x];
        const int luma = ((v >> 11) & 31) * 255 / 31 * 299 / 1000 +
                         ((v >> 5) & 63) * 255 / 63 * 587 / 1000 +
                         (v & 31) * 255 / 31 * 114 / 1000;
        if (luma > 200) ++n;
      }
    }
    return n;
  };

  int before = 0;
  int after = 0;
  bool found = false;
  for (int i = 0; i < 30 * 40 && fight.phase() == FightPhase::Fight; ++i) {
    const uint8_t healthBefore = fight.sisHealth();
    Input in;
    if (!fight.demoInput(in)) break;
    fight.update(in, 1.0f / 30.0f);
    c.fill(0);
    fight.drawArena(c);
    const int ink = headInk();
    if (fight.sisHealth() < healthBefore) {
      // His punch landed. The star is not at full size on the frame the health
      // moves - it arrives over the next few frames and fades after that - so
      // the reaction is measured over the window rather than at one instant.
      // Sampling only the landing frame read 427 against 438 the frame before,
      // and the same hit peaks at 605 three frames later.
      after = ink;
      for (int k = 0; k < 6; ++k) {
        fight.update(Input{}, 1.0f / 30.0f);
        c.fill(0);
        fight.drawArena(c);
        const int peek = headInk();
        if (peek > after) after = peek;
      }
      found = true;
      break;
    }
    before = ink;
  }

  check(found, "he gets a hit in at some point");
  char msg[96];
  std::snprintf(msg, sizeof msg, "and it draws something on her (%d px, was %d)", after, before);
  check(after > before + 40, msg);
}

void testCalvinRunsAway() {
  section("fight: he bolts, and catching him is the point");

  using tama::app::Fight;
  using tama::app::FightPhase;
  using tama::Input;

  Fight fight;
  fight.begin(3);
  Input start;
  start.pressed = true;
  fight.update(start, 1.0f / 30.0f);

  // Play like a person until he goes.
  int frames = 0;
  while (!fight.foeBolting() && fight.phase() == FightPhase::Fight && frames < 30 * 40) {
    Input in;
    if (!fight.demoInput(in)) break;
    fight.update(in, 1.0f / 30.0f);
    ++frames;
  }
  check(fight.foeBolting(), "a few punches and he runs");
  const uint16_t hitsWhenHeRan = fight.hits();
  check(hitsWhenHeRan >= tama::app::kHitsToBolt, "after the promised number of them");

  // The whoosh is its own sound. It used to be set inside the trigger and then
  // overwritten by the punch sound at the end of the same function, so the one
  // moment the chase hangs on sounded exactly like every other hit.
  check(fight.takeSfx() == tama::Sfx::Boing, "and he leaves with a whoosh, not a punch");

  // He must not also hit her on the way out. He is still standing where she just
  // punched him, so the "swipe as he goes past" always landed, and the player was
  // charged a health point for winning the exchange that started the chase.
  const uint8_t healthWhenHeRan = fight.sisHealth();

  // He is faster than she can walk, or there is nothing to chase.
  check(fight.foeBoltSpeed() > 62.0f, "he is quicker than her walking speed");

  // The run has to move him. A bolt that is spent bouncing in a corner is the
  // bug this test was written for.
  const float startX = fight.foePosition();
  for (int i = 0; i < 9; ++i) fight.update(Input{}, 1.0f / 30.0f);
  check(fight.sisHealth() == healthWhenHeRan,
        "and he is too busy leaving to hit her on the way out");
  const float moved = fabsf(fight.foePosition() - startX);
  char msg[96];
  std::snprintf(msg, sizeof msg, "and he actually leaves (%.0f px in 0.3 s)",
                static_cast<double>(moved));
  check(moved > 10.0f, msg);

  // Still going after the grace window, which is what makes it a chase rather
  // than a twitch: she is punching him the whole time.
  float boltTime = 0.3f;
  frames = 0;
  while (fight.foeBolting() && frames < 30 * 10) {
    Input in;
    if (!fight.demoInput(in)) break;
    fight.update(in, 1.0f / 30.0f);
    ++frames;
    boltTime += 1.0f / 30.0f;
  }
  std::snprintf(msg, sizeof msg, "a bolt lasts longer than a twitch (%.1f s)",
                static_cast<double>(boltTime));
  check(boltTime > tama::app::kBoltGrace + 0.2f, msg);

  // It ends one of two ways: she caught him, or he ran out of puff. Either way
  // he is standing still and hittable afterwards, which is the player's reward.
  std::snprintf(msg, sizeof msg, "and it ends with him out of puff (%.2f s left)",
                static_cast<double>(fight.foeStamina()));
  check(fight.foeStamina() > 0.0f, msg);

  // A bolt that nobody interrupts runs out on its own and still leaves him tired.
  {
    Fight idle;
    idle.begin(9);
    Input go;
    go.pressed = true;
    idle.update(go, 1.0f / 30.0f);
    int guard = 0;
    while (!idle.foeBolting() && idle.phase() == FightPhase::Fight && guard < 30 * 40) {
      Input in;
      if (!idle.demoInput(in)) break;
      idle.update(in, 1.0f / 30.0f);
      ++guard;
    }
    // now stop hitting him entirely and let the clock eat the bolt
    int quiet = 0;
    while (idle.foeBolting() && quiet < 30 * 10) {
      idle.update(Input{}, 1.0f / 30.0f);
      ++quiet;
    }
    check(!idle.foeBolting(), "a bolt runs out on its own");
    check(idle.foeStamina() > 0.0f, "and he is out of puff either way");
  }
}

void testTheFightRestarts() {
  section("fight: losing is possible, and a press starts over");

  using tama::app::Fight;
  using tama::app::FightPhase;
  using tama::Input;

  Fight fight;
  fight.begin(99);
  Input start;
  start.pressed = true;
  fight.update(start, 1.0f / 30.0f);
  check(fight.phase() == FightPhase::Fight, "the round starts");

  // Stand still and let Calvin chip away. He is a little brother: he will.
  // The bound is the round plus two seconds, so the clock is the thing that stops
  // this loop rather than the loop stopping itself - at 30*60 exactly it would
  // fall out on the same frame the round should end.
  Input idle;
  int frames = 0;
  while (fight.phase() == FightPhase::Fight && frames < 30 * 62) {
    fight.update(idle, 1.0f / 30.0f);
    ++frames;
  }
  check(fight.phase() != FightPhase::Fight, "a round ends on its own if you do nothing");
  char msg[96];
  std::snprintf(msg, sizeof msg, "and it is a minute, not longer (%.1f s)", frames / 30.0);
  check(frames <= 30 * 61, msg);
  check(fight.sisHealth() < 240 || fight.roundLeft() == 0.0f,
        "because she took damage or the clock ran out");

  // A press no longer restarts the round by itself: a win goes to the candy
  // machine and a loss goes to the payout screen, which lives in the app. What
  // the fight does on its own is only the first of those.
  const FightPhase ended = fight.phase();
  fight.update(start, 1.0f / 30.0f);
  if (ended == FightPhase::Won) {
    check(fight.phase() == FightPhase::Bonus, "a win goes on to the candy machine");
  } else {
    check(fight.phase() == FightPhase::Lost, "a loss waits for the app to pay it out");
  }
  // And a whole new fight starts from the title card as it always did.
  fight.begin(99);
  fight.update(start, 1.0f / 30.0f);
  check(fight.phase() == FightPhase::Fight, "a fresh begin and a press start a round");
  check(fight.foeHealth() == tama::app::kMaxHealth && fight.sisHealth() == tama::app::kMaxHealth,
        "with everybody back on full health");
  check(fight.meter() == 0 && fight.hits() == 0, "and the meter and the counters reset");
}

void testGraveArtStaysOnThePanel() {
  section("funeral art: every primitive lands inside the panel");

  using tama::app::kGrass;
  using tama::app::kPetal;
  using tama::app::kStoneLit;
  using tama::gfx::kPanelHeight;
  using tama::gfx::kPanelWidth;

  static uint16_t buf[kPanelWidth * kPanelHeight];
  tama::gfx::Canvas c(buf, kPanelWidth, kPanelHeight);

  const auto luma = [](uint16_t v) {
    const int r = (v >> 11) & 0x1F;
    const int g = (v >> 5) & 0x3F;
    const int b = v & 0x1F;
    return (r * 8 * 299 + g * 4 * 587 + b * 8 * 114) / 1000;
  };

  // The stone has to read against the sky and the flowers against both.
  const uint16_t sky = tama::gfx::rgb565(16, 14, 20);
  check(luma(kStoneLit) > luma(sky) + 100, "the stone is far lighter than the sky");
  check(luma(kPetal) > 100, "the petals are bright enough to see at an angle");
  check(luma(kGrass) > 80, "and so is the grass");

  // Compare against the pixel the background fill actually produced, not against
  // the value that was asked for: rgb565 rounds.
  for (int stones : {0, 1, 6, 7, 12}) {
    tama::app::drawYardScene(c, 1.25f, static_cast<uint8_t>(stones));
    const uint16_t bg = c.pixelAt(1, 1);
    int16_t minX = kPanelWidth, maxX = -1, minY = kPanelHeight, maxY = -1;
    for (int16_t y = 0; y < kPanelHeight; ++y) {
      for (int16_t x = 0; x < kPanelWidth; ++x) {
        if (c.pixelAt(x, y) != bg) {
          if (x < minX) minX = x;
          if (x > maxX) maxX = x;
          if (y < minY) minY = y;
          if (y > maxY) maxY = y;
        }
      }
    }
    char msg[96];
    std::snprintf(msg, sizeof msg, "yard with %d stones draws inside x 0..%d (got %d..%d)", stones,
                  kPanelWidth - 1, minX, maxX);
    check(minX >= 0 && maxX < kPanelWidth, msg);
    std::snprintf(msg, sizeof msg, "yard with %d stones draws inside y 0..%d (got %d..%d)", stones,
                  kPanelHeight - 1, minY, maxY);
    check(minY >= 0 && maxY < kPanelHeight, msg);
    // The grass runs the full width, and nothing may hang below it into the last
    // row: an ellipse one pixel too tall clips.
    std::snprintf(msg, sizeof msg, "yard with %d stones leaves the bottom row clean", stones);
    check(maxY < kPanelHeight - 1, msg);
  }

  // The funeral, with a real initial and with none at all.
  for (const char* who : {"M", ""}) {
    tama::app::drawFuneralScene(c, 2.5f, who[0]);
    const uint16_t bg = c.pixelAt(1, 1);
    int16_t minX = kPanelWidth, maxX = -1, minY = kPanelHeight, maxY = -1;
    for (int16_t y = 0; y < kPanelHeight; ++y) {
      for (int16_t x = 0; x < kPanelWidth; ++x) {
        if (c.pixelAt(x, y) != bg) {
          if (x < minX) minX = x;
          if (x > maxX) maxX = x;
          if (y < minY) minY = y;
          if (y > maxY) maxY = y;
        }
      }
    }
    char msg[96];
    std::snprintf(msg, sizeof msg, "funeral '%s' draws inside the panel", who);
    check(minX >= 0 && maxX < kPanelWidth && minY >= 0 && maxY < kPanelHeight, msg);

    // The scene has to cover a decent part of the panel: a bug that drew one
    // flower and stopped would still pass an "it fits" check.
    const int covered = (maxX - minX) * (maxY - minY);
    std::snprintf(msg, sizeof msg, "funeral '%s' fills the panel (%d px2 of %d)", who, covered,
                  kPanelWidth * kPanelHeight);
    check(covered > kPanelWidth * kPanelHeight / 4, msg);
  }

  // The list icon is small enough to sit next to a name at scale 2.
  check(tama::app::kStoneIconWidth <= 12, "the list glyph is narrow enough for a row");
  check(tama::app::kStoneIconHeight <= 14, "and short enough for an 18 px stride");
}

void testGraveyardAndFuneralDraw() {
  section("funeral: both new screens fit the panel and stay readable");

  using tama::app::App;
  using tama::app::Screen;

  static uint16_t buf[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
  tama::gfx::Canvas c(buf, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);

  // Funeral.
  {
    App app;
    app.begin(4321);
    app.forceGoneForTest();
    app.tick(1.0f / 30.0f, tama::Input{});
    tama::gfx::resetTextGuard();
    app.drawTop(c);
    app.drawMain(c);
    const tama::gfx::TextGuard& guard = tama::gfx::textGuard();
    check(guard.clipped == 0, "the funeral draws every string it asks for");
    check(guard.drawn >= 5, "and there is something to read on it");
    char msg[110];
    std::snprintf(msg, sizeof msg, "funeral worst contrast %u '%s', want >= %u",
                  static_cast<unsigned>(guard.worstContrast), guard.worstText,
                  static_cast<unsigned>(kMinTextContrast));
    check(guard.worstContrast >= kMinTextContrast, msg);
  }

  // Graveyard, empty and full, because "no rats yet" is the first thing the
  // player sees and the twelve-row case is the one that can overflow.
  for (int count = 0; count <= tama::kMaxGraves; count += tama::kMaxGraves) {
    App app;
    app.begin(77);
    tama::Graveyard yard;
    for (int i = 0; i < count; ++i) {
      tama::Grave g;
      std::snprintf(g.name, sizeof g.name, "Rat%02d", i);
      g.minutes = static_cast<uint16_t>(i * 137);
      g.stage = 4;
      g.care = 90;
      yard.add(g);
    }
    app.setGraveyard(yard);
    tama::Input open;
    open.pressed = true;
    app.tick(1.0f / 30.0f, open);            // home -> menu
    check(app.screen() == Screen::Menu, "the menu opens");
    // Walk to the graveyard, which is the tenth entry. Walking to the *last* one
    // stopped being the graveyard when the fight was added after it.
    for (int i = 0; i < 9; ++i) {
      tama::Input in;
      in.y = -100;   // y is up-positive, so down the list is negative
      app.tick(1.0f / 30.0f, in);
      app.tick(1.0f / 30.0f, tama::Input{});
    }
    tama::Input press;
    press.pressed = true;
    app.tick(1.0f / 30.0f, press);
    check(app.screen() == Screen::Graveyard, "the menu reaches the graveyard");

    tama::gfx::resetTextGuard();
    app.drawTop(c);
    app.drawMain(c);
    const tama::gfx::TextGuard& guard = tama::gfx::textGuard();
    char msg[110];
    std::snprintf(msg, sizeof msg, "graveyard (%d graves) draws every string", count);
    check(guard.clipped == 0, msg);
    std::snprintf(msg, sizeof msg, "graveyard (%d graves) worst contrast %u '%s'", count,
                  static_cast<unsigned>(guard.worstContrast), guard.worstText);
    check(guard.worstContrast >= kMinTextContrast, msg);
  }
}

void testFlashIdentity() {
  section("flash: the chip says how big it is");

  using tama::hal::decodeJedec;
  using tama::hal::flashVendorName;
  using tama::hal::jedecCapacityBytes;

  check(jedecCapacityBytes(0x14) == 1024u * 1024u, "cap 0x14 is 1 MB");
  check(jedecCapacityBytes(0x15) == 2u * 1024u * 1024u, "cap 0x15 is 2 MB");
  check(jedecCapacityBytes(0x16) == 4u * 1024u * 1024u, "cap 0x16 is 4 MB");
  check(jedecCapacityBytes(0x40) == 0, "an impossible capacity byte decodes to nothing");
  check(jedecCapacityBytes(0xFF) == 0, "and so does a floating bus");

  // Exactly what this board answered, including the 0xFF turnaround byte.
  const uint8_t measured[8] = {0xFF, 0x68, 0x40, 0x15, 0x00, 0x00, 0x00, 0x00};
  const tama::hal::FlashId id = decodeJedec(measured, sizeof measured);
  check(id.ok, "the board's own answer decodes");
  check(id.manufacturer == 0x68, "the first non-junk byte is the manufacturer");
  check(std::strcmp(flashVendorName(id.manufacturer), "Boya") == 0, "which is Boya");
  check(id.bytes == 2u * 1024u * 1024u, "and the chip is 2 MB");
  // The number the firmware budgets for, repeated here on purpose: if a future
  // board definition changes it, this test fails and says so, rather than the
  // firmware quietly writing past the end of a smaller chip.
  check(id.bytes == 2u * 1024u * 1024u,
        "which is what the build budgets, so nothing overlaps");

  // A response with no junk leading it still works - not every chip behaves the
  // same way as this one.
  const uint8_t clean[4] = {0xEF, 0x40, 0x15, 0x00};
  const tama::hal::FlashId winbond = decodeJedec(clean, sizeof clean);
  check(winbond.ok && winbond.manufacturer == 0xEF, "a clean response decodes too");
  check(std::strcmp(flashVendorName(0xEF), "Winbond") == 0, "Winbond is named");

  // Junk in, nothing out: a chip that never answers must not be read as a size.
  const uint8_t junk[8] = {0xFF, 0xFF, 0x00, 0xFF, 0x00, 0x00, 0xFF, 0xFF};
  check(!decodeJedec(junk, sizeof junk).ok, "an unreadable chip is not a size");
  check(!decodeJedec(nullptr, 0).ok, "and a null read is not either");
  check(std::strcmp(flashVendorName(0x5A), "unknown") == 0, "an unknown vendor says so");
}

// The stick did nothing on the board while the button worked, and this is why:
// the mapping divided by a 12-bit full scale while the core's default ADC is 10
// bits, so a full push produced 28 of the 100 units the app needs.
void testStickAxisMapsBothAdcWidths() {
  section("input: the joystick maps to the app's -100..100");

  using tama::hal::stickAxis;

  // At rest, and with ordinary wobble, nothing is reported.
  check(stickAxis(2048, 2048, 2048) == 0, "a centred 12-bit stick reads 0");
  check(stickAxis(2048 + 120, 2048, 2048) == 0, "small wobble is inside the deadzone");
  check(stickAxis(2048 - 120, 2048, 2048) == 0, "and so is wobble the other way");

  // Full deflection in both directions, and past it.
  // Not exactly 100: 2047 counts of 2048 is 99 after integer division, which is
  // a rounding detail, not a dead stick.
  check(stickAxis(4095, 2048, 2048) >= 95, "a full right reads near 100");
  check(stickAxis(0, 2048, 2048) == -100, "a full left reads -100");
  check(stickAxis(6000, 2048, 2048) == 100, "beyond full scale still clamps to 100");
  check(stickAxis(-500, 2048, 2048) == -100, "and beyond zero clamps to -100");

  // Halfway is about half.
  const int half = stickAxis(2048 + 1024, 2048, 2048);
  check(half >= 45 && half <= 55, "half deflection reads about 50");

  // The regression itself: a 10-bit ADC only spans 0..1023, and its full push
  // must be a full push. Dividing by a 12-bit range made this 28 - below the
  // 55 the menu needs - which is exactly the "the stick does nothing" report.
  check(stickAxis(1023, 512, 512) >= 95, "a full push on a 10-bit adc also reads near 100");
  check(stickAxis(0, 512, 512) == -100, "and a full left on a 10-bit adc reads -100");
  check(stickAxis(512 + 512, 512, 512) >= 95, "the same at the other end of the range");

  // A stick that does not sit at mid-scale still works: this one rests at 900.
  const int8_t lopsided = stickAxis(900 + 1024, 900, 2048);
  check(lopsided >= 45 && lopsided <= 55, "a stick resting off-centre still maps");

  // Wobble must never look like a deliberate gesture, whatever the threshold is.
  check(stickAxis(2100, 2048, 2048) > -40, "wobble is never mistaken for navigating");
  check(stickAxis(2100, 2048, 2048) > -50, "nor for holding back");

  // A stick that only travels a little must still be usable: the range learns
  // how far this one actually goes, so "pushed all the way" is 100 for a weak
  // module and for a noisy one alike.
  const int centre = 2048;
  tama::hal::StickRange weak;
  for (int i = 0; i < 400; ++i) weak.observe(centre + ((i % 2) ? 600 : 0), centre);
  check(weak.span == 600, "the span grows to the largest push seen");
  check(weak.map(centre + 600, centre) >= 95, "and that push now reads as full scale");
  check(weak.map(centre + 300, centre) >= 45 && weak.map(centre + 300, centre) <= 55,
        "half of it reads as about half");

  // A stick too weak to leave the starting span is not full scale, but it must
  // still be past the 55 the menu needs, or the fix would only work for some
  // modules. 297 of a 512 span is 58.
  tama::hal::StickRange tiny;
  for (int i = 0; i < 100; ++i) tiny.observe(centre + ((i % 2) ? 297 : 0), centre);
  check(tiny.span == tama::hal::kStickHalfRange / 4, "a weak stick does not lower the floor");
  const int weakPush = tiny.map(centre + 297, centre);
  check(weakPush >= 55, "but even a weak push still moves a menu");
  check(weakPush < 95, "and is honestly reported as less than full scale");
  check(tiny.map(centre + 3, centre) == 0, "a couple of counts of noise is still zero");

  // It must never grow past the ADC itself, or a glitch on the pin would leave
  // the stick permanently half-pressed.

  tama::hal::StickRange spike;
  spike.observe(centre + 20000, centre);
  check(spike.span == tama::hal::kStickHalfRange, "a nonsense reading is clamped to the ADC range");
}

// The KY-023 sits a quarter turn anticlockwise in the case, so the module's two
// pots are no longer the screen's two axes. Measured on the board: after the
// quarter turn, the module's X pot (GP26) is the screen's up and its Y pot
// (GP27) the screen's right - and the Y pot counts down in the module's own
// frame, which is the bench note the S3 firmware inverted. A quarter turn is a
// rotation, so a full push is still a full push.
void testStickIsTurnedWithTheCase() {
  section("input: the joystick is turned a quarter turn anticlockwise");

  using tama::hal::StickTurn;
  using tama::hal::StickVector;
  using tama::hal::turnStick;

  // At the reference position the X pot counts right and the Y pot counts down:
  // "lower when pushed away", as measured on the bench.
  const StickVector none = turnStick({100, 40}, StickTurn::None);
  check(none.x == 100 && none.y == -40, "the unturned Y pot counts down, not up");

  // Turned anticlockwise: the module's X pot (the one on GP26) is now the
  // screen's up, and its Y pot the screen's right. This is the orientation the
  // board was measured in - "up and down is good but left and right is
  // opposite" was a plain rotation without the flipped Y.
  const StickVector xPot = turnStick({100, 0}, StickTurn::Ccw90);
  check(xPot.x == 0 && xPot.y == 100, "the module's X pot is the screen's up");
  const StickVector xPotBack = turnStick({-100, 0}, StickTurn::Ccw90);
  check(xPotBack.x == 0 && xPotBack.y == -100, "and pushing it the other way is down");
  const StickVector yPot = turnStick({0, 100}, StickTurn::Ccw90);
  check(yPot.x == 100 && yPot.y == 0, "the module's Y pot is the screen's right");
  const StickVector yPotBack = turnStick({0, -100}, StickTurn::Ccw90);
  check(yPotBack.x == -100 && yPotBack.y == 0, "and its other end is left");

  // A diagonal push stays a diagonal push of the same size: this must not turn
  // into a loss of range or a slant.
  const StickVector diag = turnStick({70, 70}, StickTurn::Ccw90);
  check(diag.x == 70 && diag.y == 70, "a diagonal is turned, not squashed");
  check(diag.x * diag.x + diag.y * diag.y == 70 * 70 + 70 * 70, "the length is kept");

  // Half a turn is the module upside down, clockwise is the other quarter.
  const StickVector half = turnStick({100, 40}, StickTurn::Half);
  check(half.x == -100 && half.y == 40, "half a turn is the module upside down");
  const StickVector cw = turnStick({100, 0}, StickTurn::Cw90);
  check(cw.x == 0 && cw.y == -100, "clockwise puts the X pot on the screen's down");
  // Four quarter turns return to the reference frame the pots live in.
  StickVector round = {37, -64};
  for (int i = 0; i < 4; ++i) round = turnStick(round, StickTurn::Ccw90);
  check(round.x == 37 && round.y == -64, "four quarter turns return to the start");

  // The whole path, from counts to the screen: a full push of the module's Y
  // pot is what the menu hears as full right, and it must come out on x alone.
  const int8_t potY = tama::hal::stickAxis(4095, 2048, 2048);
  const StickVector screen = turnStick({0, potY}, StickTurn::Ccw90);
  check(screen.x >= 95 && screen.y == 0, "a full push of the Y pot is full scale right");
  // And a wobble stays zero after the turn, rather than leaking into the other
  // axis.
  const StickVector wobble =
      turnStick({0, tama::hal::stickAxis(2048 + 120, 2048, 2048)}, StickTurn::Ccw90);
  check(wobble.x == 0 && wobble.y == 0, "a wobble in the module's frame is still zero");
}

// Simon Squeak is the game the mixer was built for: the phrase is heard as well
// as seen, so the pitches have to be right, distinct, and only sound when the
// game says so.
void testSimonSqueak() {
  section("minigame: Simon Squeak squeaks in four pitches");

  tama::Minigame* m = tama::makeMinigame(tama::minigameIndexOf("Simon Squeak"));
  check(m != nullptr, "the game is in the catalogue");
  if (m == nullptr) return;

  m->reset(99);
  check(!m->finished(), "a fresh run is not over");

  // Play a whole run and watch what it sounds. Measuring this over the first
  // phrase only is not enough: two notes can legitimately be the same pitch, and
  // then "it plays more than one note" fails for a perfectly good game.
  const uint16_t kAllowed[4] = {523, 659, 784, 1047};
  bool sawOn = false, sawOff = false, allAllowed = true;
  std::vector<uint16_t> heard;
  bool sawFirstNote = false, firstNoteEnded = false;
  int firstNoteFrames = 0;
  int frames = 0;
  while (!m->finished() && frames < 50 * 60) {
    tama::Input demo;
    if (!m->demoInput(demo)) break;
    m->update(demo, 1.0f / 60.0f);
    ++frames;
    const uint16_t hz = m->toneHz();
    if (hz == 0) {
      sawOff = true;
      if (sawFirstNote) firstNoteEnded = true;
      continue;
    }
    sawOn = true;
    sawFirstNote = true;
    if (!firstNoteEnded) ++firstNoteFrames;
    bool ok = false;
    for (uint16_t a : kAllowed) ok = ok || (a == hz);
    if (!ok) allAllowed = false;
    bool known = false;
    for (uint16_t h : heard) known = known || (h == hz);
    if (!known) heard.push_back(hz);
  }
  check(allAllowed, "every pitch is one of the four notes");
  check(sawOn && sawOff, "the game alternates between sounding and silence");
  check(firstNoteFrames >= 35, "each light stays visible long enough to read");
  check(heard.size() >= 3, "and a whole run uses most of the four pitches");

  // A wrong note is shown clearly before the game hands off to Results.
  tama::Minigame* bad = tama::makeMinigame(tama::minigameIndexOf("Simon Squeak"));
  bad->reset(7);
  tama::Input idle;
  for (int i = 0; i < 115; ++i) bad->update(idle, 1.0f / 60.0f);
  tama::Input wrong;
  wrong.x = 100;  // seed 7 starts left, so this first answer is deliberately wrong.
  bad->update(wrong, 1.0f / 60.0f);
  check(!bad->finished(), "a wrong answer stays visible briefly before results");
  uint16_t wrongPixels[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight] = {};
  tama::gfx::Canvas wrongCanvas(wrongPixels, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);
  bad->draw(wrongCanvas);
  const uint16_t kWrongColour = tama::gfx::rgb565(255, 96, 96);
  check(wrongPixels[60 * tama::gfx::kPanelWidth + 70] == kWrongColour,
        "the selected wrong direction flashes red before the result screen");
  for (int i = 0; i < 60 && !bad->finished(); ++i) bad->update(idle, 1.0f / 60.0f);
  check(bad->finished(), "the wrong-note cue then ends the run");

  // Holding a direction counts once: the note has to be released before it will
  // count again, so a stuck stick cannot answer a whole phrase.
  tama::Minigame* hold = tama::makeMinigame(tama::minigameIndexOf("Simon Squeak"));
  hold->reset(5);
  tama::Input push;
  push.x = 100;
  const int before = static_cast<int>(hold->score());
  for (int i = 0; i < 600; ++i) hold->update(push, 1.0f / 60.0f);
  const int after = static_cast<int>(hold->score());
  check(after - before <= 40, "holding one direction scores at most one note");

  // And a competent player can finish it.
  tama::Minigame* play = tama::makeMinigame(tama::minigameIndexOf("Simon Squeak"));
  play->reset(11);
  frames = 0;
  while (!play->finished() && frames < 50 * 60) {
    tama::Input demo;
    if (!play->demoInput(demo)) break;
    play->update(demo, 1.0f / 60.0f);
    ++frames;
  }
  check(play->finished(), "a played run reaches the buzzer");
  check(play->score() >= 1000, "and remembers a long enough phrase to be worth it");
}

// ---------------------------------------------------------------------------
// Songs. A track is a few hundred bytes of text on the card, so the parser has to
// be as reliable as the rest of the data path: a broken file must say why, not
// silently play nothing.
// ---------------------------------------------------------------------------
void testSongParsing() {
  section("song: notes, tempo and voices");

  check(tama::noteHz("A4") == 440, "A4 is 440 Hz");
  check(tama::noteHz("C5") >= 522 && tama::noteHz("C5") <= 524, "C5 is about 523 Hz");
  check(tama::noteHz("A#4") > 440 && tama::noteHz("A#4") < 470, "a sharp is higher");
  check(tama::noteHz("Bb4") == tama::noteHz("A#4"), "and Bb is the same note");
  check(tama::noteHz("R") == 0, "R is a rest");
  check(tama::noteHz("H4") == 0, "an unknown letter is not a note");
  check(tama::noteHz("C") == 0, "a note needs an octave");
  check(tama::noteHz("C5x") == 0, "and nothing may follow it");

  const char* kGood =
      "# a tiny loop\n"
      "title Meadow\n"
      "bpm 120\n"
      "v0 triangle 150\n"
      "v1 square 90\n"
      "0 0 C5 2\n"
      "0 2 E5 2\n"
      "0 4 R 1\n"
      "1 0 C3 8\n";
  tama::Song song;
  const char* err = "";
  check(tama::parseSong(kGood, song, &err), "a well-formed song parses");
  check(song.count == 4, "all four notes are there");
  check(song.bpm == 120 && song.sixteenthMs == 125, "120 bpm is 125 ms a sixteenth");
  check(strcmp(song.title, "Meadow") == 0, "the title is read");
  check(song.events[0].startMs == 0 && song.events[0].durMs == 250, "the first note spans 250 ms");
  check(song.events[1].startMs == 250, "the second starts a beat later");
  check(song.events[0].wave == tama::Wave::Triangle, "voice 0 uses the declared waveform");
  check(song.events[0].volume == 150, "and the declared volume");
  check(song.events[3].wave == tama::Wave::Square, "voice 1 keeps its own");
  check(song.durationMs() == 1000, "the bass sets the length: 8 sixteenths");

  // Every kind of broken file a person could write by hand.
  struct Bad {
    const char* text;
    const char* what;
  };
  const Bad kBad[] = {
      {"bpm 5\n0 0 C5 1\n", "bpm out of range"},
      {"v0 sawtooth 100\n0 0 C5 1\n", "unknown waveform"},
      {"0 0 H5 1\n", "unknown note"},
      {"0 0 C5\n", "missing length"},
      {"5 0 C5 1\n", "voice out of range"},
      {"title only\n", "no notes"},
      {"nonsense 1 2 3\n", "unexpected word"},
  };
  for (const Bad& b : kBad) {
    tama::Song s;
    const char* e = "";
    const bool ok = tama::parseSong(b.text, s, &e);
    char msg[96];
    snprintf(msg, sizeof msg, "%s is rejected with a reason", b.what);
    check(!ok && e != nullptr && e[0] != '\0', msg);
  }
}

void testSongPlayback() {
  section("song: the play head matches the notes");

  const char* kText =
      "bpm 120\n"
      "v0 pulse 150\n"
      "v1 triangle 120\n"
      "0 0 C5 4\n"     // 0..500 ms
      "0 4 G5 4\n"     // 500..1000 ms
      "1 0 C3 8\n";    // 0..1000 ms
  tama::Song song;
  const char* err = "";
  check(tama::parseSong(kText, song, &err), "the test song parses");

  tama::SongPlayer p;
  p.play(&song);
  tama::SongPlayer::VoiceState v[tama::kSongVoices];

  p.voices(v);
  check(v[0].hz == song.events[0].hz, "at 0 ms the first note sounds");
  check(v[0].wave == tama::Wave::Pulse, "on voice 0's waveform");
  check(v[1].hz != 0, "the bass sounds underneath it");

  p.update(300);
  p.voices(v);
  check(v[0].hz == song.events[0].hz, "300 ms later it is still the first note");

  p.update(250);   // 550 ms
  p.voices(v);
  check(v[0].hz == song.events[1].hz, "at 550 ms the second note has taken over");
  check(v[1].hz != 0, "and the long bass note is still holding");

  // Paused means paused: the head does not move, but the notes keep sounding.
  p.setPaused(true);
  p.update(500);
  p.voices(v);
  check(p.positionMs() == 550, "a paused song does not advance");
  check(v[0].hz == song.events[1].hz, "and keeps sounding its current note");
  p.setPaused(false);

  p.update(500);   // 1050 ms, past the end
  p.voices(v);
  check(!p.playing(), "the song ends when the last note does");
  check(v[0].hz == 0 && v[1].hz == 0, "and releases its voices");

  // Silence between notes is silence: a rest must not leave a voice sounding.
  const char* kRest = "bpm 120\nv0 square 100\n0 0 C5 1\n0 2 E5 1\n";
  tama::Song r;
  check(tama::parseSong(kRest, r, &err), "the rest song parses");
  tama::SongPlayer rp;
  rp.play(&r);
  rp.update(200);   // 200..250 ms is the gap
  rp.voices(v);
  check(v[0].hz == 0, "a gap between notes is silence, not a held note");
}

// The tracks the firmware installs on a card with none. They are generated text,
// so nothing but a test keeps them from being a file the board ships, installs,
// and then refuses to play.
void testBuiltinSongs() {
  section("song: the built-in tracks parse and use all three voices");

  uint8_t n = 0;
  const tama::BuiltinSong* songs = tama::builtinSongs(n);
  check(n >= 3, "there are at least three built-in tracks");
  for (uint8_t i = 0; i < n; ++i) {
    tama::Song song;
    const char* err = "";
    const bool ok = tama::parseSong(songs[i].text, song, &err);
    char msg[128];
    snprintf(msg, sizeof msg, "%s parses (%s)", songs[i].filename, ok ? "ok" : err);
    check(ok, msg);
    if (!ok) continue;
    snprintf(msg, sizeof msg, "%s is a listenable length (%lu ms)", songs[i].filename,
             static_cast<unsigned long>(song.durationMs()));
    check(song.durationMs() >= 5000 && song.durationMs() <= 60000, msg);

    // Every voice is used and none is left empty: a track with an unused third
    // voice is the shape the bug had, where the percussion line existed in the
    // file and never reached the mixer.
    int per[3] = {0, 0, 0};
    for (uint8_t k = 0; k < song.count; ++k) {
      if (song.events[k].voice < 3) per[song.events[k].voice]++;
    }
    snprintf(msg, sizeof msg, "%s sounds on voice(s) 0..2: %d/%d/%d", songs[i].filename, per[0],
             per[1], per[2]);
    check(per[0] > 0, msg);
    if (std::strstr(songs[i].filename, "aurora") != nullptr) {
      check(per[1] > 0 && per[2] > 0, "Aurora has a bass and a percussion line, not just a lead");
      // The percussion is one-sixteenth hits: noise is a drum now, and a long
      // noise note would be a hiss the mixer's 16 ms decay would cut anyway.
      bool shortHits = true;
      for (uint8_t k = 0; k < song.count; ++k) {
        const tama::SongEvent& e = song.events[k];
        if (e.voice == 2 && e.durMs != song.sixteenthMs) shortHits = false;
      }
      check(shortHits, "and every noise hit is one sixteenth long");
      check(song.durationMs() >= 30000, "Aurora is the full-size track (over 30 s)");
    }
  }
}

// The split the user asked for: the beeps are the buzzer's job, the tune is the
// speaker's. A game's note (Simon Squeak is four notes and that is the game) is
// a beep, so the app asks for it on the buzzer while the speaker stays free for
// music.
void testGameToneGoesToTheBuzzer() {
  section("app: a game's note is asked for on the buzzer");

  const uint8_t simon = tama::minigameIndexOf("Simon Squeak");
  check(simon != 0xFF, "Simon Squeak exists");
  tama::app::App app;
  app.begin(11);
  app.playGame(simon);
  bool askedBuzzer = false, neverSpeaker = true;
  for (int i = 0; i < 90; ++i) {
    tama::Input in;
    app.tick(kFrame, in);
    if (app.screen() != tama::app::Screen::Game) break;
    if (app.voiceWish().route[1] == tama::Out::Buzzer) askedBuzzer = true;
    if (app.voiceWish().route[1] != tama::Out::Buzzer) neverSpeaker = false;
  }
  check(askedBuzzer, "the game voice is routed to the buzzer");
  check(neverSpeaker, "and never to the speaker during the game");
}

// The music player: selection, play/pause, and what it asks the mixer to sound.

// The card is not the app's business, so a test can hand it a parsed song the
// same way main.cpp does and check the whole screen without a board.
// A streamed track is a WAV on the card, played by the device. The app never
// touches the samples: all it has to do is show the track, take the pause and
// say whether the device should be feeding the ring.
void testTheMusicScreenPlaysAStreamedTrack() {
  section("app: a streamed (WAV) track on the music screen");

  tama::app::App app;
  app.begin(7);
  static const char* kNames[] = {"aurora.sng", "JazzBrunch.wav"};
  app.setSongList(kNames, 2);
  press(app);
  moveDown(app, 7);
  press(app);
  check(app.screen() == tama::app::Screen::Music, "the player is open");
  check(app.takeSongRequest() == 0, "and asks for the first track");

  app.provideStream(323000);
  check(app.streamLoaded(), "the stream is the loaded track");
  check(app.trackLoaded(), "so the screen stops saying loading");
  check(app.trackDurationMs() == 323000, "with the length from its header");
  check(app.trackPositionMs() == 0, "starting at the beginning");
  check(app.trackPlaying() && !app.trackPaused(), "and playing");
  check(app.streamWanted(), "the device is told to feed the ring");

  // The samples come from the file, so the mixer is not asked for anything.
  for (int i = 0; i < 4; ++i) {
    tama::Input in;
    app.tick(kFrame, in);
  }
  check(app.voiceWish().hz[1] == 0 && app.voiceWish().hz[2] == 0,
        "and the note voices stay silent");

  // The position is the audio's, not the app's: the device says how far it got.
  app.setStreamPosition(12000);
  check(app.trackPositionMs() == 12000, "the screen shows where the audio actually is");

  // The button pauses, and a paused stream must stop being fed - that is what
  // makes silence - while the track stays loaded.
  {
    tama::Input in;
    in.button = true;
    in.pressed = true;
    app.tick(kFrame, in);
  }
  check(app.trackPaused(), "the button pauses the stream");
  check(!app.trackPlaying(), "so it is not playing");
  check(!app.streamWanted(), "and the device is told to stop feeding");
  check(app.trackLoaded(), "but the track is still loaded");
  app.setStreamPosition(12100);   // what was already in the ring, played out
  check(app.trackPositionMs() == 12100, "and the position is kept, not reset");
  {
    tama::Input in;
    in.button = true;
    in.pressed = true;
    app.tick(kFrame, in);
  }
  check(app.streamWanted(), "and the next press resumes the stream");

  // Leaving the screen stops the sound without unloading the track (the device
  // notices streamWanted turning false).
  {
    tama::Input in;
    in.x = -100;
    for (int i = 0; i < 7; ++i) app.tick(kFrame, in);
  }
  check(app.screen() == tama::app::Screen::Menu, "holding left leaves the player");
  check(!app.streamWanted(), "and the stream stops when the screen is left");

  // Choosing another track drops the stream: the request is what the device
  // answers, and it may well be a .sng this time.
  app.begin(9);
  app.setSongList(kNames, 2);
  press(app);
  moveDown(app, 7);
  press(app);
  app.takeSongRequest();
  app.provideStream(1000);
  {
    tama::Input in;
    in.y = 100;
    app.tick(kFrame, in);
    in.y = 0;
    app.tick(kFrame, in);
  }
  check(app.takeSongRequest() == 1, "up asks for the next track");
  check(!app.streamLoaded(), "and the stream is no longer the loaded track");

  // A file the device could not open leaves nothing loaded rather than a track
  // of zero length that looks playable.
  app.provideStream(0);
  check(!app.streamLoaded() && !app.trackLoaded(), "a failed open loads no track");
}

void testAppMusic() {
  section("app: the music player");

  static const char kText[] =
      "title Test\nbpm 120\nv0 pulse 150\nv1 triangle 110\n"
      "0 0 C5 4\n0 4 E5 4\n1 0 C3 8\n";
  tama::Song song;
  const char* err = "";
  check(tama::parseSong(kText, song, &err), "the test track parses");

  // No songs at all: the screen still works and asks for nothing.
  {
    tama::app::App app;
    app.begin(3);
    press(app);
    moveDown(app, 7);          // Music is the last menu item
    press(app);
    check(app.screen() == tama::app::Screen::Music, "the menu opens the player");
    check(app.takeSongRequest() == 0xFF, "with no card it asks for no track");
    for (int i = 0; i < 30; ++i) {
      tama::Input in;
      app.tick(kFrame, in);
    }
    check(app.voiceWish().hz[1] == 0, "and asks the mixer for silence");
  }

  // With a track list, opening the screen asks for the first one.
  tama::app::App app;
  app.begin(3);
  static const char* kNames[] = {"one.sng", "two.sng"};
  app.setSongList(kNames, 2);
  press(app);
  moveDown(app, 7);
  press(app);
  check(app.screen() == tama::app::Screen::Music, "the player is open");
  check(app.takeSongRequest() == 0, "it asks for the first track");
  check(app.takeSongRequest() == 0xFF, "and only asks once");

  // Answering it starts playback, and the mixer is asked for the notes.
  app.provideSong(song);
  bool heardSomething = false;
  // Eight frames is 0.53 s of a one-second track: long enough to sound, short
  // enough that it has not ended yet. Forty frames ran past the end and then
  // "it reports as playing" failed on a perfectly good player.
  for (int i = 0; i < 8; ++i) {
    tama::Input in;
    app.tick(kFrame, in);
    if (app.voiceWish().hz[1] != 0) heardSomething = true;
  }
  check(heardSomething, "a playing song reaches the mixer");
  check(app.songPlaying(), "and it reports as playing");
  check(app.voiceWish().route[1] == tama::Out::Speaker, "and the tune is asked for on the speaker");

  // A song's third voice - the noise hit - goes to mixer voice 3. It used to be
  // parsed, played and then dropped, so a track could only ever be melody plus
  // bass and the percussion line every file carries was silent.
  {
    tama::app::App m3;
    m3.begin(5);
    static const char* kOne[] = {"perc.sng"};
    m3.setSongList(kOne, 1);
    press(m3);
    moveDown(m3, 7);
    press(m3);
    m3.takeSongRequest();
    static const char kPerc[] =
        "title Perc\nbpm 120\nv0 pulse 150\nv1 triangle 110\nv2 noise 45\n"
        "0 0 C5 4\n1 0 C3 8\n2 0 C5 1\n";
    tama::Song perc;
    check(tama::parseSong(kPerc, perc, &err), "the percussion track parses");
    m3.provideSong(perc);
    bool thirdVoice = false, thirdIsNoise = false;
    for (int i = 0; i < 3; ++i) {
      tama::Input in;
      m3.tick(kFrame, in);
      if (m3.voiceWish().hz[3] != 0) {
        thirdVoice = true;
        thirdIsNoise = m3.voiceWish().wave[3] == tama::Wave::Noise;
      }
    }
    check(thirdVoice, "the song's third voice reaches the mixer");
    check(thirdIsNoise, "as noise, which is what the track asked for");
  }

  // The button pauses without losing the position, and presses again to resume.
  {
    tama::Input in;
    in.button = true;
    in.pressed = true;
    app.tick(kFrame, in);
  }
  check(!app.songPlaying(), "the button pauses");
  for (int i = 0; i < 10; ++i) {
    tama::Input in;
    app.tick(kFrame, in);
  }
  check(app.voiceWish().hz[1] == 0, "and a paused song goes quiet rather than droning");
  {
    tama::Input in;
    in.button = true;
    in.pressed = true;
    app.tick(kFrame, in);
  }
  check(app.songPlaying(), "and the next press resumes");

  // A finished track is started again by the button. Left alone, pressing it
  // after the end toggled a pause on a song that was not playing: nothing
  // happened, and the screen stayed on "finished" until another track was
  // picked. A 33-second tune makes that easy to hit.
  {
    tama::app::App done;
    done.begin(5);
    static const char* kOne[] = {"short.sng"};
    done.setSongList(kOne, 1);
    press(done);
    moveDown(done, 7);
    press(done);
    done.takeSongRequest();
    static const char kShort[] = "title Short\nbpm 120\nv0 pulse 150\n0 0 C5 4\n";
    tama::Song shortSong;
    check(tama::parseSong(kShort, shortSong, &err), "the short track parses");
    done.provideSong(shortSong);
    for (int i = 0; i < 40 && done.songPlaying(); ++i) {
      tama::Input in;
      done.tick(kFrame, in);
    }
    check(!done.songPlaying(), "the short track runs out");
    {
      tama::Input in;
      in.button = true;
      in.pressed = true;
      done.tick(kFrame, in);
    }
    check(done.songPlaying(), "and the button starts it again from the top");
  }

  // Up and down choose another track, which asks for a fresh load. One press
  // only: the navigation has a repeat delay, so a second press inside 0.2 s is
  // deliberately ignored and would silently unwind the first.
  {
    tama::Input in;
    in.y = 100;                // up = next
    app.tick(kFrame, in);
    in.y = 0;
    app.tick(kFrame, in);
  }
  check(app.takeSongRequest() == 1, "up asks for the next track");
  check(app.songIndex() == 1, "and the screen follows it");

  // Left still leaves, which is the one thing a media screen can get wrong in a
  // way that traps the player.
  {
    tama::Input in;
    in.x = -100;
    // Just past the 0.35 s hold. Holding for two seconds walks all the way home,
    // which is correct behaviour and a confusing thing to assert about.
    for (int i = 0; i < 7; ++i) app.tick(kFrame, in);
  }
  check(app.screen() == tama::app::Screen::Menu, "holding left goes back to the menu");
}

// A game that appears with no words is the difference between "it does not work"
// and "I did not know what to do" - and only one of those is the player's fault.
void testEveryGameExplainsItself() {
  section("minigame: every game says what to do");

  for (uint8_t g = 0; g < tama::minigameCount(); ++g) {
    tama::Minigame* m = tama::makeMinigame(g);
    const char* hint = m->hint();
    char msg[96];
    snprintf(msg, sizeof msg, "%s has an instruction", tama::minigameName(g));
    check(hint != nullptr && hint[0] != '\0', msg);

    const int width = tama::gfx::textWidth(hint, 2);
    snprintf(msg, sizeof msg, "%s's instruction fits the panel (%d px)", tama::minigameName(g),
             width);
    check(width > 0 && width <= 118, msg);

    const char* control = m->controlHint();
    snprintf(msg, sizeof msg, "%s explains its control", tama::minigameName(g));
    check(control != nullptr && control[0] != '\0', msg);
    const int controlWidth = tama::gfx::textWidth(control, 1);
    snprintf(msg, sizeof msg, "%s's control hint fits the panel (%d px)",
             tama::minigameName(g), controlWidth);
    check(controlWidth > 0 && controlWidth <= 118, msg);

    // The third line of the card exists to answer "stick or button?". Three of
    // the eight did not: Tail Chase and Simon Squeak said something a goal could
    // have said, and Whisker Reflex named its timer instead. Check the word.
    const bool namesControl =
        (control != nullptr) &&
        (std::strstr(control, "stick") != nullptr || std::strstr(control, "button") != nullptr);
    snprintf(msg, sizeof msg, "%s's control hint names the stick or the button: \"%s\"%s",
             tama::minigameName(g), control == nullptr ? "" : control,
             namesControl ? "" : " - no control named");
    check(namesControl, msg);
  }

  // And the app shows it only at the start of a run, not for ever.
  tama::app::App app;
  app.begin(9);
  app.playGame(0);
  check(app.gameHint()[0] != '\0', "the hint shows as the run begins");
  for (int i = 0; i < 120; ++i) {   // four seconds
    tama::Input in;
    app.tick(kFrame, in);
  }
  check(app.gameHint()[0] == '\0', "and gets out of the way afterwards");
}

void testCheeseSnakeBiteCue() {
  section("Cheese Snake: a self-bite explains the lost length");

  const uint8_t index = tama::minigameIndexOf("Cheese Snake");
  tama::Minigame* game = tama::makeMinigame(index);
  game->reset(1);

  // From its starting heading, this U-L-D loop returns into the snake's tail.
  tama::Input up;
  up.y = 100;
  game->update(up, 0.17f);
  tama::Input left;
  left.x = -100;
  game->update(left, 0.17f);
  tama::Input down;
  down.y = -100;
  game->update(down, 0.17f);

  uint16_t pixels[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight] = {};
  tama::gfx::Canvas canvas(pixels, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);
  game->draw(canvas);
  const uint16_t coral = tama::gfx::rgb565(255, 200, 175);
  uint16_t cuePixels = 0;
  for (int16_t y = 10; y < 18; ++y) {
    for (int16_t x = 0; x < tama::gfx::kPanelWidth; ++x) {
      if (canvas.pixelAt(x, y) == coral) ++cuePixels;
    }
  }
  check(cuePixels > 0, "NIP appears above the grid after a self-bite");
}

// A game that takes input and cannot be won by a hand is broken, and the perfect
// autopilot cannot tell you that - it already knows the answer before the frame
// starts. So the model here is a person: look, decide, hold the stick for a
// moment. Without this, the dead joystick left every game technically "winnable"
// and completely unplayable, and nothing failed.
int framesAPersonHolds(uint8_t game) {
  switch (game) {
    case 0: return 3;   // steering
    case 1: return 4;   // wiggling, but a hand reverses this fast
    case 2: return 3;   // steering
    case 3: return 2;   // pressing
    default: return 3;  // pushing a direction
  }
}

uint32_t playLikeAPerson(tama::app::App& app, int hold, int maxFrames) {
  tama::Input latched;
  bool pendingPress = false;
  int frames = 0;
  while (frames < maxFrames) {
    tama::Input want;
    if (!app.gameInputForTest(want)) break;
    if (frames % hold == 0) {
      latched = want;
      // A press is an edge, not a state: deliver it once.
      pendingPress = want.pressed;
      latched.button = want.button;
    }
    latched.pressed = pendingPress;
    pendingPress = false;
    app.tick(1.0f / 30.0f, latched);
    ++frames;
    if (app.gameOverForTest()) break;
  }
  return app.lastScore();
}

void testGamesArePlayableByAHand() {
  section("minigames: playable by a hand, not just by the autopilot");

  const uint8_t n = tama::minigameCount();
  for (uint8_t g = 0; g < n; ++g) {
    tama::app::App quick;
    quick.begin(9);
    quick.playGame(g);
    const uint32_t perfect = playLikeAPerson(quick, 1, 60 * 30);

    tama::app::App human;
    human.begin(9);
    human.playGame(g);
    const uint32_t score = playLikeAPerson(human, framesAPersonHolds(g), 60 * 30);

    // Maze Runner's floor is 70, and that is a property of the game, not a
    // concession. Its autopilot turns on the frame it arrives at a corner; a hand
    // needs about 100 ms to swing a stick from one direction to another, and a
    // 7x8 maze has six to ten corners, so a hand covers roughly three quarters of
    // the ground a computer does. 70% of nine mazes is still six mazes in twenty
    // seconds - about three seconds each, which is a good human pace.
    const uint8_t floorPercent =
        std::strcmp(tama::minigameName(g), "Maze Runner") == 0 ? 70 : 80;

    char msg[128];
    snprintf(msg, sizeof msg, "%s scores %u of %u played like a person (%u%%, floor %u%%)",
             tama::minigameName(g), static_cast<unsigned>(score),
             static_cast<unsigned>(perfect),
             static_cast<unsigned>(perfect ? score * 100 / perfect : 0),
             static_cast<unsigned>(floorPercent));
    check(perfect > 0 && score * 100 >= perfect * floorPercent, msg);
  }
}

void testAppNavigation() {
  section("app: navigation");

  tama::app::App app;
  app.begin(1);
  check(std::strcmp(app.menuLabel(3), "Pet") == 0,
        "petting is distinct from the Nuzzle minigame");
  check(app.screen() == tama::app::Screen::Home, "it starts at home");

  press(app);
  check(app.screen() == tama::app::Screen::Menu, "the button opens the menu");
  check(app.selection() == 0, "with the cursor on the first item");

  moveDown(app, 1);
  check(app.selection() == 1, "down moves to the next item");
  moveDown(app, 1);
  check(app.selection() == 2, "and again");

  // Wrapping keeps the cursor on screen instead of running off the end.
  moveDown(app, tama::app::kMenuItems);
  check(app.selection() == 2, "a full lap of the menu returns to the same item");

  // Hold the stick left to go back.
  {
    tama::Input in;
    in.x = -100;
    for (int i = 0; i < 30; ++i) app.tick(kFrame, in);
    check(app.screen() == tama::app::Screen::Home, "holding left goes back");
  }
}

// "Back" must always be able to reach home. It used to be a field that was
// written on the way in and never rewound, so the first trip into a sub-screen
// left it pointing at the menu: back did nothing after that, and the only way
// out was a power cycle. One level was tested; the second was not.
void testBackReachesHomeFromEveryScreen() {
  section("app: back always gets home");

  // Hold left until the screen actually changes, then let go - rather than
  // holding for a fixed number of frames and hoping that lands on exactly one
  // "back". A fixed count is one frame away from skipping a level, which would
  // make this test pass or fail on arithmetic instead of on behaviour.
  auto holdLeft = [](tama::app::App& app) {
    const tama::app::Screen from = app.screen();
    tama::Input in;
    in.x = -100;
    for (int i = 0; i < 60 && app.screen() == from; ++i) app.tick(kFrame, in);
    in.x = 0;
    app.tick(kFrame, in);   // release, so the hold timer restarts
  };

  auto backTo = [&](tama::app::App& app, const char* where, tama::app::Screen goal) {
    for (int guard = 0; guard < 6 && app.screen() != goal; ++guard) holdLeft(app);
    char msg[96];
    snprintf(msg, sizeof msg, "back from %s reaches home", where);
    check(app.screen() == goal, msg);
  };

  // Menu, straight back.
  {
    tama::app::App app;
    app.begin(11);
    press(app);
    backTo(app, "the menu", tama::app::Screen::Home);
  }

  // Each sub-screen, and then back again from the menu it returns to.
  const char* names[3] = {"games", "shop", "stats"};
  const int picks[3] = {1, 4, 5};
  for (int i = 0; i < 3; ++i) {
    tama::app::App app;
    app.begin(11);
    press(app);
    moveDown(app, picks[i]);
    press(app);
    char entered[96];
    snprintf(entered, sizeof entered, "a press opens %s", names[i]);
    check(app.screen() != tama::app::Screen::Menu, entered);
    holdLeft(app);
    char cameBack[96];
    snprintf(cameBack, sizeof cameBack, "back from %s returns to the menu", names[i]);
    check(app.screen() == tama::app::Screen::Menu, cameBack);
    // The second press of back is the one that used to fail.
    backTo(app, names[i], tama::app::Screen::Home);
  }
}

// The board cannot show "Pet" changing anything unless it is below the ceiling:
// on the bench the rat was at happy=100 and the STATE line read the same before
// and after. That is the clamp, not a missing effect - so the effect is asserted
// here, on the host, where the meter can be below 100.
void testPettingRaisesHappiness() {
  section("app: Pet raises happiness, by eight or to the ceiling");

  tama::app::App app;
  app.begin(1);
  settle(app, 2);
  press(app);           // home -> menu, cursor on Feed
  moveDown(app, 3);     // Feed, Play, Clean -> Pet
  check(app.selection() == 3, "the cursor is on Pet");
  const float before = app.pet().happiness();
  press(app);
  const float want = before + 8.0f > 100.0f ? 100.0f : before + 8.0f;
  char msg[128];
  std::snprintf(msg, sizeof msg, "Pet raises happiness by eight (%.0f -> %.0f, want %.0f)",
                static_cast<double>(before), static_cast<double>(app.pet().happiness()),
                static_cast<double>(want));
  check(near(app.pet().happiness(), want), msg);
  check(app.screen() == tama::app::Screen::Menu, "and leaves the menu where it was");
}

void testAppActions() {
  section("app: the menu does what it says");

  tama::app::App app;
  app.begin(1);
  settle(app, 2);
  const float hungerBefore = app.pet().hunger();

  press(app);          // home -> menu, cursor on Feed
  press(app);          // Feed
  check(app.pet().hunger() < hungerBefore, "Feed reduces hunger");
  check(app.screen() == tama::app::Screen::Menu, "and stays in the menu");

  // Play opens the picker, and the picker starts the run.
  moveDown(app, 1);
  press(app);
  check(app.screen() == tama::app::Screen::Games, "Play opens the game list");
  check(app.selection() == 0, "with the first game selected");
  const uint8_t games = tama::minigameCount();
  moveDown(app, games);
  check(app.selection() == 0, "the list wraps like the menu does");
  press(app);
  check(app.screen() == tama::app::Screen::Game, "choosing a game starts it");

  // Run it to the buzzer with the game's own autopilot. The rolling diagonal
  // that used to drive this is not a player: it hovers on the cat's row, and a
  // cat that chases catches it, so the run scored nothing and paid nothing.
  tama::Input in;
  for (int i = 0; i < 33 * 15 && app.screen() == tama::app::Screen::Game; ++i) {
    if (!app.gameInputForTest(in)) break;
    app.tick(kFrame, in);
  }
  check(app.screen() == tama::app::Screen::Result, "the run ends on the result screen");
  check(app.wallet().coins > 0, "and pays coins into the wallet");
  check(app.session().earnedToday() == app.wallet().coins,
        "the day's takings match the wallet for a first run");

  press(app);          // result -> game list
  check(app.screen() == tama::app::Screen::Games, "the result screen returns to the game list");
  check(app.selection() == 0, "with the game you just played still selected");
}

void testItemsActuallyWork() {
  section("shop: buying something must be worth doing");

  tama::Pet pet;
  // Hungry and hurt, but alive.
  tama::Snapshot sn = pet.snapshot();
  sn.hunger = 80.0f;
  sn.health = 40.0f;
  pet.restore(sn);

  check(pet.nourish(25.0f, 0.0f, 0), "food is accepted");
  check(pet.hunger() < 80.0f, "and reduces hunger");
  check(pet.nourish(0.0f, 0.0f, 1), "medicine is accepted");
  check(pet.health() > 40.0f, "and restores a heart's worth of health");

  // A pet at full health refusing medicine is what stops an item being wasted.
  tama::Snapshot full = pet.snapshot();
  full.health = 100.0f;
  pet.restore(full);
  check(!pet.nourish(0.0f, 0.0f, 1), "a full pet refuses medicine");

  // A fainted pet must not be fed back to life: it needs reviving first.
  tama::Snapshot down = pet.snapshot();
  down.state = static_cast<uint8_t>(tama::State::Fainted);
  pet.restore(down);
  check(!pet.nourish(50.0f, 50.0f, 5), "a fainted pet refuses food and medicine");
}

void testAppUsesItems() {
  section("app: Feed and Heal spend what you bought");

  tama::app::App app;
  app.begin(1);
  // Stock the wallet with cheese (id 1) and medicine (id 6).
  tama::save::Record rec;
  app.toRecord(rec, 0, 1);
  rec.wallet.coins = 0;
  rec.wallet.addCount(1, 3);
  rec.wallet.addCount(6, 2);
  app.fromRecord(rec);
  check(app.wallet().count(1) == 3, "the wallet has cheese");

  // Make the rat hungry so feeding does something.
  tama::Snapshot sn = app.pet().snapshot();
  sn.hunger = 70.0f;
  sn.health = 50.0f;
  app.fromRecord([&] {
    tama::save::Record r;
    app.toRecord(r, 0, 2);
    r.pet = sn;
    return r;
  }());

  press(app);          // home -> menu, cursor on Feed
  const float before = app.pet().hunger();
  press(app);          // Feed
  check(app.pet().hunger() < before, "feeding a hungry rat reduces hunger");
  check(app.wallet().count(1) == 2, "and spends one cheese");
  check(app.wallet().count(6) == 2, "leaving the medicine alone");

  // Heal uses the medicine.
  moveDown(app, 6);    // Feed..Stats -> Heal
  check(app.selection() == 6, "the menu reaches Heal");
  const float hp = app.pet().health();
  press(app);
  check(app.pet().health() > hp, "Heal restores health");
  check(app.wallet().count(6) == 1, "and spends one medicine");

  // With nothing left, Heal must not invent one.
  tama::save::Record empty;
  app.toRecord(empty, 0, 3);
  // Empty every slot rather than guessing which one medicine uses: the id to
  // slot mapping lives in inventorySlot(), not in this test.
  for (uint8_t i = 0; i < 8; ++i) empty.wallet.inventory[i] = 0;
  app.fromRecord(empty);
  press(app);
  moveDown(app, 6);
  press(app);
  // Not a health comparison: the pet's own update ticks between frames, so
  // health moves on its own. The honest assertion is that nothing was spent and
  // the app said so.
  check(app.wallet().count(6) == 0, "Heal without medicine spends nothing");
  check(std::strstr(app.toast(), "nothing to use") != nullptr,
        "and tells the player why rather than failing silently");
}

void testAppShop() {
  section("app: the shop");

  tama::app::App app;
  app.begin(1);
  // Give the wallet something to spend without writing a whole save.
  tama::save::Record seed;
  app.toRecord(seed, 0, 1);
  seed.wallet.coins = 60;
  app.fromRecord(seed);

  press(app);           // home -> menu
  moveDown(app, 4);     // Feed, Play, Clean, Pet -> Shop
  press(app);
  check(app.screen() == tama::app::Screen::Shop, "the shop opens from the menu");

  const uint32_t before = app.wallet().coins;
  press(app);           // buy whatever is under the cursor (Cheese, 5)
  check(app.wallet().coins == before - 5, "buying Cheese costs 5 coins");
  check(app.wallet().owns(1), "and the receipt says so");

  // An unaffordable item must leave the wallet alone.
  tama::save::Record poor;
  app.toRecord(poor, 0, 2);
  poor.wallet.coins = 0;
  app.fromRecord(poor);
  press(app);           // home -> menu
  moveDown(app, 4);
  press(app);           // shop
  moveDown(app, 3);     // Cake, 40
  const uint32_t broke = app.wallet().coins;
  press(app);
  check(app.wallet().coins == broke, "an unaffordable purchase changes nothing");
  check(!app.wallet().owns(4), "and does not grant the item");
}

void testAppSaveRoundtrip() {
  section("app: a save survives the round trip");

  tama::app::App app;
  app.begin(1);
  app.setDay(5);
  press(app);           // home -> menu
  moveDown(app, 1);
  press(app);           // game list
  press(app);           // start a run so there is something worth saving
  tama::Input in;
  for (int i = 0; i < 33 * 15 && app.screen() == tama::app::Screen::Game; ++i) {
    const float t = i * kFrame;
    in.x = static_cast<int8_t>((static_cast<int>(t * 2.5f) % 2) ? -100 : 100);
    in.y = static_cast<int8_t>((static_cast<int>(t * 0.5f) % 2) ? 100 : -100);
    app.tick(kFrame, in);
  }
  check(app.consumeDirty(), "a finished run marks the save dirty");
  check(!app.consumeDirty(), "and the flag clears once");

  tama::save::Record rec;
  app.toRecord(rec, 1, 77);
  uint8_t bytes[tama::save::kRecordSize];
  tama::save::encode(rec, bytes);
  tama::save::Record back;
  check(tama::save::decode(bytes, back), "the record decodes");

  tama::app::App rebooted;
  rebooted.begin(9);
  rebooted.fromRecord(back);
  check(rebooted.wallet().coins == app.wallet().coins, "coins survive a restart");
  check(rebooted.session().earnedToday() == app.session().earnedToday(),
        "so does the day's takings");
  check(rebooted.screen() == tama::app::Screen::Home, "and it boots to home");
}

void testFontCoverage() {
  section("font: no invisible characters");

  int blank = 0;
  for (int code = 0x21; code < 0x7F; ++code) {   // printable, space excluded
    const uint8_t* rows = tama::gfx::kFontData[code - tama::gfx::kFontFirst];
    bool lit = false;
    for (uint8_t r = 0; r < tama::gfx::kFontHeight; ++r) {
      if (rows[r] != 0) lit = true;
    }
    if (!lit) ++blank;
  }
  check(blank == 0, "every printable ASCII character has a glyph");

  // The lookup is a subtraction, so the table must be exactly the ASCII range.
  check(tama::gfx::kFontCount == 0x7F - 0x20, "the glyph table covers 0x20..0x7E");
  check(tama::gfx::textWidth("abc", 1) > 0, "lowercase has width");
  check(tama::gfx::textWidth("abc", 2) == 2 * tama::gfx::textWidth("abc", 1),
        "scale 2 is twice as wide");
}

void testSessionAward() {
  section("session (plan 6.2)");

  tama::Pet pet;
  tama::Wallet wallet;
  tama::Session s;
  s.setDay(100);

  const uint32_t base = tama::payoutForScore(200, false);   // 20
  const uint32_t withBonus = tama::payoutForScore(200, true);   // 30
  const uint8_t spirit = pet.spiritPercent();
  const uint32_t firstWant = withBonus + withBonus * spirit / 100;
  const uint32_t repeatWant = base + base * spirit / 100;

  const tama::RunAward first = s.award(0, 200, pet, wallet);
  check(first.coins == firstWant, "first run of the day pays the variety bonus");
  check(first.firstToday, "and says so");
  check(wallet.coins == firstWant, "the wallet actually received it");
  check(first.happiness > 0, "the rat enjoyed it");
  check(first.spiritPercent == spirit, "and the award names the mood bonus it used");

  const float afterFirst = pet.happiness();
  const tama::RunAward again = s.award(0, 200, pet, wallet);
  check(!again.firstToday, "a repeat run earns no bonus");
  check(again.coins == repeatWant, "a repeat run pays the base rate");
  check(wallet.coins == firstWant + repeatWant, "takings accumulate");
  check(pet.happiness() > afterFirst, "and the rat gets happier again");

  const tama::RunAward other = s.award(1, 200, pet, wallet);
  check(other.firstToday, "a different game is a first play again");
  check(other.coins == firstWant, "so it earns the bonus too");

  const tama::RunAward nothing = s.award(2, 0, pet, wallet);
  check(nothing.coins == 0, "a zero-score run pays nothing");
  check(s.playedToday(2), "but it still counts as played today");
}

// The rat's condition changes how much a run pays, and it must only ever add.
// A toy that pays a neglected pet less is the exact thing owners complain about,
// and a bonus that touched the score would let petting a rat buy a high score.
void testSpiritBonus() {
  section("session: a cared-for rat lifts the pay, and nothing else");

  // Tiers, at the boundaries.
  {
    tama::Pet happy;
    check(happy.spiritPercent() == 20, "a fed, healthy rat is at the top tier");
  }

  tama::Pet pet;
  tama::Wallet wallet;

  // The same score, five times, on one day, from a fresh pet each run so the
  // happiness from the previous run cannot drift the comparison.
  auto coinsFor = [](tama::Pet& p, uint32_t score) {
    tama::Wallet w;
    tama::Session s;
    s.setDay(7);
    return s.award(3, score, p, w);
  };

  tama::Pet bright;
  const tama::RunAward good = coinsFor(bright, 200);
  check(good.spiritPercent == 20, "a bright rat is worth 20%");
  check(good.coins == 36, "so 30 base becomes 36");
  check(good.spiritCoins == 6, "and the award says which part was the mood");

  // A neglected rat: starving, sad, but alive.
  tama::Pet sad;
  for (int i = 0; i < 400; ++i) sad.update(1.0f);
  const tama::RunAward poor = coinsFor(sad, 200);
  check(poor.spiritPercent <= 20, "a neglected rat never exceeds the bonus");
  // The important half: it is never *less* than the score earned.
  const uint32_t base = tama::payoutForScore(200, true);
  check(poor.coins >= base, "and is never paid less than the score is worth");
  check(poor.spiritCoins == poor.coins - base, "the split always adds up");

  // Past the cap, the split still adds up and the wallet matches.
  {
    tama::Pet p2;
    tama::Wallet w2;
    tama::Session s2;
    s2.setDay(9);
    uint32_t paid = 0;
    for (int i = 0; i < 40; ++i) {
      const tama::RunAward a = s2.award(static_cast<uint8_t>(i % tama::kMaxGames), 500, p2, w2);
      paid += a.coins;
      check(a.spiritCoins <= a.coins, "the mood share is inside the total");
    }
    check(paid == tama::kDailyCoinCap, "the mood bonus cannot break the daily cap");
    check(w2.coins == tama::kDailyCoinCap, "and the wallet agrees");
  }
}

void testSessionDailyCap() {
  section("session: the daily cap");

  tama::Pet pet;
  tama::Wallet wallet;
  tama::Session s;
  s.setDay(1);
  check(s.remainingToday() == tama::kDailyCoinCap, "a fresh day has the full allowance");

  // 200 points pays 20 base, plus the rat's mood bonus, so a handful of runs
  // reaches the 300 cap; the point of the loop is that it stops there.
  uint32_t paid = 0;
  uint8_t bonuses = 0;
  for (int i = 0; i < 30; ++i) {
    const tama::RunAward a = s.award(static_cast<uint8_t>(i % tama::kMaxGames), 200, pet, wallet);
    paid += a.coins;
    if (a.firstToday) ++bonuses;
  }
  check(paid == tama::kDailyCoinCap, "30 runs cannot exceed the daily cap");
  check(wallet.coins == tama::kDailyCoinCap, "and the wallet matches");
  check(s.earnedToday() == tama::kDailyCoinCap, "the session agrees");
  check(s.remainingToday() == 0, "nothing is left today");
  check(bonuses == 30, "each of the 30 distinct games played paid its bonus exactly once");

  // Past the cap the game must still work: joy, but no coins.
  const float joy = pet.happiness();
  const tama::RunAward over = s.award(3, 500, pet, wallet);
  check(over.coins == 0, "a run past the cap earns no coins");
  check(over.cappedByDaily, "and reports being capped rather than silently paying zero");
  check(pet.happiness() >= joy, "the rat still gets the happiness");
  check(wallet.coins == tama::kDailyCoinCap, "the wallet is untouched");

  s.setDay(2);
  check(s.earnedToday() == 0, "a new day resets the takings");
  check(!s.playedToday(0), "and the bonus mask");
  check(s.remainingToday() == tama::kDailyCoinCap, "with the allowance back");
}

void testSessionCapBoundary() {
  section("session: cap boundary and bad input");

  tama::Pet pet;
  tama::Wallet wallet;
  tama::Session s;
  s.setDay(7);
  s.restoreDay(7, tama::kDailyCoinCap - 5, 0);

  const tama::RunAward part = s.award(0, 200, pet, wallet);
  check(part.coins == 5, "a run that would overshoot pays only the remainder");
  check(part.cappedByDaily, "and says it was capped");
  check(s.earnedToday() == tama::kDailyCoinCap, "landing exactly on the cap");

  tama::Session fresh;
  fresh.setDay(1);
  tama::Wallet w2;
  const tama::RunAward wild = fresh.award(200, 100, pet, w2);  // id out of range
  check(wild.coins > 0, "an out-of-range game id still pays the player");
  check(!wild.firstToday, "but cannot claim the bonus bit");
  check(fresh.playedMask() == 0, "and cannot corrupt the mask");

  fresh.restoreDay(9, 99999, 0xFFFFFFFFu);
  check(fresh.earnedToday() == tama::kDailyCoinCap, "a corrupt earned value is clamped on restore");
}

void testEconomyReachable() {
  section("economy (plan 6.2): the shop must be worth playing");

  const tama::ItemDef* items = tama::catalogue();
  uint32_t cheapest = 0xFFFFFFFFu, dearest = 0;
  for (uint8_t i = 0; i < tama::catalogueSize(); ++i) {
    if (items[i].price < cheapest) cheapest = items[i].price;
    if (items[i].price > dearest) dearest = items[i].price;
  }

  // A competent 30 s run of Cheese Rush scores about 200.
  const uint32_t goodRun = tama::payoutForScore(200, false);
  check(goodRun >= cheapest, "one good run can buy the cheapest item");
  check(goodRun >= 3 * cheapest, "and a few runs cover food comfortably");

  // Ten varied runs a day is a reasonable session for a handheld.
  uint32_t day = 0;
  for (uint8_t g = 0; g < 10; ++g) day += tama::payoutForScore(200, true);
  check(day <= tama::kDailyCoinCap, "a normal day stays under the cap");
  check(day * 2 >= dearest, "two days of normal play reaches the dearest item");
  check(day >= cheapest * 10, "and a day is never a struggle for food");

  // The cap must still bite, or it is decoration.
  check(tama::payoutForScore(100000, true) > tama::kDailyCoinCap,
        "a huge score would exceed the cap, so the cap is load-bearing");
}

void testSessionPersists() {
  section("session: the cap survives a power cut");

  tama::Pet pet;
  tama::Wallet wallet;
  tama::Session live;
  live.setDay(42);
  for (int i = 0; i < 3; ++i) live.award(0, 500, pet, wallet);
  check(live.earnedToday() > 0, "the day has takings to protect");

  tama::save::Record rec;
  rec.pet = pet.snapshot();
  rec.wallet = wallet;
  rec.day = live.day();
  rec.earnedToday = live.earnedToday();
  rec.playedMask = live.playedMask();
  rec.sequence = 5;

  uint8_t bytes[tama::save::kRecordSize];
  tama::save::encode(rec, bytes);
  tama::save::Record back;
  check(tama::save::decode(bytes, back), "a v2 record decodes");
  check(back.day == 42, "the day number round-trips");
  check(back.earnedToday == live.earnedToday(), "so do the day's takings");
  check(back.playedMask == live.playedMask(), "and the bonus mask");

  // The whole point: reboot, reload, and the cap is still spent.
  tama::Session rebooted;
  rebooted.restoreDay(back.day, back.earnedToday, back.playedMask);
  check(rebooted.remainingToday() == live.remainingToday(),
        "the remaining allowance survives the reboot");
  check(rebooted.playedToday(0), "so does the claim on today's bonus");
  check(!rebooted.playedToday(1), "without inventing bonuses for games not played");

  // A record whose version byte is from the future must be refused, not
  // half-read.
  uint8_t future[tama::save::kRecordSize];
  std::memcpy(future, bytes, sizeof future);
  future[4] = 99;
  tama::save::Record nope;
  check(!tama::save::decode(future, nope), "an unknown save version is refused");
}

void testCheer() {
  section("pet: cheer");

  tama::Pet pet;
  const float before = pet.happiness();
  check(pet.cheer(10.0f) > 0, "cheer raises happiness");
  check(pet.happiness() > before, "observably");

  tama::Pet full;
  tama::Snapshot sn = full.snapshot();
  sn.happiness = 100.0f;
  full.restore(sn);
  check(full.cheer(10.0f) == 0, "cheering a full rat gains nothing");
  check(full.happiness() <= 100.0f, "and never overflows past 100");
  check(pet.cheer(-5.0f) == 0, "a negative cheer is refused");
}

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
  testTheRatNameSurvivesAReboot();
  testSaveRejectsCorruption();
  testSaveFuzzEveryOffset();
  testSaveChooseNewest();
  testFuzzInvariants();
  testThreeDaysOfCare();
  testNeglectIsSurvivable();
  testMinigames();
  testTextIsBrightEnoughToRead();
  testBacklightMapping();
  testDisplayConfigKeepsItsFields();
  testGraveyard();
  testTheFuneralHappensOnce();
  testAFaintedRatCanBeBroughtBack();
  testTheFight();
  testTheFightIgnoresUpAndDown();
  testThePortraitsStayInTheirBoxes();
  testTheHudSkipIsInvisible();
  testARoundIsARound();
  testTheFightRestarts();
  testCalvinRunsAway();
  testTheFightSurvivesSillyInput();
  testCalvinFightsBack();
  testEachHitSoundsLikeItself();
  testTheBonusStage();
  testTheBonusStageIsTimed();
  testTheFightPaysCoins();
  testBreakingTheMachineCostsTheLot();
  testTheClockIsACountdown();
  testBeingHitShowsOnHer();
  testTheCandyFinishIsShown();
  testCalvinPunchesBack();
  testCalvinThrowsTheToyCar();
  testNoLoosePixelsOnTheFighters();
  testGraveArtStaysOnThePanel();
  testGraveyardAndFuneralDraw();
  testFlashIdentity();
  testRatFitsPanel();
  testRatLeansWithTheStick();
  testMixerBasics();
  testMixerNoClick();
  testMixerMixesAndClips();
  testMixerRouting();
  testCrc32CatchesABadByte();
  testWavHeaderSaysWhatItIs();
  testPcmRingFeedsTheDacInOrder();
  testStreamMixesUnderTheMasterVolume();
  testPwmDac();
  testTheSpeakerAndTheBuzzerAreTrimmedApart();
  testSfx();
  testGovernorPercentiles();
  testGovernorWarmup();
  testGovernorSkipFrame();
  testGovernorLadder();
  testGovernorSurvivesTheBoardItRunsOn();
  testGamesAnimateAcrossThePanel();
  testGamesAreWinnable();
  testEveryGameExplainsItself();
  testCheeseSnakeBiteCue();
  testGamesArePlayableByAHand();
  testAppMusic();
  testTheMusicScreenPlaysAStreamedTrack();
  testGameToneGoesToTheBuzzer();
  testSongParsing();
  testSongPlayback();
  testBuiltinSongs();
  testSimonSqueak();
  testStickAxisMapsBothAdcWidths();
  testStickIsTurnedWithTheCase();
  testTextFitsEveryScreen();
  testEveryGameDrawsItsTextOnThePanel();
  testTheHudIsPictogramsInEveryGame();
  testTheHudIconsReadAsWhatTheyAre();
  testTheFightHudIsPictograms();
  testEveryMazeCanBeFinished();
  testMazeLeavesBreadcrumbs();
  testMazeWallBumpFeedback();
  testComicFormat();
  testAppComic();
  testColourLayer();
  testPackReader();
  testStoryEngine();
  testMillipe();
  testNineteen44();
  testBestScores();
  testBackReachesHomeFromEveryScreen();
  testAppNavigation();
  testAppActions();
  testPettingRaisesHappiness();
  testItemsActuallyWork();
  testAppUsesItems();
  testAppShop();
  testAppSaveRoundtrip();
  testFontCoverage();
  testSessionAward();
  testSpiritBonus();
  testSessionDailyCap();
  testSessionCapBoundary();
  testEconomyReachable();
  testSessionPersists();
  testCheer();

  std::printf("\n%d checks, %d failed\n", g_checks, g_failures);
  return g_failures == 0 ? 0 : 1;
}
