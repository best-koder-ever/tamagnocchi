// Automated scenario suite for the real board.
//
// Runs every check the hardware can answer by itself and prints one
// machine-readable line per check, so tools/hwtest.py can parse it and return
// an exit code. Nothing here needs a human - except the one visual card, which
// is reported as MANUAL rather than pretending to be a pass.
//
//   pio run -e autotest -t upload && pio device monitor
//   tools/hwtest.py                       # or: run it and parse for you
//
// Output contract:
//   AUTOTEST v1
//   TEST <name> PASS|FAIL|MANUAL <detail>
//   AUTOTEST SUMMARY <n> passed <n> failed <n> manual
#include <Adafruit_ST7735.h>
#include <Arduino.h>
#include <SdFat.h>
#include <SPI.h>

#include "core/pet.h"
#include "app/app.h"
#include "core/governor.h"
#include "hal/audio.h"
#include "hal/stick.h"
#include "core/minigame.h"
#include "core/save.h"
#include "core/song.h"
#include "core/session.h"
#include "core/shop.h"
#include "gfx/canvas.h"
#include "gfx/sprite.h"
#include "hal/display.h"

namespace {

int g_pass = 0;
int g_fail = 0;
int g_manual = 0;

// Results are kept so the whole report can be re-printed on demand. A harness
// that only prints once loses the results whenever the host connects a moment
// late - which is exactly what happened the first time this ran.
struct Result {
  char name[22];
  char status[8];
  char detail[52];
};
constexpr int kMaxResults = 24;
Result g_results[kMaxResults];
int g_resultCount = 0;

// Two framebuffers, as globals: 40 kB each is far too much for the stack.
uint16_t g_bufA[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
uint16_t g_bufB[tama::gfx::kPanelWidth * tama::gfx::kPanelHeight];
tama::gfx::Canvas g_A(g_bufA, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);
tama::gfx::Canvas g_B(g_bufB, tama::gfx::kPanelWidth, tama::gfx::kPanelHeight);

// Deterministic PRNG so a failure can be reproduced by re-running with a seed.
uint32_t g_rng = 0x12345678u;
uint32_t nextRand() {
  g_rng ^= g_rng << 13;
  g_rng ^= g_rng >> 17;
  g_rng ^= g_rng << 5;
  return g_rng;
}

void store(const char* name, const char* status, const char* detail) {
  if (g_resultCount >= kMaxResults) return;
  Result& r = g_results[g_resultCount++];
  snprintf(r.name, sizeof r.name, "%s", name);
  snprintf(r.status, sizeof r.status, "%s", status);
  snprintf(r.detail, sizeof r.detail, "%s", detail);
  Serial.print(F("TEST "));
  Serial.print(name);
  Serial.print(' ');
  Serial.print(status);
  Serial.print(' ');
  Serial.println(detail);
}

void report(const char* name, bool ok, const char* detail) {
  store(name, ok ? "PASS" : "FAIL", detail);
  if (ok) ++g_pass; else ++g_fail;
}

void manual(const char* name, const char* detail) {
  store(name, "MANUAL", detail);
  ++g_manual;
}

// --- 1. is the CPU and runtime sane -----------------------------------------
void tBoot() {
  char buf[96];
  snprintf(buf, sizeof buf, "free=%luB f_cpu=%luMHz", static_cast<unsigned long>(rp2040.getFreeHeap()),
           static_cast<unsigned long>(F_CPU / 1000000));
  report("boot", rp2040.getFreeHeap() > 60000, buf);
}

// --- 2. can we push a full frame, and how long does it take -----------------
void tDisplayBlit(tama::hal::DualPanel& panels) {
  char buf[80];
  // A recognisable card on A: bands + text, so a broken panel is obvious to the
  // eye as well as to the clock.
  for (int i = 0; i < 8; ++i) {
    const uint16_t col = tama::gfx::rgb565(static_cast<uint8_t>(i * 30), 90,
                                           static_cast<uint8_t>(255 - i * 30));
    g_A.rect(0, static_cast<int16_t>(i * 20), tama::gfx::kPanelWidth, 20, col);
  }
  tama::gfx::drawTextCentred(g_A, "PANEL A", 64, 70, tama::gfx::kWhite, 2);
  g_B.fill(tama::gfx::rgb565(20, 24, 30));
  tama::gfx::drawTextCentred(g_B, "PANEL B", 64, 70, tama::gfx::kYellow, 2);

  panels.a().present(g_A);
  panels.b().present(g_B);
  const uint32_t aUs = panels.a().lastBlitMicros();
  const uint32_t bUs = panels.b().lastBlitMicros();

  snprintf(buf, sizeof buf, "A=%luus B=%lus total=%luus", static_cast<unsigned long>(aUs),
           static_cast<unsigned long>(bUs),
           static_cast<unsigned long>(aUs + bUs));
  // A full 128x160 frame is ~40.9 kB; anything under 40 ms means the bus is
  // clocked somewhere sane rather than crawling.
  report("display_blit", aUs < 40000 && bUs < 40000, buf);
  manual("display_visual", "A=colour bands + 'PANEL A', B='PANEL B'");
}

// --- 3. does the joystick read inside the rails -----------------------------
// The flicker fix, measured. Redrawing a static screen used to push 40 kB per
// panel every frame, which makes a TFT tear even at 15 fps. Now an unchanged
// frame costs no bus time at all, and a two-row change costs two rows.
// The bug that cost an afternoon: a panel in a landscape rotation still accepts
// a portrait canvas, and silently wraps rows 128..159 back onto 0..31, which
// looks like a drawing error and is not. Check the geometry the panel reports
// against the canvas the firmware draws.
void tGeometry(tama::hal::DualPanel& panels) {
  const int16_t aw = panels.a().width(), ah = panels.a().height();
  const int16_t bw = panels.b().width(), bh = panels.b().height();
  char buf[96];
  snprintf(buf, sizeof buf, "A=%dx%d B=%dx%d canvas=%dx%d", static_cast<int>(aw),
           static_cast<int>(ah), static_cast<int>(bw), static_cast<int>(bh),
           static_cast<int>(tama::gfx::kPanelWidth),
           static_cast<int>(tama::gfx::kPanelHeight));
  report("display_geometry",
         aw == tama::gfx::kPanelWidth && ah == tama::gfx::kPanelHeight &&
             bw == tama::gfx::kPanelWidth && bh == tama::gfx::kPanelHeight,
         buf);
}

void tDirty(tama::hal::DualPanel& panels) {
  g_A.fill(tama::gfx::rgb565(30, 40, 60));
  g_A.rect(10, 60, 60, 30, tama::gfx::rgb565(200, 120, 90));

  panels.a().invalidate();
  uint32_t t0 = micros();
  const uint16_t first = panels.a().presentChanged(g_A);
  const uint32_t firstUs = micros() - t0;

  t0 = micros();
  const uint16_t again = panels.a().presentChanged(g_A);
  const uint32_t againUs = micros() - t0;

  g_A.rect(0, 100, tama::gfx::kPanelWidth, 2, tama::gfx::kWhite);
  t0 = micros();
  const uint16_t changed = panels.a().presentChanged(g_A);
  const uint32_t changedUs = micros() - t0;

  char buf[120];
  snprintf(buf, sizeof buf, "first=%u(%luus) same=%u(%luus) two=%u(%luus)", static_cast<unsigned>(first),
           static_cast<unsigned long>(firstUs), static_cast<unsigned>(again),
           static_cast<unsigned long>(againUs), static_cast<unsigned>(changed),
           static_cast<unsigned long>(changedUs));
  report("display_dirty",
         first == tama::gfx::kPanelHeight && again == 0 && changed > 0 && changed <= 4 &&
             againUs * 8 < firstUs,
         buf);
}

void tInput() {
  // The product reads the stick at 12 bits; the core's default is 10, and the
  // difference between those two is what made a full push read as 28 units and
  // the stick look dead. Check the pin *and* the mapping.
  analogReadResolution(tama::hal::kStickAdcBits);
  const int x = analogRead(26);
  const int y = analogRead(27);
  const int sw = digitalRead(22);
  const int8_t mx = tama::hal::stickAxis(x, x);
  const int8_t full = tama::hal::stickAxis(tama::hal::kStickHalfRange * 2 - 1,
                                           tama::hal::kStickHalfRange);
  char buf[96];
  snprintf(buf, sizeof buf, "x=%d y=%d sw=%d rest=%d full=%d", x, y, sw, mx, full);
  // Stuck at a rail means a wiring fault, not a centred stick; and a full push
  // must reach well past the 55 the menu needs or the stick is effectively dead.
  const bool plausible = x > 8 && x < 4087 && y > 8 && y < 4087;
  report("input_rails", plausible && mx == 0 && full >= 95, buf);
}

// --- 4. the audio engine: is the DMA actually running, and is silence silent --
// Sample both halves of the compare word for 60 ms after a 20 ms settle, and
// count the reads where each half is away from the centre duty. The settle
// matters: a tight loop reads the same value thousands of times before the next
// DMA block lands, and the block in flight when the route changes still carries
// the old word.
static void sampleHalves(tama::hal::AudioEngine& eng, tama::Out out, int& aMoved, int& bMoved) {
  eng.setRoute(1, out);
  const uint32_t s0 = micros();
  while (micros() - s0 < 20000) {
  }
  aMoved = 0;
  bMoved = 0;
  const uint32_t t0 = micros();
  while (micros() - t0 < 60000) {
    const uint32_t word = eng.compareWord();
    if (static_cast<uint16_t>(word & 0xFFFF) != static_cast<uint16_t>(tama::kDacCenter)) ++aMoved;
    if (static_cast<uint16_t>(word >> 16) != static_cast<uint16_t>(tama::kDacCenter)) ++bMoved;
  }
}

void tAudio() {
  static tama::hal::AudioEngine eng;
  eng.begin(6);
  delay(40);

  // The PWM paces the DMA, so counting refilled blocks over a known time is a
  // direct measurement of the sample rate - the one number that says the audio
  // clock is real rather than hoped for.
  // Busy-wait, not delay(): delay() yields to the USB stack, and with the host
  // not reading fast enough that took 2.5 s instead of 0.5 s, which made a
  // perfectly good 32.4 kHz engine look like it ran at 6.5 kHz.
  const uint32_t blocks0 = eng.blocksFilled();
  const uint32_t t0 = micros();
  while (micros() - t0 < 400000) {
  }
  const uint32_t elapsed = micros() - t0;
  const uint32_t blocks = eng.blocksFilled() - blocks0;
  // 64-bit on purpose: 50 blocks x 256 samples x 1e6 overflows uint32 and
  // reported a healthy 32.4 kHz engine as 10.5 kHz.
  const uint32_t rate =
      blocks == 0 || elapsed == 0
          ? 0
          : static_cast<uint32_t>(static_cast<uint64_t>(blocks) *
                                  tama::hal::AudioEngine::kBlockSamples * 1000000u / elapsed);

  // Silence must be a constant level: an idle engine that toggles the pin makes
  // the amplifier hum, which is the classic PWM-audio complaint.
  uint16_t low = 0xFFFF, high = 0;
  for (int i = 0; i < 4000; ++i) {
    const uint16_t v = eng.level();
    if (v < low) low = v;
    if (v > high) high = v;
  }

  // Cost of one refill: the block duration is kBlockSamples/rate, so anything
  // near that means the interrupt cannot keep up and the DMA starves. The block
  // is 32 samples but 512 PWM words - the DAC modulates sixteen times a sample.
  const uint32_t r0 = micros();
  static uint32_t scratch[tama::hal::AudioEngine::kWordsPerBlock];
  for (int i = 0; i < 50; ++i) eng.refill(scratch, tama::hal::AudioEngine::kBlockSamples);
  const uint32_t refillUs = (micros() - r0) / 50;

  const uint32_t pwmHz = eng.measuredPwmHz(20000);

  // The two outputs on one slice. GP7 is the other channel, so the one DMA
  // write holds the speaker's duty in one half and the buzzer's in the other:
  // routed "Both" both halves move, routed "Buzzer" only the buzzer's half
  // moves and the speaker's sits at the centre, routed "Speaker" the other way
  // round. That is the split the user asked for (a beep on the buzzer, a tune
  // on the speaker) measured at the compare register itself.
  const bool second = eng.attachSecondOutput(7);
  eng.setVoice(1, 440, 200, tama::Wave::Triangle);
  int bothA = 0, bothB = 0, buzA = 0, buzB = 0, spkA = 0, spkB = 0;
  sampleHalves(eng, tama::Out::Both, bothA, bothB);
  sampleHalves(eng, tama::Out::Buzzer, buzA, buzB);
  sampleHalves(eng, tama::Out::Speaker, spkA, spkB);
  eng.setVoice(1, 0, 0, tama::Wave::Triangle);
  eng.setRoute(1, tama::Out::Speaker);

  char desc[200];
  eng.describe(desc, sizeof desc);

  char buf[320];
  snprintf(buf, sizeof buf,
           "rate=%lu want=%lu blocks=%lu isr=%lu spur=%lu idle=%u..%u run=%d refill=%luus pwmhz=%lu "
           "buzzer=%d both=%d/%d buzzer_only=%d/%d speaker_only=%d/%d [%s]",
           static_cast<unsigned long>(rate), static_cast<unsigned long>(eng.sampleRate()),
           static_cast<unsigned long>(blocks), static_cast<unsigned long>(eng.isrCount()),
           static_cast<unsigned long>(eng.spuriousIrqs()), static_cast<unsigned>(low),
           static_cast<unsigned>(high), eng.running() ? 1 : 0,
           static_cast<unsigned long>(refillUs), static_cast<unsigned long>(pwmHz),
           second ? 1 : 0, bothA, bothB, buzA, buzB, spkA, spkB, desc);
  // 5 % of the configured rate, and an idle level that never moves off centre.
  // Liveness is "blocks keep arriving", not dma_channel_is_busy(): in a ping-pong
  // one channel is always idle waiting for its partner, so asking whether *this*
  // channel is busy at this instant answers a different question.
  const uint32_t want = eng.sampleRate();
  report("audio_engine",
         want > 20000 && rate + want / 20 >= want && rate <= want + want / 20 && low == high &&
             blocks > 0 && pwmHz > want * 8 / 10 && second && bothA > 0 && bothB > 0 &&
             buzB > 0 && buzA * 10 < buzB && spkA > 0 && spkB * 10 < spkA,
         buf);
}

// --- 5,6. storage: mount, then a real round-trip ----------------------------
void tStorage(SdFs& sd, bool mounted) {
  report("sd_mount", mounted, mounted ? "mounted" : "no card");
  if (!mounted) return;

  // A fresh card has no tree. Make it here rather than assuming a prepared
  // card, so this test also proves the firmware can set itself up.
  if (!sd.exists("/tama")) sd.mkdir("/tama");

  char buf[96];
  const char* path = "/tama/.autotest";
  uint8_t wrote[64];
  for (uint8_t i = 0; i < sizeof wrote; ++i) wrote[i] = static_cast<uint8_t>(i * 7 + 3);

  FsFile f;
  bool ok = false;
  if (f.open(path, O_RDWR | O_CREAT | O_TRUNC)) {
    ok = f.write(wrote, sizeof wrote) == static_cast<int>(sizeof wrote);
    f.close();
  }
  uint8_t readBack[64] = {0};
  bool readOk = false;
  if (f.open(path, O_RDONLY)) {
    readOk = f.read(readBack, sizeof readBack) == static_cast<int>(sizeof readBack);
    f.close();
  }
  sd.remove(path);

  bool same = readOk;
  for (uint8_t i = 0; i < sizeof wrote; ++i) {
    if (wrote[i] != readBack[i]) same = false;
  }
  snprintf(buf, sizeof buf, "w=%d r=%d bytes=%u", ok ? 1 : 0, readOk ? 1 : 0,
           static_cast<unsigned>(sizeof wrote));
  report("sd_roundtrip", ok && readOk && same, buf);
}

// --- 7. the save format, on a real file, on a real card --------------------
void tSave(SdFs& sd, bool mounted) {
  if (!mounted) { report("save_roundtrip", false, "skipped, no card"); return; }

  tama::Pet pet;
  pet.update(600.0f);
  pet.feed();
  tama::save::Record rec;
  rec.pet = pet.snapshot();
  rec.wallet.coins = 42;
  rec.day = 42;
  rec.earnedToday = 275;      // near the 300 cap, so a refund would be obvious
  rec.playedMask = 0x05;      // games 0 and 2 already claimed today's bonus
  rec.sequence = 3;

  uint8_t bytes[tama::save::kRecordSize];
  tama::save::encode(rec, bytes);

  const char* path = "/tama/.savetest";
  FsFile f;
  bool wrote = false, readOk = false;
  if (f.open(path, O_RDWR | O_CREAT | O_TRUNC)) {
    wrote = f.write(bytes, sizeof bytes) == static_cast<int>(sizeof bytes);
    f.close();
  }
  uint8_t back[tama::save::kRecordSize] = {0};
  if (f.open(path, O_RDONLY)) {
    readOk = f.read(back, sizeof back) == static_cast<int>(sizeof back);
    f.close();
  }

  tama::save::Record out;
  const bool decoded = readOk && tama::save::decode(back, out);
  const bool same = decoded && out.wallet.coins == 42 && out.sequence == 3;
  // Power loss must not refund the daily coin cap.
  const bool sessionKept = decoded && out.day == 42 && out.earnedToday == 275 && out.playedMask == 0x05;

  // Corrupt one byte; decode must refuse rather than return nonsense.
  back[20] ^= 0xFF;
  tama::save::Record junk;
  const bool rejected = !tama::save::decode(back, junk);

  sd.remove(path);
  char buf[64];
  snprintf(buf, sizeof buf, "w=%d r=%d ok=%d cap=%d rejected=%d", wrote ? 1 : 0, readOk ? 1 : 0,
           same ? 1 : 0, sessionKept ? 1 : 0, rejected ? 1 : 0);
  report("save_roundtrip", wrote && readOk && same && sessionKept && rejected, buf);
}

// --- 8. hammer the pet rules with random input -----------------------------
// The promise that matters most: a power cut mid-write must not cost the save.
// Two files, alternating, and then tear the newest one exactly as a dying
// battery would - the older copy has to still be chosen.
void tPowerLoss(SdFs& sd, bool mounted) {
  if (!mounted) { report("power_loss", false, "skipped, no card"); return; }

  const char* pathA = "/tama/.pl_a";
  const char* pathB = "/tama/.pl_b";
  uint8_t a[tama::save::kRecordSize] = {0};
  uint8_t b[tama::save::kRecordSize] = {0};

  auto write = [&](const char* path, const tama::save::Record& rec, uint8_t* out) {
    tama::save::encode(rec, out);
    FsFile f;
    if (!f.open(path, O_WRONLY | O_CREAT | O_TRUNC)) return false;
    const bool ok = f.write(out, tama::save::kRecordSize) == static_cast<int>(tama::save::kRecordSize);
    f.close();
    return ok;
  };

  tama::Pet pet;
  tama::save::Record first;
  first.pet = pet.snapshot();
  first.wallet.coins = 11;
  first.sequence = 1;
  first.slot = 0;

  tama::save::Record second = first;
  second.wallet.coins = 22;
  second.sequence = 2;
  second.slot = 1;

  bool ok = write(pathA, first, a) && write(pathB, second, b);

  tama::save::Record picked;
  bool usedB = false;
  ok = ok && tama::save::chooseNewest(a, b, picked, usedB);
  const bool newestWins = ok && picked.wallet.coins == 22 && usedB;

  // Tear the newest record: a half-written block, which is what a dying battery
  // leaves behind.
  uint8_t torn[tama::save::kRecordSize];
  memcpy(torn, b, sizeof torn);
  torn[tama::save::kRecordSize / 2] ^= 0xFF;

  tama::save::Record recovered;
  bool usedB2 = true;
  const bool recoveredOk = tama::save::chooseNewest(a, torn, recovered, usedB2);
  const bool fellBack = recoveredOk && recovered.wallet.coins == 11 && !usedB2;

  // And if the older one is also torn, the caller is told there is no save
  // rather than being handed nonsense.
  uint8_t tornA[tama::save::kRecordSize];
  memcpy(tornA, a, sizeof tornA);
  tornA[4] = 0xEE;   // an impossible version
  tama::save::Record none;
  bool usedB3 = false;
  const bool bothTorn = !tama::save::chooseNewest(tornA, torn, none, usedB3);

  sd.remove(pathA);
  sd.remove(pathB);

  char buf[96];
  snprintf(buf, sizeof buf, "newest=%d fellback=%d bothTorn=%d", newestWins ? 1 : 0,
           fellBack ? 1 : 0, bothTorn ? 1 : 0);
  report("power_loss", newestWins && fellBack && bothTorn, buf);
}

void tPetFuzz() {
  tama::Pet pet;
  int faults = 0;
  const int kSteps = 3000;
  for (int i = 0; i < kSteps; ++i) {
    switch (nextRand() % 7) {
      case 0: pet.feed(); break;
      case 1: pet.play(); break;
      case 2: pet.clean(); break;
      case 3: pet.pet(); break;
      case 4: pet.toggleSleep(); break;
      case 5: pet.reviveFree(static_cast<uint32_t>(nextRand() % 4)); break;
      default: pet.update(static_cast<float>(nextRand() % 240)); break;
    }
    // Invariants that must always hold, whatever the input order.
    const float vals[] = {pet.hunger(), pet.happiness(), pet.energy(),
                          pet.hygiene(), pet.health(), pet.discipline()};
    for (float v : vals) {
      if (!(v >= 0.0f && v <= 100.0f)) ++faults;   // catches NaN too
    }
    if (pet.hearts() > 5) ++faults;
    const int st = static_cast<int>(pet.state());
    if (st < 0 || st > 2) ++faults;
  }
  char buf[64];
  snprintf(buf, sizeof buf, "%d steps, %d faults", kSteps, faults);
  report("pet_fuzz", faults == 0, buf);
}

// --- 9. play three in-game days, saving and reloading ----------------------
void tSimDays(SdFs& sd, bool mounted) {
  tama::Pet pet;
  int faults = 0;
  uint32_t saves = 0;

  // 3 days at 1 simulated minute per tick, caring for it as a player would.
  for (int minute = 0; minute < 3 * 24 * 60; ++minute) {
    pet.update(60.0f);
    if (pet.hunger() > 55.0f) pet.feed();
    if (pet.happiness() < 45.0f) pet.play();
    if (pet.poops() > 0) pet.clean();
    if (pet.health() < 40.0f) pet.pet();

    if (minute % 720 == 0) {   // every 12 hours
      tama::save::Record rec;
      rec.pet = pet.snapshot();
      uint8_t bytes[tama::save::kRecordSize];
      tama::save::encode(rec, bytes);
      tama::save::Record out;
      if (!tama::save::decode(bytes, out)) {
        ++faults;
      } else {
        const tama::Snapshot restored = out.pet;
        tama::Pet copy;
        copy.restore(restored);
        if (copy.stage() != pet.stage()) ++faults;
        ++saves;
      }
    }
  }

  const bool evolved = pet.stage() >= tama::Stage::Adult;
  char buf[80];
  snprintf(buf, sizeof buf, "stage=%s saves=%lu faults=%d", tama::stageName(pet.stage()),
           static_cast<unsigned long>(saves), faults);
  (void)sd;
  (void)mounted;
  report("sim_days", evolved && faults == 0, buf);
}

// --- 10. how long does drawing a frame cost the CPU ------------------------
// The full chain on the real board: play a game to the buzzer, award the
// score, and check that coins and happiness both moved. The host tests prove
// the rules; this proves the rules survive contact with the device.
// The whole product, on the device: drive the real App through real screens with
// the joystick it will actually be given, and time a real UI frame while doing
// it. This is the check that would catch a UI that crashes or crawls.
// Every effect, through the real HAL. What this proves is that the sequencer
// terminates, that the pin is released, and that the durations are what the
// tables claim - the things that hang a device or leave it buzzing.
// Every game, played by its own autopilot on the device. This is the check that
// says each game is winnable and terminates, not just that it compiles.
void tGameAutoplay() {
  const uint8_t n = tama::minigameCount();
  uint8_t won = 0;
  uint32_t best = 0;
  uint32_t total = 0;
  for (uint8_t g = 0; g < n; ++g) {
    tama::Minigame* m = tama::makeMinigame(g);
    if (m == nullptr) continue;
    m->reset(7);
    tama::Input in;
    int frames = 0;
    while (!m->finished() && frames < 45 * 60) {
      if (!m->demoInput(in)) break;
      m->update(in, 1.0f / 60.0f);
      ++frames;
    }
    total += m->score();
    if (m->score() > best) best = m->score();
    if (m->finished() && m->score() > 100) ++won;
  }

  char buf[96];
  snprintf(buf, sizeof buf, "games=%u winnable=%u best=%u total=%u", static_cast<unsigned>(n),
           static_cast<unsigned>(won), static_cast<unsigned>(best), static_cast<unsigned>(total));
  report("game_autoplay", won == n, buf);
}

// Run every minigame through the product App on the Pico, not only through its
// core class. This catches handoff bugs between game completion, results and
// coin awards that the lower-level autoplay cannot see.
void tAppAllGames() {
  tama::app::App app;
  const uint8_t n = tama::minigameCount();
  uint16_t resultMask = 0;
  uint16_t scoreMask = 0;
  uint16_t paidMask = 0;
  for (uint8_t g = 0; g < n; ++g) {
    app.begin(static_cast<uint32_t>(900 + g));
    // Each run is a fresh scenario. Advancing the day clears the prior run's
    // daily cap, while begin() intentionally preserves the live session.
    app.setDay(static_cast<uint32_t>(g) + 1u);
    app.playGame(g);
    int frames = 0;
    while (app.screen() == tama::app::Screen::Game && frames < 60 * 60) {
      tama::Input in;
      if (!app.gameInputForTest(in)) break;
      app.tick(1.0f / 30.0f, in);
      ++frames;
    }
    if (app.screen() == tama::app::Screen::Result) {
      resultMask |= static_cast<uint16_t>(1u << g);
      if (app.lastScore() > 0) scoreMask |= static_cast<uint16_t>(1u << g);
      if (app.wallet().coins > 0) paidMask |= static_cast<uint16_t>(1u << g);
    }
  }

  const uint16_t all = static_cast<uint16_t>((1u << n) - 1u);
  char buf[80];
  snprintf(buf, sizeof buf, "results=%04x scores=%04x paid=%04x", resultMask, scoreMask,
           paidMask);
  report("app_all_games", resultMask == all && scoreMask == all && paidMask == all, buf);
}

void tSfx() {
  static tama::hal::AudioEngine bz;
  bz.begin(6);
  delay(30);

  uint32_t expected = 0;
  uint32_t measured = 0;
  bool allStopped = true;
  for (uint8_t i = 0; i < static_cast<uint8_t>(tama::Sfx::Count); ++i) {
    const tama::Sfx s = static_cast<tama::Sfx>(i);
    uint8_t count = 0;
    const tama::Note* notes = tama::sfxNotes(s, count);
    expected += tama::durationMs(notes, count);

    bz.play(s);
    const uint32_t t0 = millis();
    while (bz.busy() && millis() - t0 < 3000) bz.tick(micros());
    measured += millis() - t0;
    if (bz.busy()) allStopped = false;
  }

  char buf[96];
  snprintf(buf, sizeof buf, "effects=%u expected=%lums measured=%lums stopped=%d",
           static_cast<unsigned>(tama::Sfx::Count), static_cast<unsigned long>(expected),
           static_cast<unsigned long>(measured), allStopped ? 1 : 0);
  // Within 25% of the table, and never left running.
  report("sfx_playback", allStopped && measured + 40 >= expected && measured <= expected * 5 / 4,
         buf);
}

// The music path end to end: a song on the card has to become events with the
// right times. The folder scan lives in the product, but this is the part that
// can silently break - text out, notes back.
void tMusic(SdFs& sd, bool mounted) {
  if (!mounted) {
    report("music_from_card", false, "skipped, no card");
    return;
  }
  if (!sd.exists("/tama/music")) sd.mkdir("/tama/music");
  static const char kText[] =
      "title Card Test\nbpm 120\nv0 pulse 150\nv1 triangle 110\n"
      "0 0 C5 4\n0 4 E5 4\n1 0 C3 8\n";
  static char buf[512];
  const char* path = "/tama/music/zz_test.sng";

  FsFile f = sd.open(path, O_WRONLY | O_CREAT | O_TRUNC);
  if (!f) {
    report("music_from_card", false, "cannot write");
    return;
  }
  const size_t n = f.write(kText, sizeof kText - 1);
  f.close();

  FsFile r = sd.open(path, O_RDONLY);
  if (!r) {
    report("music_from_card", false, "cannot read back");
    return;
  }
  const int got = r.read(buf, sizeof buf - 1);
  r.close();
  if (got <= 0) {
    report("music_from_card", false, "read nothing");
    return;
  }
  buf[got] = '\0';

  tama::Song song;
  const char* err = "";
  const bool ok = tama::parseSong(buf, song, &err);
  const bool shapes = ok && song.count == 3 && song.durationMs() == 1000 &&
                      song.events[0].hz == tama::noteHz("C5") &&
                      song.events[2].wave == tama::Wave::Triangle;
  char msg[112];
  snprintf(msg, sizeof msg, "wrote=%u read=%d parsed=%d notes=%u ms=%lu %s",
           static_cast<unsigned>(n), got, ok ? 1 : 0, static_cast<unsigned>(song.count),
           static_cast<unsigned long>(ok ? song.durationMs() : 0), ok ? "" : err);
  report("music_from_card", shapes, msg);
  sd.remove(path);
}

void tApp() {
  tama::app::App a;
  a.begin(4321);

  // Cost of drawing a genuine frame: the rat plus the interface.
  const uint32_t t0 = micros();
  a.drawTop(g_A);
  a.drawMain(g_B);
  const uint32_t drawUs = micros() - t0;

  constexpr float dt = 1.0f / 15.0f;
  auto press = [&]() {
    tama::Input in;
    in.button = true;
    in.pressed = true;
    a.tick(dt, in);
    in.pressed = false;
    a.tick(dt, in);
  };

  press();                                  // home -> menu
  const bool menu = a.screen() == tama::app::Screen::Menu;
  {
    tama::Input in;                         // Feed -> Play
    in.y = -100;
    a.tick(dt, in);
    in.y = 0;
    a.tick(dt, in);
  }
  press();                                  // Play opens the game list
  const bool picking = a.screen() == tama::app::Screen::Games;
  press();                                  // start the highlighted game
  const bool playing = a.screen() == tama::app::Screen::Game;

  // Play it out with a rolling diagonal, exactly as the host test does.
  tama::Input in;
  for (int i = 0; i < 33 * 15 && a.screen() == tama::app::Screen::Game; ++i) {
    const float t = i * dt;
    in.x = static_cast<int8_t>((static_cast<int>(t * 2.5f) % 2) ? -100 : 100);
    in.y = static_cast<int8_t>((static_cast<int>(t * 0.5f) % 2) ? 100 : -100);
    a.tick(dt, in);
  }
  const bool finished = a.screen() == tama::app::Screen::Result;

  char buf[96];
  snprintf(buf, sizeof buf, "menu=%d pick=%d play=%d done=%d coins=%u draw=%luus", menu ? 1 : 0,
           picking ? 1 : 0, playing ? 1 : 0, finished ? 1 : 0,
           static_cast<unsigned>(a.wallet().coins), static_cast<unsigned long>(drawUs));
  // 20 ms for both panels leaves the rest of the 66 ms frame for the bus.
  report("app_screens", menu && picking && playing && finished && drawUs < 20000, buf);

  // Leave the real home screen on the panels, so the next check has something
  // honest to look at.
  a.drawTop(g_A);
  a.drawMain(g_B);
}

void tSession() {
  tama::Pet pet;
  tama::Wallet wallet;
  tama::Session session;
  session.setDay(1);

  const uint8_t idx = tama::minigameIndexOf("Cheese Rush");
  tama::Minigame* game = tama::makeMinigame(idx);
  if (game == nullptr) {
    report("session_award", false, "Cheese Rush missing");
    return;
  }
  // Static instance, not ours to free.
  game->reset(7);

  // Cheese Rush only scores if the rat reaches a cheese, and the positions are
  // private, so play it with its own autopilot. A scripted rolling diagonal
  // used to work and stopped when the cat learned to hunt (30-54 px/s, leading
  // the rat): it scored 0 on the board while every host test was green, because
  // the host test had already been moved onto the autopilot and this copy was
  // left behind. Same input contract as everywhere: -100..100 is full stick.
  constexpr float kDt = 1.0f / 60.0f;
  for (int i = 0; i < 31 * 60 && !game->finished(); ++i) {
    tama::Input in;
    if (!game->demoInput(in)) break;
    game->update(in, kDt);
  }

  const float joyBefore = pet.happiness();
  const tama::RunAward a = session.award(idx, game->score(), pet, wallet);

  char buf[112];
  snprintf(buf, sizeof buf, "score=%u coins=%u spirit=%u+%u joy=%d/%u",
           static_cast<unsigned>(game->score()), static_cast<unsigned>(a.coins),
           static_cast<unsigned>(a.spiritPercent), static_cast<unsigned>(a.spiritCoins),
           static_cast<int>(a.happiness), static_cast<unsigned>(wallet.coins));
  // The score is deterministic for this seed and input pattern, so requiring a
  // nonzero one is safe and catches a game that silently scores nothing. The
  // expected pay is the score's worth plus the rat's mood bonus - which is 20%
  // for a fresh, healthy pet, so comparing against the bare score would fail.
  const uint32_t base = tama::payoutForScore(game->score(), true);
  const uint32_t expected = base + base * a.spiritPercent / 100;
  const bool paidCorrectly = a.coins == expected;
  report("session_award", game->finished() && game->score() > 0 && a.coins >= 1 &&
                              paidCorrectly && wallet.coins == a.coins &&
                              pet.happiness() >= joyBefore && a.happiness >= 0,
         buf);
}

void tFrameBudget() {
  const uint32_t t0 = micros();
  for (int i = 0; i < 10; ++i) {
    g_A.fill(tama::gfx::rgb565(90, 140, 200));
    g_A.ellipse(40, 100, 30, 20, tama::gfx::kGreen);
    for (int h = 0; h < 5; ++h) {
      g_A.circle(static_cast<int16_t>(20 + h * 20), 20, 5, tama::gfx::kRed);
    }
    tama::gfx::drawText(g_A, "FRAME", 10, 60, tama::gfx::kWhite);
  }
  const uint32_t perFrame = (micros() - t0) / 10;
  char buf[48];
  snprintf(buf, sizeof buf, "%luus/frame", static_cast<unsigned long>(perFrame));
  // Drawing must never be the bottleneck; the bus is (constitution 1.3).
  report("frame_budget", perFrame < 5000, buf);
}

// The promise that outranks every feature (architecture.md section 16): no
// frame over 33.3 ms. This measures real frames - tick, draw both panels, push
// the dirty rows - rather than a synthetic fill, and fails if the governor had
// to step down, because a governor that engages means the design is wrong.
void tGovernorRun(tama::hal::DualPanel& panels) {
  tama::app::App a;
  a.begin(777);

  // One frame: tick, draw both panels, push the dirty rows - the product's
  // loop, minus the pacing and the card.
  auto frame = [&](float dt, tama::Input& in) -> uint32_t {
    const uint32_t t0 = micros();
    a.tick(dt, in);
    a.drawTop(g_A);
    a.drawMain(g_B);
    panels.a().presentChanged(g_A, tama::kRowsPerFrame);
    panels.b().presentChanged(g_B, tama::kRowsPerFrame);
    return micros() - t0;
  };

  // A cold first draw is a boot-class frame: in the product the App is created
  // once and the governor skips its warm-up frames for exactly this reason. It
  // is measured, reported, and held only to the hard limit.
  tama::Input idle;
  const uint32_t coldUs = frame(1.0f / 30.0f, idle);

  constexpr float dt = 1.0f / 30.0f;
  tama::FrameGovernor gov;
  gov.setWarmup(0);
  tama::Input in;
  uint8_t levelMax = 0;

  for (int i = 0; i < 150; ++i) {
    const float t = i * dt;
    in.x = static_cast<int8_t>((static_cast<int>(t * 2.5f) % 2) ? -100 : 100);
    in.y = static_cast<int8_t>((static_cast<int>(t * 0.5f) % 2) ? 100 : -100);
    gov.addFrame(frame(dt, in));
    if (gov.level() > levelMax) levelMax = gov.level();
  }

  // Then do what a player does: press through the screens. A warm screen change
  // is a real steady-state event and must fit the budget - the cold one above
  // is not, and saying so is the difference between a gate and a rubber stamp.
  tama::FrameGovernor nav;
  nav.setWarmup(0);
  tama::Input b;
  uint32_t navMax = 0;
  for (int step = 0; step < 6; ++step) {
    b.pressed = true;
    b.button = true;
    nav.addFrame(frame(dt, b));
    b.pressed = false;
    b.button = false;
    for (int i = 0; i < 30; ++i) {
      in.y = static_cast<int8_t>((i % 8 < 4) ? 100 : -100);
      in.x = 0;
      nav.addFrame(frame(dt, in));
    }
    if (nav.maxUs() > navMax) navMax = nav.maxUs();
  }

  char buf[192];
  snprintf(buf, sizeof buf,
           "p50=%luus p99=%luus max=%luus over=%lu/%lu level=%u cold=%luus navmax=%luus",
           static_cast<unsigned long>(gov.p50Us()), static_cast<unsigned long>(gov.p99Us()),
           static_cast<unsigned long>(gov.maxUs()), static_cast<unsigned long>(gov.overBudget()),
           static_cast<unsigned long>(gov.frames()), static_cast<unsigned>(levelMax),
           static_cast<unsigned long>(coldUs), static_cast<unsigned long>(navMax));
  // A governor that had to step down means the design does not fit, whatever
  // the percentiles say. The navigation phase is held to the budget too: if a
  // screen change stops fitting, that is a product defect, not a boot frame.
  report("frame_gate",
         gov.p99Us() <= tama::kFrameBudgetUs && gov.overBudget() == 0 && levelMax == 0 &&
             navMax <= tama::kFrameBudgetUs && nav.overBudget() == 0 &&
             coldUs <= tama::kFrameHardLimitUs,
         buf);
}

}  // namespace

void setup() {
  Serial.begin(115200);
  // Native USB on this core: give the host a moment to attach so the first
  // lines are not lost.
  const uint32_t start = millis();
  while (!Serial && (millis() - start) < 3000) delay(10);

  Serial.println(F("AUTOTEST v1"));
  Serial.flush();

  static tama::hal::DualPanel panels;
  panels.begin();

  SdFs sd;
  bool mounted = false;
  SdSpiConfig cfg(13, DEDICATED_SPI, SD_SCK_MHZ(12), &SPI1);
  SPI1.setRX(12);
  SPI1.setCS(13);
  SPI1.setSCK(14);
  SPI1.setTX(15);
  SPI1.begin();
  mounted = sd.begin(cfg);

  tBoot();
  tDisplayBlit(panels);
  tGeometry(panels);
  tDirty(panels);
  tInput();
  tAudio();
  tStorage(sd, mounted);
  tSave(sd, mounted);
  tPowerLoss(sd, mounted);
  tPetFuzz();
  tSimDays(sd, mounted);
  tGameAutoplay();
  tAppAllGames();
  tSfx();
  tApp();
  tSession();
  tMusic(sd, mounted);
  tFrameBudget();
  tGovernorRun(panels);

  // Leave the colour card on screen for a moment: the one check that needs eyes.
  panels.a().present(g_A);
  panels.b().present(g_B);

  Serial.print(F("AUTOTEST SUMMARY "));
  Serial.print(g_pass);
  Serial.print(F(" passed "));
  Serial.print(g_fail);
  Serial.print(F(" failed "));
  Serial.print(g_manual);
  Serial.println(F(" manual"));
  Serial.flush();
}

// Re-emit the whole report. Called on request (any byte from the host) and
// periodically, so a host that connects late still gets the results.
void printReport() {
  Serial.println(F("AUTOTEST v1"));
  for (int i = 0; i < g_resultCount; ++i) {
    Serial.print(F("TEST "));
    Serial.print(g_results[i].name);
    Serial.print(' ');
    Serial.print(g_results[i].status);
    Serial.print(' ');
    Serial.println(g_results[i].detail);
  }
  Serial.print(F("AUTOTEST SUMMARY "));
  Serial.print(g_pass);
  Serial.print(F(" passed "));
  Serial.print(g_fail);
  Serial.print(F(" failed "));
  Serial.print(g_manual);
  Serial.println(F(" manual"));
  Serial.flush();
}

void loop() {
  // Any byte from the host asks for the report again.
  if (Serial.available()) {
    while (Serial.available()) Serial.read();
    printReport();
  }
  // And repeat on a timer, so nothing depends on timing.
  static uint32_t last = 0;
  if (millis() - last > 5000) {
    last = millis();
    printReport();
  }
  delay(50);
}
