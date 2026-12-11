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
#include "core/save.h"
#include "gfx/canvas.h"
#include "hal/audio.h"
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
constexpr uint8_t kLed = 25;

// --- save files: two alternating slots, never one ---
constexpr const char* kSlot0 = "/tama/slot0";
constexpr const char* kSlot1 = "/tama/slot1";
// Per-unit display calibration: the two panels are not guaranteed identical, and
// one may be mounted the other way up. Saved on the card so it survives a flash.
constexpr const char* kDisplayCfg = "/tama/display.txt";

// A full frame on both panels is ~30 ms of bus, so 15 fps is the honest cap
// (constitution 1.3). One save write per few seconds at most.
constexpr uint32_t kFrameUs = 66000;
constexpr uint32_t kSaveIntervalMs = 3000;

tama::hal::DualPanel panels;
tama::hal::Buzzer buzzer;
SdFs sd;
tama::app::App app;

uint16_t g_bufA[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
uint16_t g_bufB[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
tama::gfx::Canvas g_canvasA(g_bufA, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);
tama::gfx::Canvas g_canvasB(g_bufB, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);

bool g_mounted = false;
uint8_t g_writeSlot = 0;
uint16_t g_sequence = 0;
uint32_t g_lastSaveMs = 0;
uint32_t g_lastFrameUs = 0;
uint32_t g_bootMs = 0;
uint32_t g_day = 0;
bool g_prevButton = false;
bool g_tuningB = true;   // which panel the tuning keys affect
int g_centreX = 2048;   // measured at boot, never assumed: these pots are not
int g_centreY = 2048;   // centred on 2048 and a wrong centre reads as "held"

bool mountCard() {
  SdSpiConfig cfg(kSdCs, DEDICATED_SPI, SD_SCK_MHZ(12), &SPI1);
  if (!sd.begin(cfg)) return false;
  if (!sd.exists("/tama")) sd.mkdir("/tama");   // a blank card needs no prep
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
  Serial.printf("stick centre x=%d y=%d button=%d\n", g_centreX, g_centreY,
                g_prevButton ? 1 : 0);
}

int8_t axis(int raw, int centre) {
  // Full deflection is roughly +-1800 counts from the rest position; scale to
  // the -100..100 the app expects and drop a deadzone so a resting stick is 0.
  int v = (raw - centre) * 100 / 1800;
  if (v > 100) v = 100;
  if (v < -100) v = -100;
  if (v > -14 && v < 14) v = 0;
  return static_cast<int8_t>(v);
}

// Joystick -> the app's -100..100 normalised input.
void readInput(tama::Input& in) {
  in.x = axis(analogRead(kJoyX), g_centreX);
  in.y = axis(analogRead(kJoyY), g_centreY);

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
  }
  return "?";
}

void loadDisplayConfig() {
  if (!g_mounted) return;
  FsFile f;
  if (!f.open(kDisplayCfg, O_RDONLY)) return;
  char buf[64] = {0};
  const int n = f.read(buf, sizeof buf - 1);
  f.close();
  if (n <= 0) return;

  int rotA = 3, rotB = 3, dxA = 0, dyA = 0, dxB = 0, dyB = 0;
  if (sscanf(buf, "%d %d %d %d %d %d", &rotA, &rotB, &dxA, &dyA, &dxB, &dyB) != 6) {
    Serial.println("display: config unreadable, using defaults");
    return;
  }
  panels.a().setRotation(static_cast<uint8_t>(rotA & 3));
  panels.b().setRotation(static_cast<uint8_t>(rotB & 3));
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
  const int n = snprintf(buf, sizeof buf, "%u %u %d %d %d %d\n",
                         static_cast<unsigned>(panels.a().rotation()),
                         static_cast<unsigned>(panels.b().rotation()),
                         panels.a().offsetX(), panels.a().offsetY(), panels.b().offsetX(),
                         panels.b().offsetY());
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
  p.setRotation(p.rotation() == 3 ? 1 : 3);
  printDisplayConfig();
  saveDisplayConfig();
}

void nudge(int16_t dx, int16_t dy) {
  (g_tuningB ? panels.b() : panels.a()).nudgeOffset(dx, dy);
  printDisplayConfig();
  saveDisplayConfig();
}

void printState() {
  Serial.printf("STATE screen=%s stage=%s state=%s mood=%s hearts=%u coins=%u day=%u "
                "earned=%u frame=%luus\n",
                screenName(app.screen()), tama::stageName(app.pet().stage()),
                tama::stateName(app.pet().state()), tama::moodName(app.pet().mood()),
                static_cast<unsigned>(app.pet().hearts()),
                static_cast<unsigned>(app.wallet().coins), static_cast<unsigned>(g_day),
                static_cast<unsigned>(app.session().earnedToday()),
                static_cast<unsigned long>(g_lastFrameUs));
}

// A serial channel so the firmware can be driven and checked without looking at
// the panel. Deliberately tiny: this is a development aid, not a protocol.
bool handleSerial(tama::Input& in) {
  if (!Serial.available()) return false;
  const int c = Serial.read();
  switch (c) {
    case 's': printState(); break;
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
    case 't': cycleRotation(); return false;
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
    default: break;
  }
  return false;
}

}  // namespace

void setup() {
  Serial.begin(115200);

  pinMode(kJoySw, INPUT_PULLUP);
  pinMode(kLed, OUTPUT);
  calibrateStick();

  SPI.setSCK(kTftSck);
  SPI.setTX(kTftMosi);
  panels.begin();
  buzzer.begin(kSpeaker);
  buzzer.setVolume(50);   // the PAM8403 is loud; start well below full

  g_mounted = mountCard();
  loadDisplayConfig();
  app.begin(micros());
  loadSave();

  g_bootMs = millis();
  Serial.printf("tamagnocchi up: sd=%s free=%uB\n", g_mounted ? "yes" : "no",
                static_cast<unsigned>(rp2040.getFreeHeap()));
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
  if (handleSerial(in)) {
    // Inject exactly this frame, then continue as normal next time.
  }

  // dt is the time since the *previous* tick, which includes the pacing sleep.
  // Using the blit time alone made the game clock run at ~60% of real time, so
  // a 30 s minigame needed 48 s on the wall clock.
  static uint32_t lastTickUs = 0;
  float dt = lastTickUs == 0 ? 1.0f / 15.0f : (nowUs - lastTickUs) / 1e6f;
  lastTickUs = nowUs;
  if (dt > 0.25f) dt = 0.25f;   // a stall must not fast-forward the pet
  app.tick(dt, in);

  // The app only names a sound; this is the only place that touches the pin.
  const tama::Sfx wanted = app.takeSfx();
  if (wanted != tama::Sfx::Count) buzzer.play(wanted);
  buzzer.tick(nowUs);

  app.drawTop(g_canvasA);
  app.drawMain(g_canvasB);
  panels.presentBoth(g_canvasA, g_canvasB);
  g_lastFrameUs = micros() - nowUs;

  // Coalesce saves: a run finishing and a purchase both set the dirty flag, but
  // the card sees at most one write per interval (plan 5.4).
  if (app.consumeDirty() && nowMs - g_lastSaveMs >= kSaveIntervalMs) writeSave();

  digitalWrite(kLed, (nowMs / 500) % 2);

  // Hold the frame rate rather than spin: the bus is the budget, not the CPU.
  const uint32_t spent = micros() - nowUs;
  if (spent < kFrameUs) delayMicroseconds(kFrameUs - spent);
}
