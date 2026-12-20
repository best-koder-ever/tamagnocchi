#include "core/save.h"

namespace tama {
namespace save {
namespace {

constexpr size_t kPayloadOffset = 12;

inline void putU16(uint8_t* p, uint16_t v) {
  p[0] = static_cast<uint8_t>(v & 0xFF);
  p[1] = static_cast<uint8_t>((v >> 8) & 0xFF);
}
inline uint16_t getU16(const uint8_t* p) {
  return static_cast<uint16_t>(p[0] | (p[1] << 8));
}
inline void putU32(uint8_t* p, uint32_t v) {
  p[0] = static_cast<uint8_t>(v & 0xFF);
  p[1] = static_cast<uint8_t>((v >> 8) & 0xFF);
  p[2] = static_cast<uint8_t>((v >> 16) & 0xFF);
  p[3] = static_cast<uint8_t>((v >> 24) & 0xFF);
}
inline uint32_t getU32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}
inline void putU64(uint8_t* p, uint64_t v) {
  for (int i = 0; i < 8; ++i) p[i] = static_cast<uint8_t>((v >> (8 * i)) & 0xFF);
}
inline uint64_t getU64(const uint8_t* p) {
  uint64_t v = 0;
  for (int i = 0; i < 8; ++i) v |= static_cast<uint64_t>(p[i]) << (8 * i);
  return v;
}

// All the 0..100 stats are stored as one byte. The pet never needs more
// resolution than 1%, and a fixed-width field keeps the format stable.
inline uint8_t q(float v) {
  if (v < 0.0f) v = 0.0f;
  if (v > 100.0f) v = 100.0f;
  return static_cast<uint8_t>(v + 0.5f);
}

}  // namespace

uint32_t crc32(const uint8_t* data, size_t length) {
  uint32_t crc = 0xFFFFFFFFu;
  for (size_t i = 0; i < length; ++i) {
    crc ^= data[i];
    for (int b = 0; b < 8; ++b) {
      const uint32_t mask = (crc & 1u) ? 0xEDB88320u : 0u;
      crc = (crc >> 1) ^ mask;
    }
  }
  return ~crc;
}

void encode(const Record& rec, uint8_t out[kRecordSize]) {
  for (size_t i = 0; i < kRecordSize; ++i) out[i] = 0;

  putU32(out + 0, kMagic);
  out[4] = kVersion;
  out[5] = rec.slot;
  putU16(out + 6, rec.sequence);

  uint8_t* p = out + kPayloadOffset;
  p[0] = q(rec.pet.hunger);
  p[1] = q(rec.pet.happiness);
  p[2] = q(rec.pet.energy);
  p[3] = q(rec.pet.hygiene);
  p[4] = q(rec.pet.health);
  p[5] = q(rec.pet.discipline);
  p[6] = q(rec.pet.weight);
  p[7] = q(rec.pet.careQuality);
  putU32(p + 8, static_cast<uint32_t>(rec.pet.ageSeconds));
  putU16(p + 12, static_cast<uint16_t>(rec.pet.poopTimer * 10.0f));
  putU32(p + 14, static_cast<uint32_t>(rec.pet.faintedSeconds));
  p[18] = q(rec.pet.carePoints);
  putU16(p + 19, rec.pet.poops);
  p[21] = rec.pet.stage;
  p[22] = rec.pet.state;
  p[23] = rec.pet.flags;
  putU32(p + 24, rec.pet.lastFreeReviveDay);

  putU32(p + 28, rec.wallet.coins);
  putU64(p + 32, rec.wallet.owned[0]);
  putU64(p + 40, rec.wallet.owned[1]);
  for (int i = 0; i < 8; ++i) p[48 + i] = rec.wallet.inventory[i];
  for (int i = 0; i < 3; ++i) p[56 + i] = rec.wallet.equipped[i];

  putU32(p + 60, rec.day);
  putU32(p + 64, rec.earnedToday);
  putU32(p + 68, rec.playedMask);

  // The last 28 bytes of the payload, unused since v1. A name is at most nine
  // characters and a counter is two bytes, so this needs no version bump: an old
  // record reads back as zeroes, which is exactly "no name saved".
  for (uint8_t i = 0; i < kGraveNameLength; ++i) p[88 + i] = static_cast<uint8_t>(rec.ratName[i]);
  putU16(p + 98, rec.ratsBorn);

  // Best scores: 0..7 at p+72..87 (where they have always been) and 8..15 in
  // the free tail at p+100..115, which ends exactly at the payload's end.
  for (uint8_t i = 0; i < kMaxGames; ++i) {
    putU16(p + (i < 8 ? 72 + 2 * i : 100 + 2 * (i - 8)), rec.bestScore[i]);
  }

  putU32(out + 8, crc32(out + kPayloadOffset, kRecordSize - kPayloadOffset));
}

bool decode(const uint8_t in[kRecordSize], Record& out) {
  if (getU32(in + 0) != kMagic) return false;
  if (in[4] != kVersion) return false;
  const uint32_t stored = getU32(in + 8);
  if (crc32(in + kPayloadOffset, kRecordSize - kPayloadOffset) != stored) return false;

  out.slot = in[5];
  out.sequence = getU16(in + 6);

  const uint8_t* p = in + kPayloadOffset;
  out.pet.hunger = p[0];
  out.pet.happiness = p[1];
  out.pet.energy = p[2];
  out.pet.hygiene = p[3];
  out.pet.health = p[4];
  out.pet.discipline = p[5];
  out.pet.weight = p[6];
  out.pet.careQuality = p[7];
  out.pet.ageSeconds = static_cast<float>(getU32(p + 8));
  out.pet.poopTimer = getU16(p + 12) / 10.0f;
  out.pet.faintedSeconds = static_cast<float>(getU32(p + 14));
  out.pet.carePoints = p[18];
  out.pet.poops = getU16(p + 19);
  out.pet.stage = p[21];
  out.pet.state = p[22];
  out.pet.flags = p[23];
  out.pet.lastFreeReviveDay = getU32(p + 24);

  out.wallet.coins = getU32(p + 28);
  out.wallet.owned[0] = getU64(p + 32);
  out.wallet.owned[1] = getU64(p + 40);
  for (int i = 0; i < 8; ++i) out.wallet.inventory[i] = p[48 + i];
  for (int i = 0; i < 3; ++i) out.wallet.equipped[i] = p[56 + i];

  out.day = getU32(p + 60);
  out.earnedToday = getU32(p + 64);
  out.playedMask = getU32(p + 68);
  for (uint8_t i = 0; i < kMaxGames; ++i) {
    out.bestScore[i] = getU16(p + (i < 8 ? 72 + 2 * i : 100 + 2 * (i - 8)));
  }

  for (uint8_t i = 0; i < kGraveNameLength; ++i) out.ratName[i] = static_cast<char>(p[88 + i]);
  out.ratName[kGraveNameLength - 1] = '\0';   // a corrupt name must still terminate
  out.ratsBorn = getU16(p + 98);
  return true;
}

bool chooseNewest(const uint8_t a[kRecordSize], const uint8_t b[kRecordSize],
                  Record& out, bool& usedSlotB) {
  Record ra, rb;
  const bool oka = decode(a, ra);
  const bool okb = decode(b, rb);
  if (oka && okb) {
    // Sequence numbers wrap; a normal save never jumps by more than half the
    // range between two writes, so compare signed distance.
    const int16_t d = static_cast<int16_t>(rb.sequence - ra.sequence);
    if (d > 0) {
      out = rb;
      usedSlotB = true;
    } else {
      out = ra;
      usedSlotB = false;
    }
    return true;
  }
  if (oka) { out = ra; usedSlotB = false; return true; }
  if (okb) { out = rb; usedSlotB = true; return true; }
  return false;
}

}  // namespace save
}  // namespace tama
