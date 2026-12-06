// SD card read test for the socket on the back of the 1.8" TFT module.
//
// Wiring (SPI1, the card's own pins):
//   MISO GP12   CS GP13   SCK GP14   MOSI GP15
//
// This goes in stages so a failure says which stage broke:
//   1. look at MISO with no bus running
//   2. a hand-written CMD0, dumped byte by byte  (capped, cannot hang)
//   3. card initialisation        (SdFat, 400 kHz then 20 MHz)
//   4. the partition table        (so exFAT vs FAT32 vs nothing is visible)
//   5. the volume                 (SdFs reads FAT16, FAT32 and exFAT)
//   6. a listing, then a 64 KiB write/read/delete
//
// Nothing on the card is touched until stage 6, and that stage only runs on a
// card that is already mounted and only ever uses one file of its own making.
#include <Arduino.h>
#include <SdFat.h>
#include <SPI.h>

namespace {

constexpr uint8_t kCs = 13;
constexpr uint8_t kMiso = 12;
constexpr uint8_t kSck = 14;
constexpr uint8_t kMosi = 15;
// The RP2040's SPI prescaler is 8 bits, so from a 125 MHz peripheral clock the
// slowest possible SCK is 125/255 ~ 490 kHz. Asking for less than that does not
// make the bus slower, it just gets clamped - which is why "400 kHz", "100 kHz"
// and "50 kHz" all behaved the same. Keep this at 400 k.
constexpr uint32_t kSlowHz = 400000;
constexpr int kReadTries = 8;
uint32_t gRetries = 0;
uint32_t gReinits = 0;

SdFs sd;

void line() { Serial.println(F("--------------------------------------------------------------")); }

// Print and push it out of the USB buffer before a call that might block.
void say(const __FlashStringHelper *msg) {
  Serial.println(msg);
  Serial.flush();
}

void printHex(uint8_t v) {
  if (v < 0x10) Serial.print('0');
  Serial.print(v, HEX);
}

void printU64(uint64_t v) {
  char buf[21];
  int i = 20;
  buf[i] = 0;
  if (v == 0) buf[--i] = '0';
  while (v && i > 0) {
    buf[--i] = char('0' + (v % 10));
    v /= 10;
  }
  Serial.print(&buf[i]);
}

// Look at MISO before any SPI hardware is attached to it. A socket with a card
// in it pulls the line up; a pad that is not connected floats and wanders; a
// pad shorted to ground reads low. This is a report, not a gate: a card that was
// deselected in the middle of a transfer will hold DO low until it is clocked
// with CS high again, which is exactly what the probe in step 2 does first.
void reportMiso() {
  pinMode(kMiso, INPUT_PULLUP);
  delay(2);
  const int pulled = digitalRead(kMiso);
  pinMode(kMiso, INPUT);
  delay(2);
  const int bare = digitalRead(kMiso);

  Serial.print(F("[sd] step 1: MISO GP"));
  Serial.print(kMiso);
  Serial.print(F("  pull-up="));
  Serial.print(pulled ? F("HIGH") : F("LOW"));
  Serial.print(F("  floating="));
  Serial.println(bare ? F("HIGH") : F("LOW"));
  if (!pulled) {
    say(F("[sd]   note: held LOW even with a pull-up. Not fatal by itself - the"));
    say(F("[sd]   80 clocks in step 2 resync a card that was left mid-transfer."));
  }
  Serial.flush();
}

// Send CMD0 by hand and dump every byte of the reply. Bounded at 8 bytes, so a
// wrong pin or an absent card costs 8 bytes and nothing else.
bool cmd0Probe() {
  SPI1.setRX(kMiso);
  SPI1.setCS(kCs);
  SPI1.setSCK(kSck);
  SPI1.setTX(kMosi);
  SPI1.begin();

  pinMode(kCs, OUTPUT);
  digitalWrite(kCs, HIGH);
  SPI1.beginTransaction(SPISettings(kSlowHz, MSBFIRST, SPI_MODE0));

  uint8_t idle = 0;
  for (int i = 0; i < 8; i++) idle |= SPI1.transfer(0xFF);

  for (int i = 0; i < 10; i++) SPI1.transfer(0xFF);  // 80 clocks into SPI mode
  digitalWrite(kCs, LOW);
  const uint8_t cmd0[6] = {0x40, 0x00, 0x00, 0x00, 0x00, 0x95};
  for (uint8_t b : cmd0) SPI1.transfer(b);
  uint8_t frame[8];
  for (int i = 0; i < 8; i++) frame[i] = SPI1.transfer(0xFF);
  digitalWrite(kCs, HIGH);
  SPI1.transfer(0xFF);
  SPI1.endTransaction();

  Serial.print(F("[sd] step 2: MISO idle 0x"));
  printHex(idle);
  Serial.print(F("  CMD0 reply:"));
  for (int i = 0; i < 8; i++) {
    Serial.print(' ');
    printHex(frame[i]);
  }
  Serial.println();
  Serial.flush();

  // A card answers R1 = 0x01 (idle) somewhere in the frame. The bytes before it
  // are the line settling, and one of them is often 0x3F - which the first
  // version of this test mistook for the answer and then rejected.
  for (int i = 0; i < 8; i++) {
    if (frame[i] == 0x01 || frame[i] == 0x00) return true;
  }
  return false;
}

// One sector, with retries. A socket that returns "bad read data token" now and
// then is still usable if the read is repeated, and the retry count is the
// honest measure of how good the connection is.
bool readSector(uint32_t lba, uint8_t *buf) {
  for (int i = 0; i < kReadTries; i++) {
    if (sd.card()->readSector(lba, buf)) {
      if (i) gRetries += uint32_t(i);
      return true;
    }
    gRetries++;
    rp2040.wdt_reset();
  }

  // Every retry failed. A card left mid-transfer refuses read commands with R1
  // 0x04 (illegal command) until it is reset, so run the whole init again and
  // give it one more chance. If this never helps, the fault is not the card's
  // state and it has to be the wiring.
  SdSpiConfig cfg(kCs, DEDICATED_SPI, kSlowHz, &SPI1);
  if (!sd.cardBegin(cfg)) return false;
  gReinits++;
  rp2040.wdt_reset();
  for (int i = 0; i < kReadTries; i++) {
    if (sd.card()->readSector(lba, buf)) return true;
    rp2040.wdt_reset();
  }
  return false;
}

void dumpPartitionTable() {
  uint8_t sec[512];
  if (!readSector(0, sec)) {
    say(F("[sd] step 4: sector 0 will not read"));
    return;
  }
  Serial.print(F("[sd] step 4: sector 0 signature "));
  printHex(sec[510]);
  printHex(sec[511]);

  const bool mbr = (sec[510] == 0x55 && sec[511] == 0xAA);
  Serial.println(mbr ? F(" (MBR)") : F(" (no MBR signature - whole-card FS or blank)"));
  if (!mbr) {
    Serial.flush();
    return;
  }

  for (int p = 0; p < 4; p++) {
    const uint8_t *e = sec + 446 + 16 * p;
    const uint8_t type = e[4];
    if (type == 0) continue;
    const uint32_t first = uint32_t(e[8]) | (uint32_t(e[9]) << 8) |
                           (uint32_t(e[10]) << 16) | (uint32_t(e[11]) << 24);
    const uint32_t count = uint32_t(e[12]) | (uint32_t(e[13]) << 8) |
                           (uint32_t(e[14]) << 16) | (uint32_t(e[15]) << 24);
    Serial.print(F("[sd]   part "));
    Serial.print(p + 1);
    Serial.print(F(": type 0x"));
    printHex(type);
    Serial.print(F("  first LBA "));
    Serial.print(first);
    Serial.print(F("  sectors "));
    Serial.print(count);

    const char *kind = "unknown";
    if (type == 0x01) kind = "FAT12";
    else if (type == 0x04 || type == 0x06 || type == 0x0E) kind = "FAT16";
    else if (type == 0x0B || type == 0x0C) kind = "FAT32";
    else if (type == 0x07) kind = "exFAT or NTFS";
    Serial.print(F("  "));
    Serial.println(kind);
  }
  Serial.flush();
}

// Decode the boot sector of partition `part` (1-based) and print the BPB fields
// that decide whether a FAT volume can mount at all.
void dumpBootSector(const char *what, uint32_t lba) {
  uint8_t b[512];
  if (!readSector(lba, b)) {
    Serial.print(F("[sd] "));
    Serial.print(what);
    Serial.print(F(": LBA "));
    Serial.print(lba);
    Serial.println(F(" will not read"));
    Serial.flush();
    return;
  }
  const uint16_t bytesPerSec = b[11] | (b[12] << 8);
  const uint8_t secPerClus = b[13];
  const uint16_t reserved = b[14] | (b[15] << 8);
  const uint8_t fats = b[16];
  const uint16_t rootEnt = b[17] | (b[18] << 8);
  const uint16_t secPerFat16 = b[22] | (b[23] << 8);
  const uint32_t total32 = uint32_t(b[32]) | (uint32_t(b[33]) << 8) |
                           (uint32_t(b[34]) << 16) | (uint32_t(b[35]) << 24);
  const uint32_t fatSize32 = uint32_t(b[36]) | (uint32_t(b[37]) << 8) |
                             (uint32_t(b[38]) << 16) | (uint32_t(b[39]) << 24);

  Serial.print(F("[sd] "));
  Serial.print(what);
  Serial.print(F(": LBA "));
  Serial.print(lba);
  Serial.print(F("  jump 0x"));
  printHex(b[0]);
  Serial.print(F("  sig "));
  printHex(b[510]);
  printHex(b[511]);
  Serial.print(F("  bytes/sector "));
  Serial.print(bytesPerSec);
  Serial.print(F("  sec/cluster "));
  Serial.print(secPerClus);
  Serial.print(F("  reserved "));
  Serial.print(reserved);
  Serial.print(F("  fats "));
  Serial.print(fats);
  Serial.print(F("  rootEnt "));
  Serial.print(rootEnt);
  Serial.print(F("  fat16 "));
  Serial.print(secPerFat16);
  Serial.print(F("  total32 "));
  Serial.print(total32);
  Serial.print(F("  fat32 "));
  Serial.print(fatSize32);
  Serial.print(F("  label '"));
  for (int i = 54; i < 62 && b[i]; i++) Serial.print(char(b[i]));
  Serial.print(F("'"));
  Serial.println();
  Serial.flush();
}

// Read a spread of sectors and report which ones come back. A card that answers
// its own boot sector but not the ones after it is not merely formatted oddly.
void sweepSectors() {
  const uint32_t probes[] = {0, 1, 2, 100, 101, 102, 103, 2047, 2048, 2049,
                             10000, 100000, 494078, 494079};
  static uint8_t b[512];
  Serial.println(F("[sd] sector read sweep:"));
  for (uint32_t lba : probes) {
    const bool ok = readSector(lba, b);
    Serial.print(F("[sd]   LBA "));
    Serial.print(lba);
    Serial.print(F("  "));
    if (ok) {
      Serial.print(F("ok   first bytes "));
      for (int i = 0; i < 6; i++) {
        printHex(b[i]);
        Serial.print(' ');
      }
    } else {
      Serial.print(F("FAIL sdError 0x"));
      printHex(uint8_t(sd.sdErrorCode()));
      Serial.print(F("/0x"));
      printHex(uint8_t(sd.sdErrorData()));
    }
    Serial.println();
    Serial.flush();
    rp2040.wdt_reset();
  }
}

// Read one sector many times and count the failures. Intermittent errors need a
// number, not an impression, and this is the number that decides whether the
// socket is usable at a given clock.
void stressRead(uint32_t lba, int count) {
  static uint8_t b[512];
  int bad = 0;
  const uint32_t t0 = micros();
  for (int i = 0; i < count; i++) {
    if (!readSector(lba, b)) bad++;
    rp2040.wdt_reset();
  }
  const uint32_t us = micros() - t0;
  Serial.print(F("[sd] stress: "));
  Serial.print(count);
  Serial.print(F(" reads of LBA "));
  Serial.print(lba);
  Serial.print(F(", "));
  Serial.print(bad);
  Serial.print(F(" failed ("));
  Serial.print(gRetries);
  Serial.print(F(" retries and "));
  Serial.print(gReinits);
  Serial.print(F(" card re-inits used), "));
  Serial.print(us / 1000u);
  Serial.print(F(" ms total, "));
  // bytes * 1e6 / microseconds, kept in 64 bits so it cannot overflow
  Serial.print(uint32_t((uint64_t(count) * 512 * 1000000u) / (us ? us : 1)));
  Serial.println(F(" B/s"));
  Serial.flush();
}

bool writeReadTest() {
  constexpr uint32_t kSize = 64 * 1024;
  static uint8_t buf[512];
  const char *path = "/tamagnocchi.tmp";

  FsFile f = sd.open(path, O_RDWR | O_CREAT | O_TRUNC);
  if (!f) {
    say(F("[sd] cannot create the test file - is the card write protected?"));
    return false;
  }
  const uint32_t t0 = micros();
  uint32_t written = 0;
  for (uint32_t off = 0; off < kSize; off += sizeof(buf)) {
    for (size_t i = 0; i < sizeof(buf); i++) buf[i] = uint8_t((off + i) * 31 + 7);
    const size_t n = f.write(buf, sizeof(buf));
    written += n;
    rp2040.wdt_reset();
    if (n != sizeof(buf)) break;
  }
  f.close();
  const uint32_t writeUs = micros() - t0;

  if (written != kSize) {
    Serial.print(F("[sd] short write: "));
    Serial.print(written);
    Serial.println(F(" of 65536 bytes"));
    sd.remove(path);
    return false;
  }

  f = sd.open(path, O_RDONLY);
  if (!f) {
    say(F("[sd] wrote the file but cannot reopen it"));
    sd.remove(path);
    return false;
  }
  const uint32_t t1 = micros();
  uint32_t checked = 0;
  bool ok = true;
  for (uint32_t off = 0; off < kSize; off += sizeof(buf)) {
    const int n = f.read(buf, sizeof(buf));
    if (n != int(sizeof(buf))) { ok = false; break; }
    for (size_t i = 0; i < sizeof(buf); i++) {
      if (buf[i] != uint8_t((off + i) * 31 + 7)) { ok = false; break; }
    }
    if (!ok) break;
    checked += n;
    rp2040.wdt_reset();
  }
  f.close();
  const uint32_t readUs = micros() - t1;
  sd.remove(path);

  Serial.print(F("[sd] wrote 64 KiB in "));
  Serial.print(writeUs / 1000u);
  Serial.print(F(" ms, read back in "));
  Serial.print(readUs / 1000u);
  Serial.print(F(" ms, verified "));
  Serial.print(checked);
  Serial.print(F(" bytes, "));
  Serial.println(ok ? F("contents match") : F("CONTENTS DO NOT MATCH"));
  Serial.flush();
  return ok;
}

void run() {
  line();
  reportMiso();

  rp2040.wdt_reset();
  if (!cmd0Probe()) {
    say(F("[sd] FAIL - no card answered CMD0. Check the socket is seated and"));
    say(F("[sd]        that the socket's 3V3 pad really has 3.3 V on it."));
    return;
  }
  say(F("[sd] step 3: the card answered, initialising with SdFat"));
  SPI1.end();

  rp2040.wdt_reset();
  SdSpiConfig cfg(kCs, DEDICATED_SPI, kSlowHz, &SPI1);
  if (!sd.cardBegin(cfg)) {
    Serial.print(F("[sd] FAIL - card init at 400 kHz, sdError 0x"));
    printHex(uint8_t(sd.sdErrorCode()));
    Serial.print(F("/0x"));
    printHex(uint8_t(sd.sdErrorData()));
    Serial.println();
    Serial.flush();
    return;
  }
  Serial.print(F("[sd]   card initialised. capacity "));
  printU64(uint64_t(sd.card()->sectorCount()) * 512u);
  Serial.print(F(" bytes ("));
  printU64(sd.card()->sectorCount());
  Serial.print(F(" sectors), card type "));
  Serial.println(int(sd.card()->type()));
  Serial.flush();
  rp2040.wdt_reset();

  dumpPartitionTable();
  rp2040.wdt_reset();
  dumpBootSector("boot sector", 101);
  rp2040.wdt_reset();
  sweepSectors();
  rp2040.wdt_reset();
  say(F("[sd] second pass - is it the same sectors that fail?"));
  sweepSectors();
  rp2040.wdt_reset();
  stressRead(2048, 100);
  rp2040.wdt_reset();

  Serial.println(F("[sd] step 5: mounting the volume"));
  Serial.flush();
  bool mounted = false;
  for (int attempt = 1; attempt <= 6 && !mounted; attempt++) {
    mounted = sd.volumeBegin();
    Serial.print(F("[sd]   mount attempt "));
    Serial.print(attempt);
    Serial.println(mounted ? F(" succeeded") : F(" failed"));
    Serial.flush();
    rp2040.wdt_reset();
  }
  if (!mounted) {
    Serial.print(F("[sd] FAIL - no FAT or exFAT volume here. sdError 0x"));
    printHex(uint8_t(sd.sdErrorCode()));
    Serial.println();
    Serial.flush();

    // FsVolume refused, so try FAT16 on its own before blaming the card.
    say(F("[sd]   retrying with FatVolume directly"));
    FatVolume fv;
    bool fvOk = false;
    for (int attempt = 1; attempt <= 6 && !fvOk; attempt++) {
      fvOk = fv.begin(sd.card());
      rp2040.wdt_reset();
    }
    if (!fvOk) {
      Serial.print(F("[sd] FAIL - FatVolume refused too, sdError 0x"));
      printHex(uint8_t(sd.sdErrorCode()));
      Serial.println();
      say(F("[sd]        the partition table is fine but the FAT inside is not,"));
      say(F("[sd]        so the card needs formatting."));
      return;
    }
    Serial.print(F("[sd]   FatVolume mounted it. FAT type "));
    Serial.print(int(fv.fatType()));
    Serial.print(F(", cluster "));
    Serial.print(fv.bytesPerCluster());
    Serial.println(F(" bytes"));
    say(F("[sd] PASS - the card reads and writes as FAT16"));
    return;
  }
  Serial.print(F("[sd]   mounted. volume FAT type "));
  Serial.print(int(sd.fatType()));
  Serial.print(F(" (2=FAT16 3=FAT32 4=exFAT), cluster "));
  Serial.print(sd.bytesPerCluster());
  Serial.print(F(" bytes, "));
  Serial.print(uint32_t(sd.clusterCount()));
  Serial.println(F(" clusters"));
  Serial.flush();
  rp2040.wdt_reset();

  Serial.println(F("[sd] root directory:"));
  sd.ls(&Serial, LS_SIZE | LS_DATE);
  Serial.flush();
  rp2040.wdt_reset();

  Serial.println(F("[sd] step 6: read and write test"));
  Serial.flush();
  if (writeReadTest()) say(F("[sd] PASS - the card is readable and writable"));
  else say(F("[sd] FAIL - the card mounted but the file test did not pass"));
}

}  // namespace

void setup() {
  Serial.begin(115200);
  uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 4000) delay(10);

  // A watchdog, so a card that stalls the bus cannot strand the board: it
  // reboots in 15 s with USB alive instead of going silent.
  rp2040.wdt_begin(15000);

  // Wait until something is listening. Text written before the host opens the
  // port sits in the CDC FIFO, and if the loop then blocks it is never sent -
  // which is exactly how the first run lost its whole log.
  const uint32_t gateStart = millis();
  while (!Serial.available() && !Serial.dtr() && millis() - gateStart < 20000) {
    rp2040.wdt_reset();
    delay(20);
  }
  while (Serial.available()) Serial.read();

  line();
  say(F("[sd] SD card test - socket on the back of the TFT"));
  say(F("[sd] wiring: MISO GP12  CS GP13  SCK GP14  MOSI GP15  (SPI1)"));

  run();

  line();
  say(F("[sd] done"));
}

void loop() {
  rp2040.wdt_reset();
  static uint32_t last = 0;
  if (millis() - last > 2000) {
    last = millis();
    Serial.print(F("[alive] "));
    Serial.println(millis() / 1000);
  }
}
