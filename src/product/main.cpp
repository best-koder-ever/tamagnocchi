// -----------------------------------------------------------------------------
// tamagnocchi — the product firmware
//
// This file is deliberately thin: it owns the pins, the clock and the SD card,
// and nothing else. Every decision the player can see lives in app::App, which
// is why the simulator and the tests exercise the same code that runs here.
//
// Wiring is in docs/pins.md and must be changed there first.
// -----------------------------------------------------------------------------

#include <Arduino.h>
#include <SdFat.h>

#include "app/app.h"
#include "core/governor.h"
#include "core/save.h"
#include "app/builtin_comic.h"
#include "core/builtin_packs.h"
#include "core/builtin_story.h"
#include "core/crc32.h"
#include "core/pcm.h"
#include "core/story.h"
#include "core/wav.h"
#include "hal/backlight.h"
#include "hal/flashid.h"
#include "app/builtin_songs.h"
#include "core/song.h"
#include "gfx/canvas.h"
#include "gfx/sprite.h"
#include "hal/audio.h"
#include "hal/stick.h"
#include "hal/display.h"

namespace {

// --- displays: shared SPI0, separate chip selects ---
constexpr uint8_t kTftSck = 18;
constexpr uint8_t kTftMosi = 19;
constexpr uint8_t kTftDc = 16;

// --- microSD on SPI1, so a card read can never stall a pixel ---
constexpr uint8_t kSdCs = 13;

// --- controls ---
constexpr uint8_t kJoyX = 26;
constexpr uint8_t kJoyY = 27;
constexpr uint8_t kJoySw = 22;
constexpr uint8_t kSpeaker = 6;
constexpr uint8_t kPiezo = 7;   // the buzzer: the same PWM slice's other channel, in phase
constexpr uint8_t kLed = 25;

// --- save files: two alternating slots, never one ---
constexpr const char* kSlot0 = "/tama/slot0";
constexpr const char* kSlot1 = "/tama/slot1";
// Per-unit display calibration: the two panels are not guaranteed identical, and
// one may be mounted the other way up. Saved on the card so it survives a flash.
constexpr const char* kDisplayCfg = "/tama/display.txt";
// The graveyard. Its own file, not a field in the save slot: it only ever grows
// at one end, it is written once per death rather than once per five seconds,
// and keeping it out of the save record means a corrupt yard cannot cost the
// player their pet.
constexpr const char* kGraveFile = "/tama/graves.txt";
// The config file keeps a seventh field where the gamma profile used to live.
// It is written as 0 and ignored on read, so an older `display.txt` still loads
// into the right fields instead of shifting brightness into the gamma slot.
// Backlight. Pins only work after the module's LED wire is moved off 3V3; until
// then this writes to a pin nothing is listening to, which is harmless.
constexpr int8_t kBacklightA = 8;
constexpr int8_t kBacklightB = 9;
tama::hal::Backlight g_backlight;
bool g_calibrate = false;   // the calibration pattern instead of the app

// The frame interval for the diagnostic tuner, which redraws both panels in
// full every frame and so cannot hold 30 fps. The product loop asks the
// governor instead (tama::FrameGovernor::targetFrameUs).
constexpr uint32_t kFrameUs = 33300;
// kRowsPerFrame lives in core/governor.h, next to the budget it spends.
constexpr uint32_t kSaveIntervalMs = 3000;

tama::hal::DualPanel panels;
tama::hal::AudioEngine buzzer;
tama::Out g_fxRoute = tama::Out::Buzzer;

// s = speaker only, b = buzzer only, x = both. One letter per voice, so the
// split can be read back over serial instead of being judged by ear.
char routeChar(tama::Out out) {
  return out == tama::Out::Buzzer ? 'b' : out == tama::Out::Both ? 'x' : out == tama::Out::Speaker ? 's' : '?';
}   // where the one-shot effects go; 'e' cycles it
SdFs sd;
tama::app::App app;

uint16_t g_bufA[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
uint16_t g_bufB[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
tama::gfx::Canvas g_canvasA(g_bufA, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);
tama::gfx::Canvas g_canvasB(g_bufB, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);

bool g_mounted = false;

// A track is twenty megabytes, so the room left on the card decides whether an
// upload can work. Rounded down: "0 MB free" is the honest answer under a
// megabyte, and the only question being asked is "is there space for a song".
uint32_t cardFreeMb() {
  if (!g_mounted) return 0;
  const uint32_t clusters = static_cast<uint32_t>(sd.freeClusterCount());
  return static_cast<uint32_t>((static_cast<uint64_t>(clusters) * sd.bytesPerCluster()) /
                               (1024ull * 1024ull));
}

uint8_t g_writeSlot = 0;
uint16_t g_sequence = 0;
uint32_t g_lastSaveMs = 0;
uint32_t g_lastFrameUs = 0;
uint32_t g_bootMs = 0;
tama::FrameGovernor g_gov;
uint32_t g_day = 0;
bool g_prevButton = false;
bool g_tuningB = true;   // which panel the tuning keys affect
bool g_diag = false;     // orientation test pattern on both panels
bool g_tune = false;     // on-device display tuning, driven by the joystick
uint32_t g_tuneIdleMs = 0;
uint32_t g_tuneLastMs = 0;
bool g_tunePrevUp = false;
bool g_tunePrevDown = false;
bool g_tunePrevLeft = false;
bool g_tunePrevRight = false;
int g_centreX = 2048;   // measured at boot, never assumed: these pots are not
int g_centreY = 2048;   // centred on 2048 and a wrong centre reads as "held"

// ---------------------------------------------------------------------------
// music: the card side of the player
//
// The app knows what to do with a Song but nothing about files, so this is where
// the folder is scanned and a requested track is read and parsed. A song is a few
// hundred bytes of text, so it loads in one read at the moment the player picks
// it - nothing streams while it plays.
// ---------------------------------------------------------------------------
constexpr const char* kMusicDir = "/tama/music";
uint8_t g_songCount = 0;
char g_songNames[tama::app::kMaxSongs][tama::app::kSongNameLength];
const char* g_songNamePtrs[tama::app::kMaxSongs];
char g_songText[8192];   // a full 16-bar track is about 4 KB of text

uint8_t scanSongs();

// Comics work the same way as music: the firmware brings its own, because the
// card is on SPI1 and never appears as a host drive. The whole file is held in
// RAM while it is open - one page of art is decoded straight into the panel
// canvas, so this buffer is the only cost, and the sample is 13 KB.
constexpr const char* kComicDir = "/tama/comics";
constexpr uint32_t kComicBufferBytes = 32 * 1024;   // about ten pages of art
uint8_t g_comicBytes[kComicBufferBytes];

void installComicIfEmpty() {
  FsFile dir = sd.open(kComicDir);
  if (dir) {
    FsFile entry;
    bool any = false;
    while (!any && entry.openNext(&dir, O_RDONLY)) {
      char name[64];
      entry.getName(name, sizeof name);
      entry.close();
      const size_t len = strlen(name);
      if (len > 4 && strcmp(name + len - 4, ".tbc") == 0) any = true;
    }
    dir.close();
    if (any) return;
  }
  char path[64];
  snprintf(path, sizeof path, "%s/%s", kComicDir, tama::kBuiltinComicFile);
  FsFile f = sd.open(path, O_WRONLY | O_CREAT | O_TRUNC);
  if (!f) {
    Serial.printf("comic: cannot write %s\n", path);
    return;
  }
  const size_t wrote = f.write(tama::kBuiltinComic, tama::kBuiltinComicBytes);
  f.close();
  Serial.printf("comic: installed %s (%u of %u bytes)\n", path, static_cast<unsigned>(wrote),
                static_cast<unsigned>(tama::kBuiltinComicBytes));
}

// The comics on the card, by name. The app keeps the names and asks for one at a
// time, because a second full comic does not fit in RAM alongside the first.
uint8_t g_comicCount = 0;
char g_comicNames[tama::app::kMaxComics][tama::app::kSongNameLength];
const char* g_comicNamePtrs[tama::app::kMaxComics];

uint8_t scanComics() {
  uint8_t n = 0;
  FsFile dir = sd.open(kComicDir);
  if (!dir) return 0;
  FsFile entry;
  while (n < tama::app::kMaxComics && entry.openNext(&dir, O_RDONLY)) {
    char name[tama::app::kSongNameLength];
    entry.getName(name, sizeof name);
    entry.close();
    const size_t len = strlen(name);
    if (len <= 4 || strcmp(name + len - 4, ".tbc") != 0) continue;
    // The .tbc is kept in the name: it tells the player these are comics and not
    // the songs above them in another menu.
    snprintf(g_comicNames[n], tama::app::kSongNameLength, "%s", name);
    g_comicNamePtrs[n] = g_comicNames[n];
    ++n;
  }
  dir.close();
  return n;
}

// Reads one comic into the buffer the app borrows. Returns false with a printed
// reason, because a silent "it will not open" is the worst possible answer.
bool loadComic(uint8_t index) {
  if (index >= g_comicCount) return false;
  char path[72];
  snprintf(path, sizeof path, "%s/%s", kComicDir, g_comicNames[index]);
  FsFile f = sd.open(path, O_RDONLY);
  if (!f) {
    Serial.printf("comic: cannot open %s\n", path);
    app.setComic(nullptr, 0);
    return false;
  }
  const int size = static_cast<int>(f.size());
  if (size <= 0 || static_cast<uint32_t>(size) > kComicBufferBytes) {
    Serial.printf("comic: %s is %d bytes, buffer is %u\n", path, size,
                  static_cast<unsigned>(kComicBufferBytes));
    f.close();
    app.setComic(nullptr, 0);
    return false;
  }
  const int got = static_cast<int>(f.read(g_comicBytes, static_cast<size_t>(size)));
  f.close();
  app.setComic(g_comicBytes, static_cast<uint32_t>(got));
  Serial.printf("comic: loaded %s (%d bytes, %u pages, error=%d)\n", path, got,
                static_cast<unsigned>(app.comicPages()), static_cast<int>(app.comicError()));
  return true;
}

// Content packs: text files a game reads when it starts (a level table, a
// story). The bytes borrow the comic buffer - a game and a comic are never open
// at once - so a pack costs no RAM of its own. A pack the card does not have is
// simply not loaded: the game keeps its built-in default in flash.
constexpr uint32_t kPackBufferBytes = 16 * 1024;

bool servePack(const char* path) {
  // Packs only ever live in the two content folders, under a plain name. A path
  // here is a fixed string in firmware, but a card is somebody else's data and
  // the check costs nothing.
  const bool inLevels = strncmp(path, "/tama/levels/", 13) == 0 && strchr(path + 13, '/') == nullptr;
  const bool inStories = strncmp(path, "/tama/stories/", 14) == 0 && strchr(path + 14, '/') == nullptr;
  if ((!inLevels && !inStories) || strstr(path, "..") != nullptr) {
    Serial.printf("pack: refusing %s\n", path);
    app.providePack(nullptr, 0);
    return false;
  }
  FsFile f = sd.open(path, O_RDONLY);
  if (!f) {
    Serial.printf("pack: no %s, the game keeps its built-in copy\n", path);
    app.providePack(nullptr, 0);
    return false;
  }
  const int size = static_cast<int>(f.size());
  if (size <= 0 || static_cast<uint32_t>(size) > kPackBufferBytes) {
    Serial.printf("pack: %s is %d bytes, buffer is %u\n", path, size,
                  static_cast<unsigned>(kPackBufferBytes));
    f.close();
    app.providePack(nullptr, 0);
    return false;
  }
  const int got = static_cast<int>(f.read(g_comicBytes, static_cast<size_t>(size)));
  f.close();
  if (got <= 0) {
    Serial.printf("pack: could not read %s\n", path);
    app.providePack(nullptr, 0);
    return false;
  }
  Serial.printf("pack: loaded %s (%d bytes)\n", path, got);
  app.providePack(reinterpret_cast<const char*>(g_comicBytes), static_cast<uint32_t>(got));
  return true;
}

// Every content pack (the story, the wave table) lives on the card so it can
// be rewritten on a computer without a compiler. A card that has no copy gets
// the built-in one written once; flash keeps that same text as the fallback, so
// a missing or broken file on the card leaves the game playable (see servePack).
void installPacksIfMissing() {
  for (uint8_t i = 0; i < tama::kBuiltinPackCount; ++i) {
    const tama::BuiltinPack& p = tama::kBuiltinPacks[i];
    char dir[48];
    snprintf(dir, sizeof dir, "%s", p.path);
    char* slash = strrchr(dir, '/');
    if (slash != nullptr) {
      *slash = '\0';
      if (!sd.exists(dir)) sd.mkdir(dir);
    }
    if (sd.exists(p.path)) continue;
    FsFile f = sd.open(p.path, O_WRONLY | O_CREAT | O_TRUNC);
    if (!f) {
      Serial.printf("pack: cannot write %s\n", p.path);
      continue;
    }
    const size_t wrote = f.write(p.text, p.length);
    f.close();
    Serial.printf("pack: installed %s (%u of %u bytes)\n", p.path, static_cast<unsigned>(wrote),
                  static_cast<unsigned>(p.length));
  }
}

// The card is on SPI1 and never appears as a host drive, so the firmware brings
// its own tracks: any built-in song that is not on the card is written there, the
// same rule the level and story packs follow. It used to install only when the
// folder was empty, which meant a track added in a firmware update never reached
// a card that already had music on it. A file that is already there is left
// alone, so an edited track is never overwritten.
void installSongsIfMissing() {
  uint8_t count = 0;
  const tama::BuiltinSong* songs = tama::builtinSongs(count);
  for (uint8_t i = 0; i < count; ++i) {
    char path[64];
    snprintf(path, sizeof path, "%s/%s", kMusicDir, songs[i].filename);
    if (sd.exists(path)) continue;
    FsFile f = sd.open(path, O_WRONLY | O_CREAT | O_TRUNC);
    if (!f) {
      Serial.printf("music: cannot write %s\n", path);
      continue;
    }
    const size_t len = strlen(songs[i].text);
    const size_t wrote = f.write(songs[i].text, len);
    f.close();
    Serial.printf("music: installed %s (%u of %u bytes)\n", path, static_cast<unsigned>(wrote),
                  static_cast<unsigned>(len));
  }
}

uint8_t scanSongs() {
  uint8_t n = 0;
  FsFile dir = sd.open(kMusicDir);
  if (!dir) return 0;
  FsFile entry;
  while (n < tama::app::kMaxSongs && entry.openNext(&dir, O_RDONLY)) {
    char name[tama::app::kSongNameLength];
    entry.getName(name, sizeof name);
    entry.close();
    const size_t len = strlen(name);
    // Two kinds of track share the folder: a .sng is notes and loads in one
    // read, a .wav is a recording and is streamed off the card while it plays.
    // The player does not care which; main.cpp picks the reader by extension.
    if (len < 5 || (strcmp(name + len - 4, ".sng") != 0 && strcmp(name + len - 4, ".wav") != 0)) {
      continue;
    }
    snprintf(g_songNames[n], tama::app::kSongNameLength, "%s", name);
    g_songNamePtrs[n] = g_songNames[n];
    ++n;
  }
  dir.close();
  return n;
}

// Which reader a track needs: a .wav is streamed, anything else is parsed as a
// .sng.
bool isWavName(uint8_t index) {
  if (index >= tama::app::kMaxSongs) return false;
  const size_t len = strlen(g_songNames[index]);
  return len >= 4 && strcmp(g_songNames[index] + len - 4, ".wav") == 0;
}

// Loads track `index` into `out`. Returns false with a printed reason, because a
// silent "it will not play" is the worst possible answer.
bool loadSong(uint8_t index, tama::Song& out) {
  if (index >= tama::app::kMaxSongs || g_songNames[index][0] == '\0') return false;
  char path[64];
  snprintf(path, sizeof path, "%s/%s", kMusicDir, g_songNames[index]);
  FsFile f = sd.open(path, O_RDONLY);
  if (!f) {
    Serial.printf("music: cannot open %s\n", path);
    return false;
  }
  const int n = f.read(g_songText, sizeof g_songText - 1);
  f.close();
  if (n <= 0) {
    Serial.printf("music: %s is empty\n", path);
    return false;
  }
  g_songText[n] = '\0';
  const char* err = "";
  if (!tama::parseSong(g_songText, out, &err)) {
    Serial.printf("music: %s: %s\n", path, err);
    return false;
  }
  Serial.printf("music: %s ok, %u notes, %lu ms\n", path, static_cast<unsigned>(out.count),
                static_cast<unsigned long>(out.durationMs()));
  return true;
}

// ---------------------------------------------------------------------------
// streamed tracks
//
// A .sng is notes and lives in RAM; a WAV is a recording of a few dozen
// megabytes and is read while it plays. The card cannot be touched from the
// audio interrupt (7.9 ms per block), so the main loop reads the file into a
// ring (core/pcm.h) and the interrupt takes a block per refill. Between the two
// there is no lock: one index each.
// ---------------------------------------------------------------------------
constexpr uint32_t kDacRateHz = 32470;   // 133 MHz / 4096: the only rate the DAC has
constexpr uint32_t kPcmChunk = 256;      // samples per card read (one DMA block)

tama::PcmRing g_ring;
int16_t g_pcmBuf[kPcmChunk];

struct WavTrack {
  bool open = false;
  bool feeding = false;      // the ring is being filled because the app wants sound
  FsFile file;
  uint32_t dataOffset = 0;   // where the samples start in the file
  uint32_t dataBytes = 0;    // how many of them there are
  uint32_t rate = 0;
  uint32_t fileRead = 0;     // bytes read out of the data chunk since the open
  uint32_t poppedAtOpen = 0; // g_ring.popped() when this file was opened
  uint32_t pumpUs = 0;       // how long the last ring refill took
  uint32_t pumpMaxUs = 0;    // and the worst one since the track started
  uint32_t pumps = 0;        // calls that found work to do
  uint32_t pushed = 0;       // samples handed to the ring since the open
  uint32_t calls = 0;        // every call, including the ones that found the ring full
  uint16_t ringAfter = 0;    // the ring right after the last refill
  uint32_t starts = 0;       // how often the stream was (re)started
  uint32_t stops = 0;        // and how often it was paused or left
  uint32_t fullSkips = 0;    // calls that found the ring with no room
  uint32_t readUs = 0;       // time spent in the card read
  uint32_t lowCalls = 0;     // calls that found the ring below half
  uint32_t lastWorkUs = 0;   // when the last refill actually read something
  uint32_t maxGapUs = 0;     // and the longest wait between two of those
};
WavTrack g_wav;

void closeWav() {
  if (!g_wav.open) return;
  buzzer.enableStream(false);
  g_wav.file.close();
  g_ring.reset();
  g_wav = WavTrack{};
}

// Opens track `index` as a stream. Returns its duration in ms, or 0 with the
// reason printed - the same contract loadSong has for a broken .sng.
uint32_t openWav(uint8_t index) {
  if (index >= tama::app::kMaxSongs || g_songNames[index][0] == '\0') return 0;
  char path[64];
  snprintf(path, sizeof path, "%s/%s", kMusicDir, g_songNames[index]);
  closeWav();
  if (!g_wav.file.open(path, O_RDONLY)) {
    Serial.printf("music: cannot open %s\n", path);
    return 0;
  }
  uint8_t head[96];
  const int n = g_wav.file.read(head, sizeof head);
  tama::WavInfo info;
  const char* err = "";
  if (n <= 0 || !tama::parseWavHeader(head, static_cast<size_t>(n), info, &err)) {
    Serial.printf("music: %s: %s\n", path, n <= 0 ? "empty" : err);
    g_wav.file.close();
    return 0;
  }
  const uint32_t fileBytes = static_cast<uint32_t>(g_wav.file.fileSize());
  uint32_t bytes = info.dataBytes;
  if (bytes == 0 || bytes > fileBytes - info.dataOffset) bytes = fileBytes - info.dataOffset;
  bytes &= ~1u;   // whole 16-bit samples only
  if (bytes < 2) {
    Serial.printf("music: %s: no samples\n", path);
    g_wav.file.close();
    return 0;
  }
  if (!g_wav.file.seekSet(info.dataOffset)) {
    Serial.printf("music: %s: cannot seek to the samples\n", path);
    g_wav.file.close();
    return 0;
  }
  g_wav.dataOffset = info.dataOffset;
  g_wav.dataBytes = bytes;
  g_wav.rate = info.rate;
  g_wav.poppedAtOpen = g_ring.popped();
  g_wav.fileRead = 0;
  g_wav.open = true;
  g_wav.feeding = false;
  g_ring.reset();
  buzzer.attachStream(&g_ring);
  buzzer.clearStreamStats();
  const uint32_t ms = g_wav.dataBytes / 2 * 1000u / g_wav.rate;
  Serial.printf("music: %s ok, %lu Hz %s, %lu ms (%lu KB streamed)\n", path,
                static_cast<unsigned long>(g_wav.rate),
                g_wav.rate == kDacRateHz ? "= the DAC" : "PLAYS AT THE DAC RATE - not converted",
                static_cast<unsigned long>(ms), static_cast<unsigned long>(bytes / 1024));
  return ms;
}

// Samples the audio has actually played since this file was opened, wrapped at
// the end of the track: the file loops, and this is also the position the
// screen shows - one clock, the audio's.
uint32_t wavPlayedSamples() {
  if (!g_wav.open || g_wav.dataBytes == 0) return 0;
  const uint32_t total = g_wav.dataBytes / 2;
  return (g_ring.popped() - g_wav.poppedAtOpen) % total;
}

// Keep the ring full: read from wherever the file is, wrap at the end of the
// track, and never more than the ring has room for.
void pumpWav() {
  if (!g_wav.open || !g_wav.feeding) return;
  ++g_wav.calls;
  const uint32_t t0 = micros();
  uint32_t room = g_ring.space();
  if (room < kPcmChunk) ++g_wav.fullSkips;
  if (g_ring.buffered() < 2048) ++g_wav.lowCalls;
  while (room >= kPcmChunk) {
    if (g_wav.fileRead >= g_wav.dataBytes) {
      // Loop: the end of the track is the start of the next one. The ring keeps
      // what is left of the old pass, so the seam has no silence in it.
      if (!g_wav.file.seekSet(g_wav.dataOffset)) {
        Serial.printf("music: cannot rewind the stream\n");
        g_wav.feeding = false;
        return;
      }
      g_wav.fileRead = 0;
    }
    uint32_t want = g_wav.dataBytes - g_wav.fileRead;
    if (want > kPcmChunk * 2) want = kPcmChunk * 2;
    const uint32_t rd0 = micros();
    const int got = g_wav.file.read(g_pcmBuf, want);
    g_wav.readUs += micros() - rd0;
    if (got <= 0 || (got & 1) != 0) {
      Serial.printf("music: read error at %lu of %lu\n", static_cast<unsigned long>(g_wav.fileRead),
                    static_cast<unsigned long>(g_wav.dataBytes));
      g_wav.feeding = false;
      return;
    }
    g_wav.fileRead += static_cast<uint32_t>(got);
    const uint32_t pushed = g_ring.push(g_pcmBuf, static_cast<uint32_t>(got) / 2);
    g_wav.pushed += pushed;
    room = g_ring.space();
    if (pushed == 0) break;
    ++g_wav.pumps;
  }
  g_wav.ringAfter = static_cast<uint16_t>(g_ring.buffered());
  if (g_ring.pushed() != 0) {
    const uint32_t nowUs = micros();
    if (g_wav.lastWorkUs != 0 && nowUs - g_wav.lastWorkUs > g_wav.maxGapUs) {
      g_wav.maxGapUs = nowUs - g_wav.lastWorkUs;
    }
    g_wav.lastWorkUs = nowUs;
  }
  g_wav.pumpUs = micros() - t0;
  if (g_wav.pumpUs > g_wav.pumpMaxUs) g_wav.pumpMaxUs = g_wav.pumpUs;
}

// The device side of a streamed track: the app says whether it should sound and
// where it is; this seeks, feeds and reports back. Called once per frame.
void serviceWavStream() {
  if (!g_wav.open) return;
  const bool want = app.streamWanted();
  if (want && !g_wav.feeding) {
    ++g_wav.starts;
    // Start or resume: go to where the audio got to, drop whatever the ring
    // still held from before, then let the interrupt have it.
    const uint32_t at = g_wav.dataOffset + wavPlayedSamples() * 2;
    if (g_wav.file.seekSet(at)) g_wav.fileRead = at - g_wav.dataOffset;
    g_ring.reset();
    buzzer.clearStreamStats();
    g_wav.feeding = true;
    buzzer.enableStream(true);
  } else if (!want && g_wav.feeding) {
    ++g_wav.stops;
    // Pause, or the screen was left: the interrupt fades out within a block and
    // stops popping. The ring keeps its contents, which the resume path drops.
    g_wav.feeding = false;
    buzzer.enableStream(false);
  }
  pumpWav();
  app.setStreamPosition(wavPlayedSamples() * 1000u / g_wav.rate);
}

bool mountCard() {
  SdSpiConfig cfg(kSdCs, DEDICATED_SPI, SD_SCK_MHZ(12), &SPI1);
  if (!sd.begin(cfg)) return false;
  if (!sd.exists("/tama")) sd.mkdir("/tama");   // a blank card needs no prep
  if (!sd.exists(kMusicDir)) sd.mkdir(kMusicDir);
  return true;
}

// Reads both slots and keeps the newest valid one. A missing or corrupt card is
// a fresh start, never a fatal error (constitution 5).
bool loadSave() {
  if (!g_mounted) return false;
  uint8_t a[tama::save::kRecordSize] = {0};
  uint8_t b[tama::save::kRecordSize] = {0};
  bool gotA = false, gotB = false;

  FsFile f;
  if (f.open(kSlot0, O_RDONLY)) {
    gotA = f.read(a, sizeof a) == static_cast<int>(sizeof a);
    f.close();
  }
  if (f.open(kSlot1, O_RDONLY)) {
    gotB = f.read(b, sizeof b) == static_cast<int>(sizeof b);
    f.close();
  }
  if (!gotA && !gotB) return false;

  tama::save::Record rec;
  bool usedB = false;
  if (!tama::save::chooseNewest(a, b, rec, usedB)) return false;

  app.fromRecord(rec);
  g_sequence = static_cast<uint16_t>(rec.sequence + 1);
  g_writeSlot = usedB ? 0 : 1;   // write to the *other* slot next
  g_day = rec.day;
  return true;
}

void writeSave() {
  if (!g_mounted) return;
  tama::save::Record rec;
  app.toRecord(rec, g_writeSlot, g_sequence);
  uint8_t bytes[tama::save::kRecordSize];
  tama::save::encode(rec, bytes);

  // Write the older slot, so a cut mid-write still leaves a valid peer.
  const char* path = g_writeSlot == 0 ? kSlot0 : kSlot1;
  FsFile f;
  if (!f.open(path, O_WRONLY | O_CREAT | O_TRUNC)) return;
  const bool ok = f.write(bytes, sizeof bytes) == static_cast<int>(sizeof bytes);
  f.close();
  if (!ok) return;

  g_writeSlot ^= 1;
  ++g_sequence;
  g_lastSaveMs = millis();
}

// A KY-023 does not sit at mid-scale, and one of ours rests near 512. Assuming
// 2048 made a resting stick read as "held hard left", which the app correctly
// took as "go back" - so every screen exited as soon as it opened. Measure the
// rest position instead.
void calibrateStick() {
  // Explicit, because the mapping's units depend on it and the core's default is
  // 10 bits: a stick at rest reads 512 there, which looked like a centred stick
  // and hid the scale error for months.
  analogReadResolution(tama::hal::kStickAdcBits);
  constexpr int kSamples = 24;
  long sumX = 0, sumY = 0;
  for (int i = 0; i < kSamples; ++i) {
    sumX += analogRead(kJoyX);
    sumY += analogRead(kJoyY);
    delay(2);
  }
  g_centreX = static_cast<int>(sumX / kSamples);
  g_centreY = static_cast<int>(sumY / kSamples);
  // Swallow a button already held at power-on, so it is not mistaken for a
  // deliberate press on the first frame.
  g_prevButton = digitalRead(kJoySw) == LOW;
  Serial.printf("stick centre x=%d y=%d (%d-bit adc) button=%d\n", g_centreX, g_centreY,
                tama::hal::kStickAdcBits, g_prevButton ? 1 : 0);
}

// The mapping is hal::stickAxis, so it can be tested from both ends of the range.
// It used to divide by a hardcoded 1800 counts, which is a 12-bit figure: with
// the core's default 10-bit ADC a full push became 28 units, under the app's 55
// deadzone, and the stick did nothing at all.
tama::hal::StickRange g_rangeX;
tama::hal::StickRange g_rangeY;

// The KY-023 sits a quarter turn anticlockwise in the case, so its pots are
// turned into the screen's axes in one place: see hal::turnStick.
constexpr tama::hal::StickTurn kStickTurn = tama::hal::StickTurn::Ccw90;

int8_t axis(int raw, int centre) { return tama::hal::stickAxis(raw, centre); }

// The two pots as the module itself sees them, still -100..100 in the module's
// own frame.
tama::hal::StickVector readStickModule() {
  const int rawX = analogRead(kJoyX);
  const int rawY = analogRead(kJoyY);
  // Learn how far this stick actually travels, so "pushed all the way" is 100
  // whatever the module's swing turns out to be. Per pot, so a turn of the
  // module does not mix one pot's span into the other's.
  g_rangeX.observe(rawX, g_centreX);
  g_rangeY.observe(rawY, g_centreY);
  return {g_rangeX.map(rawX, g_centreX), g_rangeY.map(rawY, g_centreY)};
}

// The same reading in the screen's axes: +x right, +y up.
tama::hal::StickVector readStick() { return tama::hal::turnStick(readStickModule(), kStickTurn); }

// Joystick -> the app's -100..100 normalised input.
void readInput(tama::Input& in) {
  const tama::hal::StickVector v = readStick();
  in.x = v.x;
  in.y = v.y;

  const bool down = digitalRead(kJoySw) == LOW;
  in.pressed = down && !g_prevButton;
  in.button = down;
  g_prevButton = down;
}

const char* screenName(tama::app::Screen s) {
  switch (s) {
    case tama::app::Screen::Home: return "home";
    case tama::app::Screen::Menu: return "menu";
    case tama::app::Screen::Games: return "games";
    case tama::app::Screen::Shop: return "shop";
    case tama::app::Screen::Game: return "game";
    case tama::app::Screen::Result: return "result";
    case tama::app::Screen::Stats: return "stats";
    case tama::app::Screen::Music: return "music";
    case tama::app::Screen::Comics: return "comics";
    case tama::app::Screen::Comic: return "comic";
    case tama::app::Screen::Funeral: return "funeral";
    case tama::app::Screen::Graveyard: return "graveyard";
    case tama::app::Screen::Fight: return "fight";
  }
  return "?";
}

void loadGraveyard() {
  if (!g_mounted) return;
  FsFile f;
  if (!f.open(kGraveFile, O_RDONLY)) return;
  char buf[tama::kGraveTextSize] = {0};
  const int n = f.read(buf, sizeof buf - 1);
  f.close();
  if (n <= 0) return;
  buf[n] = '\0';
  tama::Graveyard yard;
  const uint8_t loaded = yard.fromText(buf);
  app.setGraveyard(yard);
  Serial.printf("graveyard: %u rat(s) remembered\n", static_cast<unsigned>(loaded));
}

void saveGraveyard() {
  if (!g_mounted) return;
  char buf[tama::kGraveTextSize];
  const uint16_t n = app.graveyard().toText(buf, sizeof buf);
  if (n == 0) return;   // would not fit: refuse rather than write a short file
  FsFile f;
  if (!f.open(kGraveFile, O_WRONLY | O_CREAT | O_TRUNC)) return;
  f.write(buf, n);
  f.close();
}

void loadDisplayConfig() {
  if (!g_mounted) return;
  FsFile f;
  if (!f.open(kDisplayCfg, O_RDONLY)) return;
  char buf[64] = {0};
  const int n = f.read(buf, sizeof buf - 1);
  f.close();
  if (n <= 0) return;

  int rotA = tama::hal::kPortraitA;
  int rotB = tama::hal::kPortraitA;
  int dxA = 0, dyA = 0, dxB = 0, dyB = 0;
  int legacyGamma = 0;   // position 7, no longer used; see kDisplayCfg
  int bright = 60;
  const int fields = sscanf(buf, "%d %d %d %d %d %d %d %d", &rotA, &rotB, &dxA, &dyA, &dxB, &dyB,
                            &legacyGamma, &bright);
  if (fields < 6) {
    Serial.println("display: config unreadable, using defaults");
    return;
  }
  if (fields >= 8 && bright >= 0 && bright <= 100) {
    g_backlight.setLevel(static_cast<uint8_t>(bright));
  }
  // A config written by an older build could name a landscape rotation, which
  // would silently wrap the bottom of the canvas onto the top. Refuse it.
  auto portrait = [](int r) {
    return (r & 3) == static_cast<int>(tama::hal::kPortraitA) ||
                   (r & 3) == static_cast<int>(tama::hal::kPortraitB)
               ? (r & 3)
               : static_cast<int>(tama::hal::kPortraitA);
  };
  rotA = portrait(rotA);
  rotB = portrait(rotB);
  panels.a().setRotation(static_cast<uint8_t>(rotA));
  panels.b().setRotation(static_cast<uint8_t>(rotB));
  panels.a().setOffset(static_cast<int16_t>(dxA), static_cast<int16_t>(dyA));
  panels.b().setOffset(static_cast<int16_t>(dxB), static_cast<int16_t>(dyB));
  Serial.printf("display: loaded rotA=%d rotB=%d A(%d,%d) B(%d,%d)\n", rotA, rotB, dxA, dyA, dxB,
                dyB);
}

void saveDisplayConfig() {
  if (!g_mounted) return;
  FsFile f;
  if (!f.open(kDisplayCfg, O_WRONLY | O_CREAT | O_TRUNC)) return;
  char buf[64];
  const int n = snprintf(buf, sizeof buf, "%u %u %d %d %d %d %u %u\n",
                         static_cast<unsigned>(panels.a().rotation()),
                         static_cast<unsigned>(panels.b().rotation()),
                         panels.a().offsetX(), panels.a().offsetY(), panels.b().offsetX(),
                         panels.b().offsetY(),
                         0u,   // was the gamma profile; the panel ignores it, so it is fixed
                         static_cast<unsigned>(g_backlight.level()));
  f.write(buf, n);
  f.close();
}

void printDisplayConfig() {
  Serial.printf("display: A rot=%u off=(%d,%d)  B rot=%u off=(%d,%d)  (adjusting %c)\n",
                static_cast<unsigned>(panels.a().rotation()), panels.a().offsetX(),
                panels.a().offsetY(), static_cast<unsigned>(panels.b().rotation()),
                panels.b().offsetX(), panels.b().offsetY(), g_tuningB ? 'B' : 'A');
}

// One press per plausible correction, because the offset that matters here is a
// whole module quirk (80 rows) and nobody wants to press a key eighty times.
// The list is ordered by how likely each value is, and it prints what it set.
// Back to a known state. Worth having: the saved config outlives every reflash,
// so a bad guess has to be undoable without hunting for the right value.
void resetDisplayConfig() {
  panels.a().setRotation(tama::hal::kPortraitA);
  panels.a().setOffset(0, 0);
  panels.b().setRotation(tama::hal::kPortraitA);
  panels.b().setOffset(0, 0);
  saveDisplayConfig();
  Serial.println("display: reset to portrait (rot 0 / 2), offset (0,0)");
  printDisplayConfig();
}

void cycleRowOffset() {
  static const int16_t kCandidates[] = {80, 0, -80, 2, 1, 160, -160, 3, -1};
  static uint8_t idx = 0;
  tama::hal::Panel& p = g_tuningB ? panels.b() : panels.a();
  // Start from the candidate that matches what is set now, so the first press
  // is a change rather than a repeat.
  for (uint8_t i = 0; i < sizeof(kCandidates) / sizeof(kCandidates[0]); ++i) {
    const uint8_t at = static_cast<uint8_t>((idx + i) % (sizeof(kCandidates) / sizeof(kCandidates[0])));
    if (kCandidates[at] != p.offsetY()) {
      idx = at;
      break;
    }
  }
  p.setOffset(p.offsetX(), kCandidates[idx]);
  idx = static_cast<uint8_t>((idx + 1) % (sizeof(kCandidates) / sizeof(kCandidates[0])));
  printDisplayConfig();
  saveDisplayConfig();
}

void cycleColOffset() {
  static const int16_t kCandidates[] = {2, 0, 1, -1, 80, -80};
  static uint8_t idx = 0;
  tama::hal::Panel& p = g_tuningB ? panels.b() : panels.a();
  for (uint8_t i = 0; i < sizeof(kCandidates) / sizeof(kCandidates[0]); ++i) {
    const uint8_t at = static_cast<uint8_t>((idx + i) % (sizeof(kCandidates) / sizeof(kCandidates[0])));
    if (kCandidates[at] != p.offsetX()) {
      idx = at;
      break;
    }
  }
  p.setOffset(kCandidates[idx], p.offsetY());
  idx = static_cast<uint8_t>((idx + 1) % (sizeof(kCandidates) / sizeof(kCandidates[0])));
  printDisplayConfig();
  saveDisplayConfig();
}

// Only the two portrait rotations are offered: 0 and 2 are landscape, and the
// canvas is 128x160 regardless.
void cycleRotation() {
  tama::hal::Panel& p = g_tuningB ? panels.b() : panels.a();
  // Portrait only: 0 and 2 differ by 180 degrees, 1 and 3 would go landscape.
  p.setRotation(p.rotation() == 0 ? 2 : 0);
  printDisplayConfig();
  saveDisplayConfig();
}

void nudge(int16_t dx, int16_t dy) {
  (g_tuningB ? panels.b() : panels.a()).nudgeOffset(dx, dy);
  printDisplayConfig();
  saveDisplayConfig();
}

// An orientation pattern that cannot be misread: a labelled top, a labelled
// bottom, an arrow pointing up, and row ticks with numbers. If a panel is
// offset or flipped, this shows exactly how, instead of leaving you to guess
// from a drawing of a rat.
// A calibration pattern, for judging things a person has to look at: the viewing
// angle, how evenly the backlight sits behind the panel, and whether mid-tones
// survive it. Sixteen grey steps, three colour ramps and five flat patches.
//
// It exists because the app's own UI is flat, saturated colour and hidden
// problems do not show there. The gamma tables that used to be switched from
// this screen are gone: a straight ramp - deliberately far from any tuned curve
// - changed nothing either, so this clone ignores the registers. See
// docs/research.md.
void drawCalibration(tama::gfx::Canvas& c) {
  c.fill(tama::gfx::kBlack);

  // Title, so it is obvious which screen this is and which panel.
  c.rect(0, 0, tama::gfx::kPanelWidth, 12, tama::gfx::rgb565(60, 60, 70));
  tama::gfx::drawTextCentred(c, "calibrate", 64, 2, tama::gfx::kWhite, 1);

  // Sixteen grey steps across the width, 3 rows each: the band where this
  // panel loses its mid-tones first, and the first thing to look at.
  const int16_t rampTop = 14;
  const int16_t stepW = tama::gfx::kPanelWidth / 16;
  for (int16_t i = 0; i < 16; ++i) {
    const uint8_t v = static_cast<uint8_t>(i * 17);   // 0, 17, ... 255
    c.rect(static_cast<int16_t>(i * stepW), rampTop, stepW, 26, tama::gfx::rgb565(v, v, v));
  }

  // Three colour ramps, one per channel, 6 rows each.
  for (int16_t i = 0; i < 16; ++i) {
    const uint8_t v = static_cast<uint8_t>(i * 17);
    const int16_t x = static_cast<int16_t>(i * stepW);
    c.rect(x, 42, stepW, 6, tama::gfx::rgb565(v, 0, 0));
    c.rect(x, 49, stepW, 6, tama::gfx::rgb565(0, v, 0));
    c.rect(x, 56, stepW, 6, tama::gfx::rgb565(0, 0, v));
  }

  // Flat reference patches: black, white, and the two colours the app uses most.
  // Mid-greys, which is where a cheap panel loses the most.
  const uint16_t patches[5] = {tama::gfx::kBlack, tama::gfx::rgb565(128, 128, 128),
                               tama::gfx::kWhite, tama::gfx::rgb565(242, 198, 92),
                               tama::gfx::rgb565(26, 24, 36)};
  for (int16_t i = 0; i < 5; ++i) {
    c.rect(static_cast<int16_t>(4 + i * 24), 66, 22, 22, patches[i]);
    c.frameRect(static_cast<int16_t>(4 + i * 24), 66, 22, 22, tama::gfx::rgb565(90, 90, 90));
  }

  // Full-width white-on-black text at both ends: legibility is what a bad
  // viewing angle destroys first, and it degrades with the angle, not the curve.
  tama::gfx::drawTextCentred(c, "the rat sat", 64, 96, tama::gfx::kWhite, 2);

  // Edge markers. If these are washed out or inverted, the panel is being looked
  // at from the wrong side; nothing in software can fix that.
  c.rect(0, 118, 6, 6, tama::gfx::kWhite);
  c.rect(tama::gfx::kPanelWidth - 6, 118, 6, 6, tama::gfx::kWhite);
  c.rect(0, tama::gfx::kPanelHeight - 6, 6, 6, tama::gfx::kWhite);
  c.rect(tama::gfx::kPanelWidth - 6, tama::gfx::kPanelHeight - 6, 6, 6, tama::gfx::kWhite);

  char buf[24];
  snprintf(buf, sizeof buf, "bright %u%%", static_cast<unsigned>(g_backlight.level()));
  // White, not grey: this screen exists to be judged at an angle, and grey text
  // is the first thing a TN panel loses. Line length is capped at 18 characters
  // so the centred text clears the corner markers at y=118 and y=154.
  tama::gfx::drawTextCentred(c, buf, 64, 118, tama::gfx::kWhite, 1);
  tama::gfx::drawTextCentred(c, "stick: brightness", 64, 140, tama::gfx::kWhite, 1);
  // Until the module LED wire moves off 3V3 the stick changes the number and
  // nothing else, which reads as a dead control. Point at the destination
  // rather than at the fault: where the wire goes is the thing you need to know
  // while holding a soldering iron.
  tama::gfx::drawTextCentred(c, "led -> gp8 gp9", 64, 150,
                             tama::gfx::rgb565(255, 216, 120), 1);
}

void drawDiagnostic(tama::gfx::Canvas& c, const char* name) {
  c.fill(tama::gfx::rgb565(16, 16, 24));

  // the top 16 rows: red band, white label
  c.rect(0, 0, tama::gfx::kPanelWidth, 14, tama::gfx::rgb565(200, 40, 40));
  tama::gfx::drawTextCentred(c, "T O P", 64, 4, tama::gfx::kWhite, 2);

  // the bottom 16 rows: blue band
  c.rect(0, tama::gfx::kPanelHeight - 14, tama::gfx::kPanelWidth, 14,
         tama::gfx::rgb565(40, 70, 200));
  tama::gfx::drawTextCentred(c, "BOTTOM", 64, tama::gfx::kPanelHeight - 11, tama::gfx::kWhite, 1);

  // an arrow pointing at the top
  c.triangle(64, 22, 50, 44, 78, 44, tama::gfx::rgb565(240, 200, 80));
  c.rect(60, 44, 9, 16, tama::gfx::rgb565(240, 200, 80));

  // row ticks with their numbers, so an offset is readable as a number
  for (int y = 60; y < 140; y += 20) {
    c.hLine(0, static_cast<int16_t>(y), 10, tama::gfx::rgb565(190, 255, 190));
    char buf[8];
    snprintf(buf, sizeof buf, "%d", y);
    tama::gfx::drawText(c, buf, 14, static_cast<int16_t>(y - 2), tama::gfx::rgb565(190, 255, 190), 1);
  }

  // which panel this is: left third letter A, right third letter B
  tama::gfx::drawTextCentred(c, name, 24, 118, tama::gfx::kWhite, 2);
  tama::gfx::drawTextCentred(c, "left", 24, 136, tama::gfx::kWhite, 1);
  tama::gfx::drawTextCentred(c, "right", 104, 136, tama::gfx::kWhite, 1);
  c.rect(0, 100, 4, 30, tama::gfx::rgb565(200, 200, 60));    // left edge marker
  c.rect(tama::gfx::kPanelWidth - 4, 100, 4, 30, tama::gfx::rgb565(200, 60, 200));  // right edge
}

// The same candidate list the serial key uses, exposed so the on-device tuner and
// the serial key cannot drift apart.
int16_t nextRowOffset(int16_t current) {
  // 0 is last, so from a clean state the first press tries +80 - the whole-module
  // quirk these panels are known for.
  static const int16_t kValues[] = {80, -80, 2, 1, 160, -160, 3, -1, 0};
  for (uint8_t i = 0; i < sizeof(kValues) / sizeof(kValues[0]); ++i) {
    if (kValues[i] == current) {
      return kValues[(i + 1) % (sizeof(kValues) / sizeof(kValues[0]))];
    }
  }
  return kValues[0];
}

// The unselected line of the tuner is dimmed, not grey: it still has to survive
// this panel at an angle.
constexpr uint16_t kDimmed = 0xCE79;  // rgb565(206,206,220)

void drawTuneOverlay(tama::gfx::Canvas& c) {
  const tama::hal::Panel& a = panels.a();
  const tama::hal::Panel& b = panels.b();
  c.rect(0, 46, tama::gfx::kPanelWidth, 52, tama::gfx::rgb565(10, 10, 16));
  char buf[40];
  snprintf(buf, sizeof buf, "A rot%u y%+d", static_cast<unsigned>(a.rotation()), a.offsetY());
  tama::gfx::drawText(c, buf, 4, 50, g_tuningB ? kDimmed : tama::gfx::kWhite, 1);
  snprintf(buf, sizeof buf, "B rot%u y%+d", static_cast<unsigned>(b.rotation()), b.offsetY());
  tama::gfx::drawText(c, buf, 4, 62, g_tuningB ? tama::gfx::kWhite : kDimmed, 1);
  tama::gfx::drawText(c, "left/right panel", 4, 78, tama::gfx::rgb565(190, 255, 190), 1);
  tama::gfx::drawText(c, "up/down offset", 4, 88, tama::gfx::rgb565(190, 255, 190), 1);
}

// Where the frame actually goes. The governor can only say which section wrote
// last, and the pacing sleep that follows the frame makes that misleading - so
// the two panel writes are timed directly. Without this, "the fight is slow" is
// a guess about which of drawing, checksumming and SPI is responsible.
uint64_t g_drawUs = 0;     // drawTop + drawMain
uint64_t g_tickUs = 0;     // app.tick
uint64_t g_spiAUs = 0;
uint64_t g_spiBUs = 0;
uint64_t g_rowsA = 0;
uint64_t g_rowsB = 0;
uint32_t g_panelFrames = 0;

void printState() {
  static const char* const kSectionName[] = {"none", "sd", "spiA", "spiB", "phys", "audio"};
  Serial.printf("AUDIO blocks=%lu rate=%lu pwm=%lu\n",
                static_cast<unsigned long>(buzzer.blocksFilled()),
                static_cast<unsigned long>(buzzer.sampleRate()),
                static_cast<unsigned long>(buzzer.measuredPwmHz(5000)));
  Serial.printf("GOV p50=%luus p99=%luus max=%luus over=%lu/%lu level=%u culprit=%s\n",
                static_cast<unsigned long>(g_gov.p50Us()),
                static_cast<unsigned long>(g_gov.p99Us()),
                static_cast<unsigned long>(g_gov.maxUs()),
                static_cast<unsigned long>(g_gov.overBudget()),
                static_cast<unsigned long>(g_gov.frames()),
                static_cast<unsigned>(g_gov.level()),
                kSectionName[static_cast<uint8_t>(g_gov.culprit())]);
  if (g_panelFrames) {
    Serial.printf("PANELS frames=%lu a=%luus/%lu rows b=%luus/%lu rows\n",
                  static_cast<unsigned long>(g_panelFrames),
                  static_cast<unsigned long>(g_spiAUs / g_panelFrames),
                  static_cast<unsigned long>(g_rowsA / g_panelFrames),
                  static_cast<unsigned long>(g_spiBUs / g_panelFrames),
                  static_cast<unsigned long>(g_rowsB / g_panelFrames));
    // The averages are over every frame since boot, so they must be read next
    // to the governor's p50 rather than against one frame's time: mixing a
    // lifetime average with one frame's g_lastFrameUs reported a 36 ms "other"
    // that did not exist.
    Serial.printf("SPLIT tick=%luus draw=%luus spiA=%luus spiB=%luus p50=%luus\n",
                  static_cast<unsigned long>(g_tickUs / g_panelFrames),
                  static_cast<unsigned long>(g_drawUs / g_panelFrames),
                  static_cast<unsigned long>(g_spiAUs / g_panelFrames),
                  static_cast<unsigned long>(g_spiBUs / g_panelFrames),
                  static_cast<unsigned long>(g_gov.p50Us()));
    Serial.printf("RUNS a=%lu b=%lu per frame\n",
                  static_cast<unsigned long>(panels.a().writes() / g_panelFrames),
                  static_cast<unsigned long>(panels.b().writes() / g_panelFrames));
  }
  // The four care meters, whole percent (this printf has no %f). Without them
  // the one thing a press of "Pet" changes - happiness, by eight - was invisible
  // on this console, and "did the care action do anything?" could only be answered
  // with eyes on the TFT.
  const unsigned hunger = static_cast<unsigned>(app.pet().hunger() + 0.5f);
  const unsigned happy = static_cast<unsigned>(app.pet().happiness() + 0.5f);
  const unsigned energy = static_cast<unsigned>(app.pet().energy() + 0.5f);
  const unsigned clean = static_cast<unsigned>(app.pet().hygiene() + 0.5f);
  Serial.printf("STATE screen=%s game=%s stage=%s state=%s mood=%s hearts=%u coins=%u day=%u "
                "earned=%u spirit=%u spiritcoins=%u score=%u hunger=%u happy=%u energy=%u "
                "clean=%u sel=%u frame=%luus heap=%u\n",
                screenName(app.screen()),
                app.screen() == tama::app::Screen::Game ? tama::minigameName(app.gameIndex()) : "-",
                tama::stageName(app.pet().stage()),
                tama::stateName(app.pet().state()), tama::moodName(app.pet().mood()),
                static_cast<unsigned>(app.pet().hearts()),
                static_cast<unsigned>(app.wallet().coins), static_cast<unsigned>(g_day),
                static_cast<unsigned>(app.session().earnedToday()),
                static_cast<unsigned>(app.pet().spiritPercent()),
                static_cast<unsigned>(app.award().spiritCoins),
                static_cast<unsigned>(app.lastScore()), hunger, happy, energy, clean,
                static_cast<unsigned>(app.selection()),
                static_cast<unsigned long>(g_lastFrameUs),
                static_cast<unsigned>(rp2040.getFreeHeap()));
  if (app.screen() == tama::app::Screen::Fight) {
    const tama::app::Fight& f = app.fight();
    // One name per FightPhase, in order. The bonus stage was added to the enum
    // without adding its name here, and this printed whatever followed the array
    // - "phase=none" - which is an out-of-bounds read in a debug line.
    static const char* const kPhase[] = {"title", "fight", "won", "lost", "bonus"};
    static_assert(sizeof kPhase / sizeof kPhase[0] ==
                      static_cast<size_t>(tama::app::FightPhase::Bonus) + 1,
                  "a FightPhase was added without a name here");
    // No %f: this core's printf has no float support, and it printed "clock=s".
    // Positions in tenths of a pixel, because this printf has no floats. They are
    // here to be watched while playing: the fight's worst bug so far was her
    // being teleported by a clamp that had no side test, and "she jumped" is much
    // easier to prove when both positions are printed ten times a second.
    // "You never see him punch" was true twice over: the swing had no drawing,
    // and this line could not say whether he was winding up, swinging, or how
    // cross she was. One line per second is enough to watch the cycle from a
    // terminal.
    static const char* const kSisMood[] = {"focused", "yell", "smug", "annoyed", "furious",
                                           "hurt"};
    static const char* const kFoeMood[] = {"smirk", "laugh", "surprised", "shocked", "dizzy",
                                           "upset"};
    static_assert(sizeof kSisMood / sizeof kSisMood[0] ==
                      static_cast<size_t>(tama::app::Sis::Hurt) + 1,
                  "a Sis mood was added without a name here");
    static_assert(sizeof kFoeMood / sizeof kFoeMood[0] ==
                      static_cast<size_t>(tama::app::Foe::Upset) + 1,
                  "a Foe mood was added without a name here");
    Serial.printf(
        "FIGHT phase=%s foe=%u/%u sis=%u/%u meter=%u combo=%u hits=%u swings=%u "
        "at=%u.%u/%u.%u machine=%u bh=%u bm=%u candy=%u clock=%u.%us "
        "windup=%u swing=%u mood=%s/%s taken=%u car=%u/%u/%u\n",
        kPhase[static_cast<uint8_t>(f.phase())], static_cast<unsigned>(f.foeHealth()),
        static_cast<unsigned>(tama::app::kMaxHealth), static_cast<unsigned>(f.sisHealth()),
        static_cast<unsigned>(tama::app::kMaxHealth), static_cast<unsigned>(f.meter()),
        static_cast<unsigned>(f.combo()), static_cast<unsigned>(f.hits()),
        static_cast<unsigned>(f.foeSwings()),
        static_cast<unsigned>(f.sisPosition()),
        static_cast<unsigned>((f.sisPosition() - static_cast<int>(f.sisPosition())) * 10),
        static_cast<unsigned>(f.foePosition()),
        static_cast<unsigned>((f.foePosition() - static_cast<int>(f.foePosition())) * 10),
        static_cast<unsigned>(f.machineHealth()), static_cast<unsigned>(f.bonusHits()),
        static_cast<unsigned>(f.bonusMisses()), static_cast<unsigned>(f.candyWon()),
        static_cast<unsigned>(f.roundLeft()),
        static_cast<unsigned>((f.roundLeft() - static_cast<int>(f.roundLeft())) * 10),
        f.foeWindingUp() ? 1u : 0u, f.foeSwinging() ? 1u : 0u,
        kSisMood[static_cast<uint8_t>(f.sisMood())], kFoeMood[static_cast<uint8_t>(f.foeMood())],
        static_cast<unsigned>(f.sisHitsTaken()), static_cast<unsigned>(f.carThrows()),
        f.carWindingUp() ? 1u : 0u, f.carInFlight() ? 1u : 0u);
  }
}

// Says what the flash chip actually is, once, at boot. The board file claims
// 2 MB and nothing on this clone confirms it, so the firmware measures it: the
// JEDEC ID is the only thing that knows, and a build that assumed wrong would
// fail at run time in a way that looks like memory corruption.
void reportOurFlash() {
  const tama::hal::FlashId id = tama::hal::readFlashId();
  if (!id.ok) {
    Serial.printf("FLASH unknown: JEDEC %02X %02X %02X (no answer)\n", id.manufacturer,
                  id.memoryType, id.capacity);
    return;
  }
  Serial.printf("FLASH %s %02X %02X cap=%02X -> %lu bytes (%lu KB), build assumes %lu KB\n",
                tama::hal::flashVendorName(id.manufacturer), id.manufacturer, id.memoryType,
                id.capacity, static_cast<unsigned long>(id.bytes),
                static_cast<unsigned long>(id.bytes / 1024),
                static_cast<unsigned long>(PICO_FLASH_SIZE_BYTES / 1024));
  if (id.bytes != PICO_FLASH_SIZE_BYTES) {
    Serial.printf("FLASH MISMATCH: chip is %lu KB, build budgets %lu KB\n",
                  static_cast<unsigned long>(id.bytes / 1024),
                  static_cast<unsigned long>(PICO_FLASH_SIZE_BYTES / 1024));
  }
}

// --- putting a file on the card over the serial port -------------------------
//
// The card is on SPI1 and never appears as a host drive, so this is the only
// way a track that is too big for the firmware's flash gets onto it. The host
// says how many bytes and what CRC-32 they have, the device writes them to
// <name>.part and only renames the file into place once every byte has arrived
// and the CRC matches: a track interrupted halfway is a file the scanner never
// sees, not a track that plays as noise.
//
// It is a state machine pumped from the main loop, not a blocking read. A 20 MB
// track takes minutes over this connection, and the first version sat in a loop
// for all of them - the toy stopped drawing, the stick did nothing and the music
// player froze mid-note. Now the toy keeps running while the file arrives.
constexpr uint32_t kPutMaxBytes = 64u * 1024u * 1024u;
// The USB side only ever hands over 256 bytes at a time, but the card is the
// slow end: a sector costs milliseconds, and the library only uses its
// multi-sector write when it is given whole sectors at once. So the bytes are
// gathered here and written out in one go, which is what makes a track take
// minutes instead of an hour.
constexpr uint32_t kPutChunk = 4096;
constexpr uint32_t kPutReportBytes = 4u * 1024u * 1024u;
// A call to the pump reads at most this much before it hands the frame back.
// Without a limit it read the whole file in one call and the toy froze for the
// minutes the transfer took - the same freeze the blocking version had, just
// hidden inside a "non-blocking" one. 4 kB is one card write: about 37 ms, so
// the toy keeps drawing at twenty frames a second while a track arrives.
constexpr uint32_t kPutSlice = 4096;
constexpr uint32_t kPutHeaderMs = 20000;   // a host that announced and went away
constexpr uint32_t kPutSilenceMs = 10000;  // mid-payload and no bytes

struct PutJob {
  bool active = false;
  bool parsing = false;      // still collecting the header line
  FsFile file;
  char line[96] = {0};
  uint32_t lineAt = 0;
  char name[40] = {0};
  char path[64] = {0};
  char part[64] = {0};
  uint32_t bytes = 0;
  uint32_t got = 0;
  uint32_t crc = 0;
  uint32_t wantCrc = 0;
  uint32_t lastMs = 0;
  uint32_t startMs = 0;   // for the rate in the report
  uint32_t bufAt = 0;     // how much of the write buffer is filled
  uint32_t nextReport = kPutReportBytes;
  uint32_t writeUs = 0;   // where the time goes, so "it is slow" has a number
  uint32_t calls = 0;
  uint32_t framesAtStart = 0;   // the toy's frame rate is the price of the pump
};
PutJob g_put;

void putAbort(const char* why) {
  if (g_put.file.isOpen()) g_put.file.close();
  if (g_put.part[0] != '\0' && sd.exists(g_put.part)) sd.remove(g_put.part);
  Serial.printf("put: %s - nothing kept\n", why);
  g_put = PutJob{};
}

// 'F' from the host: arm the job and ask for the header line.
void putBegin() {
  if (g_put.active) {
    Serial.println("put: busy (a file is already arriving)");
    return;
  }
  g_put = PutJob{};
  g_put.active = true;
  g_put.parsing = true;
  g_put.lastMs = millis();
  Serial.println("put: send \"<name> <bytes> <crc32 hex>\" - name goes in /tama/music");
}

// Reads `n` bytes from the serial port, or as many as are there.
uint32_t serialRead(uint8_t* dst, uint32_t n) {
  uint32_t at = 0;
  while (at < n) {
    const int c = Serial.read();
    if (c < 0) break;
    dst[at++] = static_cast<uint8_t>(c);
  }
  return at;
}

void putPayload();

void servicePut() {
  if (!g_put.active) return;

  if (g_put.parsing) {
    while (Serial.available() && g_put.lineAt + 1 < sizeof g_put.line) {
      const int c = Serial.read();
      if (c < 0) break;
      if (c == '\n' || c == '\r') {
        if (g_put.lineAt == 0) continue;
        g_put.line[g_put.lineAt] = '\0';
        g_put.parsing = false;
        break;
      }
      g_put.line[g_put.lineAt++] = static_cast<char>(c);
    }
    if (g_put.parsing) {
      if (millis() - g_put.lastMs > kPutHeaderMs) putAbort("no header");
      return;
    }
    unsigned long bytes = 0, wantCrc = 0;
    if (sscanf(g_put.line, "%39s %lu %lx", g_put.name, &bytes, &wantCrc) != 3) {
      Serial.printf("put: cannot read \"%s\"\n", g_put.line);
      g_put = PutJob{};
      return;
    }
    g_put.bytes = static_cast<uint32_t>(bytes);
    g_put.wantCrc = static_cast<uint32_t>(wantCrc);
    for (const char* p = g_put.name; *p != '\0'; ++p) {
      const char c = *p;
      const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                      (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
      if (!ok) {
        Serial.printf("put: bad character '%c' in the name\n", c);
        g_put = PutJob{};
        return;
      }
    }
    if (g_put.bytes == 0 || g_put.bytes > kPutMaxBytes) {
      Serial.printf("put: %lu bytes is not a size this will take (max %lu)\n",
                    static_cast<unsigned long>(g_put.bytes),
                    static_cast<unsigned long>(kPutMaxBytes));
      g_put = PutJob{};
      return;
    }
    snprintf(g_put.path, sizeof g_put.path, "%s/%s", kMusicDir, g_put.name);
    snprintf(g_put.part, sizeof g_put.part, "%s/%s.part", kMusicDir, g_put.name);
    if (sd.exists(g_put.part)) sd.remove(g_put.part);
    if (!g_put.file.open(g_put.part, O_WRONLY | O_CREAT | O_TRUNC)) {
      Serial.printf("put: cannot create %s\n", g_put.part);
      g_put = PutJob{};
      return;
    }
    // Claim the clusters up front. Left to itself SdFat extends the file one
    // 512-byte sector at a time, and a card takes milliseconds per sector, which
    // is what made a track take minutes; with the run already allocated the
    // writes go out in blocks.
    g_put.file.preAllocate(g_put.bytes);
    g_put.lastMs = millis();
    g_put.startMs = g_put.lastMs;
    g_put.framesAtStart = g_gov.frames();
    Serial.printf("put: ready for %lu bytes (%s)\n", static_cast<unsigned long>(g_put.bytes),
                  g_put.path);
    return;
  }

  putPayload();
}

bool flushPut(const uint8_t* buf) {
  if (g_put.bufAt == 0) return true;
  const uint32_t n = g_put.bufAt;
  g_put.bufAt = 0;
  const uint32_t t0 = micros();
  if (g_put.file.write(buf, n) != n) {
    putAbort("card write failed");
    return false;
  }
  g_put.writeUs += micros() - t0;
  return true;
}

void putPayload() {
  if (!g_put.file.isOpen()) {
    putAbort("the file went away");
    return;
  }
  static uint8_t buf[kPutChunk];
  ++g_put.calls;
  if (!Serial.available()) {
    if (millis() - g_put.lastMs > kPutSilenceMs) putAbort("timed out mid-file");
    return;
  }
  const uint32_t budget = g_put.got + kPutSlice;
  while (g_put.got < g_put.bytes && g_put.got < budget) {
    const int avail = Serial.available();
    if (avail <= 0) break;
    uint32_t want = g_put.bytes - g_put.got;
    if (want > kPutChunk - g_put.bufAt) want = kPutChunk - g_put.bufAt;
    if (want > static_cast<uint32_t>(avail)) want = static_cast<uint32_t>(avail);
    const uint32_t n = serialRead(buf + g_put.bufAt, want);
    if (n == 0) break;
    g_put.crc = tama::crc32Update(g_put.crc, buf + g_put.bufAt, n);
    g_put.bufAt += n;
    g_put.got += n;
    g_put.lastMs = millis();
    if (g_put.bufAt == kPutChunk && !flushPut(buf)) return;
    if (g_put.got >= g_put.nextReport) {
      Serial.printf("put: %lu of %lu\n", static_cast<unsigned long>(g_put.got),
                    static_cast<unsigned long>(g_put.bytes));
      g_put.nextReport += kPutReportBytes;
    }
  }
  if (g_put.got < g_put.bytes) return;
  if (!flushPut(buf)) return;

  if (g_put.crc != g_put.wantCrc) {
    putAbort("crc mismatch");
    return;
  }
  g_put.file.close();
  if (sd.exists(g_put.path)) sd.remove(g_put.path);
  FsFile done;
  if (done.open(g_put.part, O_RDONLY) && done.rename(g_put.path)) {
    done.close();
  } else {
    if (done.isOpen()) done.close();
    putAbort("cannot rename into place");
    return;
  }
  const uint32_t took = millis() - g_put.startMs;
  Serial.printf("put: ok %s, %lu bytes, crc %08lx, %lu ms (%lu kB/s), "
                "%lu frame(s), card %lu us in %lu look(s)\n", g_put.path,
                static_cast<unsigned long>(g_put.bytes), static_cast<unsigned long>(g_put.crc),
                static_cast<unsigned long>(took),
                static_cast<unsigned long>(took ? g_put.bytes / took : 0),
                static_cast<unsigned long>(g_gov.frames() - g_put.framesAtStart),
                static_cast<unsigned long>(g_put.writeUs),
                static_cast<unsigned long>(g_put.calls));
  g_put = PutJob{};
  // The player's list is a scan of this folder, so take it again.
  g_songCount = scanSongs();
  app.setSongList(g_songNamePtrs, g_songCount);
  Serial.printf("music: %u track(s) on the card\n", static_cast<unsigned>(g_songCount));
}

void printTrims() {
  Serial.printf("trim speaker=%u buzzer=%u (volume %u)\n",
                static_cast<unsigned>(buzzer.trim(tama::Out::Speaker)),
                static_cast<unsigned>(buzzer.trim(tama::Out::Buzzer)),
                static_cast<unsigned>(buzzer.volume()));
}

void stepTrim(tama::Out out, int delta) {
  int want = static_cast<int>(buzzer.trim(out)) + delta;
  if (want < 0) want = 0;
  if (want > 2000) want = 2000;
  buzzer.setTrim(out, static_cast<uint16_t>(want));
  printTrims();
}

// A serial channel so the firmware can be driven and checked without looking at
// the panel. Deliberately tiny: this is a development aid, not a protocol.
bool handleSerial(tama::Input& in) {
  if (!Serial.available()) return false;
  const int c = Serial.read();
  switch (c) {
    case 's': printState(); break;
    // 'j' watches the stick for a couple of seconds: raw counts and what the app
    // would see. This is how a range or wiring fault gets diagnosed without a
    // multimeter, and how "the stick does nothing" stops being a guess.
    // 'm' asks the player what it is doing: which tracks it found, which one is
    // loaded, and whether it is sounding. Silence with the right answer here
    // means the amplifier, not the player.
    case 'm': {
      const tama::app::App::VoiceWish& w = app.voiceWish();
      Serial.printf("music: %u track(s), index %u (%s), playing=%d tone=%u/%u/%u "
                    "route=%c/%c/%c/%c\n",
                    static_cast<unsigned>(g_songCount), static_cast<unsigned>(app.songIndex()),
                    app.songIndex() < g_songCount ? g_songNames[app.songIndex()] : "-",
                    app.songPlaying() ? 1 : 0, static_cast<unsigned>(w.hz[1]),
                    static_cast<unsigned>(w.hz[2]), static_cast<unsigned>(w.hz[3]),
                    routeChar(g_fxRoute), routeChar(w.route[1]), routeChar(w.route[2]),
                    routeChar(w.route[3]));
      if (g_mounted) {
        Serial.printf("card: %lu MB free\n", static_cast<unsigned long>(cardFreeMb()));
      }
      if (g_wav.open) {
        Serial.printf("wav: %s, read %lu of %lu bytes, ring %lu of %u, popped %lu, "
                      "underruns %lu, feeding=%d, pump %lu/%lu us\n",
                      g_songNames[app.songIndex()],
                      static_cast<unsigned long>(g_wav.fileRead),
                      static_cast<unsigned long>(g_wav.dataBytes),
                      static_cast<unsigned long>(g_ring.buffered()),
                      static_cast<unsigned>(tama::PcmRing::kCapacity),
                      static_cast<unsigned long>(g_ring.popped()),
                      static_cast<unsigned long>(buzzer.streamUnderruns()),
                      g_wav.feeding ? 1 : 0, static_cast<unsigned long>(g_wav.pumpUs),
                      static_cast<unsigned long>(g_wav.pumpMaxUs));
        Serial.printf("wav ring: head %lu tail %lu buffered %lu space %lu, "
                      "on=%d gain=%u\n",
                      static_cast<unsigned long>(g_ring.pushed()),
                      static_cast<unsigned long>(g_ring.popped()),
                      static_cast<unsigned long>(g_ring.buffered()),
                      static_cast<unsigned long>(g_ring.space()),
                      buzzer.streamEnabled() ? 1 : 0,
                      static_cast<unsigned>(buzzer.streamGain()));
        Serial.printf("wav pump: %lu call(s), %lu chunk(s) read, %lu sample(s) pushed, "
                      "ring after the last one %u, %lu start(s), %lu stop(s)\n",
                      static_cast<unsigned long>(g_wav.calls),
                      static_cast<unsigned long>(g_wav.pumps),
                      static_cast<unsigned long>(g_wav.pushed),
                      static_cast<unsigned>(g_wav.ringAfter),
                      static_cast<unsigned long>(g_wav.starts),
                      static_cast<unsigned long>(g_wav.stops));
        Serial.printf("wav room: %lu call(s) found the ring full, %lu found it below half, "
                      "%lu us in the card, longest gap %lu us\n",
                      static_cast<unsigned long>(g_wav.fullSkips),
                      static_cast<unsigned long>(g_wav.lowCalls),
                      static_cast<unsigned long>(g_wav.readUs),
                      static_cast<unsigned long>(g_wav.maxGapUs));
      }
      return false;
    }
    // 'q' is the stream ring, and nothing else: a handful of bytes that can be
    // polled hundreds of times a second without the reply itself perturbing what
    // it measures (a full 'm' report is longer than the USB buffer and the wait
    // for room in it is long enough to starve the sound it is asking about).
    case 'q':
      Serial.printf("q %lu %u %lu %u\n", static_cast<unsigned long>(g_ring.buffered()),
                    static_cast<unsigned>(buzzer.streamGain()),
                    static_cast<unsigned long>(buzzer.streamUnderruns()),
                    static_cast<unsigned>(tama::PcmRing::kCapacity));
      return false;
    // 'X' removes the track the player is pointing at. There is no card reader
    // in this house, so a test tone or an upload that produced a file the toy
    // will not play has to be takeable back over the same wire it came in on.
    case 'X': {
      if (app.songIndex() >= g_songCount) {
        Serial.println("card: no track selected");
        return false;
      }
      char path[64];
      snprintf(path, sizeof path, "%s/%s", kMusicDir, g_songNames[app.songIndex()]);
      closeWav();
      if (!sd.remove(path)) {
        Serial.printf("card: cannot remove %s\n", path);
        return false;
      }
      Serial.printf("card: removed %s\n", path);
      g_songCount = scanSongs();
      app.setSongList(g_songNamePtrs, g_songCount);
      // Point the player at whatever it is now showing, so a deleted track
      // cannot leave the screen offering a file that is gone.
      app.provideStream(0);
      app.reloadSong();
      Serial.printf("music: %u track(s) on the card\n", static_cast<unsigned>(g_songCount));
      return false;
    }
    // Where the one-shot effects go: the buzzer (the piezo), both, or the
    // speaker. A try-it-out switch for the split, not a setting that is saved.
    case 'e': {
      if (g_fxRoute == tama::Out::Buzzer) {
        g_fxRoute = tama::Out::Both;
      } else if (g_fxRoute == tama::Out::Both) {
        g_fxRoute = tama::Out::Speaker;
      } else {
        g_fxRoute = tama::Out::Buzzer;
      }
      buzzer.setRoute(tama::kSfxVoice, g_fxRoute);
      const char* name = g_fxRoute == tama::Out::Buzzer   ? "buzzer"
                         : g_fxRoute == tama::Out::Both   ? "buzzer + speaker"
                                                          : "speaker";
      Serial.printf("effects -> %s%s\n", name, buzzer.hasSecondOutput() ? "" : " (no buzzer attached)");
      return false;
    }
    // The boot banner scrolls past before a serial terminal can attach, so the
    // one thing worth re-reading on demand gets its own command.
    case 'f': reportOurFlash(); return false;
    case 'g': {
      Serial.print("best:");
      for (uint8_t i = 0; i < tama::minigameCount(); ++i) {
        Serial.printf(" %s=%u", tama::minigameName(i), static_cast<unsigned>(app.bestScore(i)));
      }
      Serial.println();
      return false;
    }
    // Duplicate the built-in comic under another name. A development aid, and a
    // deliberate one: the card is SPI1 and never appears as a host drive, so
    // this is the only way to get a second comic in front of the chooser without
    // writing a card image by hand.
    case 'C': {
      char path[72];
      snprintf(path, sizeof path, "%s/copy-%u.tbc", kComicDir,
               static_cast<unsigned>(g_comicCount));
      FsFile f = sd.open(path, O_WRONLY | O_CREAT | O_TRUNC);
      if (!f) {
        Serial.printf("comic: cannot write %s\n", path);
        return false;
      }
      const size_t wrote = f.write(tama::kBuiltinComic, tama::kBuiltinComicBytes);
      f.close();
      g_comicCount = scanComics();
      app.setComicList(g_comicNamePtrs, g_comicCount);
      Serial.printf("comic: wrote %s (%u bytes), %u comic(s) now\n", path,
                    static_cast<unsigned>(wrote), static_cast<unsigned>(g_comicCount));
      return false;
    }
    case 'c': {
      // A real page turn: decode the current page again into panel B's canvas
      // and time it. Same work drawMain does, so the number means something.
      const uint32_t t0 = micros();
      const bool ok = tama::decodeComicPage(app.comicBytes(), app.comicLength(),
                                            app.comicHeader(), app.comicPage(), g_canvasB.data());
      const uint32_t us = micros() - t0;
      Serial.printf("comic: %u page(s), page %u, error=%d, decode=%luus ok=%d, last=%luus\n",
                    static_cast<unsigned>(app.comicPages()), static_cast<unsigned>(app.comicPage()),
                    static_cast<int>(app.comicError()), static_cast<unsigned long>(us),
                    ok ? 1 : 0, static_cast<unsigned long>(app.comicDecodeMicros()));
      return false;
    }
    case 'j': {
      Serial.println("stick: move it now (raw, and mapped -100..100); press the button too");
      for (int i = 0; i < 24; ++i) {
        const int rx = analogRead(kJoyX);
        const int ry = analogRead(kJoyY);
        // sw is the press switch itself: 1 = closed to ground. A second button
        // wired in parallel with it shows up here the same way, which is how a
        // new button is checked without guessing.
        const int sw = digitalRead(kJoySw) == LOW ? 1 : 0;
        // pots = the module's own frame, screen = after the quarter turn the
        // case gives it, which is what the app sees.
        const tama::hal::StickVector v = tama::hal::turnStick(
            {axis(rx, g_centreX), axis(ry, g_centreY)}, kStickTurn);
        Serial.printf("  raw x=%d y=%d -> pots x=%d y=%d screen x=%d y=%d sw=%d\n", rx, ry,
                      axis(rx, g_centreX), axis(ry, g_centreY), v.x, v.y, sw);
        delay(80);
      }
      Serial.printf("stick centre x=%d y=%d span x=%d y=%d (adc %d-bit)\n", g_centreX,
                    g_centreY, g_rangeX.span, g_rangeY.span, tama::hal::kStickAdcBits);
      // This command sleeps for two seconds on purpose, so keep that out of the
      // frame statistics rather than reporting a 1.9 s frame that is really a
      // debugging aid.
      g_gov.skipNextFrame();
      return false;
    }
    case 'b': in.button = true; in.pressed = true; return true;
    case 'u': in.y = 100; return true;
    case 'd': in.y = -100; return true;
    case 'l': in.x = -100; return true;
    case 'r': in.x = 100; return true;
    // A quick way to hear every effect without playing the game.
    case '0': buzzer.play(tama::Sfx::Blip); return true;
    case '1': buzzer.play(tama::Sfx::Eat); return true;
    case '2': buzzer.play(tama::Sfx::Coin); return true;
    case '3': buzzer.play(tama::Sfx::Win); return true;
    case '4': buzzer.play(tama::Sfx::Lose); return true;
    case '5': buzzer.play(tama::Sfx::Faint); return true;
    // --- display tuning, so a flipped or offset panel can be fixed by eye
    // without reflashing, and the answer is kept on the card.
    // A / B choose the panel, t flips it 180, [ ] move it up/down, { } left/right.
    case 'A': g_tuningB = false; printDisplayConfig(); return false;
    case 'B': g_tuningB = true; printDisplayConfig(); return false;
    // Development only: age the rat to death now, instead of waiting the real
    // 24 hours it takes a fainted rat to become gone. Goes through the real
    // update path, so what dies here dies the way it would on its own.
    case 'D': {
      app.forceGoneForTest();
      Serial.printf("state: %s - the funeral should be on screen\n", tama::stateName(app.pet().state()));
      return false;
    }

    // The graveyard, as text: the same records the panel shows, so a bug in the
    // drawing cannot hide a bug in the data.
    case 'G': {
      const tama::Graveyard& yard = app.graveyard();
      Serial.printf("graves: %u of %u\n", static_cast<unsigned>(yard.count()),
                    static_cast<unsigned>(tama::kMaxGraves));
      for (uint8_t i = 0; i < yard.count(); ++i) {
        const tama::Grave& g = yard.at(i);
        char age[16];
        tama::formatAge(g.minutes, age, sizeof age);
        Serial.printf("  %-9s %-8s stage=%u day=%u care=%u\n", g.name, age,
                      static_cast<unsigned>(g.stage), static_cast<unsigned>(g.day),
                      static_cast<unsigned>(g.care));
      }
      Serial.printf("  current rat: %s\n", app.ratName());
      return false;
    }

    // The calibration pattern: the screen to judge the panels by eye.
    case 'P':
      g_calibrate = !g_calibrate;
      Serial.printf("calibrate %s (stick brightness, < >)\n", g_calibrate ? "on" : "off");
      return false;
    case '<':
      g_backlight.setLevel(tama::hal::backlightStep(g_backlight.level(), -1));
      saveDisplayConfig();
      Serial.printf("backlight %u%%\n", static_cast<unsigned>(g_backlight.level()));
      return false;
    case '>':
      g_backlight.setLevel(tama::hal::backlightStep(g_backlight.level(), 1));
      saveDisplayConfig();
      Serial.printf("backlight %u%%\n", static_cast<unsigned>(g_backlight.level()));
      return false;
    case 't': cycleRotation(); return false;
    case 'R': resetDisplayConfig(); return false;
    case 'T':
      g_tune = true;
      g_tuneIdleMs = millis();
      Serial.println("display tuning: left/right picks a panel, up cycles the row "
                     "offset, down flips it 180. Stops after 45 s idle.");
      return false;
    case 'z':
      g_diag = !g_diag;
      // The pattern is drawn straight onto the panel B canvas, behind the shell's
      // back, so the HUD cache has to be told its pixels are gone.
      app.forceRedraw();
      Serial.printf("diagnostic %s\n", g_diag ? "on" : "off");
      return false;
    case 'y': cycleRowOffset(); return false;   // whole-row corrections
    case 'x': cycleColOffset(); return false;
    case '[': nudge(0, -1); return false;
    case ']': nudge(0, 1); return false;
    case '{': nudge(-1, 0); return false;
    case '}': nudge(1, 0); return false;
    case 'p': printDisplayConfig(); return false;
    // Volume, because "too loud" is a matter of taste and of which channel of
    // the amplifier is connected. + / - step it by 10.
    case '+':
      buzzer.setVolume(static_cast<uint8_t>(buzzer.volume() + 10));
      Serial.printf("volume %u\n", static_cast<unsigned>(buzzer.volume()));
      return false;
    case '-':
      buzzer.setVolume(static_cast<uint8_t>(buzzer.volume() < 10 ? 0 : buzzer.volume() - 10));
      Serial.printf("volume %u\n", static_cast<unsigned>(buzzer.volume()));
      return false;
    // The two output trims, live: an amplifier and a bare piezo want different
    // amounts of the same mix, and "how much" is decided by ear with the toy in
    // the hand. 5 % a press for the speaker, 40 % for the buzzer. 'v' prints
    // both, so a setting found by ear can be written back into core/mixer.h.
    case 'w': stepTrim(tama::Out::Speaker, -5); return false;
    case 'W': stepTrim(tama::Out::Speaker, 5); return false;
    case 'k': stepTrim(tama::Out::Buzzer, -40); return false;
    case 'K': stepTrim(tama::Out::Buzzer, 40); return false;
    case 'v': printTrims(); return false;
    // A file in, over this cable: the card cannot be mounted anywhere, so this
    // is how a streamed track gets to it (tools/push_music.py is the host end).
    case 'F': putBegin(); return false;
    default: break;
  }
  return false;
}

}  // namespace

void setup() {
  Serial.begin(115200);
  reportOurFlash();

  pinMode(kJoySw, INPUT_PULLUP);
  pinMode(kLed, OUTPUT);
  calibrateStick();

  SPI.setSCK(kTftSck);
  SPI.setTX(kTftMosi);
  panels.begin();
  g_backlight.begin(kBacklightA, kBacklightB);
  g_backlight.setLevel(60);
  buzzer.begin(kSpeaker);
  // GP7 is slice 3 channel B, so the piezo wired there plays the speaker's audio
  // with no extra timer or DMA. A wrong pin is refused quietly.
  const bool piezo = buzzer.attachSecondOutput(kPiezo);
  // The split: one-shot effects are the buzzer's, music and the game tones are
  // the speaker's. Serial 'e' cycles the effects' route for trying it out.
  g_fxRoute = piezo ? tama::Out::Buzzer : tama::Out::Speaker;
  buzzer.setRoute(tama::kSfxVoice, g_fxRoute);
  Serial.printf("audio: outputs speaker=GP%u buzzer=GP%u (%s); effects -> %s, 'e' cycles\n",
                static_cast<unsigned>(kSpeaker), static_cast<unsigned>(kPiezo),
                piezo ? "same slice" : "REFUSED - wrong pin",
                g_fxRoute == tama::Out::Buzzer ? "buzzer" : "speaker");
  buzzer.setVolume(tama::kDefaultVolumePercent);   // the PAM8403 is loud; 50 % was too loud

  g_mounted = mountCard();
  if (g_mounted) {
    // The player's track list comes from the card, so it is scanned once at boot
    // rather than on every entry to the screen.
    installSongsIfMissing();
    g_songCount = scanSongs();
    app.setSongList(g_songNamePtrs, g_songCount);
    Serial.printf("music: %u track(s) on the card\n", static_cast<unsigned>(g_songCount));
    installComicIfEmpty();
    g_comicCount = scanComics();
    app.setComicList(g_comicNamePtrs, g_comicCount);
    Serial.printf("comic: %u comic(s) on the card\n", static_cast<unsigned>(g_comicCount));
    installPacksIfMissing();
  }
  loadDisplayConfig();
  app.begin(micros());
  if (g_mounted && g_comicCount > 0) loadComic(0);
  loadGraveyard();
  loadSave();

  // Hold the action button while powering on for the calibration pattern. It is
  // device-only on purpose: the point of that screen is to be looked at, and
  // needing a laptop to reach it defeats it.
  {
    uint32_t low = 0;
    const uint32_t start = millis();
    while (millis() - start < 900) {
      if (digitalRead(kJoySw) == LOW) {
        low += 10;
      } else if (low > 0) {
        low = 0;
      }
      delay(10);
      if (low >= 500) break;
    }
    if (low >= 500) g_calibrate = true;
  }

  // Hold the stick up while powering on to enter display tuning. Checked over a
  // second so a stick resting slightly off-centre cannot trigger it.
  {
    uint32_t held = 0;
    const uint32_t start = millis();
    while (millis() - start < 1200) {
      if (readStick().y >= 60) {
        held += 10;
      } else if (held > 0) {
        held = 0;
      }
      delay(10);
      if (held >= 600) break;
    }
    if (held >= 600) {
      g_tune = true;
      g_tuneIdleMs = millis();
      Serial.println("display tuning: left/right picks a panel, up cycles the row "
                     "offset, down flips it 180. Stops after 45 s idle.");
    }
  }

  g_gov.reset();
  g_bootMs = millis();
  Serial.printf("tamagnocchi up: sd=%s free=%uB\n", g_mounted ? "yes" : "no",
                static_cast<unsigned>(rp2040.getFreeHeap()));
  if (g_mounted) {
    // The card's size, because a track is twenty megabytes: the question that
    // matters when an upload runs out of room.
    const uint32_t sectors = sd.card()->sectorCount();
    Serial.printf("sd: card %lu MB (%lu sectors), cluster %lu bytes, %lu clusters\n",
                  static_cast<unsigned long>(sectors / 2048),
                  static_cast<unsigned long>(sectors),
                  static_cast<unsigned long>(sd.bytesPerCluster()),
                  static_cast<unsigned long>(sd.clusterCount()));
    Serial.printf("sd: %lu MB free\n", static_cast<unsigned long>(cardFreeMb()));
  }
}

// Reachable without a serial monitor, because a handheld with two screens and a
// stick should not need a laptop to fix its own display.
bool tuneStep(const tama::Input& in) {
  const bool up = in.y >= 60;
  const bool down = in.y <= -60;
  const bool left = in.x <= -60;
  const bool right = in.x >= 60;
  bool changed = false;

  if (left && !g_tunePrevLeft) { g_tuningB = false; changed = true; }
  if (right && !g_tunePrevRight) { g_tuningB = true; changed = true; }
  if (up && !g_tunePrevUp) {
    tama::hal::Panel& p = g_tuningB ? panels.b() : panels.a();
    p.setOffset(p.offsetX(), nextRowOffset(p.offsetY()));
    changed = true;
  }
  if (down && !g_tunePrevDown) {
    tama::hal::Panel& p = g_tuningB ? panels.b() : panels.a();
    // Portrait only: 0 and 2 differ by 180 degrees, 1 and 3 would go landscape.
  p.setRotation(p.rotation() == 0 ? 2 : 0);
    changed = true;
  }

  // Any touch of the stick keeps the tuner alive: staring at the picture for a
  // while is part of the job.
  if (up || down || left || right) g_tuneIdleMs = millis();

  g_tunePrevUp = up;
  g_tunePrevDown = down;
  g_tunePrevLeft = left;
  g_tunePrevRight = right;

  if (changed) {
    g_tuneIdleMs = millis();
    saveDisplayConfig();
    printDisplayConfig();
  }
  // Forty-five seconds of not touching it means the tuning is finished.
  if (millis() - g_tuneIdleMs > 45000) {
    g_tune = false;
    g_diag = false;
    Serial.println("tuning done, saved");
  }
  return true;
}

void loop() {
  const uint32_t nowUs = micros();
  const uint32_t nowMs = millis();

  // A day is 24 h of *device* time. With no RTC, time pauses while off, which
  // is the honest behaviour a virtual pet can have without a clock.
  const uint32_t daysUp = (nowMs - g_bootMs) / 86400000u;
  if (daysUp > 0 && g_day < 0xFFFFFFFFu) app.setDay(g_day + daysUp);

  tama::Input in;
  readInput(in);
  // Serial command injection also works inside the tuner, which is how the
  // tuner itself can be tested without physically moving the stick.
  if (!g_put.active) handleSerial(in);

  if (g_tune) {
    tuneStep(in);
    drawDiagnostic(g_canvasA, "A");
    drawDiagnostic(g_canvasB, "B");
    drawTuneOverlay(g_canvasB);
    panels.presentBoth(g_canvasA, g_canvasB);
    delayMicroseconds(kFrameUs);
    return;
  }

  if (g_calibrate) {
    // Operable from the device, not just from a serial terminal, because this is
    // the screen you look at with the toy in your hand: the stick is brightness.
    static uint8_t lastLevel = g_backlight.level();
    static bool held = false;
    if (in.y >= 40 || in.y <= -40) {
      if (!held) {
        g_backlight.setLevel(tama::hal::backlightStep(g_backlight.level(), in.y > 0 ? 1 : -1, 5));
        saveDisplayConfig();
        held = true;
      }
    } else {
      held = false;
    }
    if (g_backlight.level() != lastLevel) lastLevel = g_backlight.level();

    drawCalibration(g_canvasA);
    drawCalibration(g_canvasB);
    panels.presentBoth(g_canvasA, g_canvasB);
    delayMicroseconds(kFrameUs);
    return;
  }

  // A file arriving owns the port: its bytes are payload, not commands.
  servicePut();
  if (!g_put.active && handleSerial(in)) {
    // Inject exactly this frame, then continue as normal next time.
  }

  // dt is the time since the *previous* tick, which includes the pacing sleep.
  // Using the blit time alone made the game clock run at ~60% of real time, so
  // a 30 s minigame needed 48 s on the wall clock.
  static uint32_t lastTickUs = 0;
  float dt = lastTickUs == 0 ? 1.0f / 15.0f : (nowUs - lastTickUs) / 1e6f;
  lastTickUs = nowUs;
  if (dt > 0.25f) dt = 0.25f;   // a stall must not fast-forward the pet
  const uint32_t tick0 = micros();
  app.tick(dt, in);
  g_tickUs += micros() - tick0;

  // The app only names a sound; this is the only place that touches the pin.
  const tama::Sfx wanted = app.takeSfx();
  if (wanted != tama::Sfx::Count) buzzer.play(wanted);
  // The player asked for a track: read it, parse it, hand it back. A .sng is
  // parsed into RAM; a .wav is opened and streamed, and the app is told how long
  // it is.
  {
    const uint8_t want = app.takeSongRequest();
    if (want != 0xFF) {
      g_gov.markSection(tama::Section::Sd);
      static tama::Song song;
      if (isWavName(want)) {
        const uint32_t ms = openWav(want);
        if (ms > 0) app.provideStream(ms);
      } else {
        closeWav();
        if (loadSong(want, song)) app.provideSong(song);
      }
      g_gov.markSection(tama::Section::SpiB);
    }
  }
  // A streamed track is fed here, once a frame: fill the ring and tell the app
  // how far the audio has got.
  serviceWavStream();
  // The player picked a comic: read it into the buffer and open it.
  {
    const uint8_t want = app.takeComicRequest();
    if (want != 0xFF) {
      g_gov.markSection(tama::Section::Sd);
      loadComic(want);
      g_gov.markSection(tama::Section::SpiB);
    }
  }
  // A game started and named its pack: read it in while the instruction card
  // is on screen, so the first update already has it.
  if (const char* want = app.takePackRequest()) {
    g_gov.markSection(tama::Section::Sd);
    servePack(want);
    g_gov.markSection(tama::Section::SpiB);
  }

  const tama::app::App::VoiceWish& wish = app.voiceWish();
  for (uint8_t v = 1; v < tama::kVoices; ++v) {
    buzzer.setVoice(v, wish.hz[v], wish.volume[v], wish.wave[v]);
    buzzer.setRoute(v, wish.route[v]);
  }
  buzzer.tick(nowUs);

  const uint32_t draw0 = micros();
  if (g_diag) {
    drawDiagnostic(g_canvasA, "A");
    drawDiagnostic(g_canvasB, "B");
  } else {
    app.drawTop(g_canvasA);
    app.drawMain(g_canvasB);
  }
  g_drawUs += micros() - draw0;
  g_gov.markSection(tama::Section::SpiA);
  const uint32_t spiA0 = micros();
  const uint16_t rowsA = panels.a().presentChanged(g_canvasA, tama::kRowsPerFrame);
  g_spiAUs += micros() - spiA0;
  g_rowsA += rowsA;
  g_gov.markSection(tama::Section::SpiB);
  const uint32_t spiB0 = micros();
  const uint16_t rowsB = panels.b().presentChanged(g_canvasB, tama::kRowsPerFrame);
  g_spiBUs += micros() - spiB0;
  g_rowsB += rowsB;
  ++g_panelFrames;
  app.setAnimating(g_gov.animate());

  // Coalesce saves: a run finishing and a purchase both set the dirty flag, but
  // the card sees at most one write per interval (plan 5.4). This sits inside
  // the measured frame on purpose: a card write that stalls the loop is exactly
  // the kind of hitch the governor exists to catch, and timing it outside the
  // frame would make it invisible and leave culprit=none.
  // A grave is written as soon as it is dug, not on the save throttle: this is
  // the one write where losing the last few seconds means losing a rat.
  if (app.takeGraveyardDirty()) {
    g_gov.markSection(tama::Section::Sd);
    saveGraveyard();
    g_gov.markSection(tama::Section::SpiB);
  }

  // Test the throttle first: consumeDirty() clears the flag, so asking it first
  // threw the flag away whenever a change landed inside the save interval - the
  // change was then never written until something else set the flag again. The
  // order is the whole fix: short-circuit means consumeDirty() is only called
  // when a write is actually allowed, and the flag waits for the next frame if
  // it is not.
  if (nowMs - g_lastSaveMs >= kSaveIntervalMs && app.consumeDirty()) {
    g_gov.markSection(tama::Section::Sd);
    writeSave();
    g_gov.markSection(tama::Section::SpiB);
  }
  g_lastFrameUs = micros() - nowUs;
  g_gov.addFrame(g_lastFrameUs);
  // A frame this long is not a slow frame, it is a stall - and a stall is what
  // empties the stream ring and puts a hole in the music. Say so when it
  // happens, with the section that was running, because "the music stutters"
  // needs a name and a number to be fixed.
  if (g_lastFrameUs > 100000) {
    static const char* const kSecName[] = {"none", "sd", "spiA", "spiB", "phys", "audio"};
    Serial.printf("frame: %lu us in %s\n", static_cast<unsigned long>(g_lastFrameUs),
                  kSecName[static_cast<uint8_t>(g_gov.culprit())]);
  }

  digitalWrite(kLed, (nowMs / 500) % 2);

  // Hold the frame rate rather than spin: the bus is the budget, not the CPU.
  // The interval comes from the governor, which lengthens it when it has to.
  // The wait is not slept through: it is the time an upload and a streamed
  // track are fed with. Once per frame was not enough - the audio interrupt
  // takes a block every 7.9 ms and the ring only holds 126 ms, so a frame that
  // ran long left a hole in the sound. Filling the ring here, where nothing
  // else is happening, is what makes the record continuous.
  const uint32_t target = g_gov.targetFrameUs();
  for (;;) {
    const uint32_t spentNow = micros() - nowUs;
    if (spentNow >= target) break;
    const uint32_t left = target - spentNow;
    if (g_put.active) {
      servicePut();        // an upload: every byte in the wait is a byte sooner
      continue;
    }
    if (g_wav.feeding) {
      const uint32_t before = g_ring.pushed();
      pumpWav();
      if (g_ring.pushed() != before) continue;   // it did work, go again
    }
    // Nothing to do for the moment: sleep a short slice and look again rather
    // than the whole remainder, because the ring is emptying while this sleeps.
    delayMicroseconds(left > 2000 ? 2000 : left);
    if (left <= 2000) break;
  }
}
