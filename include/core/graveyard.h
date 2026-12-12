// The graveyard: the rats that have died, kept so they are not simply deleted.
//
// This is the one feature that came straight out of reading what players of these
// toys ask for. From a thread on the genre, verbatim: "when it dies have a little
// funeral service... a graveyard". A pet that is silently replaced teaches the
// player that the pet did not matter; a row of small graves teaches the opposite,
// and it costs almost nothing to keep.
//
// Pure data and text, no card and no clock, so the whole thing is testable on the
// host: the product layer owns the file, exactly like the music player and the
// comic reader.
//
// The text format is one grave per line, newest first:
//
//     Nutmeg|42|2|3|74
//     name   |  | |  `- care quality at death, 0..100
//            |  | `---- day it died
//            |  `------ stage it reached, as pet.h's Stage
//            `--------- minutes it lived
//
// Parsing is deliberately forgiving: a line that does not make sense is skipped
// rather than aborting the file, because a half-written line is what a power cut
// during a save looks like, and losing one grave must not lose the other eleven.
#pragma once

#include <stdint.h>

namespace tama {

constexpr uint8_t kMaxGraves = 12;
constexpr uint8_t kGraveNameLength = 10;   // 9 characters and a terminator
// Twelve lines of about thirty characters, with room to spare.
constexpr uint16_t kGraveTextSize = 512;

struct Grave {
  char name[kGraveNameLength] = {0};
  uint16_t minutes = 0;
  uint8_t stage = 0;
  uint16_t day = 0;
  uint8_t care = 0;
};

class Graveyard {
 public:
  // Newest first. When the yard is full the oldest falls off the end: a list
  // that silently stops recording is worse than one that forgets the beginning.
  void add(const Grave& grave);

  uint8_t count() const { return count_; }
  const Grave& at(uint8_t index) const;
  void clear();

  // Serialise to a caller-owned buffer. Returns the number of characters written
  // (excluding the terminator), or 0 if the buffer is too small to hold the whole
  // yard - a truncated file would lose graves on the next read.
  uint16_t toText(char* out, uint16_t size) const;

  // Read back what toText wrote. Anything unparseable is skipped. Returns how
  // many graves were actually loaded.
  uint8_t fromText(const char* text);

 private:
  Grave graves_[kMaxGraves] = {};
  uint8_t count_ = 0;
};

// A name, chosen from a fixed list by a seed rather than typed: the toy has a
// joystick and one button, so a name entry screen is not on the table. Pure and
// deterministic, which is what lets a test pin it.
void ratName(uint32_t seed, char* out, uint16_t size);

// A one-line epitaph from how well the rat was looked after. Three bands, so a
// neglected rat is not told it had a lovely time.
const char* graveEpitaph(uint8_t care);

// "12 min", "3 h 05", "2 days": the same wording the home screen uses, so the
// graveyard does not invent a second way to say an age.
void formatAge(uint16_t minutes, char* out, uint16_t size);

}  // namespace tama
