// The save format. Fixed 128 bytes, explicit little-endian, CRC32, and two
// alternating slots so a power cut can never destroy the only copy (plan 8.1).
//
// This file is pure logic: it never touches a filesystem. storage/ hands it
// bytes; the host tests feed it fuzzed ones.
#pragma once

#include <cstddef>
#include <cstdint>

#include "core/graveyard.h"
#include "core/pet.h"
#include "core/shop.h"

namespace tama {
namespace save {

constexpr size_t kRecordSize = 128;
constexpr uint8_t kVersion = 2;   // v2 added the session (day cap) fields

// Best score per minigame. These went into the payload that v2 left as zeroes,
// so an old record reads back as "no best yet" and nothing needs migrating.
//
// Sixteen, not eight, and still in the same 128-byte record: the payload has
// 16 bytes free at its tail (p+100..p+115, after ratName at 88..97 and
// ratsBorn at 98..99). Scores 0..7 sit at p+72..87 as they always did; 8..15
// are stored in the free tail, so a record written before this reads them as
// zeroes = "no best yet" - the same trick the rat's name used.
constexpr uint8_t kMaxGames = 16;

static_assert(kRecordSize == 128, "the slot size is part of the format");
constexpr uint32_t kMagic = 0x414D4154;  // "TAMA" little-endian

struct Record {
  Snapshot pet;
  Wallet wallet;
  // The session's day bookkeeping. Persisted so a power cut cannot refund the
  // daily coin cap: without these, pulling the cable is a way to farm coins.
  uint32_t day = 0;
  uint32_t earnedToday = 0;
  uint32_t playedMask = 0;
  // A score is 16 bits: the best measured run of any game is under 2000, and a
  // run long enough to overflow it would be a bug worth seeing.
  uint16_t bestScore[kMaxGames] = {};
  // The living rat's name, so it does not change every time the toy is switched
  // off. Empty in a record written before names existed, which reads as "this rat
  // has not been named yet" rather than as a rat called nothing.
  char ratName[kGraveNameLength] = {};
  // How many rats this save has had, which is what makes the next name different
  // from the last one without needing a clock.
  uint16_t ratsBorn = 1;
  uint8_t slot = 0;
  uint16_t sequence = 0;
};

uint32_t crc32(const uint8_t* data, size_t length);
void encode(const Record& rec, uint8_t out[kRecordSize]);

// Returns false when the magic, version or CRC is wrong - a caller must treat
// that as "no save here", never as a fatal error.
bool decode(const uint8_t in[kRecordSize], Record& out);

// Picks the newest *valid* record from the two slots. Returns false if neither
// slot holds a valid record (a brand-new card).
bool chooseNewest(const uint8_t a[kRecordSize], const uint8_t b[kRecordSize],
                  Record& out, bool& usedSlotB);

}  // namespace save
}  // namespace tama
