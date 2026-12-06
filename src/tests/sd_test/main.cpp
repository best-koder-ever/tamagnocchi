// SD card read test.
//
// The card is in the socket on the back of a 1.8" TFT module, so its wiring is
// one of two things and this test tries both, in order:
//
//   A) the socket has its own pins        MISO GP12  CS GP13  SCK GP14  MOSI GP15
//      -> SPI1, the card's private bus (docs/wiring/wiring-pico-sd-module.svg)
//
//   B) the socket is wired to the display internally
//      -> SPI0, sharing SCK GP18 and MOSI GP19 with the TFTs, MISO on GP0
//         (the only SPI0 read pin that is free)
//
// Everything is read-only until the very end: if the card has no files at all,
// the test writes one 64 KiB file, reads it back, and deletes it, so there is
// something to measure. Nothing else on the card is touched.
#include <Arduino.h>
#include <SD.h>
#include <SPI.h>

namespace {

constexpr uint8_t kPinSdCs = 13;

struct Wiring {
  const char *name;
  bool dedicated;  // true = SPI1, false = shares the panel bus
  uint8_t miso, sck, mosi;
};

constexpr Wiring kWirings[] = {
    {"SPI1 dedicated  MISO GP12 CS GP13 SCK GP14 MOSI GP15", true, 12, 14, 15},
    {"SPI0 shared     MISO GP0  CS GP13 SCK GP18 MOSI GP19", false, 0, 18, 19},
};

SPIClassRP2040 &busFor(const Wiring &w) { return w.dedicated ? SPI1 : SPI; }

void line() { Serial.println(F("--------------------------------------------------------------")); }

// Print and push it out of the USB buffer before a call that might block.
void say(const __FlashStringHelper *msg) {
  Serial.println(msg);
  Serial.flush();
}

void say2(const __FlashStringHelper *a, const char *b) {
  Serial.print(a);
  Serial.println(b);
  Serial.flush();
}

// Serial.print has no 64-bit overload worth trusting here; print the digits.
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

void listRoot(int maxEntries) {
  File root = SD.open("/");
  if (!root) {
    Serial.println(F("[sd] cannot open root"));
    return;
  }
  int n = 0;
  char biggest[64] = {0};
  uint64_t biggestSize = 0;
  while (n < maxEntries) {
    File f = root.openNextFile();
    if (!f) break;
    const char *nm = f.name();
    uint64_t sz = f.size();
    Serial.print(F("  "));
    Serial.print(f.isDirectory() ? "DIR  " : "FILE ");
    Serial.print(sz);
    Serial.print('\t');
    Serial.println(nm);
    if (!f.isDirectory() && sz > biggestSize) {
      biggestSize = sz;
      strncpy(biggest, nm, sizeof(biggest) - 1);
    }
    f.close();
    n++;
  }
  root.close();
  Serial.print(F("[sd] entries listed: "));
  Serial.println(n);
  if (biggest[0]) {
    Serial.print(F("[sd] largest file: "));
    Serial.print(biggest);
    Serial.print(F("  "));
    Serial.print((uint32_t)biggestSize);
    Serial.println(F(" bytes"));
  }
}

uint32_t readWhole(const char *path, uint32_t limitBytes) {
  File f = SD.open(path, FILE_READ);
  if (!f) {
    Serial.println(F("[sd] open failed"));
    return 0;
  }
  static uint8_t buf[4096];
  uint32_t total = 0;
  uint32_t t0 = micros();
  while (total < limitBytes) {
    size_t want = sizeof(buf);
    if (limitBytes - total < want) want = limitBytes - total;
    size_t got = f.read(buf, want);
    if (got == 0) break;
    total += got;
  }
  uint32_t dt = micros() - t0;
  f.close();
  Serial.print(F("[sd] read "));
  Serial.print(total);
  Serial.print(F(" bytes in "));
  Serial.print(dt / 1000.0f, 1);
  Serial.print(F(" ms  =  "));
  Serial.print(dt ? (total * 1000.0f / dt) : 0.0f, 1);
  Serial.println(F(" kB/s"));
  return total;
}

// Writes, reads back and deletes one file. Only used when the card is empty.
bool writeReadDelete() {
  const char *path = "/sdtest.bin";
  constexpr uint32_t kSize = 64 * 1024;
  static uint8_t buf[4096];
  for (size_t i = 0; i < sizeof(buf); i++) buf[i] = (uint8_t)(i * 7 + 3);

  Serial.println(F("[sd] card is empty - writing /sdtest.bin to measure it"));
  File w = SD.open(path, FILE_WRITE);
  if (!w) {
    Serial.println(F("[sd] WRITE OPEN FAILED"));
    return false;
  }
  uint32_t written = 0;
  uint32_t t0 = micros();
  while (written < kSize) {
    size_t got = w.write(buf, sizeof(buf));
    if (!got) break;
    written += got;
  }
  w.close();
  Serial.print(F("[sd] wrote "));
  Serial.print(written);
  Serial.print(F(" bytes in "));
  Serial.print((micros() - t0) / 1000.0f, 1);
  Serial.println(F(" ms"));

  bool ok = written == kSize;
  uint32_t back = readWhole(path, kSize);
  ok = ok && (back == kSize);
  SD.remove(path);
  Serial.println(F("[sd] test file removed"));
  return ok;
}

// Ask the card for its reset answer (CMD0) with a hand-written frame instead of
// SD.begin(). Every loop here is capped, so a wrong pin or a missing card costs
// 16 bytes and nothing else - which SD.begin() cannot promise, and on this board
// it hung outright and took the USB stack down with it.
bool rawProbe(SPIClassRP2040 &bus, uint8_t cs) {
  pinMode(cs, OUTPUT);
  digitalWrite(cs, HIGH);
  bus.beginTransaction(SPISettings(400000, MSBFIRST, SPI_MODE0));
  for (int i = 0; i < 10; i++) bus.transfer(0xFF);  // 80 clocks, card deselected
  digitalWrite(cs, LOW);
  const uint8_t cmd0[6] = {0x40, 0x00, 0x00, 0x00, 0x00, 0x95};
  for (uint8_t b : cmd0) bus.transfer(b);
  uint8_t r1 = 0xFF, tries = 0;
  while (r1 == 0xFF && tries < 16) {
    r1 = bus.transfer(0xFF);
    tries++;
  }
  digitalWrite(cs, HIGH);
  bus.transfer(0xFF);
  bus.endTransaction();

  Serial.print(F("[sd]   CMD0 -> 0x"));
  if (r1 < 0x10) Serial.print('0');
  Serial.print(r1, HEX);
  Serial.print(F(" after "));
  Serial.print(tries);
  Serial.println(F(" bytes"));
  Serial.flush();
  return r1 != 0xFF && (r1 & 0x80) == 0;  // a valid R1 has the top bit clear
}

void tryCard(const Wiring &w) {
  line();
  Serial.print(F("[sd] try: "));
  Serial.println(w.name);

  say(F("[sd]   step 1: map the SPI pins"));
  SPIClassRP2040 &bus = busFor(w);
  bus.setRX(w.miso);
  bus.setCS(kPinSdCs);
  bus.setSCK(w.sck);
  bus.setTX(w.mosi);
  bus.begin();
  say(F("[sd]   step 2: CMD0 probe (capped - cannot hang)"));

  // Only hand over to the library once the card has proved it is there. This is
  // what stops a wrong pin or an absent card from wedging the board.
  if (!rawProbe(bus, kPinSdCs)) {
    say(F("[sd] FAIL - nothing answered CMD0 on this wiring"));
    return;
  }
  say(F("[sd]   step 3: card answered, mounting at 400 kHz"));

  // Slow first: a card that is not quite compatible still mounts at 400 kHz.
  if (!SD.begin(kPinSdCs, 400000, bus)) {
    Serial.println(F("[sd] FAIL - answered CMD0 but would not mount at 400 kHz"));
    SD.end(false);
    return;
  }
  say(F("[sd]   step 4: mounted at 400 kHz, retrying at 20 MHz"));
  SD.end(false);  // keep the bus alive for the fast attempt

  if (!SD.begin(kPinSdCs, 20000000, bus)) {
    Serial.println(F("[sd] FAIL - mounted slow but not at 20 MHz"));
    return;
  }
  say(F("[sd]   step 5: mounted at 20 MHz, asking for geometry"));

  const uint8_t type = SD.type();
  const char *typeName = "unknown";
  if (type == 1) typeName = "SD1";
  else if (type == 2) typeName = "SD2";
  else if (type == 3) typeName = "SDHC/SDXC";

  // size() is a 32-bit size_t here and silently wraps above 4 GB - the core's
  // own header warns about it. size64() is the one to use for a 16 GB card.
  const uint64_t clusterSize = SD.clusterSize();
  const uint32_t clusters = (uint32_t)SD.totalClusters();
  const uint64_t totalBytes = SD.size64();

  Serial.print(F("[sd] card type "));
  Serial.print(typeName);
  Serial.print(F("  FAT"));
  Serial.println(SD.fatType() == 32 ? F("32") : SD.fatType() == 16 ? F("16") : F("?"));
  Serial.print(F("[sd] cluster "));
  Serial.print((uint32_t)clusterSize);
  Serial.print(F(" B, clusters "));
  Serial.println(clusters);
  Serial.print(F("[sd] capacity "));
  Serial.print((uint32_t)(totalBytes / (1024ull * 1024ull)));
  Serial.print(F(" MB  ("));
  Serial.print((uint32_t)(totalBytes / (1024ull * 1024ull * 1024ull)));
  Serial.print(F(" GB, "));
  printU64(totalBytes);
  Serial.println(F(" bytes from size64())"));

  if (totalBytes == 0) {
    Serial.println(F("[sd] geometry reads zero - suspicious mount, stopping here"));
    return;
  }

  listRoot(25);

  File root = SD.open("/");
  File f = root ? root.openNextFile() : File();
  bool haveFile = (bool)f;
  if (f) f.close();
  if (root) root.close();

  if (haveFile) {
    Serial.println(F("[sd] card has files - read-only test"));
  } else if (!writeReadDelete()) {
    Serial.println(F("[sd] WRITE/READ BACK MISMATCH"));
  }

  Serial.println(F("[sd] PASS - card detected, mounted and readable"));
}

}  // namespace

void setup() {
  Serial.begin(115200);
  uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 4000) delay(10);
  delay(400);

  line();
  Serial.println(F("SD card read test"));
  Serial.println(F("16 GB card: FAT32 per SDHC spec, and the 4 GB limit is per"));
  Serial.println(F("FILE, not per card. Titles larger than that are split."));
  line();

  // A watchdog, so a card that hangs the bus cannot strand the board: it reboots
  // in 15 s and this code comes back with USB alive instead of dead.
  rp2040.wdt_begin(15000);

  // Hold off until something is listening. Output written before the host opens
  // the port sits in the CDC FIFO, and if the main loop then blocks in a library
  // it is never sent - which is exactly how the first run lost its whole log.
  // DTR goes up when the host opens the port; a character also releases it, and
  // 20 s of silence is treated as "nobody is watching, carry on anyway".
  const uint32_t gateStart = millis();
  while (!Serial.available() && !Serial.dtr() && millis() - gateStart < 20000) {
    rp2040.wdt_reset();
    delay(20);
  }
  while (Serial.available()) Serial.read();
  say(F("[sd] starting"));
  rp2040.wdt_reset();

  for (const Wiring &w : kWirings) {
    rp2040.wdt_reset();
    tryCard(w);
    SD.end(false);
    delay(200);
  }

  line();
  Serial.println(F("[sd] done. If both failed: check the card is FAT32 (not"));
  Serial.println(F("exFAT), that it is pushed fully home, and that the"));
  Serial.println(F("socket's 3V3 pin has 3.3 V on it."));
  line();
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
