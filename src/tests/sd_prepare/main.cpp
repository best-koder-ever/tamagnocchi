// -----------------------------------------------------------------------------
// tamagnocchi — SD card preparation
//
// The card lives on the Pico's SPI1 bus, not on a USB reader, so the host-side
// prepare-sd.sh cannot reach it. This sketch does the job from the board:
// wipe the volume, build the /tama tree, and verify that every directory it
// claims to have created is actually writable.
//
// Destructive. Waits for 'Y' on the serial port before touching anything, and
// prints what it found first, so an accidental run costs nothing.
// -----------------------------------------------------------------------------

#include <Arduino.h>
#include <SdFat.h>

namespace {

// --- same wiring as the firmware and the autotest suite ---
constexpr uint8_t kSdCs = 13;

const char* const kTree[] = {
    "/tama",           "/tama/backup",  "/tama/sprites", "/tama/levels",
    "/tama/music",     "/tama/comics",  "/tama/svg",     "/tama/themes",
};
constexpr size_t kTreeCount = sizeof(kTree) / sizeof(kTree[0]);

SdFs sd;
uint8_t g_sectorBuf[512];

void say(const char* fmt, ...) {
  char buf[192];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof buf, fmt, ap);
  va_end(ap);
  Serial.println(buf);
  Serial.flush();
}

// Re-arms the prompt so a host that connects late can still answer. Without
// this the window closes while the serial monitor is still opening.
bool waitForYes(uint32_t timeoutMs) {
  const uint32_t start = millis();
  uint32_t lastPrompt = start;
  say("");
  say("This ERASES the card. Send 'Y' to continue (waiting %lu s).",
      static_cast<unsigned long>(timeoutMs / 1000));
  while (millis() - start < timeoutMs) {
    if (Serial.available()) {
      const int c = Serial.read();
      if (c == 'Y' || c == 'y') return true;
      if (c == 'n' || c == 'N') return false;
    }
    if (millis() - lastPrompt > 5000) {
      lastPrompt = millis();
      say("still waiting for 'Y' ...");
    }
    delay(10);
  }
  return false;
}

bool mount() {
  SdSpiConfig cfg(kSdCs, DEDICATED_SPI, SD_SCK_MHZ(12), &SPI1);
  return sd.begin(cfg);
}

const char* fsName() {
  switch (sd.fatType()) {
    case FAT_TYPE_EXFAT: return "exFAT";
    case FAT_TYPE_FAT32: return "FAT32";
    case FAT_TYPE_FAT16: return "FAT16";
    default: return "unknown";
  }
}

void showVolume() {
  const uint32_t sectors = sd.card()->sectorCount();
  const uint32_t bpc = sd.bytesPerCluster();
  // Integer MiB throughout: this core builds with newlib-nano, where %f
  // silently prints nothing.
  const uint64_t totalMiB = static_cast<uint64_t>(sectors) / 2048ULL;
  const uint64_t freeMiB = static_cast<uint64_t>(sd.freeClusterCount()) * bpc / 1048576ULL;
  say("  %s, %lu B clusters, %llu MiB total, %llu MiB free", fsName(),
      static_cast<unsigned long>(bpc), static_cast<unsigned long long>(totalMiB),
      static_cast<unsigned long long>(freeMiB));
}

// A directory that reports success but cannot hold a file is the failure mode
// that hides until save time, so prove it now.
bool proveWritable(const char* dir) {
  char path[96];
  snprintf(path, sizeof path, "%s/.w", dir);
  const char* msg = "hello";
  FsFile f;
  if (!f.open(path, O_WRONLY | O_CREAT | O_TRUNC)) return false;
  const bool wrote = f.write(msg, 5) == 5;
  f.close();
  char back[8] = {0};
  bool readBack = false;
  if (f.open(path, O_RDONLY)) {
    readBack = f.read(back, 5) == 5 && memcmp(back, msg, 5) == 0;
    f.close();
  }
  sd.remove(path);
  return wrote && readBack;
}

// The plan recorded 39.7 kB/s from an earlier probe of a different library.
// Measure it here so the number in the docs is real: 32 KiB in 4 KiB blocks,
// then a fresh open and read back.
void measureThroughput() {
  constexpr size_t kChunk = 4096;
  constexpr size_t kChunks = 8;
  static uint8_t buf[kChunk];
  memset(buf, 0xA5, sizeof buf);

  FsFile f;
  if (!f.open("/tama/.speed", O_WRONLY | O_CREAT | O_TRUNC)) {
    say("speed: open for write failed");
    return;
  }
  const uint32_t t0 = micros();
  bool ok = true;
  for (size_t i = 0; i < kChunks && ok; ++i) ok = f.write(buf, kChunk) == static_cast<int>(kChunk);
  f.close();
  const uint32_t writeUs = micros() - t0;
  if (!ok) {
    say("speed: write failed");
    return;
  }

  const uint32_t t1 = micros();
  if (!f.open("/tama/.speed", O_RDONLY)) {
    say("speed: open for read failed");
    return;
  }
  size_t got = 0;
  for (size_t i = 0; i < kChunks; ++i) {
    const int n = f.read(buf, kChunk);
    if (n <= 0) break;
    got += static_cast<size_t>(n);
  }
  f.close();
  const uint32_t readUs = micros() - t1;
  sd.remove("/tama/.speed");

  const uint64_t bytes = kChunk * kChunks;
  const uint64_t wKib = bytes * 1000ULL / writeUs;   // kB/s, integer maths
  const uint64_t rKib = bytes * 1000ULL / readUs;
  say("throughput: write %llu kB/s, read %llu kB/s (%u B verified, %lu us each way)",
      static_cast<unsigned long long>(wKib), static_cast<unsigned long long>(rKib),
      static_cast<unsigned>(got), static_cast<unsigned long>(readUs));
}

}  // namespace

void setup() {
  Serial.begin(115200);
  const uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 3000) delay(10);
  delay(300);

  say("");
  say("=== tamagnocchi SD PREPARE ===");

  if (!mount()) {
    say("FAIL mount — no card, or wrong wiring. Nothing changed.");
    return;
  }

  say("before:");
  showVolume();

  if (!waitForYes(120000)) {
    say("ABORTED — no confirmation. Card untouched.");
    return;
  }

  say("");
  say("formatting...");
  FatFormatter formatter;
  if (!formatter.format(sd.card(), g_sectorBuf)) {
    say("FAIL format — card may be write-protected or failing.");
    return;
  }
  say("format ok");

  // The volume object describes the old filesystem; start over.
  sd.end();
  delay(100);
  if (!mount()) {
    say("FAIL remount after format");
    return;
  }
  say("after:");
  showVolume();

  say("");
  size_t made = 0, writable = 0;
  for (size_t i = 0; i < kTreeCount; ++i) {
    const bool existed = sd.exists(kTree[i]);
    const bool ok = existed || sd.mkdir(kTree[i]);
    const bool rw = ok && proveWritable(kTree[i]);
    say("%-15s %s", kTree[i], ok ? (existed ? "ok (existed)" : "ok (created)") : "FAIL mkdir");
    if (ok) ++made;
    if (rw) ++writable;
    else say("              ^ NOT WRITABLE");
  }

  say("");
  measureThroughput();

  const bool pass = made == kTreeCount && writable == kTreeCount;
  say("");
  say("PREPARE %s %u/%u dirs writable", pass ? "PASS" : "FAIL", static_cast<unsigned>(writable),
      static_cast<unsigned>(kTreeCount));
  say("=== done — reflash the firmware now ===");
}

void loop() { delay(1000); }
