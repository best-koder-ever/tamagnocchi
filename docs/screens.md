# Displays: which one shows what

The firmware talks to a 128×64 SSD1306 OLED today. This page is the map for
adding the rest of the screens without turning the build into a wiring project.

## Which board runs it?

| | ESP32-S3 SuperMini | **RP2040 Pico** | RP2040 Zero |
| --- | --- | --- | --- |
| Usable GPIO | ~11–14 | **26** | ~20 |
| ADC | 2–3 (ADC2 unusable with Wi-Fi) | **3 × 12-bit** | 3 |
| RAM | 512 KB + 2 MB PSRAM | 264 KB | 264 KB |
| Clock | 240 MHz dual Xtensa | 133 MHz dual M0+ | 133 MHz dual M0+ |
| Radio | Wi-Fi + BLE | none | none |
| Hardware buses | 2 SPI, 2 I²C | **2 SPI, 2 I²C, 2 UART** | same chip |
| Size | 22×18 mm | 51×21 mm | 18×23.5 mm |
| USB | USB-C native | micro-USB | USB-C |
| Best role here | main board when size or Wi-Fi matters | **easiest main board** | I²C satellite node |

The full rig needs **19 pins** (2 OLED + 4 TFT + 2 TFT2 + 2 stick + 1 stick
button + 6 buttons + 1 buzzer + 1 spare). The Pico has 26 and two SPI buses,
so every screen gets its own bus and nothing needs an expander. The SuperMini
has ~12 and needs the ladder/expander tricks above.

Choose the **Pico** for the simplest wiring, the **SuperMini** if you need
Wi-Fi/NTP or the tiny footprint, and the **Zero** as a second board over I²C
(see below).

Firmware targets:

| Board | Command |
| --- | --- |
| ESP32 devkit | `pio run -e esp32dev -t upload` |
| ESP32-S3 devkit | `pio run -e esp32s3 -t upload` |
| ESP32-S3 SuperMini | `pio run -e esp32s3_supermini -t upload` |
| RP2040 Pico | `pio run -e pico`, then copy `.pio/build/pico/firmware.uf2` to the `RPI-RP2` drive |

On RP2040 the default pins in `src/main.cpp` are `Wire` = GP4/GP5, buttons
GP6/GP7/GP8 and buzzer GP9.

## The screens on hand

| Screen | Controller | Size / pixels | Bus | Colour | Pins needed | Where it fits |
| --- | --- | --- | --- | --- | --- | --- |
| Nokia 5110 LCD | PCD8544 | 84×48 | SPI, write-only | 1-bit | 5 (CLK, DIN, DC, CE, RST) + 3.3 V, backlight | Retro HUD / face, charm |
| 0.96" OLED | SSD1306 | 128×64 | I²C | 1-bit | 2 (SDA, SCL) | **Status HUD** (current firmware) |
| 1.8" TFT | ST7735S | 128×160 | SPI | 16-bit | 3 shared + CS/DC/RST | **Main pet + animation** |
| 2.4"/2.8" TFT + SD | ILI9341 | 240×320 | SPI | 16-bit | same + SD_CS | **Dashboard, menus, saves** |
| 3.5" / 2.8" Uno shield | ILI9486 / ILI9341 | 480×320 / 320×240 | 8-bit parallel | 16-bit | 13 + 5 V | **Uno node only** (5 V) |

Rule of thumb: **1-bit screens show state, colour screens show character,
big screens show detail.**

### Not this one: the 2.8" mcufriend Uno shield

A common find in a parts box: a blue board marked `2.8" TFT LCD Shield` and
`mcufriend.com`, with `LCD_RST LCD_CS LCD_RS LCD_WR LCD_RD`, `DB0-DB7`, an SD
slot and two small SOIC chips. It looks like a bigger version of the 1.8" and is
not:

| | 1.8" KMR (ours) | 2.8" Uno shield |
| --- | --- | --- |
| Bus | SPI, 4 wires + CS/DC/RST | **8-bit parallel**, DB0-DB7 + WR + RS + CS + RST |
| Controller | ST7735S, known | **varies per board**: ILI9341, ILI9325, ILI9327, SPFD5408, ST7789... |
| Logic level | 3.3 V, direct | 5 V Uno shield, via a level shifter |
| SD slot | - | wired into the same bus on most of these, so not usable as SPI |
| Shape | 35x50 mm module | 70x55 mm Uno shield |

Why it does not go on the Pico:

- **Twelve signals, and the data pins must be contiguous.** TFT_eSPI writes an
  8-bit bus as a masked GPIO write, so `DB0-DB7` have to sit on eight
  consecutive GPIOs. The free set (`GP0-GP5, GP8-GP11, GP14, GP23, GP24`) is not
  a run of eight with GP6/GP7 taken by the speaker - it would mean moving the
  speaker and giving up everything else, including the planned SD pins.
- **The controller is unknown until you ask it.** mcufriend boards are famous
  for shipping whatever chip was cheap; the wrong driver setting is a white
  screen with no error. Identification needs a read-register pass
  (`MCUFRIEND_kbv` on an Uno, or `Read_User_Setup` on the Pico).
- **It is four times the footprint** of the panel it would replace, on a
  handheld.

It is not a bad screen - it is an Uno part. Keep it for an Arduino, or for the
"Uno as a display node" option below, where 13 pins and 5 V are free.

### How fast can these panels actually go?

Measured against the bus, not the CPU - the panel's interface is always the
limit. Full-frame update:

| Panel | Interface | Frame bytes | Full frame | fps ceiling | per pixel |
| --- | --- | --- | --- | --- | --- |
| 1.8" TFT | SPI 32 MHz | 40 960 | **10.2 ms** | 98 | 0.50 us |
| 1.8" TFT | SPI 15 MHz | 40 960 | 21.8 ms | 46 | 1.07 us |
| 1.8" TFT, **both** panels | SPI 32 MHz shared | 40 960 ea | **20.5 ms** | 49 | 1.00 us |
| OLED | I2C 400 kHz | 1 024 | **29.1 ms** | 34 | 3.55 us |
| OLED | I2C 1 MHz | 1 024 | 11.5 ms | 87 | 1.41 us |

**The I2C OLED is the slower screen, not the faster one** - seven times slower
per pixel. It only *feels* quick because a 128x64 mono frame is 1 KB against the
TFT's 40 KB, so there is far less to move.

So is the TFT old? Somewhat: ST7735 write clocks top out around 32 MHz, where a
modern ST7789 module takes 80 MHz. But 10 ms a frame is 100 fps, and the pet
loop runs at 30 - **the firmware is the bottleneck, not the glass.** Two things
follow:

- Updating both panels costs double, because they share one SPI bus.
- Redrawing only what changed (dirty rectangles) is worth far more than any
  clock increase; the current firmware already does this.

A genuinely faster screen would need the S3's parallel LCD interface - see
[architecture.md](architecture.md) section 15 - not a faster SPI clock.

## Easiest build order

Each stage works on its own, so a problem is always isolated to the stage you
just added.

1. **Stage 1 — pet + one screen.** ESP32 (or S3) + 1.8" TFT + 3 buttons.
   `pio run -e esp32s3 -t upload`. Game logic already complete.
2. **Stage 2 — add the HUD.** 0.96" OLED on I²C (2 wires, shared with nothing).
   Address `0x3C`; no code conflict with the SPI screens.
3. **Stage 3 — add input.** Joystick on 2 ADC pins + buttons through one
   I²C expander (see below). Enables mini-games.
4. **Stage 4 — add the dashboard.** ILI9341 on the *same* SPI bus, own `CS`.
5. **Stage 5 (optional) — add the Uno node.** 5 V shields live there, not on
   the S3. See the UART link section.

## Minimum-wire build (S3 Mini)

Six GPIOs drive **both** the 0.96" OLED and the 1.8" TFT, and 13 GPIOs cover
the whole machine including the joystick:

| Function | GPIO | Notes |
| --- | --- | --- |
| OLED SDA | 4 | I²C |
| OLED SCL | 5 | I²C |
| TFT SCK | 12 | |
| TFT MOSI | 11 | |
| TFT CS | 10 | |
| TFT DC (A0) | 9 | |
| *TFT RESET* | — | **tie to EN** (both reset together) |
| *TFT LED* | — | **tie to 3V3** (backlight always on) |
| *TFT MISO* | — | not needed, display is write-only |
| Joystick VRx | 1 | must be an ADC pin |
| Joystick VRy | 2 | must be an ADC pin |
| Buttons A/B/C | 6, 7, 15 | or move to an I²C expander |

Power rails are shared, so the total wire count is 8, not 4+6:

```
3V3 ──┬── OLED VCC
      ├── TFT VCC
      ├── TFT LED
      └── Joystick +5V   ← feed 3.3 V here, never 5 V
GND ──┬── OLED GND
      ├── TFT GND
      └── Joystick GND
```

**Joystick safety:** the KY-023 is usually wired for 5 V. On 3.3 V its outputs
stay inside the S3's ADC range; on 5 V, a full deflection pushes 5 V into a
3.3 V pin. Wire `+5V` to `3V3` and ignore the label.

**The floor is 6 GPIOs**: 2 for I²C, 4 for SPI (SCK, MOSI, CS, DC). Neither bus
can go lower without removing a screen — and if you must, drop the OLED (it is
the only optional one; the TFT can show the same HUD).

If pins still tighten up, move *all* buttons to one MCP23017/PCF8574 on the
I²C bus and the count drops to 9.

### ESP32-S3 SuperMini

The SuperMini is the tightest case: it breaks out roughly 11–14 GPIOs, and
several are already spoken for.

| Pins | Why they are unavailable |
| --- | --- |
| GPIO19 / 20 | native USB (the USB-C connector) |
| GPIO43 / 44 | UART0 / USB-serial |
| GPIO0, 45, 46 | strapping pins / BOOT button |
| GPIO26–37 | flash and PSRAM |

That leaves **GPIO 1–13** (plus 21/47/48 on some revisions, one of which drives
the on-board RGB LED).

| Build | Pins | Fits the SuperMini? |
| --- | --- | --- |
| 6 display + 2 joystick + 1 buzzer | 9 | ✅ comfortable |
| + 3 pet buttons | 12 | ⚠️ only if all 13 are broken out |
| buttons/joystick SW on an MCP23017 | 9 | ✅ comfortable + room to spare |

Suggested assignment (all inside 1–13, axes on ADC1):

| Signal | GPIO |
| --- | --- |
| Joystick VRx / VRy | 1 / 2 |
| Buzzer | 3 |
| OLED SDA / SCL | 4 / 5 |
| TFT DC / CS | 9 / 10 |
| TFT MOSI / SCK | 11 / 12 |

`pio run -e esp32s3_supermini -t upload` targets this board with the correct
4 MB flash and partition layout — the generic `esp32s3` env assumes 8 MB.


## One SPI bus for every SPI screen

Share `SCK` and `MOSI` (and `MISO` only if you use SD); give every device its
own chip select. This is what keeps the wiring small:

| Signal | ESP32 / S3 pin | Shared by |
| --- | --- | --- |
| SCK | 12 | Nokia, 1.8" TFT, ILI9341 |
| MOSI | 11 | Nokia, 1.8" TFT, ILI9341 |
| MISO | 13 | SD card only |
| CS — Nokia | 15 | `CE` |
| CS — 1.8" TFT | 10 | |
| CS — ILI9341 | 14 | |
| DC — Nokia | 16 | |
| DC — 1.8" TFT | 9 | |
| DC — ILI9341 | 21 | |
| RST (all) | 8 | one shared reset line is fine |
| SD_CS | 48 | ILI9341 module only |
| SDA / SCL (OLED) | 4 / 5 | I²C bus |
| Buttons | 6, 7, 17 | or via expander |
| Joystick X / Y | 1 / 2 | ADC1 |
| Buzzer | 18 | |

That is ten SPI/I²C pins for four screens. If your S3 Mini breaks out fewer
pins, drop `MISO` (no SD) and share `RST`.

## Two of the same 1.8" TFT on one Pico

Two identical KMR-1.8 panels cost **one extra GPIO**, not a second set of
wires. SPI is a bus: everything except chip select is shared.

| Signal | Shared by both | Note |
| --- | --- | --- |
| `SCK` | yes | one wire to both headers |
| `SDA` (MOSI) | yes | |
| `A0` (DC) | yes | it is a level, not a select |
| `LED+` / `LED-` | yes | 3V3 / GND, backlights always on |
| `VCC` / `GND` | yes | |
| `RESET` | **careful** | see below |
| `CS` | **no** | one per panel — this is the extra pin |

Proposed map on the Pico (screen work lives there, see
[hardware.md](hardware.md#pico-tft--joystick-two-separate-sheets)):

| Signal | Panel A | Panel B |
| --- | --- | --- |
| `SCK` | `GP18` | `GP18` |
| `SDA` | `GP19` | `GP19` |
| `A0` | `GP16` | `GP16` |
| `RESET` | `GP20` | `GP28` (pin 34) — separate, see the trap below |
| `CS` | `GP17` | `GP21` — free because the backlight moved to 3V3 |
| `LED+` / `LED-` | 3V3 / GND | 3V3 / GND |

Each panel gets its own sheet, same layout as the first one:
[wiring/wiring-pico-tft.svg](wiring/wiring-pico-tft.svg) for A and
[wiring/wiring-pico-tft-b.svg](wiring/wiring-pico-tft-b.svg) for B.

### The shared-reset trap

The driver toggles the reset line while initialising a panel. With both panels
on one reset, initialising the second one resets the first, and the first comes
up as garbage because its registers were wiped.

- **Separate `RESET` pins** is the safe choice: `GP20` for panel A and `GP28`
  for panel B. Both are on the same edge as the other screen pads, so no wire
  has to loop around the board. Pins are not the scarce resource here, and
  re-initialising one panel never disturbs the other.
- **Shared `RESET`** saves one wire: pulse the line once at boot, then give both
  drivers no reset pin (`-1`) so they use a software reset. Any later re-init
  must then be done for both panels together.

### Consequences worth knowing

- **Per-panel rotation is independent** — each driver object keeps its own. A
  stacked pair can have the top panel upside down, or a folding "book" layout.
- **Two full repaints** is 2 x 40 KB. At the 24 MHz SPI default that is about
  13 ms per panel, so ~26 ms for both, roughly 20 fps if everything is redrawn.
  Erasing only what changed, as `pico_screen` already does for its dot, makes
  this irrelevant.
- **RAM** is a non-issue: the panel objects carry no framebuffer. Two 16-bit
  canvases would be 80 KB of the Pico's 264 KB if we ever want one.
- **Both panels are the same model**, so they share one init sequence
  (`INITR_BLACKTAB`). If one turns out to be a `GREENTAB` variant, they will
  disagree about colour and each needs its own init call.

### Layout decision, still open

- **Stacked** (one above the other, DS style): 128x320 portrait, pet on top and
  stats/menu below, narrow case. Favoured for a handheld.
- **Side by side**: 256x160 landscape, needs a wide case.

## Many buttons without many wires

A **PCF8574** (8 inputs) or **MCP23017** (16 inputs, interrupt output) on the
same I²C bus as the OLED turns 8–16 buttons into 2 wires. Read it once per
frame and feed the results to `tama::Button`; the debounce logic already
handles slow/async reads. MCP23017 is the better choice if you want reliable
pull-ups and interrupts; PCF8574 is the cheaper one.

A thumbstick (KY-023) is 2 analog pins + 1 digital button — read the axes with
`analogRead()` mapped to −100..+100 and hand them to `tama::Joystick`.

## Should a second MCU handle input?

| Option | Pins on the S3 | Extra parts | Extra firmware | Level shifting | Verdict |
| --- | --- | --- | --- | --- | --- |
| MCP23017 (16 in) | **0** (I²C) | 1 chip, ~$1 | ~30 lines | none | ✅ best |
| PCF8574 (8 in) | **0** (I²C) | 1 chip, ~$0.7 | ~20 lines | none | ✅ cheap |
| Resistor ladder | **1** (ADC) | resistors | ~20 lines | none | ✅ fewest parts |
| Arduino Uno | 2 (UART) | board $5–10 | second sketch + protocol | divider required | ⚠️ only for 5 V shields |
| Arduino Leonardo | 2 (UART) | board $8–15 | second sketch + protocol | divider required | ❌ no advantage |
| **RP2040 Zero** | **0** (I²C target) | board ~$4 | second firmware (I²C slave) | **none — 3.3 V** | ✅ best if you own one |
| USB gamepad on the S3 | 0 (USB host) | gamepad | TinyUSB host | n/a | 🤔 fun, more code |

Why a second MCU does **not** make buttons easier:

- Every button still needs a wire to *something*; you have only moved the
  wiring, not removed it. The expander moves 16 buttons onto 2 wires.
- Two boards double the failure modes: two firmwares, two power rails, one
  protocol, and any bug needs debugging across the link.
- `tama::Button` takes a `bool` and `nowMs`; it does not care where the value
  came from. GPIO, expander, matrix or UART all plug into the same code with
  no changes.
- The Uno adds 6 ADC channels and 14 digital pins; the MCP23017 adds 16 inputs
  and an interrupt line for a fraction of the board, power and code.

The **Uno earns its place for the 5 V mcufriend shields**, where the problem is
a 13-line 5 V parallel bus, not the number of buttons. That is a real reason;
"more buttons" is not.

The **Leonardo** has native USB HID, which only helps when it talks to a PC as
a keyboard/gamepad. In this design it is a slave to the S3, so it buys nothing
over an Uno — while giving up the Arduino shield ecosystem. If you want a real
gamepad, plug a USB pad into the S3 itself: the S3 has USB host (TinyUSB), so
no second MCU is needed at all.


## No expander? Two options

### 1. Resistor ladder — one ADC pin, zero chips

Each button connects a **different resistor** from the ADC node to GND; the
node is pulled up to 3V3. Pressing a button produces a distinct reading:

```
3V3 ──[ 10k ]──┬──────────────► ADC pin
               ├──[ 1k  ]──┐
               ├──[ 2.2k]──┤
               ├──[ 4.7k]──┤        (one switch per resistor)
               └──[ 10k ]──┘
                          ─┴─ GND
```

Well separated with a 10 k pull-up: 1 k, 2.2 k, 4.7 k, 10 k give four clearly
distinct bands. Calibrate once and `tama::ResistorLadder` does the rest:

```cpp
tama::ResistorLadder ladder;
ladder.setReleasedValue(analogRead(PIN));   // nothing pressed
ladder.calibrate(0, 410);                   // A
ladder.calibrate(1, 1024);                  // B
ladder.calibrate(2, 2048);                  // C
...
const int8_t pressed = ladder.read(analogRead(PIN));  // -1 = none
```

Limits: **one button at a time** (no chords or diagonals), and it shares the
ADC with the joystick — fine for A/B/C/Start, not for a 16-button pad.

### 2. RP2040 Zero — the expander that eats everything

Better than the Uno for this job because it is **3.3 V**: it talks I²C to the
S3 with **no level shifters**, on the same two wires as the OLED, so it costs
**zero extra S3 pins**.

| | RP2040 Zero |
| --- | --- |
| Core | dual Cortex-M0+ @ 133 MHz, 264 KB RAM, 2 MB flash |
| GPIO | ~20 exposed, plus 3× 12-bit ADC and PIO |
| Link | I²C target @ 400 kHz (~40 KB/s) or UART |
| Power | 3.3 V — feed it from the S3's 3V3 pin (~30–50 mA) |

Two useful roles:

- **Input node** — read 20 buttons, both stick axes, rotary encoders; debounce
  locally; expose a 6-byte register map. The S3 polls at 60 Hz:

  ```
  reg 0  sequence
  reg 1  stick X     reg 2  stick Y
  reg 3  buttons LSB reg 4  buttons MSB
  reg 5  flags (pressed-edges)
  ```

- **Display node** — let it own the 1.8" TFT (or the Nokia), render sprites
  locally at 30 fps, and accept state changes at 5–10 Hz. That frees the
  4–6 S3 pins the TFT was using.

Rules of thumb:

- I²C moves **commands, not frames** (~40 KB/s). A 128×160 frame is 41 KB.
- The RP2040 is *slower* than the S3 (133 MHz M0+ vs 240 MHz dual Xtensa):
  give it peripherals, not game logic.
- PlatformIO target (not enabled by default here):

  ```ini
  [env:rp2040_zero]
  platform = raspberrypi
  board = pico                ; 2 MB flash, same as the Zero
  framework = arduino
  board_build.core = earlephilhower
  ```

  Use `board = waveshare_rp2040_zero` if your platform version knows it.



## Sharing drawing code

Every screen above has an **Adafruit GFX** driver (SSD1306, PCD8544, ST7735,
ILI9341), so one renderer written against `Adafruit_GFX&` works on all of them:

```cpp
void drawHud(Adafruit_GFX& gfx, const tama::Pet& pet) {
  gfx.setCursor(0, 0);
  gfx.print(tama::moodName(pet.mood()));
  // bars, numbers … all scaled from gfx.width()/height()
}
```

Colour panels get black/white drawing too, which looks fine and keeps you from
maintaining two code paths. If you later want speed on the TFTs, swap that one
implementation for TFT_eSPI/LovyanGFX and leave the rest alone.

## Power

Backlights are the load, not the panels:

| Screen | Backlight current |
| --- | --- |
| Nokia 5110 | ~10–20 mA (needs a ~100–330 Ω series resistor) |
| 0.96" OLED | ~10–20 mA |
| 1.8" TFT | ~20–40 mA |
| ILI9341 | ~40–80 mA |
| Uno shield | ~100–200 mA |

Three panels plus an Uno can exceed 400 mA. Feed the build from 5 V USB and
use a 3.3 V buck rated ≥1 A, not the dev board's regulator.

## Uno as a display node (optional)

The 5 V mcufriend shields belong on the Uno. The S3 sends semantic commands
over UART and the Uno draws them:

```
S3 → Uno   D1;BAR;FOOD;42        Uno → S3   EV;BTN;A;PRESS
           D1;TXT;0;0;HAPPY                  EV;TOUCH;120;64
           D2;LOG;Fed the pet
```

- Uno TX (5 V) → S3 RX: **1 k/2 k divider** or a 74AHCT125.
- S3 TX (3.3 V) → Uno RX: works in practice (V_IH ≈ 3.0 V); a shifter is safer.
- Uno has 2 KB RAM: no framebuffers, primitives only — which is why the
  protocol carries *meaning*, never pixels.
- With a shield fitted, Uno `D0/D1` stay free for this link, and the shield's
  SD card slot can own the save file.
