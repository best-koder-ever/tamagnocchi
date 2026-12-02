# Hardware & wiring

Target: a single ESP32 devkit, an SSD1306 128×64 I²C OLED, three tactile
buttons and one piezo buzzer.

## Bill of materials

| Qty | Part | Notes |
| --- | --- | --- |
| 1 | ESP32 DevKitC / WROOM-32 | 3.3 V logic; 30- or 38-pin clones both fine |
| 1 | SSD1306 OLED 128×64 I²C | 4-pin module (VCC, GND, SDA, SCL), address `0x3C` |
| 3 | Momentary push buttons | 6×6 mm tactile switches are ideal |
| 1 | Piezo buzzer | Passive is preferred; `tone()` works with both |
| 1 | Breadboard + jumpers | |
| 1 | 100 nF capacitor (optional) | Across buzzer terminals to soften the click |

## Connection diagram

```
                    +-------------------------------+
                    |           ESP32               |
                    |                               |
   OLED SDA --------| GPIO 21                       |
   OLED SCL --------| GPIO 22                       |
   OLED VCC --------| 3V3                           |
   OLED GND --------| GND                           |
                    |                               |
   Button A --------| GPIO 32 ---- [ GND ]          |   feed
   Button B --------| GPIO 33 ---- [ GND ]          |   play
   Button C --------| GPIO 25 ---- [ GND ]          |   sleep / wake
                    |                               |
   Buzzer (+) ------| GPIO 26                       |
   Buzzer (-) ------| GND                           |
                    +-------------------------------+
```

Buttons use the ESP32's internal pull-ups (`INPUT_PULLUP`), so they only need a
connection between the GPIO and GND — no external resistors.

## Screen-only bring-up (4 wires)

Wire the OLED to the S3 SuperMini on its own first — no buttons, no buzzer —
so a wiring fault cannot be blamed on anything else.

![OLED to ESP32-S3 SuperMini wiring](wiring-oled-s3.svg)

*(Vector source: [wiring-oled-s3.svg](wiring-oled-s3.svg) ·
[raster 3200×2240](wiring-oled-s3.png))*

| OLED pin | S3 SuperMini | Why |
|---|---|---|
| `VCC` | `3V3` | Never use `5V`; most 0.96" modules have no regulator or level shifter |
| `GND` | `GND` | Common ground |
| `SDA` | `GPIO5` | Data |
| `SCL` | `GPIO6` | Clock |

That is the whole cable: **4 wires**. Some modules label the data lines `SDA`/`SCL`,
others `SDI`/`SCK` or `D0`/`D1` — `SDA`→`SDA`, `SCL`→`SCL` either way.

```
   OLED module                ESP32-S3 SuperMini
   +---------+                +--------------+
   | VCC o---|----------------|o 3V3         |
   | GND o---|----------------|o GND         |
   | SDA o---|----------------|o GPIO5       |
   | SCL o---|----------------|o GPIO6       |
   +---------+                +--------------+

   These pins were found by scanning the real board, not read off a
   datasheet: on this clone the pad silkscreen numbers run one lower than
   the GPIO numbers, so the pads printed 4 and 5 are GPIO5 and GPIO6.
   Verify against `hello_screen`'s log, which prints the pair it found.
```

Then flash the bring-up firmware and watch the serial log:

```bash
pio run -e hello_screen -t upload      # press RESET on the board afterwards
pio device monitor                     # or: pio run -e hello_screen -t monitor
```

Expected when the screen works:

```
tamagnochi screen test - 4 wires: VCC->3V3 GND->GND SDA->5 SCL->6
scan SDA=5 SCL=6          : 0x3C
SSD1306 128x64 ready at 0x3C on SDA=5 SCL=6
alive frames=2 up=5000ms 128x64 0x3C SDA=5 SCL=6
```

The panel shows `HELLO` in large text at the top, then a round face with the
pet's name, the detected address and the pin pair. The face blinks every 3
seconds, so a frozen picture means a frozen firmware, not a dead panel.

### Two-colour panels

Most 0.96" modules are **not** monochrome. The controller is 1 bit per pixel,
but the glass has two emitters: rows **0–15 glow yellow**, rows **16–63 glow
blue**. The colour belongs to the row, not to the pixel value — you cannot draw
blue text at the top or yellow text at the bottom.

The card therefore keeps the title inside the 16 px yellow band and everything
else below it. `test/host/hello_card.cpp` asserts that invariant, because a
layout that straddles row 16 renders one word in two colours.

Expected when the pair is wrong (this is what a mis-wired board looks like):

```
scan SDA=5 SCL=6          : nothing answered
scan SDA=6 SCL=5 swapped  : nothing answered
no ACK on any known pair - diagnosing:
idle levels: SDA bare=1 pull-up=1 | SCL bare=1 pull-up=1
  -> external pull-ups seen: the module has power and is connected
  probe 0x3C -> error 2 (address NACK - nothing at this address)
sweeping every pin pair for an ACK ...
  FOUND 0x3C on SDA=GPIO5 SCL=GPIO6
SSD1306 128x64 ready at 0x3C on SDA=5 SCL=6
```

Read it like this:

| Line | Meaning |
|---|---|
| `pull-up=1` on both | The module's own resistors are holding the bus high — it has power |
| `bare=1` on both | Those pull-ups are external, i.e. the module is really connected |
| `error 2` | Nothing acknowledged at that address — wrong pins, not a dead panel |
| `FOUND … SDA=GPIO5` | The firmware found the panel; rewire to the pair it printed |

If the sweep finds nothing, `pull-up=0` means VCC or GND is not reaching the
module, and a line stuck at `0` means a short to ground or a wrong pad.

The firmware retries every 5 seconds, so you can move wires while it runs and
watch the card appear without reflashing.

**If the scan finds `0x3C` but the sign-on line reports `SSD1306 init failed`**,
the panel is probably an SH1106 (very common visually identical clone). It needs
the `Adafruit SH110X` library instead of `Adafruit SSD1306`.

**128×32 panels** are detected automatically and get a compact two-line card.

## Notes

- **I²C address** — almost all SSD1306 modules ship at `0x3C`. If the display
  stays blank and the serial log says `SSD1306 init failed`, either the wiring
  is wrong or the module is at `0x3D` (change `kOledAddress` in `src/main.cpp`).
- **Changing pins** — all pin assignments are `constexpr` at the top of
  `src/main.cpp`.
- **Power** — the OLED and ESP32 both run from 3.3 V. Do not feed a 5 V-only
  OLED module's signal pins without checking its regulator/level shifting.
- **Buzzer volume** — `tone()` drives the pin directly. For a louder passive
  buzzer, drive it through a small NPN transistor.
- **Battery** — for a portable build, power the devkit from a LiPo + boost
  converter on the 5 V/VIN pin. Keep in mind the current firmware does not
  deep-sleep, so battery life is measured in hours, not weeks.

## Enclosure ideas

- A 3D-printed keychain shell with a 3-button front panel
- Altoids tin with the OLED in the lid
- Cardboard prototype first — get the wiring right before committing to a case

## First-boot troubleshooting

### `Guru Meditation Error ... IllegalInstruction` right at boot

The image was built for **QIO at 80 MHz** but the board's embedded flash (XMC
on the S3 SuperMini) only boots reliably in **DIO**. Rebuild with:

```ini
board_build.flash_mode = dio
board_build.f_flash = 80000000L
```

`env:esp32s3_supermini` and `env:selftest` already do this.

### `Serial data stream stopped` or `Write timeout` while uploading

The running application is crash-looping and has wedged the USB CDC stack, so
esptool cannot sync. A plain replug does **not** help — the app crashes again
before the tool connects.

Recovery (physical):

1. Unplug USB.
2. Hold **BOOT**.
3. Plug USB back in.
4. Release **BOOT**.

The ROM download mode keeps USB alive, and the next `pio run -t upload`
succeeds. If that still fails, hold BOOT and tap RESET instead.

If the board still panics after rebuilding for DIO, fall back to the older
Arduino core, which is better tested on early S3 silicon (this board reports
revision v0.2):

```ini
platform = espressif32@6.9.0
```

### Verify a board before wiring anything

```bash
pio run -e selftest -t upload
```

Prints chip model, revision, cores, clock, flash and heap sizes over USB at
115200 baud, then prints `hello tamagnochi #N` every 500 ms while toggling
GPIO2 — a scope or LED on GPIO2 confirms the GPIO path.

## This S3 SuperMini has no USB auto-reset

Confirmed on the bench (ESP32-S3 QFN56 rev v0.2, 4 MB XMC flash):

- esptool's `Hard resetting via RTS pin` does **not** start the app — the
  clone's DTR/RTS lines are not wired to EN/BOOT.
- After `pio run -t upload`, **press RESET** (or replug USB) to run the new
  firmware. Flashing itself succeeds and verifies every time.
- The board re-enumerates after a reset, so the port can move from
  `/dev/ttyACM0` to `/dev/ttyACM1`. Check `ls /dev/ttyACM*` before opening it.
- If the chip is stuck in ROM download mode (it prints
  `boot:0x20 (DOWNLOAD(USB/UART0))` and `waiting for download`), you can boot
  the flashed app remotely:

  ```bash
  esptool --port /dev/ttyACM0 --baud 115200 \
          --before no-reset --after watchdog-reset flash-id
  ```

  The watchdogs resets the chip and the app starts.

Verified working output:

```
hello tamagnochi #110  up=56210 ms
hello tamagnochi #111  up=56710 ms
```
