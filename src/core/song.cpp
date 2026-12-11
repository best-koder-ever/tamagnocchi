#include "core/song.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace tama {
namespace {

constexpr int kSemitone[7] = {9, 11, 0, 2, 4, 5, 7};   // A B C D E F G

bool isDigit(char c) { return c >= '0' && c <= '9'; }
bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\r'; }

int toInt(const char*& p, bool& ok) {
  while (isSpace(*p)) ++p;   // these are always called mid-line
  int v = 0;
  bool any = false;
  while (isDigit(*p)) {
    v = v * 10 + (*p - '0');
    ++p;
    any = true;
  }
  if (!any) ok = false;
  return v;
}

Wave waveByName(const char* name) {
  if (strcmp(name, "square") == 0) return Wave::Square;
  if (strcmp(name, "pulse") == 0) return Wave::Pulse;
  if (strcmp(name, "triangle") == 0) return Wave::Triangle;
  if (strcmp(name, "sine") == 0) return Wave::Sine;
  if (strcmp(name, "noise") == 0) return Wave::Noise;
  return Wave::Count;   // invalid
}

// One token, stopping at whitespace.
void nextWord(const char*& p, char* out, size_t size) {
  while (isSpace(*p)) ++p;
  size_t i = 0;
  while (*p != '\0' && !isSpace(*p) && i + 1 < size) out[i++] = *p++;
  out[i] = '\0';
}

}  // namespace

uint16_t noteHz(const char* name) {
  if (name == nullptr || name[0] == '\0') return 0;
  if (name[0] == 'R' || name[0] == 'r') return 0;   // a rest
  const char letter = name[0];
  int semis = -1;
  for (int i = 0; i < 7; ++i) {
    if ("ABCDEFG"[i] == letter) semis = kSemitone[i];
  }
  if (semis < 0) return 0;
  const char* p = name + 1;
  if (*p == '#') { ++semis; ++p; }
  else if (*p == 'b') { --semis; ++p; }
  if (!isDigit(*p)) return 0;
  int octave = 0;
  while (isDigit(*p)) octave = octave * 10 + (*p++ - '0');
  if (*p != '\0') return 0;   // trailing junk is not a note

  // A4 = 440 Hz, MIDI 69. C0 is MIDI 12, so the octave digit is (octave + 1) * 12.
  const int midi = semis + (octave + 1) * 12;
  if (midi < 12 || midi > 120) return 0;
  return static_cast<uint16_t>(440.0 * pow(2.0, (midi - 69) / 12.0) + 0.5);
}

uint32_t Song::durationMs() const {
  uint32_t end = 0;
  for (uint8_t i = 0; i < count; ++i) {
    const uint32_t e = events[i].startMs + events[i].durMs;
    if (e > end) end = e;
  }
  return end;
}

bool parseSong(const char* text, Song& out, const char** error) {
  out.count = 0;
  out.bpm = 120;
  out.sixteenthMs = 125;
  out.title[0] = '\0';
  if (error != nullptr) *error = "";

  if (text == nullptr) {
    if (error != nullptr) *error = "empty file";
    return false;
  }

  // Voice settings live in the header and apply to every note parsed afterwards.
  uint8_t waveOf[kSongVoices];
  uint8_t volOf[kSongVoices];
  for (uint8_t v = 0; v < kSongVoices; ++v) {
    waveOf[v] = static_cast<uint8_t>(Wave::Square);
    volOf[v] = 120;
  }

  // One line at a time, with the line's end known up front. The first version
  // skipped to the newline and then forgot to step over it, so every comment
  // turned the next line into an error.
  const char* cursor = text;
  while (*cursor != '\0') {
    const char* eol = cursor;
    while (*eol != '\0' && *eol != '\n') ++eol;

    const char* p = cursor;
    while (p < eol && isSpace(*p)) ++p;
    const bool blank = p == eol || *p == '#';

    if (!blank) {
      // Work on a copy so the token readers can use ordinary NUL-terminated
      // strings instead of bounded ones.
      char line[96];
      size_t n = 0;
      for (const char* q = p; q < eol && n + 1 < sizeof line; ++q) line[n++] = *q;
      line[n] = '\0';

      char word[24];
      const char* r = line;
      nextWord(r, word, sizeof word);

      if (strcmp(word, "bpm") == 0) {
        bool ok = true;
        const int bpm = toInt(r, ok);
        if (!ok || bpm < 20 || bpm > 400) {
          if (error != nullptr) *error = "bpm must be 20..400";
          return false;
        }
        out.bpm = static_cast<uint16_t>(bpm);
        out.sixteenthMs = static_cast<uint16_t>(60000 / (bpm * 4));
      } else if (strcmp(word, "title") == 0) {
        while (isSpace(*r)) ++r;
        size_t i = 0;
        while (*r != '\0' && i + 1 < sizeof out.title) out.title[i++] = *r++;
        out.title[i] = '\0';
      } else if (word[0] == 'v' && isDigit(word[1]) && word[2] == '\0') {
        const int v = word[1] - '0';
        if (v < 0 || v >= kSongVoices) {
          if (error != nullptr) *error = "voice must be 0..2";
          return false;
        }
        char wave[16];
        nextWord(r, wave, sizeof wave);
        const Wave w = waveByName(wave);
        if (w == Wave::Count) {
          if (error != nullptr) *error = "unknown waveform (square pulse triangle sine noise)";
          return false;
        }
        bool ok = true;
        const int vol = toInt(r, ok);
        if (!ok || vol < 0 || vol > 255) {
          if (error != nullptr) *error = "voice volume must be 0..255";
          return false;
        }
        waveOf[v] = static_cast<uint8_t>(w);
        volOf[v] = static_cast<uint8_t>(vol);
      } else if (isDigit(word[0])) {
        if (out.count >= kMaxSongEvents) {
          if (error != nullptr) *error = "too many notes";
          return false;
        }
        const int v = word[0] - '0';
        if (v < 0 || v >= kSongVoices) {
          if (error != nullptr) *error = "voice must be 0..2";
          return false;
        }
        bool ok = true;
        const int start = toInt(r, ok);
        char note[16];
        nextWord(r, note, sizeof note);
        const int len = toInt(r, ok);
        if (!ok || len <= 0) {
          if (error != nullptr) *error = "a note needs voice, start, name and length";
          return false;
        }
        const bool rest = note[0] == 'R' || note[0] == 'r';
        const uint16_t hz = noteHz(note);
        if (!rest && hz == 0) {
          if (error != nullptr) *error = "unknown note name";
          return false;
        }
        SongEvent& e = out.events[out.count++];
        // Times come from the tempo known at this point, so a file that sets bpm
        // after its notes is measured at the old tempo - which is why bpm goes
        // at the top, and the tests pin that behaviour rather than pretend.
        e.startMs = static_cast<uint16_t>(start * out.sixteenthMs);
        e.durMs = static_cast<uint16_t>(len * out.sixteenthMs);
        e.hz = hz;
        e.voice = static_cast<uint8_t>(v);
        e.volume = volOf[v];
        e.wave = static_cast<Wave>(waveOf[v]);
      } else {
        if (error != nullptr) *error = "unexpected word (bpm, title, v0..v2, or a note)";
        return false;
      }
    }

    cursor = (*eol == '\n') ? eol + 1 : eol;
  }

  if (out.count == 0) {
    if (error != nullptr) *error = "no notes";
    return false;
  }
  return true;
}

bool SongPlayer::update(uint32_t deltaMs) {
  if (!playing_ || paused_ || song_ == nullptr) return playing_;
  positionMs_ += deltaMs;
  if (positionMs_ >= song_->durationMs()) {
    positionMs_ = song_->durationMs();
    playing_ = false;
    return false;
  }
  return true;
}

void SongPlayer::voices(VoiceState out[kSongVoices]) const {
  for (uint8_t v = 0; v < kSongVoices; ++v) {
    out[v].hz = 0;
    out[v].volume = 0;
    out[v].wave = Wave::Square;
  }
  if (song_ == nullptr) return;
  for (uint8_t i = 0; i < song_->count; ++i) {
    const SongEvent& e = song_->events[i];
    if (e.voice >= kSongVoices) continue;
    if (positionMs_ < e.startMs) continue;
    if (positionMs_ >= static_cast<uint32_t>(e.startMs) + e.durMs) continue;
    // The first event that covers this moment wins for that voice, so two notes
    // on one voice never fight: the earlier one simply keeps the slot.
    if (out[e.voice].hz != 0) continue;
    out[e.voice].hz = e.hz;
    out[e.voice].volume = e.volume;
    out[e.voice].wave = e.wave;
  }
}

}  // namespace tama
