# AGENTS.md — notes for AI agents working on tamagnocchi

Everything here was **verified on real hardware on 2026-12-02**. Read this
before changing build settings, pin maps or flashing procedure. Most of it is
the result of failures that cost hours.

## Project in one paragraph

`tamagnocchi` is an ESP32/RP2040 virtual-pet toy. Shared, host-testable C++ in
`include/` + `src/` (pet rules, input, Snake, binary link protocol). Firmware
entry points: `src/main.cpp` (toy), `src/bridge/main.cpp` (S3 helper),
`src/selftest/main.cpp` (board bring-up), `src/hello_screen/main.cpp` (screen
bring-up). Docs in `docs/`: `architecture.md`
(the plan), `dual-board.md`, `screens.md`, `hardware.md`.

## Fast commands

```bash
# host tests (all three must pass)
g++ -std=c++17 -Wall -Wextra -Iinclude src/tamagotchi.cpp test/host/main.cpp -o /tmp/pet_test && /tmp/pet_test
g++ -std=c++17 -Wall -Wextra -Iinclude src/input.cpp src/snake.cpp test/host/games.cpp -o /tmp/games_test && /tmp/games_test
g++ -std=c++17 -Wall -Wextra -Iinclude src/protocol.cpp test/host/protocol.cpp -o /tmp/protocol_test && /tmp/protocol_test

# firmware
pio run                     # builds all 7 envs
pio run -e selftest -t upload   # board bring-up test
pio run -e hello_screen -t upload  # I2C scan + hello-world card on the OLED
pio run -e beep_test -t upload     # audio bring-up: PWM on GPIO8
pio run -e i2s_test -t upload      # same test through I2S (MAX98357A)
pio run -e buzzer_test -t upload    # passive buzzer sweep + tunes (GPIO7)
python3 tools/make_audio_clips.py  # regenerate include/audio_clips.h
```

Environment list: `esp32dev`, `esp32s3`, `esp32s3_supermini`, `s3_bridge`,
`pico`, `selftest`, `hello_screen`, `beep_test`, `buzzer_test`.

## Pin map

**[docs/pins.md](docs/pins.md) is the source of truth for what every pin is
doing on both boards.** Read it before assigning a pin, and update it in the
same commit as the wiring change. Never allocate a pin from memory.

## Board facts (verified)

### Verified on the physical board (2026-12-02)

- **I2C is GPIO5 (SDA) / GPIO6 (SCL)**, not 4/5. Confirmed by scanning: 4/5
  returns address NACK, GPIO5/6 answers 0x3C. The pad silkscreen on this clone
  runs one number lower than the GPIO number, so "pad 4" is GPIO5.
- The OLED is a **two-colour** 128x64: rows 0-15 yellow, 16-63 blue. The
  controller is 1 bit/px, so colour is a property of the row, never of the
  data. Any layout that straddles row 16 renders one word in two colours.
- Buzzer moved to **GPIO7** because GPIO6 is now SCL.
- Audio I2S reserves **GPIO9 (BCLK), GPIO10 (LRC), GPIO8 (DIN)** for a
  MAX98357A. Those three are the only sensible free pins left on the SuperMini.
- **Open question:** `src/bridge/main.cpp` puts the UART link on GPIO17/18, but
  the offset above implies this clone only breaks out about GPIO2-14. Confirm
  the pad labels before wiring the Pico link, then move it to free pads.
- **ADC arithmetic on the SuperMini:** ADC1 is GPIO1-10 only, ADC2 (GPIO11-20)
  is unusable while Wi-Fi runs. With buttons on 1/2/3, I2C on 5/6, buzzer 7 and
  audio on 8/9/10, exactly one ADC1 pin is left (GPIO4). A joystick needs two
  analog axes, so it does not fit on the S3 without moving the buttons - this is
  why the joystick plan moves to the Pico.
- **GPIO4 is reserved for a sound sensor** (electret + LM393/LM358 board):
  analog output to an ADC1 pin, envelope-detected. The red mic module on the
  bench is not an amplifier and cannot drive a speaker.
- Confirmed on **two units** of the buzzer: middle pin does nothing, and unit
  quality varies wildly (one buzzy, one clean) - blame the disc, not the wiring.
- The buzzer module's **middle pin does nothing**: measured identical sound with
  it on 5V, on 3V3, and disconnected. The piezo sits straight across S and GND,
  so there is no transistor stage to power.
- It is a **piezo** (painfully loud from a ~20 mA pin means piezo, not coil) and
  it is too loud at 50 % duty. Attenuate with duty in firmware (`kDefaultDuty`,
  `[volume]` section), tape over the hole, or a ~4.7 nF series capacitor.
- A passive buzzer is **not** driven with PCM: it needs `ledcWriteTone()` at the
  note frequency. `env:buzzer_test` is a nine-section audition (range, bass,
  legato, staccato, arpeggios, speed, theme, tremolo) that reports its total
  duration as a self-check.
- The user owns a **PAM8403** (stereo, 2.5-5.5 V, ~24 dB fixed gain, BTL output:
  never ground the speaker negative). Its input needs a 10 uF DC block, because
  filtered PWM silence sits at 1.65 V.
- PWM depth differs by platform and it matters: RP2040 does **12 bit at 30 kHz**
  (~74 dB), ESP32 LEDC does **8 bit at 62.5 kHz** (~50 dB) in this code base.
  The Pico is therefore the better PWM source; I²S beats both.
- Audio has two backends: I2S (MAX98357A) and PWM (any analog amp via an
  RC low-pass, works on RP2040 too). The user's amp board has **trim pots**, so
  it is the analog/PWM kind unless the chip says otherwise.
- Audio layer compiles for all ESP32 targets but is **unheard** — no amplifier
  on the bench yet, so the I2S setup is unverified in hardware.
- The module has external I2C pull-ups: with `pinMode(INPUT)` (no internal
  pull-up) both lines still read 1. That is how `hello_screen` proves the
  module is powered when nothing ACKs.

### ESP32-S3 SuperMini (the board in use)

| | |
| --- | --- |
| Chip | ESP32-S3 QFN56 **rev v0.2**, dual-core, 240 MHz |
| Flash | **4 MB** embedded XMC (manufacturer 46), 3.3 V, quad |
| PSRAM | 2 MB (AP_3v3) |
| USB | **native USB-Serial/JTAG** → `/dev/ttyACM*` |
| GPIO broken out | **≈1–13** (SuperMini layout — confirm pad labels) |
| Unavailable | 0/45/46 (strapping), 19/20 (USB), 26–37 (flash/PSRAM) |
| MAC | `1c:db:d4:84:eb:f0` |
| Auto-reset | **none** — DTR/RTS are not wired to EN/BOOT |

### RP2040 Pico clone (the second board)

**Verified on hardware (2026-12-03):** `cpu: 133000000 Hz`, Arduino core
1.8.10, USB CDC enumerates as `2e8a:000a`, LED on GP25, mounts at
`/media/m/RPI-RP2` in BOOTSEL. A 1200-baud touch on `/dev/ttyACM*` always
re-enters BOOTSEL, so no button press is needed; a `cp` immediately after the
mount appears can raise `PermissionError`, retry after ~2 s.
`env:pico_screen` is the display + input test: 1.8" ST7735 on SPI0
(SCK=GP18, MOSI=GP19, CS=GP17, DC=GP16, RST=GP20, BLK=GP21) and the KY-023
stick on GP26/GP27/GP22. With **nothing** connected the two ADC pins read
~100-250 with a few counts of jitter — that floating signature is the quickest
way to tell "not wired yet" from "wired but broken".

`env:pico_screen` also carries a **wiring probe**: each axis is read with the
internal pull-down and then the pull-up. A floating pin swings the full range
(>3000 counts); a connected 10 k pot barely moves. Verified on hardware
2026-12-03 with the stick attached to a dead rail: `VRx low 251 high 444 swing
193`, `VRy low 142 high 277 swing 135` — a pot is present and its supply is
dead, which is what pin 37 (`3V3_EN`, a 100 k-pulled input) does. Real 3V3 is
pin 36, the 5th pad from the USB end of the right row; a black TFT plus axes
near zero is almost always that one-pad error.

40 castellated pins, BOOTSEL, DEBUG (SWD) pads, **USB-C**, ~26 usable GPIO,
3 ADC channels. Regulator type is unconfirmed — test 3.7 V into VSYS and watch
`3V3` (stays 3.30 V = buck-boost; sags ≈2.6 V = LDO that needs 5 V).

## Non-negotiable build settings

### ESP32-S3 SuperMini (`env:esp32s3_supermini`, `env:selftest`)

```ini
board_upload.flash_size = 4MB
board_build.partitions = default.csv      ; board default is 8MB — wrong here
board_build.flash_mode = dio              ; QIO panics with IllegalInstruction
board_build.f_flash = 80000000L           ; there is no *_40m bootloader in core 3.x
build_flags = -DARDUINO_USB_CDC_ON_BOOT=1 -DARDUINO_USB_MODE=1
```

Every one of those lines fixes a failure that actually happened:

| Symptom | Cause |
| --- | --- |
| `Guru Meditation … IllegalInstruction` at boot, before any output | image built QIO@80 MHz; this board's ROM boots DIO |
| Nothing on `/dev/ttyACM*`, no banner | `Serial` mapped to UART0; needs `ARDUINO_USB_CDC_ON_BOOT=1` |
| Upload fails / boots wrong | 8 MB partition table on a 4 MB chip |
| `bootloader_dio_40m.elf not found` | core 3.x only ships dio_80m, opi_80m, qio_80m, qio_120m |

If a board still panics with these settings, fall back to
`platform = espressif32@6.9.0` (Arduino 2.x / IDF 4.4) — early v0.2 silicon is
better tested there.

### RP2040 Pico

```ini
platform = https://github.com/maxgerhardt/platform-raspberrypi.git
board_build.core = earlephilhower
```

The official PlatformIO `raspberrypi` platform only ships the Mbed core and
fails with `fatal error: Arduino.h: No such file or directory`.

## Flashing / USB gotchas (do not repeat)

1. **The S3 has no USB auto-reset.** `Hard resetting via RTS pin` does nothing.
   After `pio run -t upload`, **press RESET** or replug USB.
2. **The port number changes** on reset (`ttyACM0` → `ttyACM1`). Always
   re-glob `/dev/ttyACM*` instead of hardcoding a path.
3. **Do not toggle DTR/RTS manually.** In pyserial, `setDTR(False)` +
   `setRTS(True)` puts the chip into download mode, where it prints
   `boot:0x20 (DOWNLOAD(USB/UART0))` and stays silent. Open the port and read
   without touching the control lines.
4. **Recovering a crash-looping board** (esptool reports
   `Serial data stream stopped` / `Write timeout`): unplug, hold **BOOT**,
   plug USB back in, release BOOT. Only a physical action clears it.
5. **Starting the app from download mode** (no button needed):
   ```bash
   esptool --port /dev/ttyACM0 --baud 115200 \
           --before no-reset --after watchdog-reset flash-id
   ```
6. **`pio device monitor` refuses piped stdin** in automated shells. Use
   pyserial for scripted reads:
   ```python
   import serial, glob, time
   s = serial.Serial(sorted(glob.glob('/dev/ttyACM*'))[-1], 115200, timeout=0.5)
   print(s.readline().decode())
   ```

## PlatformIO source filtering (multi-firmware repo)

`src/` holds the product firmware (`main.cpp`, `bridge/`). `src/tests/` holds
one bring-up firmware per peripheral, each with its own `setup()`/`loop()`:

```
src/tests/hello_screen     SSD1306 hello card on the S3
src/tests/beep_test        audio playback (PWM, or I2S with -DTAMA_AUDIO_I2S=1)
src/tests/buzzer_test      passive piezo sweep and tunes
src/tests/pico_test        Pico board bring-up
src/tests/pico_screen      one TFT + joystick
src/tests/pico_dual_screen two TFTs on one SPI bus
src/tests/selftest         S3 board self-test
```

The base env excludes the whole tree once, so adding a test never touches the
shared filter:

```ini
build_src_filter = +<*> -<bridge/> -<tests/>
```

A test env includes exactly one folder, plus any shared sources it needs:

```ini
[env:dual_screen]
extends = env:pico
build_src_filter = +<tests/pico_dual_screen/>
```

`src_dir` is a `[platformio]` option, **not** a per-env one - setting it in an
env is silently ignored and the link then fails with `undefined reference to
setup`. Keep tests under `src/tests/` and filter, never move them outside `src/`.

Wiring diagrams live in `docs/wiring/` (`wiring-oled-s3`, `wiring-pico-tft`,
`wiring-pico-tft-b`, `wiring-pico-stick`, `wiring-pico-button`,
`wiring-pico-buzzer`), each as `.svg`
plus a `.png`. Render the PNG with librsvg (gtk `Rsvg` + pycairo, 1.7x), not
ImageMagick's `convert`: its built-in SVG renderer cannot draw the gradients and
turns the Pico board black.

## RP2040 API differences

- I²C: `Wire.setSDA(pin); Wire.setSCL(pin); Wire.begin();`
  `Wire.begin(sda, scl)` **does not exist** on the Philhower core.
- `board = pico` assumes 2 MB flash; 4/8/16 MB clones work unchanged.

## Power facts

- The Adafruit **micro-Lipo is a charger only** — no 5 V boost, no load
  sharing. It cannot run the toy while charging.
- The green **"DC/DC 0.8–20 V 3 A"** module is a **buck** (MP1584 class):
  min input ≈4.5 V, cannot boost a 3.7 V cell. Use it *after* the 5 V rail to
  make 3.3 V, and set the trimpot to 3.30 V with no load first.
- A **boost** (MT3608 or PowerBoost) is mandatory between the LiPo and the
  boards.
- S3: feed `5V` **through a Schottky diode** (that pin is tied to USB VBUS).
  Pico: `VSYS` is safe to feed externally.
- **KY-023 joystick**: power from **3V3, never 5 V** — VRx/VRy would exceed
  the 3.3 V ADC pins. Keep axes on ADC1 (GPIO1–10) on S3.

## Protocol

Binary frames in `include/protocol.h`:
`A5 5A | ver:4 type:4 | seq | len | payload | crc8`. Types: HELLO, PET_STATE
(30 Hz), IMU (100 Hz), ENV, TIME, EVENT, CMD, ACK. Little-endian. The decoder
resynchronises on the next `A5 5A`; 46 host checks cover corruption,
truncation and resync. UART at 921600 baud uses ~3 % of capacity.

## Before claiming success

1. All seven envs build: `pio run`
2. All three host suites pass (commands above)
3. For hardware claims: capture real serial output, and quote it
4. For flashing claims: `Hash of data verified` from esptool, plus a **running**
   app observed on the port — a successful write alone is not proof
