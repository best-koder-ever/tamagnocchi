#include "core/sfx.h"

namespace tama {
namespace {

// Kept short on purpose: a virtual pet that beeps for a second is annoying, and
// the speaker is right next to the player's hands.
const Note kBlip[] = {{1320, 18}, {0, 6}};
const Note kYes[] = {{880, 45}, {1320, 60}, {0, 10}};
const Note kNo[] = {{440, 60}, {330, 90}, {0, 10}};
const Note kEat[] = {{1046, 35}, {1318, 35}, {1568, 55}, {0, 10}};
const Note kPlay[] = {{784, 40}, {988, 40}, {1175, 40}, {1568, 70}, {0, 10}};
const Note kCoin[] = {{1568, 35}, {2093, 80}, {0, 12}};
const Note kWin[] = {{784, 55}, {988, 55}, {1175, 55}, {1568, 110}, {2093, 140}, {0, 20}};
const Note kLose[] = {{784, 70}, {622, 70}, {523, 130}, {0, 20}};
const Note kFaint[] = {{880, 90}, {660, 90}, {494, 110}, {330, 200}, {0, 20}};

struct Entry {
  const Note* notes;
  uint8_t count;
};

const Entry kTable[] = {
    {kBlip, sizeof(kBlip) / sizeof(Note)},   {kYes, sizeof(kYes) / sizeof(Note)},
    {kNo, sizeof(kNo) / sizeof(Note)},       {kEat, sizeof(kEat) / sizeof(Note)},
    {kPlay, sizeof(kPlay) / sizeof(Note)},   {kCoin, sizeof(kCoin) / sizeof(Note)},
    {kWin, sizeof(kWin) / sizeof(Note)},     {kLose, sizeof(kLose) / sizeof(Note)},
    {kFaint, sizeof(kFaint) / sizeof(Note)},
};

}  // namespace

const Note* sfxNotes(Sfx sfx, uint8_t& count) {
  const uint8_t i = static_cast<uint8_t>(sfx);
  if (i >= static_cast<uint8_t>(Sfx::Count)) {
    count = 0;
    return nullptr;
  }
  count = kTable[i].count;
  return kTable[i].notes;
}

uint16_t frequencyAt(const Note* notes, uint8_t count, uint32_t elapsedMs) {
  if (notes == nullptr) return 0;
  uint32_t until = 0;
  for (uint8_t i = 0; i < count; ++i) {
    until += notes[i].ms;
    if (elapsedMs < until) return notes[i].hz;
  }
  return 0;
}

uint32_t durationMs(const Note* notes, uint8_t count) {
  if (notes == nullptr) return 0;
  uint32_t total = 0;
  for (uint8_t i = 0; i < count; ++i) total += notes[i].ms;
  return total;
}

}  // namespace tama
