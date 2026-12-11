# Architecture: the design, and why it went where it did

> **The ESP32-S3 is not part of this build.** The two-board design (Pico + S3)
> was dropped in favour of a single Pico: two TFTs, the joystick, the button, the
> PAM8403 and the microSD card, in one box. The S3 notes below are kept because
> the reasoning about links, audio summing and power is still worth reading, but
> nothing here depends on that board any more. `TODO.md` is the live list.

> **Status: the Pico half is built and running.** The app, the panels, the card,
> the audio engine and the frame governor all exist; the S3 half never will.

The goal is not "one brain plus a helper". Both processors must be doing useful
work every frame, and each must own the things it is measurably better at.

## 1. Design principles

1. **Latency on the Pico, throughput on the S3.**
   - Pico: deterministic 133 MHz M0+, no OS jitter, no radio → input scan,
     fixed-step simulation, sprite rendering, motion sensing.
   - S3: 240 MHz dual core, 2 MB PSRAM, Wi-Fi → large-area rendering,
     sensor fusion, history, network, storage.
2. **Every screen has an owner.** No screen is slaved to the other board
   through the link, except the link carrying *state*, never pixels.
3. **Two cores per chip, split by job.** Rendering on core 1, I/O and logic on
   core 0, so a slow frame never stalls input.
4. **Graceful degradation.** Unplug either board and the other keeps working
   with reduced features. The link is never a dependency for the toy loop.

## 2. Workload split

| Work | Runs on | Rate | Why that chip |
| --- | --- | --- | --- |
| Pet simulation (hunger/joy/power/HP) | Pico core 0 | 60 Hz fixed step | Deterministic timing; no radio interrupts |
| Input scan (buttons, stick, IMU) | Pico core 0 | 1 kHz | Sub-millisecond reaction, zero link latency |
| 1.8" TFT pet view + animation | Pico core 1 | 30–60 fps | 128×160×2 B = 41 KB/frame ≈ 5 ms at 62.5 MHz SPI |
| Buzzer patterns / audio cues | Pico core 1 | event | PWM timing must not jitter |
| Link encode/decode | both | 30–100 Hz | 32-byte frames, <1 % of link capacity |
| ILI9341 dashboard (charts, menus, history) | S3 core 1 | 10–20 fps | 240×320×2 B = 154 KB/frame; PSRAM framebuffer |
| 0.96" OLED HUD | S3 core 1 | 5–10 fps | I²C only 2 pins — the pin-starved chip's win |
| Environmental sensor fusion | S3 core 0 | 1 Hz | Slow data, cheap to process |
| Wi-Fi / NTP / web dashboard / history | S3 core 0 | continuous | Only the S3 has a radio |
| Storage (NVS/SD saves, logs) | S3 core 0 | on change | Flash + SD live here |

Rough CPU load after this split:

| | Pico | S3 |
| --- | --- | --- |
| Core 0 | input 1 kHz ≈ 2 %, sim 60 Hz ≈ 2 %, link ≈ 2 % | Wi-Fi ≈ 10 %, sensors ≈ 2 %, web ≈ 5 % |
| Core 1 | sprite render 60 fps ≈ 30–40 % | dashboard 15 fps ≈ 35–45 % |
| Headroom | > 50 % | > 40 % |

Both chips are genuinely loaded, and both keep headroom for games.

## 3. Screens and their roles

Default build (the two screens you have):

| Screen | Owner | Content | Rate |
| --- | --- | --- | --- |
| **1.8" ST7735 128×160** | Pico | the pet: animated sprite, hearts, bars, mini-games | 30–60 fps |
| **0.96" SSD1306 128×64** | S3 | always-on HUD: clock, link health, Wi-Fi, pet summary | 5–10 fps |

Optional additions, each fits its owner's spare pins:

| Screen | Owner | Content | Extra pins |
| --- | --- | --- | --- |
| ILI9341 240×320 + SD | S3 | dashboard: numbers, 60-min graphs, scores, menu | 5 (+1 SD) |
| Nokia 5110 84×48 | Pico | retro "stamp": mood icon + age, 1-bit charm | 2 (shares SPI) |

Nothing is mirrored: the HUD is summary, the TFT is character, the dashboard is
detail, the Nokia is flavour.

## 4. Pin maps

### Pico (RP2040, 26 GPIO exposed)

| Function | GPIO | Notes |
| --- | --- | --- |
| Link TX / RX | 0 / 1 | `Serial1` (UART0), 921600 |
| Buttons A–H | 2, 3, 6, 7, 8, 9, 10, 11 | 8 direct, scanned at 1 kHz |
| IMU I²C (SDA/SCL) | 4 / 5 | MPU-6050 class, 400 kHz |
| Joystick X / Y | 26 / 27 | ADC0 / ADC1 |
| Joystick button | 12 | `INPUT_PULLUP` |
| Buzzer | 13 | PWM |
| TFT SPI0 SCK / MOSI | 18 / 19 | hardware SPI + DMA |
| TFT CS / DC | 17 / 16 | RST tied to RUN |
| Nokia CE / DC | 20 / 21 | shares SCK/MOSI, RST tied to RUN |
| Battery sense | 28 | 100k/100k divider on the cell |
| Free | 14, 15, 22 | encoder, extra button, LED |

Used: 22 of 26. **No expander needed.**

### S3 SuperMini (~12 usable GPIO)

This table is the **built** assignment, not the early plan - the screens moved to
the Pico, so the SPI lines left this board and freed the space the link needed.

| Function | GPIO | Notes |
| --- | --- | --- |
| Link TX / RX | 11 / 12 | to Pico GP1 (RX) and GP0 (TX), 115200 first |
| Buttons A / B / C | 1 / 2 / 3 | `INPUT_PULLUP` to GND |
| Sound sensor | 4 | reserved, ADC1 |
| I²C SDA / SCL | 5 / 6 | OLED plus any environmental sensor |
| Piezo | 7 | passive, LEDC |
| I²S DIN / BCLK / LRC | 8 / 9 / 10 | MAX98357A, if the amp moves here |
| Spare | 13 | status LED or a fourth button |

Unavailable: 0/45/46 (strapping), 19/20 (USB), 26-37 (flash). Only GPIO 1-13
reach the edge of a SuperMini, which is why the earlier 17/18 link plan could
not be built.

## 5. Wiring

```
        Pico                                  S3 SuperMini
   GP0 TX ─────────────────────────────────► GPIO12 RX
   GP1 RX ◄───────────────────────────────── GPIO11 TX
        GND ───────────────────────────────── GND
              (power separate until §12 exists)
```

- Both 3.3 V logic: **no level shifters**, no dividers.
- Common 5 V supply and **common ground**; 3.3 V buck ≥1 A feeds both.
- Backlight total ≈ 160 mA with all four screens — well inside a 1 A buck.
- The 5 V rail comes from a LiPo boost, with a **Schottky diode into the S3's
  `5V` pin** to avoid fighting USB — see §12 for the full power tree.

## 6. Input plan ("most buttons")

| Tier | Buttons | Path | Latency |
| --- | --- | --- | --- |
| Gameplay | 8 + stick + stick-click | Pico GPIO, 1 kHz scan | < 1 ms |
| Menus / extras | up to 16 more | PCF8574/MCP23017 on Pico I²C | < 2 ms |
| Wireless | any HID pad | S3 USB host or BLE → `CMD`/`EVENT` frames | 5–15 ms |

Rule: anything that affects a running game stays local to the Pico. Expanders
and gamepads are for menus and slow actions — never for jumps or shooting.

## 7. Sensor plan

| Sensor | Board | Rate | Game effect |
| --- | --- | --- | --- |
| IMU (accel/gyro) | Pico | 100 Hz | tilt to steer mini-games, shake to wake/annoy the pet |
| Temperature / humidity / pressure | S3 | 1 Hz | "too cold/hot" mood modifier, weather on the dashboard |
| Ambient light | S3 | 1 Hz | day/night cycle, screen brightness, sleep schedule |
| Wi-Fi (NTP + weather) | S3 | 60 s | real age across power cycles, outdoor conditions |

Motion is on the Pico because jitter matters; environment is on the S3 because
it is slow and pairs naturally with the dashboard.

## 8. Link v2 — binary, bidirectional

**Implemented**: `include/protocol.h` + `src/protocol.cpp`, with 46 host
checks covering framing, CRC rejection, resync, truncation and every payload
type. Both firmwares now use it; the earlier ASCII protocol has been removed.

The v1 ASCII line protocol was fine for telemetry but wasteful for 100 Hz
motion and 60 Hz state. It is replaced by:

```
A5 5A | ver:4 type:4 | seq:8 | len:8 | payload[len] | crc8
```

| Type | Name | Direction | Rate | Payload |
| --- | --- | --- | --- | --- |
| 1 | HELLO | both | on boot | protocol version, capabilities |
| 2 | PET_STATE | Pico → S3 | 30 Hz | mood, hunger, joy, power, hp, age, flags |
| 3 | IMU | Pico → S3 | 100 Hz | ax, ay, az, gx, gy, gz (int16) |
| 4 | ENV | S3 → Pico | 1 Hz | temp, humidity, pressure, lux |
| 5 | TIME | S3 → Pico | 60 s | unix seconds |
| 6 | EVENT | both | as needed | button/game/notification id |
| 7 | CMD | S3 → Pico | as needed | start game, set mode, reset |
| 8 | ACK | both | per command | type + seq |

Frame overhead 6 bytes; CRC-8 (poly 0x07). A receiver that sees a bad length or
CRC drops to the next `A5 5A` sync pair.

## 9. Timing and bandwidth budget

| Traffic | Bytes/s |
| --- | --- |
| PET_STATE 30 Hz × 32 B | 960 |
| IMU 100 Hz × 18 B | 1 800 |
| ENV 1 Hz × 20 B | 20 |
| TIME / events / acks | ~200 |
| **Total** | **≈ 3 KB/s** |

At 921600 baud (≈ 92 KB/s) that is **3 % utilisation** — 30× headroom, so
games can burst without ever competing for the wire.

Worst-case one-way latency: 32 B ≈ 0.35 ms transfer + <0.5 ms handling.

## 10. Firmware layout (to be written after sign-off)

```
include/          pet, input, snake, link (shared, host-tested)
src/              Pico firmware: real-time loop, TFT + Nokia renderers
src/dashboard/    S3 firmware: OLED HUD, Wi-Fi, sensors, storage
test/host/        unit tests for all shared logic
```

PlatformIO environments: `pico`, `s3_dashboard` (replacing `s3_bridge`).

## 11. Failure modes

| Failure | Behaviour |
| --- | --- |
| Link cable unplugged | Pico plays on; S3 shows `LINK LOST`, keeps clock/sensors |
| Link CRC storm | Both drop frames independently; no crash, no blocking |
| S3 Wi-Fi down | Time freezes at last value; everything else runs |
| Pico reset mid-game | S3 notices `seq` restart via HELLO, keeps history |
| S3 crash | Pico unaffected — it owns the toy loop |

## 12. Power: one LiPo, both boards

### What the Adafruit micro-Lipo does and does not do

The micro-Lipo board is a **charger only**: USB in → charged cell out on
`BAT` at 3.7–4.2 V. It has **no boost to 5 V** and **no load-sharing path**.

That matters:

- Neither board accepts 4.2 V on its 3.3 V pin, so a boost or buck is required.
- Without load sharing, running the toy while charging means the charger never
  sees a proper end-of-charge and the rail sags on Wi-Fi bursts.

Two ways forward:

| Option | Parts | Notes |
| --- | --- | --- |
| **A — recommended** | PowerBoost 500 **Charger** or 1000 **Charger** | Charger + 5 V boost + load sharing in one board; the micro-Lipo becomes a spare |
| B | Keep micro-Lipo + PowerBoost 1000 Basic + load-share MOSFETs | Cheapest, but you own the load-share circuit |
| C | Keep micro-Lipo, charge only when off | Simple, no parts, worst ergonomics |

### What the green DC-DC module is — and is not

The "DC/DC 0.8–20 V 3 A" board is a **step-down (buck)** converter, almost
certainly MP1584EN. Two consequences:

- It **cannot boost**. A LiPo at 3.0–4.2 V can never produce 5 V through it.
- Its **minimum input is about 4.5 V**, so it should not be fed from the LiPo
  at all — even a fully charged cell is below that floor.

So it is not a replacement for the boost; it is the *second* stage:

| Stage | Part | Output | Feeds |
| --- | --- | --- | --- |
| 1 | LiPo boost (MT3608, PowerBoost) | 5.0 V | Pico VSYS, S3 `5V` via Schottky, TFT `VCC` |
| 2 | This buck, set to 3.3 V | 3.3 V | OLED, Nokia, I²C sensors |

### Bring-up checklist (before any board is connected)

1. Power the buck from 5 V with **no load**, turn the trimpot until the output
   reads **3.30 V** — these modules ship at random settings.
2. Lock the trimpot with a dab of nail polish; it drifts if knocked.
3. Set the boost to **5.00 V** with no load.
4. Fit 100 µF electrolytic + 100 nF at each rail output.
5. Measure both rails **under load** before plugging in a board.
6. Only then connect Pico `VSYS`, the S3 through its Schottky, and the screens.

### A bigger battery buys runtime, not voltage

A larger cell only extends how long it runs; the boost is still mandatory.

| Cell | Two screens | + ILI9341 + Wi-Fi active |
| --- | --- | --- |
| 2000 mAh | 5–6 h | 3.5–4 h |
| 3000 mAh | 8–9 h | 5–6 h |
| 5000 mAh | 13–15 h | 9–10 h |

Charging becomes the limit: the micro-Lipo tops out at 500 mA with the jumper
bridged, so a 5000 mAh cell needs ~10 h to fill.

### Clone Pico caveats (this build uses one)

The board is RP2040-compatible: 40 castellated pins, `BOOTSEL`, `DEBUG` SWD
pads, UF2 upload. Firmware needs no change. Two hardware details differ from
the reference design:

**1. The 3.3 V regulator decides how you can power it.**

| Regulator | Behaviour | How to power |
| --- | --- | --- |
| RT6150 buck-boost (genuine Pico and good clones) | VSYS accepts 1.8–5.5 V | LiPo straight into VSYS works |
| AMS1117 / SGM2212 / ME6211 class LDO | needs ≈4.5 V in | must come from the 5 V rail |

Two-minute test, no markings needed:

1. Power from USB, confirm `3V3` reads 3.30 V.
2. Feed **3.7 V** into `VSYS` from a diode-protected source.
3. Measure `3V3` again: still 3.30 V → buck-boost, LiPo-direct is fine.
   Drops to ~2.5–2.7 V → it is an LDO, use the 5 V boost.

Visual hint: a small square inductor next to the regulator means a switching
converter; no inductor means an LDO.

**2. Flash size.** `board = pico` in PlatformIO assumes 2 MB. Clones ship with
2, 4, 8 or 16 MB; anything ≥2 MB works without changes — the image simply
occupies part of the chip. A 2 MB image will not fit a 1 MB board, but that
variant is rare.

Other clone notes:

- `BOOTSEL` + drag-and-drop UF2 is the reliable upload path. **This build's
  clone has a USB-C connector** (some clones use micro-USB), so a single
  USB-C cable type covers both boards.
- Many clone USB-C ports omit the **5.1 kΩ CC pull-downs**. Symptom: the board
  works from an A-to-C cable but is dead on a C-to-C cable from a USB-C
  charger or laptop port. If that happens, it is the cable/port, not the board
  — use an A-to-C cable.
- On clones without a wireless module the on-board LED is on **GP25**; some
  omit the LED entirely. This firmware does not depend on it.
- The `DEBUG` 3-pin header exposes SWDIO/GND/SWDCLK — useful if a clone ever
  bricks its bootloader.
- Check for the Schottky diode between `VBUS` and `VSYS`. Most clones copy it;
  if it is missing, do not feed `VSYS` while USB is plugged in.

### Power tree

```
 LiPo 3.7 V ──► [charger] ──► BAT ──► [5 V boost] ──┬──► Schottky ──► S3 "5V" pin
                (micro-USB)                          ├──► Pico VSYS
                                                     └──► ST7735 / ILI9341 VCC
                                                          (their own 3.3 V LDO)
                                                              │
                                                              └──► 3.3 V buck ──► OLED, Nokia, sensors
```

**The Schottky on the S3 is not optional.** Its `5V` pin is wired to USB VBUS,
so without a diode the boost output and a plugged-in USB cable fight each
other. A 1N5819 or SS34 costs 0.3 V and saves the board. The Pico is safe
for external 5 V on `VSYS` — it already has an internal diode from VBUS.

Screens: the 1.8" and ILI9341 modules include their own 3.3 V regulator, so
`VCC` goes to the 5 V rail. The OLED, Nokia and I²C sensors are 3.3 V — feed
them from a small buck, not from a dev board's regulator, because backlights
alone can exceed what those regulators are comfortable with.

### Battery sensing

Voltage divider on the cell, 100 k / 100 k plus 100 nF to ground (4.2 V → 2.1 V):

| Board | Pin | Note |
| --- | --- | --- |
| Pico | GP28 (ADC, free in the map) | 12-bit, plenty for a fuel gauge |
| S3 | GPIO1 (ADC1) | alternative if the Pico pin is needed |

Use one of them to show a battery gauge on the OLED HUD and to trigger
low-battery behaviour: dim backlights, stop Wi-Fi, put the pet to sleep.

### Runtime estimate (2000 mAh cell, ~85 % boost efficiency)

| Configuration | 5 V load | Runtime |
| --- | --- | --- |
| Pico + 1.8" TFT + OLED + S3 (Wi-Fi idle) | ≈ 200 mA | **5–6 h** |
| + ILI9341 dashboard | ≈ 280 mA | **4–5 h** |
| + Wi-Fi active / dashboard streaming | ≈ 350 mA | **3.5–4 h** |
| Sleep: screens off, Wi-Fi off, Pico dormant | ≈ 25 mA | days |

Recommend a **2000–2500 mAh protected cell**. Prefer a **1 A boost**: Wi-Fi TX
peaks plus four backlights will make a 500 mA boost sag.

### Charging while running

Load sharing is mandatory for normal use. Without it the charger never
terminates, and Wi-Fi peaks brown out the rail. If you stay with the plain
micro-Lipo, add the MOSFET load-share pair or only charge with the toy off.

### Programming with the battery attached

- **Pico:** safe. Feeding `VSYS` does not backfeed USB, so you can flash while
  the boost is connected.
- **S3:** do **not** plug USB in while the boost drives its `5V` pin unless the
  Schottky is fitted.

### Sleep is part of the power budget

- Pico in dormant sleep ≈ 1.3 mA; S3 deep sleep ≈ 10 µA with Wi-Fi off.
- Pet ageing must continue while asleep: the S3 keeps the epoch, and the Pico
  asks for `TIME` on wake, so a sleeping toy still ages correctly.


## 13. Phases and acceptance criteria

What is already built, before the phases below: both TFTs, the joystick, the
OLED, the piezo, and amplified audio through the PAM8403 at 10-bit / 130 kHz
with a 4k7+1k2 divider. The phases are therefore about **integration**, not
bring-up.

| Phase | Work | Done when |
| --- | --- | --- |
| P0 | Link v2 + HELLO, link health on OLED | **code complete (46 checks)** — bench gate: 10 min at 921600, zero CRC errors |
| P1 | Pico renders pet to the 1.8" TFT; S3 renders HUD from PET_STATE | 30 fps sustained, < 2 frames of lag, both cores < 50 % |
| P2 | S3 Wi-Fi: NTP age + web dashboard | phone shows live stats with < 1 s latency; age survives reboot |
| P3 | Sensors: IMU on Pico, environment on S3 | tilt steers a game; darkness puts the pet to sleep |
| P4 | Buttons: 8 direct + expander to 16 | every button reacts in < 5 ms |
| P5 | Mini-games on Pico, scores/history on S3 | Snake playable at 60 fps, high score persists |
| P6 | Optional ILI9341 dashboard + Nokia stamp | 10–20 fps dashboard, no frame drops in games |

## 14. What is next, in order

Seven milestones, each with a bench test that either passes or does not. Nothing
here needs a purchase until M5.

### M1 - the link (3 wires, one evening)

| Wire | Pico | S3 |
| --- | --- | --- |
| data to S3 | GP0 (pin 1, TX) | GPIO12 (RX) |
| data to Pico | GP1 (pin 2, RX) | GPIO11 (TX) |
| reference | GND (pin 3) | GND |

Both boards 3.3 V, so no shifting. Cross the data pair - TX to RX both ways -
and connect the ground **first**, since a floating ground with the data lines
attached is what damages UART pins.

Start at **115200**, not 921600: jumper wires and a breadboard are the worst
case for a long line, and the protocol does not care about the rate. Raise it
only after the soak test is clean.

The protocol already exists in [include/protocol.h](../include/protocol.h) and is
covered by a host test. The first frames to send are `HELLO` and `PING`; the
acceptance test is:

1. Pico prints a counter, S3 prints what it received - 1000 frames.
2. Zero CRC errors, zero resyncs, in ten minutes.
3. Unplug the data wire mid-run: the receiving side notices within a second and
   the OLED says `link lost`, rather than the firmware hanging.
4. Plug it back in: it recovers without a reset.

Do not put audio over this link. At 460800 baud it carries 8-bit 22 kHz at
best - which is what the Pico already plays locally. The link carries **events
and state**, not samples.

### M2 - the pet lives on the Pico

The screens, the joystick and the speaker are all on the Pico, so the pet goes
there and the S3 becomes the radio: time, weather, persistence, alerting.

- Port `src/main.cpp`'s pet loop to the Pico, drawing to TFT A.
- `PET_STATE` travels one way (Pico to S3) for the HUD; `TIME`, `WEATHER` and
  `BUTTON` travel the other way.
- The S3 keeps the OLED as the status HUD, so a problem with the link is
  visible without a serial console.

Done when: the pet runs on the TFT at 30 fps, the joystick moves it, the OLED
shows age and mood, and pulling the link only stops the time syncing.

### M2.5 - the frame governor

Before the first real game, so that "it lags" is ever a measurable statement
rather than a feeling. Full design in section 16.

- A frame-time histogram in fixed memory: p50, p99, max, overruns.
- The ledgers constants, so a new feature has to argue with a number.
- One `lastSection` byte, so an overrun names its culprit.
- The quality ladder, with 0.5 s down and 10 s up hysteresis.

Done when: five minutes of both panels animating with audio playing reports
p99 <= 33.3 ms and zero frames over 100 ms, and pulling the SD card out mid-run
logs a culprit instead of stuttering silently.

### M3 - SD card under the Pico (GP12/13)

Two wires that have been reserved since the beginning: `MISO` on GP12, `CS` on
GP13, sharing the TFT's SPI bus.

- Saves: the pet's stats outlive a power cycle without wearing the flash.
- Music: minutes instead of seconds, chosen at runtime instead of compiled in.
- The card must be 3.3 V - no module with its own regulator, no level shifter.

Done when: the pet is fed, powered off, powered on, and is still fed; and a
2-minute track plays from the card while the screens keep running.

### M4 - fold the audio engine into the product

Right now the good audio is a test env (`pico_audio_amp_div`), not the pet's
firmware. Bring the tested pieces across: 10-bit at 130 kHz, the 4k7/222/1k2
divider, the fades that start from the last sample, and the rounded duty.

Done when: every sound effect fades in and out with no click, the carrier is
inaudible at idle, and the two TFTs keep their frame rate while a sound plays.

### M5 - power it properly (the first purchase)

LiPo, boost to 5 V, Schottky into the S3, battery sense on an ADC pin. The
budget: two backlights ~160 mA, both boards ~80 mA, the amp up to 250 mA on
peaks - a 1 A boost covers it.

Done when: it runs two hours unplugged, the HUD shows a believable percentage,
and plugging USB does not fight the battery.

### M6 - the case

Bezel for the TFT, a cap on the joystick, a grille over the 3 W speaker, and a
port the USB reaches. This is where the project stops feeling like a bench.

### Small things worth doing on the way

- Measure the speaker's DC resistance (3-4 ohm or 6-7 ohm) - it decides how much
  power is actually available.
- Mark the PAM8403's own pot position with a dot of paint once it sounds right.
- A second `222` in parallel halves the filter corner to 7.7 kHz and takes
  another 6 dB off the carrier - only if hiss is still audible in silence.

## 15. Ideas: what the two chips are actually good for

### Is the S3 wasted on a small screen?

Partly - but not for the reason it looks. Measured against the work this project
does, the two chips are not "slow" and "fast", they are **good at different
things**:

| | RP2040 (Pico) | ESP32-S3 |
| --- | --- | --- |
| Core | 2 x Cortex-M0+ @ 133 MHz | 2 x Xtensa LX7 @ 240 MHz |
| Integer speed | baseline | roughly 2-3x |
| **Float** | **soft-float, ~10-50x slower** | hardware single-precision FPU |
| RAM | 264 KB | 512 KB + 2 MB PSRAM |
| Radio | none | Wi-Fi + BLE 5 |
| Precise I/O | **8 PIO state machines** | none comparable |
| Display hardware | SPI (DMA) | SPI **plus LCD_CAM parallel** |

Now the part that decides it: a 128x160 ST7735 frame is 40 KB. Over SPI at
32 MHz that is 4 MB/s, so about **10 ms per full frame - and both chips saturate
that bus already.** The wall is the panel's SPI clock, not the CPU. The S3's
extra megahertz buy exactly nothing on these screens; the Pico draws them as
fast as they can accept pixels.

Where the S3 would genuinely win:

- **A parallel panel.** LCD_CAM drives an 8-bit i8080 display at 20 MHz - four
  to eight times the bandwidth of SPI. That is what makes a 320x240 viable at
  60 fps. The 2.8" Uno shield is exactly this kind of panel, but it has an
  unknown controller and needs ~13 pins, so it stays a no.
- **Maths.** Any real simulation - mood as a function of a dozen interacting
  variables, probability, smoothing - is float work, and soft-float on the M0+
  is where the Pico loses badly.
- **Not pixels, though.** Whoever owns the panel must own the render loop. If
  the S3 drew the TFT, every frame would cross the UART: 40 KB at 460800 baud is
  **0.89 s per frame** - one frame every nine tenths of a second, where the panel
  can take ten per second. That single number is why the plan puts the renderer
  on the Pico and keeps the link for events.

So the rule is: **the S3 is slow-clock, well-connected, floating-point capable;
the Pico is fast where it counts - deterministic I/O and pixels.** Use each for
its half.

### Giving the S3 a real job

The OLED alone undersells it. In the plan above the S3 owns:

| Job | Why it must be the S3 |
| --- | --- |
| NTP time, day/night, seasons | only board with Wi-Fi |
| Weather -> pet behaviour | needs HTTP, JSON, TLS |
| Phone companion, OTA updates | BLE 5, and updates over the air |
| Persistence beyond NVS | room for a log, not just counters |
| Voice / sound capture | second I2S port, spare |
| Alerting while the Pico sleeps | it can wake, beep and go back down |

That is a full half of a product, not a status display.

### Hardware worth adding

Ordered by how much fun per hour of work. Nothing here is speculative hardware
nobody sells.

| Add | Bus / pins | Cost | Unlocks | Effort |
| --- | --- | --- | --- | --- |
| **I2S MEMS mic** (INMP441) | S3 8/9/10 - already reserved | ~3 | the pet hears you: clap, shout, sing | medium |
| **Vibration motor** + 1 transistor | Pico GP2 | ~1 | haptic heartbeat, feeding, alarms | small |
| **IMU** (MPU6050 / LSM6DS3) | Pico I2C on GP4/GP5 | ~2 | tilt to play, shake, pick-up detection | small |
| **Colour light sensor** (BH1750) | same I2C bus | ~2 | sleeps in the dark, reacts to lamps | small |
| **Temp/humidity** (BME280) | same I2C bus | ~3 | "the pet is cold" - it notices the room | small |
| **NeoPixel ring** (8-12) | Pico GP3, PIO driven | ~2 | mood glow through the case | small |
| **NFC reader** (RC522 / PN532) | Pico SPI or I2C | ~4 | feed the pet with cards, unlock secrets | medium |
| **IR LED + receiver** | Pico GP8/GP9 | ~1 | two pets meet and trade, no radio | medium |
| **Fuel gauge** (MAX17048) | S3 I2C 5/6 | ~4 | a battery percentage that is true | small |

Two notes on pins, because they constrain what is possible:

- **Analogue inputs on the Pico are nearly gone.** ADC channels exist only on
  GP26-GP29, and three are already the stick and a screen reset. Anything
  analogue new has to become **I2C** - which is fine, and why the table puts
  sensors on the bus rather than on ADC pins.
- **The Pico has no I2C in use at all right now.** GP4/GP5 (I2C0) are free, so a
  single two-wire bus can carry the IMU, the light sensor and the barometer
  together, each on its own address.

### The three that would change the toy most

1. **Mic on the S3.** Cheapest jump in perceived intelligence: the pet reacts to
   noise level now, and to a clap or a whistle later. The I2S pins are already
   reserved and unused.
2. **Haptic motor.** Every event becomes physical - a tiny heartbeat you can
   feel while it sleeps. One GPIO and one transistor.
3. **IMU on the I2C bus.** Turns the case into an input: tilt, shake, pick up,
   put down, turn over. Most of the pet's charm lives here.

### Ideas that need no hardware at all

- **Two pets, one street.** BLE advertise/scan: when two units are near, they
  notice each other, exchange a mood byte, and both get a small happiness bump.
  Costs nothing but firmware.
- **Streaks and history.** The S3 has room to keep a week of state; the OLED can
  show a seven-day mood sparkline.
- **Voice from the phone.** Record a phrase, send it over BLE, store it on the SD,
  play it through the PAM. The pet speaks in your voice.
- **Web dashboard.** Already planned in P2: live stats in a browser, plus a
  "feed" button on the phone.
- **OTA updates.** Also nearly free once Wi-Fi is up, and it means the toy can
  ship before it is finished.

## 16. The frame governor

One requirement outranks every feature: **a frame never takes longer than
33.3 ms** (30 fps). Features get added; that stays.

### The invariant, stated properly

Average frame rate is the wrong thing to measure. A build that averages 60 fps
with one 40 ms hitch per second looks worse than a flat 25 fps, because the eye
notices the hitch, not the average. So:

- **p99 frame time ≤ 33.3 ms.** One frame in a hundred may be slightly long.
- **No frame over 100 ms, ever.** That is not a quality setting, it is a bug - it
  is logged with the section that caused it, and in a development build it stops
  the program instead of hiding.
- **Input to pixels ≤ 33.3 ms.** The joystick is read at the top of the frame and
  the result is drawn in that same frame.

### Three layers, and the first one does the real work

| Layer | Runs | Purpose |
| --- | --- | --- |
| **Ledger** | at design time | declare what each subsystem may spend, assert the sum fits |
| **Governor** | every frame | measure p99 and step a quality ladder down or up |
| **Assertion** | development builds | name the culprit section, flash the HUD red |

The ledger is what prevents lag. The governor only protects the worst case, and
if it engages habitually the design is wrong, not the timing.

### The ledger

Measured on this hardware, 12 MHz SPI (not 32 MHz: jumper wires on a breadboard
tear above about 21 MHz, and this is a soldered-then-breadboarded build):

| Work | Bytes | Time | Share of 33.3 ms |
| --- | --- | --- | --- |
| one row of one panel | 256 B | 0.2 ms | 0.6 % |
| 56 rows, both panels (the per-frame budget) | 28 KB | 22.4 ms | 67 % |
| 32x32 sprite, one panel | 2 KB | 0.5 ms | 1.5 % |
| same sprite, both panels | 4 KB | 1.0 ms | 3 % |
| full redraw, one panel | 40.9 KB | 31.8 ms | 95 % |
| full redraw, both panels | 81.9 KB | 63.6 ms | 191 % |
| full 128x64 OLED frame at 400 kHz | 1 KB | 25-29 ms | 75-87 % |

Three consequences, all already load-bearing:

1. **The default frame is dirty rows, not full redraws.** A full redraw of one
   panel alone does not fit a frame, and two of them is out of the question.
   An unchanged frame pushes **zero rows** in 1.9 ms of checksum work; a typical
   animated frame is **13.8 ms**, down from 40.5 ms when every frame rewrote
   both panels.
2. **Rows are spent on a budget.** `presentChanged(canvas, 56)` pushes at most 56
   rows per panel per frame and resumes from the next row on the following
   frame, so a full-screen change costs three calm frames instead of one 36 ms
   hitch. That 36 ms was measured, at 76 rows per panel with both panels fully
   dirty - which is why the budget is 56 and not more.
3. **The OLED is a whole frame by itself**, which is exactly why it belongs to the
   S3 and refreshes at 2-5 Hz with partial updates.

Design budget, with 60 % of the slot deliberately unclaimed:

| Subsystem | May spend |
| --- | --- |
| game logic and physics | 3 ms |
| panel A dirty rects | 4 ms |
| panel B status card | 3 ms |
| audio ISR | 1 ms |
| SD, amortised | 4 ms |
| **unclaimed headroom** | **18 ms** |

### The ladder

| Step | What changes | Frame interval |
| --- | --- | --- |
| 0 | full rate, dirty rows, rat animated | 33.3 ms (30 fps) |
| 1 | slower cadence | 50 ms (20 fps) |
| 2 | animation off, redraw only on change | 66 ms (15 fps) |
| 3 | same, minimum cadence | 100 ms (10 fps) |

Step down when the p99 has been over 33.3 ms long enough for the **overrun to add
up to 0.5 s**; step back up only after **10 s below 90 % of the budget** (30 ms).
The asymmetry is what stops it hunting between two levels. The 10 s is counted in
frame *work*, not wall time, so at 30 fps it is about 20 s on the clock.

Charging the *overrun* rather than the whole frame is the difference between "the
last second could not keep up" and "there was a burst of redraws": ten frames of
40 ms is a third of a second of wall time but only 67 ms of overrun, and paying
for all of it meant walking back through four screens dropped the toy to 20 fps
for the next twenty seconds.`testGovernorSurvivesTheBoardItRunsOn` holds both
ends: four long frames from a save do not cost a level, eighty frames of 40 ms
do, and the level comes back on the frames the device actually produces.

Three deviations from the original design, all found by measuring rather than
reasoning:

- **The recovery threshold is 90 % of budget.** It started at a flat 20 ms (the
  original design), which is below normal operation (p50 13 ms, p99 23 ms) and
  would have left the governor engaged for ever. It then went to 75 % (25 ms),
  which is this board's steady p99 measured over USB serial - 24-25 ms - so p99
  landed *inside* the dead band and a single 113 ms card write parked the device
  at 20 fps until the next boot, silently. `testGovernorRecoversFromARealCardWrite`
  pins the measured steady state so neither mistake can come back.
- **The ladder changes the frame interval and animation only.** The design also
  listed "panel B to 10 fps" and "sprites 24x24". Those are not implemented,
  because they have not been needed: with the row budget doing the work, the
  governor has never left level 0 on real hardware. Steps that exist only on
  paper would be untested code on the slow path.

### Measurement and attribution

A 64-bucket histogram in **1 ms** steps: fixed array, no allocation, no floating
point, about 1 microsecond per frame. It yields p50, p99 and max for the life of
the build, for less than the status line it feeds.

Why 1 ms and not the 0.25 ms first specified: 64 buckets of 0.25 ms only reach
16 ms and 64 of 0.5 ms only reach 32 ms - both stop short of the 33.3 ms budget,
so a 40 ms frame lands in the saturating top bucket and is reported as "32 ms",
which reads as fine. That is a real bug this project had. 1 ms x 64 reaches
64 ms, past the budget, and there is a `static_assert` so the bucket count can
never again be shrunk below the budget. A frame over 100 ms is counted
separately: that is not a quality step, it is a bug.

Attribution is the part usually skipped and then missed. One byte written at the
top of each section that can block - `SD`, `SPI_A`, `SPI_B`, `PHYS`, `AUDIO_ISR` -
turns "it lagged" into `[gov] 41.2 ms over, culprit=SD (28 ms)`. One store per
section is free; guessing is not.

Two mistakes here were worth learning from, because both made the tool lie:

- **The section marker was cleared after each block**, so by the time the frame
  was recorded the culprit was always `None`. The marker now holds the last
  blocking section and is overwritten only when the next one starts.
- **The card save was timed outside the measured frame**, so an SD stall was
  attributed to nothing and did not count as over budget at all. The save now
  happens inside the frame, between the bus work and the accounting.

### What the governor cannot fix

- **Two full redraws in one frame.** Budget it away instead.
- **A slow input path.** Polling the stick in a callback costs a whole extra
  frame; poll at the top of the frame.
- **The audio ISR.** It preempts the loop, so it never shows up in the frame
  delta - it steals budget invisibly. Keep its body fixed-length.
- **Wi-Fi jitter** on the S3, which arrives as p99 spikes.

## 17. A second audio source on L

Once the S3 has music of its own there are two sources and one speaker. They can
share the amplifier, but only if they are summed in the right place.

### The topology

Sum **after** each source has its own DC block, and through a resistor:

```
Pico GP6 --[4k7]--+--+--[1uF]--[4k7]--+
                  |  |                 |
                [222][1k2]             |
                  |  |                 |
                 GND GND               +=== L  (PAM8403)
                                       |
S3 GPIO7 --[4k7]--+--[1uF]--[4k7]------+
                  |
                [222]
                  |
                 GND
```

The 222 and the 1k2 are two separate shunts to ground, not a chain: the 222 is
the filter, the 1k2 sets the divider.

The two 4k7 resistors closest to `L` are the mixers. They exist so that neither
source sees the other's divider as its load.

**Never join the two at `L` directly.** Two 1 uF caps onto the same node means
each one is terminated by the *other* branch's ~1 kΩ divider: the coupling corner
moves from about 17 Hz up to about 160 Hz and the bass disappears, and the two
sources pull on each other's level.

### What it costs, in numbers

- **Parts:** 2 x 4k7, 1 x 222, 1 x 1 uF. All in the box - no purchase.
- **Corner:** 1 uF into 4k7 plus (4k7 in parallel with the amp's input) is about
  **17 Hz**. No audible loss.
- **Level, today:** one branch only, so the source still reaches ~97 % of the amp.
  Fitting the extra 4k7 on the Pico side changes almost nothing audible.
- **Level, both branches:** each source lands at about **54 % (-5.4 dB)**, which
  is exactly the headroom you want if music and effects can overlap. Compensate by
  raising software volume from 30 % to about 55 % - that also lifts the 10-bit
  quantisation floor from 52 dB to 57 dB.
- **Uncertain:** the PAM8403's input impedance is quoted between roughly 44 kOhm
  and 142 kOhm depending on the copy. The topology is insensitive to it (3-10 %
  level), and volume absorbs the rest.

### The three real risks

1. **Clock beating.** The Pico's carrier is 130 kHz. If the S3 uses PWM anywhere
   near that, the difference lands in the audio band and drifts as the two
   crystals disagree - a whistle that slowly moves. **Rule: the S3's carrier must
   be at least 10x the Pico's.** Use hardware PDM at 1-3 MHz, not PWM. Its carrier
   is then ~36 dB down through the 222 and its difference products are inaudible.
2. **Ground and power.** The two boards already share GND through the link. But
   do not power both over USB from the same host: two regulators back-feeding the
   same 5 V rail is a hum generator. Power the S3 from the Pico's VBUS, one cable.
3. **Pin choice: GPIO7, not GPIO13.** GPIO7 is the passive-piezo pin, now
   superseded by the amplifier. GPIO13 sits next to the link on GPIO12, and PDM is
   a fast square wave - keep the noisy edge on the far side of the module.

### Rejected: streaming music over the UART

At 460800 baud the link carries about 46 kB/s. 16 kHz 8-bit mono is 16 kB/s, so it
fits at 35 % duty - and then the link carries nothing else, and every dropped byte
is an audible click. It also inverts the architecture: the S3 would depend on the
Pico for its own music. The S3 plays its own.

That caps the music library: the SuperMini has 4 MB of flash, which is about
**two minutes at 16 kHz/16-bit**, or four at 8 kHz. Fine for loops, and the SD
card in M3 is the answer for anything longer.

## 18. Open decisions

1. **Screen assignment** — default is TFT on Pico, OLED on S3 (both are then
   continuously rendering). Swap only if you want the big dashboard on the S3
   from day one.
2. **Sensors you already own** — IMU? BME280/BH1750? If none, P3 needs a
   shopping list before it can be built.
3. **Button target** — 8 direct (fast, no parts) or 16 with an expander.
4. **Optional screens** — include the ILI9341 and Nokia now, or after P5.
5. **Power path** — PowerBoost *Charger* (recommended: swap the micro-Lipo for
   it) versus keeping the micro-Lipo and adding a boost plus load sharing.
