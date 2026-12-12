// -----------------------------------------------------------------------------
// tamagnocchi — sound effects as data
//
// A squeak is a handful of notes, so sounds are tables rather than sampled
// clips: a few dozen bytes each instead of kilobytes, and no SD read on the hot
// path. Everything here is pure, so the sequencer can be tested on the host and
// the HAL only has to turn a frequency into a pin.
// -----------------------------------------------------------------------------
#pragma once

#include <stdint.h>

#include "core/wave.h"

namespace tama {

enum class Sfx : uint8_t {
  Blip,    // a button, quiet and short
  Yes,     // something worked
  No,      // it did not
  Eat,     // feeding
  Play,    // starting a game
  Coin,    // buying, or being paid
  Win,     // a good run
  Lose,    // a poor run
  Faint,   // the rat went down
  // The fight. Appended, never inserted: the enum is indexed by table position.
  Punch,   // a glove landing
  Bonk,    // cartoon impact, high and silly
  Boing,   // a bounce off the floor
  Special, // the big one
  Taunt,   // Calvin being pleased with himself
  Count,
};

struct Note {
  uint16_t hz;   // 0 = rest
  uint16_t ms;
};

const Note* sfxNotes(Sfx sfx, uint8_t& count);

// How an effect should sound, not just what pitch it is. A coin is a thin pulse,
// a faint is a hiss; the mixer can make both, so the difference lives in data.
struct SfxStyle {
  Wave wave;
  uint8_t volume;   // 0..255, before the master volume
};

SfxStyle sfxStyle(Sfx sfx);

// The frequency to output `elapsedMs` into the clip, or 0 for silence. Returns 0
// once the clip has finished, so the caller can stop.
uint16_t frequencyAt(const Note* notes, uint8_t count, uint32_t elapsedMs);

// Total length of a clip in milliseconds.
uint32_t durationMs(const Note* notes, uint8_t count);

}  // namespace tama
