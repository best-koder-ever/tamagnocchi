// -----------------------------------------------------------------------------
// tamagnocchi — songs as data
//
// A track is a short text file on the card: three voices, notes written by name,
// positions and lengths in sixteenths. A few hundred bytes, so a track loads in
// one read and lives in RAM; nothing streams off the card while it plays.
//
// Text rather than a binary blob because a song is something a person may want
// to write by hand and fix with a text editor, and because the parser can then be
// tested from both ends - good files, and every kind of broken one.
// -----------------------------------------------------------------------------
#pragma once

#include <stdint.h>

#include "core/wave.h"

namespace tama {

constexpr uint8_t kSongVoices = 3;
// A 16-bar track of three voices is about 250 notes; 96 was enough for the two
// short built-ins and nothing else. The event is ten bytes, so the table is
// 2.5 KB in RAM, and two copies of a Song exist (the loader's and the app's).
constexpr uint8_t kMaxSongEvents = 255;

struct SongEvent {
  uint16_t startMs = 0;
  uint16_t durMs = 0;
  uint16_t hz = 0;      // 0 = rest
  uint8_t voice = 0;
  uint8_t volume = 0;
  Wave wave = Wave::Square;
};

struct Song {
  uint16_t bpm = 120;
  uint16_t sixteenthMs = 125;   // 60000 / (bpm * 4)
  uint8_t count = 0;
  SongEvent events[kMaxSongEvents];
  char title[24] = {0};

  uint32_t durationMs() const;
};

// Parses the text of a track. On failure returns false and points `error` at a
// fixed string saying which line was wrong and why - a silent "no songs" screen
// is worse than knowing the file is broken.
bool parseSong(const char* text, Song& out, const char** error);

// The pitch of a note name: "C5", "A#4", "Bb3", "R" for a rest. Returns 0 for a
// rest and for anything unrecognised, which the parser treats as an error.
uint16_t noteHz(const char* name);

// Plays a parsed song. Pure time -> voice state, so a test can ask "what is
// sounding at 3.4 s" instead of listening.
class SongPlayer {
 public:
  struct VoiceState {
    uint16_t hz = 0;      // 0 = silent
    uint8_t volume = 0;
    Wave wave = Wave::Square;
  };

  void play(const Song* song) {
    song_ = song;
    positionMs_ = 0;
    playing_ = song != nullptr;
  }
  void stop() { playing_ = false; }
  void setPaused(bool paused) { paused_ = paused; }
  bool paused() const { return paused_; }
  bool playing() const { return playing_; }
  const Song* song() const { return song_; }

  // Advances the play head. Returns false once the song has run out.
  bool update(uint32_t deltaMs);
  uint32_t positionMs() const { return positionMs_; }
  uint32_t durationMs() const { return song_ == nullptr ? 0 : song_->durationMs(); }

  // What each voice should be sounding right now.
  void voices(VoiceState out[kSongVoices]) const;

 private:
  const Song* song_ = nullptr;
  uint32_t positionMs_ = 0;
  bool playing_ = false;
  bool paused_ = false;
};

}  // namespace tama
