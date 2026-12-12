#include "core/graveyard.h"

#include <stdio.h>
#include <string.h>

namespace tama {
namespace {

// Small, warm names a person would give a pet rat. Kept short because the grave
// line has to fit on a 128 px panel at a readable size.
constexpr const char* kNames[] = {
    "Nutmeg", "Pebble", "Socks",  "Mochi",  "Biscuit", "Pepper", "Clover", "Waffle",
    "Pip",    "Hazel",  "Crumb",  "Nibbles", "Tofu",   "Marbles", "Poppy", "Custard",
    "Maple",  "Button", "Truffle", "Noodle", "Ash",   "Olive",  "Sprout", "Juniper",
};
constexpr uint8_t kNameCount = sizeof(kNames) / sizeof(kNames[0]);

void copyName(char* out, uint16_t size, const char* source) {
  if (size == 0) return;
  uint16_t i = 0;
  for (; source[i] != '\0' && i + 1 < size; ++i) out[i] = source[i];
  out[i] = '\0';
}

// Bounded field copy that always terminates, so a corrupt line cannot run off
// the end of a grave's name.
void copyField(char* out, uint16_t size, const char* begin, const char* end) {
  if (size == 0) return;
  uint16_t i = 0;
  for (const char* p = begin; p < end && i + 1 < size; ++p) out[i++] = *p;
  out[i] = '\0';
}

}  // namespace

void Graveyard::add(const Grave& grave) {
  // Always at the front, so the yard reads newest-first and the rat that just
  // died is always the first row. When the yard is full the oldest falls off the
  // end: a list that silently stops recording is worse than one that forgets the
  // beginning.
  const uint8_t last = count_ < kMaxGraves ? count_ : static_cast<uint8_t>(kMaxGraves - 1);
  for (uint8_t i = last; i > 0; --i) graves_[i] = graves_[i - 1];
  graves_[0] = grave;
  if (count_ < kMaxGraves) ++count_;
}

const Grave& Graveyard::at(uint8_t index) const {
  static const Grave empty{};
  return index < count_ ? graves_[index] : empty;
}

void Graveyard::clear() {
  count_ = 0;
  for (uint8_t i = 0; i < kMaxGraves; ++i) graves_[i] = Grave{};
}

uint16_t Graveyard::toText(char* out, uint16_t size) const {
  if (out == nullptr || size == 0) return 0;
  uint16_t used = 0;
  for (uint8_t i = 0; i < count_; ++i) {
    const Grave& g = graves_[i];
    char line[48];
    const int n = snprintf(line, sizeof line, "%s|%u|%u|%u|%u\n", g.name,
                           static_cast<unsigned>(g.minutes), static_cast<unsigned>(g.stage),
                           static_cast<unsigned>(g.day), static_cast<unsigned>(g.care));
    if (n <= 0 || used + static_cast<uint16_t>(n) + 1 > size) return 0;   // would not fit
    memcpy(out + used, line, static_cast<size_t>(n));
    used = static_cast<uint16_t>(used + n);
  }
  out[used] = '\0';
  return used;
}

uint8_t Graveyard::fromText(const char* text) {
  clear();
  if (text == nullptr) return 0;

  Grave parsed[kMaxGraves] = {};
  uint8_t parsedCount = 0;

  const char* p = text;
  while (*p != '\0' && parsedCount < kMaxGraves) {
    const char* lineEnd = p;
    while (*lineEnd != '\0' && *lineEnd != '\n') ++lineEnd;

    // Five fields, separated by '|'. Anything less is a damaged line.
    const char* field[5] = {nullptr, nullptr, nullptr, nullptr, nullptr};
    const char* start = p;
    uint8_t found = 0;
    for (const char* q = p; q <= lineEnd; ++q) {
      if (q == lineEnd || *q == '|') {
        if (found < 5) field[found] = start;
        ++found;
        start = q + 1;
      }
    }
    // found counts separators + the final field, so a good line has exactly 5.
    if (found == 5) {
      Grave g;
      copyField(g.name, kGraveNameLength, field[0], field[1] - 1);
      unsigned minutes = 0, stage = 0, day = 0, care = 0;
      if (g.name[0] != '\0' &&
          sscanf(field[1], "%u", &minutes) == 1 && sscanf(field[2], "%u", &stage) == 1 &&
          sscanf(field[3], "%u", &day) == 1 && sscanf(field[4], "%u", &care) == 1) {
        g.minutes = static_cast<uint16_t>(minutes > 0xFFFFu ? 0xFFFFu : minutes);
        g.stage = static_cast<uint8_t>(stage > 255u ? 255u : stage);
        g.day = static_cast<uint16_t>(day > 0xFFFFu ? 0xFFFFu : day);
        g.care = static_cast<uint8_t>(care > 100u ? 100u : care);
        parsed[parsedCount] = g;
        ++parsedCount;
      }
    }

    p = lineEnd;
    if (*p == '\n') ++p;
    if (lineEnd == p) break;   // no progress: malformed tail, stop
  }

  // The file is newest-first, and add() inserts at the front, so push them in
  // backwards or the whole yard comes back reversed.
  for (uint8_t i = parsedCount; i > 0; --i) add(parsed[i - 1]);
  return count_;
}

void ratName(uint32_t seed, char* out, uint16_t size) {
  if (out == nullptr || size == 0) return;
  // A cheap integer mix, so two rats born in the same second do not share a name:
  // the seed is the boot counter, not the clock.
  uint32_t x = seed * 2654435761u;
  x ^= x >> 15;
  copyName(out, size, kNames[x % kNameCount]);
}

const char* graveEpitaph(uint8_t care) {
  if (care >= 70) return "a good life";
  if (care >= 40) return "was loved";
  return "gone too soon";
}

void formatAge(uint16_t minutes, char* out, uint16_t size) {
  if (out == nullptr || size == 0) return;
  if (minutes >= 2880) {
    snprintf(out, size, "%u days", static_cast<unsigned>(minutes / 1440));
  } else if (minutes >= 60) {
    snprintf(out, size, "%u h %02u", static_cast<unsigned>(minutes / 60),
             static_cast<unsigned>(minutes % 60));
  } else {
    snprintf(out, size, "%u min", static_cast<unsigned>(minutes));
  }
}

}  // namespace tama
