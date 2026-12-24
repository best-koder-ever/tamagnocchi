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

![OLED to ESP32-S3 SuperMini wiring](wiring/wiring-oled-s3.svg)

*(Vector source: [wiring/wiring-oled-s3.svg](wiring/wiring-oled-s3.svg) ·
[raster 3200×2240](wiring/wiring-oled-s3.png))*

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
tamagnocchi screen test - 4 wires: VCC->3V3 GND->GND SDA->5 SCL->6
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

## Pico: TFT + joystick (two separate sheets)

The bigger screen (1.8", 128x160 ST7735) and the joystick live on the **Pico**,
not the S3: the Pico has plenty of ADC pins, and the S3's ADC1 is already full
(see the ADC arithmetic note in [AGENTS.md](../AGENTS.md)).

Two sheets, one per module, so a wiring mistake can only ever involve one
device. Numbered badges appear at both ends of every wire, and the numbers are
also the order to fit them in — 1, 2, 3 … down the list.

![TFT to Pico wiring](wiring/wiring-pico-tft.svg)

![Joystick to Pico wiring](wiring/wiring-pico-stick.svg)

On each sheet the module's pins are drawn **level with the Pico pad they go
to**, so every wire is one straight line with no crossings. That means the
order down the module's own header may differ from your module's printed
order — match the **label**, never the position. Both names are printed on the
sheets, so it reads the same whichever way your board is silkscreened.

| Module | Typical printed order |
| --- | --- |
| 1.8" TFT (KMR-1.8) | VCC GND CS RESET A0 SDA SCK LED |
| KY-023 | GND +5V VRx VRy SW — or GND VCC X Y SEL |

If your TFT has **no** `BLK`/`LED` pin, the backlight is hard-wired on: fit
seven wires and leave `GP8`/`GP9` free. `SCK` and `A0` are the two you must not
skip — `SCK` is the clock, `A0` is `DC`.

### The arcade button: the same press as the joystick

![Arcade button to the Pico](wiring/wiring-pico-button.svg)

An arcade button that should do **what the joystick's press does** needs no new
pin and no firmware change: wire it in parallel with the joystick's `SW`, which
is already GP22. Two wires, both to pins the joystick already uses.

| Wire | Switch tab | Pico pin | What it joins |
| --- | --- | --- | --- |
| 1 | `NO` (normally open) | **29** — GP22 | the joystick's `SW` wire, the same node |
| 2 | `COM` (common) | **28** — GND | the GND beside pin 29; any GND pin is the same net (3, 8, 13, 18, 23, 28, 33, 38) |

Why it just works: `pinMode(kJoySw, INPUT_PULLUP)` and `digitalRead(kJoySw) == LOW`
is the whole of the press input. A switch between GP22 and GND pulls the pin low
whichever switch closes; a second wire twisted into the same pin (or soldered to
the joystick's `SW` lead) is the entire modification. Pressing both at once is
still one press. No resistor: the pull-up is inside the Pico. Never run these
wires to 3V3 (pin 36) — the button shorts to ground, and a stray 3V3 wire is how
a button costs a Pico.

- **Cheap 30 mm arcade buttons** have a microswitch with three tabs: `COM`, `NO`,
  `NC`. Use `COM` and `NO`, leave `NC` empty — a wire on `NC` makes the button
  read as pressed all the time. The stamping order differs by switch; read the
  letters, not the positions. A switch has no polarity, so swapping the two
  wires changes nothing.
- **A light inside the button** has its own two tabs and its own LED; this build
  does not drive it. Leave them unconnected.
- **Check it without guessing:** send `j` over serial and press the button —
  each line prints `sw=1` while it is held and `sw=0` when released, for either
  the arcade button or the joystick press.
- **A separate button** (a different function later) needs a free header pin:
  GP0–GP5, GP10 or GP11 (pins 1, 2, 4–7, 14, 15). GP23–GP25 are not on the
  40-pin header, so they were never options.

### The panel in use: KMR-1.8

The 1.8" module is marked **`KMR 1.8 SPI`** on its PCB. That is the very common
128x160 ST7735 board, and it renames four signals and drops one:

The sheet is drawn with your board's own labels, with the other naming beside
them, so either silkscreen matches:

| KMR-1.8 silk | Also printed as | Pico pad | Pin number |
| --- | --- | --- | --- |
| `GND` | | `GND` | 38 |
| `VCC` | `3V3` | `3V3` | 36 |
| `LED` | `LED+`, `BLK`, `BLED` | `3V3` | 36 |
| `LED-` | only on some boards | `GND` | 38 |
| `RESET` | `RES`, `RST` | `GP20` | 26 |
| `SDA` | `MOSI`, `DIN` | `GP19` | 25 |
| `SCK` | `SCL`, `CLK` | `GP18` | 24 |
| `CS` | `SS` | `GP17` | 22 |
| `A0` | `DC`, `RS` | `GP16` | 21 |

The backlight is the `LED` wire and nothing else on most of these boards: the
LED anode comes out on the pin, the cathode is already tied to the module's own
`GND` through a resistor on the PCB. Some boards do break the cathode out as a
second pin, `LED-`; count the pads on your own module before wiring anything
below. Either way the backlight is **always on** as it ships, because `LED` goes
to `3V3/36`. There is no MISO, because a display only receives.

**Do not move that wire straight to a GPIO without measuring first.** An RP2040
pad tops out at 12 mA of drive, and a 1.8" white backlight normally wants more.
The exact figure is on the board, not in this file: see
[the backlight section](#the-backlight-is-on-3v3-which-is-why-it-is-too-bright).

`SCK` and `A0` are the two that must never be left floating: `SCK` is the
clock, and `A0` tells the panel whether the next byte is a command or pixel
data. The board has **no regulator and no level shifter**, so 5 V on `VCC` or
on any signal pin damages it — everything runs at 3.3 V.

#### If you want to dim the backlight

Three routes. Pick by how much soldering you want, and measure before the
second one - the number is what decides it.

| Route | Needs, per panel | Gets you |
| --- | --- | --- |
| Leave it on `3V3` | nothing | full glare, always |
| Series resistor | one resistor | a fixed, dimmer setting - no firmware involved |
| Transistor switch | one transistor, two resistors | the software brightness slider |

**Measure first.** This is the only number that decides anything:

```
   3V3/36 ---o  (unplug this end)
                \
                 \  multimeter, DC mA range, in series
                  \
   3V3/36 ---o----+---- module `LED`
```

Plug in, let the panel strike, read mA. Both panels lit. Nothing else needs to
be running. The figure is the whole backlight current for one panel.

- **Under 12 mA** - a pad can source it. Move `LED` from `3V3` to `GP8` (panel
  A) and `GP9` (panel B). The firmware already PWMs both at 20 kHz. No other
  part, no other change.
- **Over 12 mA** - a pad cannot. Use a resistor or a transistor. Driving the
  pin anyway does not just dim the LED, it drags the pad voltage down and puts
  an out-of-spec current through `IOVDD`; two panels make it twice as bad.

##### Route 2 - one resistor, fixed dimming

Cheapest fix, and it needs nothing from the firmware. In series with the `LED`
wire, between `3V3` and the module pin:

```
   3V3/36 ---[ R ]---- module `LED`
```

The module's own resistor is sized for 3.3 V, so the headroom is small - a
white LED drops about 3.0 V of it - and that makes the external value sensitive:
`22` to `47` ohms is the whole useful range, and even `10` ohms is visible.
Anything in 1/4 W is fine (it dissipates tens of milliwatts).

To land on the right value without arithmetic: fit a **100 ohm trimmer** in
series, turn it until the panel looks right in a dim room, then measure the
trimmer and replace it with the nearest fixed resistor. Expect somewhere around
`15`-`33` ohms. Below roughly 2 mA a backlight gets uneven - you will see the
LEDs, not a flat sheet - so stop well before "off".

This route leaves the brightness slider dead, and the calibration screen says so.

##### Route 3 - a transistor, software dimming

The GPIO then drives the base or gate and carries no LED current. Which switch
depends on how many backlight pads the module has.

**If the module has a separate `LED-`** (count the pads): low-side NPN, the
usual arrangement, and the firmware's existing PWM works unchanged - HIGH is on.

```
   LED- ---- NPN collector
              NPN emitter ---- GND
              NPN base ----[ 1k ]---- GP8 (panel A) / GP9 (panel B)
   LED+ ---- 3V3
```

Any small NPN: 2N3904, BC337, or an N-MOSFET like 2N7000, which then wants a
100k from gate to GND so it cannot float on at power-up.

**If `LED` is the only pad** (the common KMR-1.8, cathode already grounded
inside): the switch has to sit in the high side, and a P-channel part needs an
inverter in front of it, because a PNP with its emitter on `3V3` can never be
turned on by a 3.3 V base.

```
                 3V3 --- PMOS source
                          PMOS drain ---- module `LED`
                          PMOS gate ----+----[ 10k ]---- 3V3   (off by default)
                                        |
                                   NPN collector
                                   NPN emitter ---- GND
                                   NPN base ----[ 1k ]---- GP8
```

`AO3401` (PMOS) and any small NPN. Two inversions is still one inversion: GPIO
**LOW** turns the backlight **on**, so the PWM duty has to be inverted in
firmware. That is a two-line change in `hal::backlight` - say so if you build
this variant, because as committed it drives the pin non-inverting.

### Complete pin table

| Signal | Also printed as | Pico pad | Pin number | Notes |
| --- | --- | --- | --- | --- |
| TFT `VCC` | `3V3`, `VDD` | `3V3` | 36 | never 5 V |
| TFT `GND` | | `GND` | 38 | |
| TFT `SCL` | **`SCK`**, `CLK` | `GP18` | 24 | SPI0 clock — required |
| TFT `SDA` | **`MOSI`**, `DIN` | `GP19` | 25 | SPI0 TX |
| TFT `CS` | `SS`, `CSX` | `GP17` | 22 | chip select |
| TFT `DC` | **`A0`**, `RS` | `GP16` | 21 | command / data — required |
| TFT `RES` | **`RST`**, `RESET` | `GP20` | 26 | may be tied to 3V3 |
| TFT `LED` | **`LED+`**, **`BLK`**, `BLED` | `3V3` | 36 | backlight anode — always on as shipped |
| TFT `LED-` | | `GND` | 38 | backlight cathode; already grounded inside on boards with one `LED` pad |
| Stick `GND` | | `GND` | 38 | third wire on this pad |
| Stick `+5V` | `VCC` | `3V3` | 36 | label says 5 V, wire it to 3V3 |
| Stick `VRx` | `X` | `GP26` | 31 | ADC0 |
| Stick `VRy` | `Y` | `GP27` | 32 | ADC1 |
| Stick `SW` | `SEL`, `BTN` | `GP22` | 29 | `INPUT_PULLUP`, LOW when pressed |

`3V3` (pin 36) and `GND` (pin 38) end up with three wires each on the screen
sheet alone — `VCC` + `LED+` on 36, `GND` + `LED-` on 38 — and the stick adds a
fourth. A breadboard rail fed from those two pads is much tidier than stacking
dupont leads.

### The picture flickers, then the screen goes black but stays lit

Two separate bugs, both in the draw loop of the first test build:

- **Flicker:** it called `fillScreen(BLACK)` and redrew the whole frame at
  30 fps, so every frame showed the clear. The frame is now drawn once and only
  the dot's own 16x16 square is erased and redrawn.
- **Black but lit:** `Serial.printf` blocks when nothing is reading the port and
  the USB buffer fills. The loop stalled just after a full-screen clear, so the
  panel was left black with the backlight still on. Every print is now guarded
  by `Serial.availableForWrite()`, so a missing monitor can never freeze the
  display.

Both only matter when the board runs without a serial monitor attached, which
is exactly how it will be used in the final toy.

### If the screen stays black and the stick reads near zero

Both at once almost always means **the 3V3 rail is not live**. The Pico has
three pads that look alike at the end of the right-hand row:

| Pad, counting from the USB end | Name | Behaviour |
| --- | --- | --- |
| 3rd | `GND` (38) | 0 V |
| 4th | `3V3_EN` (37) | input with a 100 k pull-up — **powers nothing** |
| 5th | `3V3` (36) | the 3.3 V output, this is the one |

A panel wired to `3V3_EN` stays dark, and a 10 k pot wired to it puts its
wipers at roughly 0.3 V, so both axes read 100-450 instead of ~2048.

The firmware tells you which case you are in — the pull-up/pull-down probe
around each axis distinguishes a missing pot from a dead supply:

```
[wiring] VRx low 251 high 444 swing 193  -> a pot is attached, its supply is dead
[wiring] VRx low   3 high 4092 swing 4089 -> FLOATING, no pot on that pad at all
[wiring] VRx low 2031 high 2062 swing 31  -> connected and centred
```

More than ~3000 counts of swing means the pin follows the internal pull and
nothing is attached. Under ~900 with a low reading means the pot is there but
its supply end has no 3.3 V.

**Every one of those numbers is 12-bit, and 12-bit is not the default.** The
RP2040 core starts at 10 bits, so `analogRead()` returns 0..1023 and a centred
stick reads 512, not 2048. This cost a whole evening: the diagnostic builds
called `analogReadResolution(12)` and the product did not, so the product
divided a 10-bit reading by a 12-bit full scale and turned a full push into 28
of the 100 units the app needs - under its 55 deadzone. The stick looked dead
while the button, being a plain digital input, kept working.

The product now sets the resolution in `calibrateStick()` and maps through
`hal::stickAxis`, and the state line says which width it is using:

```
stick centre x=2060 y=2064 (12-bit adc) button=0
```

Send `j` over serial to watch the stick for two seconds: it prints the raw
counts and what the app would see, which is the difference between "the stick is
broken" and "the stick is fine and the scale is wrong".

### Which way up the stick is

A KY-023 is two pots on a square board, so how the module sits in the case
decides which pot is horizontal and which way each one counts. Ours is mounted
a quarter turn anticlockwise, and the board says what that did to the axes:

| Push | Pot that moves | Counts |
| --- | --- | --- |
| up (away from you) | `VRx` - GP26, the module's X pot | up |
| right | `VRy` - GP27, the module's Y pot | right |

So the module's X pot is the screen's up and its Y pot the screen's right. That
turn is applied once, in `hal::turnStick` ([include/hal/stick.h](../include/hal/stick.h)),
and the product says which turn it is in one line:

```cpp
constexpr tama::hal::StickTurn kStickTurn = tama::hal::StickTurn::Ccw90;
```

One trap, measured twice: in the module's own frame **the Y pot counts down** -
it reads lower when the stick is pushed away (the bench note under "Screen test"
that made the `pico_screen` firmware set `kInvertY`). A plain rotation of the
quarter turn therefore came out with the vertical axis right and the horizontal
one mirrored ("up and down is good but left and right is opposite"); the
reference frame is flipped first, so Ccw90 is `(x, y) -> (y, x)` and not
`(-y, x)`. That also means the product's vertical axis is no longer inverted the
way the old build was.

`None`, `Ccw90`, `Half` and `Cw90` are the four ways up and
`testStickIsTurnedWithTheCase` pins the measured one down; if the stick ever
feels wrong in a new case, that constant is the only thing to change. The serial
watch prints both frames - the pots as the module reads them, and the pair the
app is given after the turn:

```
  raw x=4063 y=2046 -> pots x=100 y=0 screen x=0 y=100 sw=0
stick centre x=2060 y=2064 span x=2047 y=2047 (adc 12-bit)
```

That is the quickest way to tell a swapped axis from an inverted one: push the
stick up and `screen y` should be the number that goes positive.

### Is the board even powered?

The firmware answers that from its own ADC — GPIO29 is `VSYS` through a 3:1
divider, so the log shows the real input voltage:

```
[power] VSYS reads 1998 counts = 4823 mV, so the board is powered
```

~4800 mV is normal from a USB port. If that line appears, the Pico is alive no
matter what a multimeter says.

**When the meter reads 0 V on `3V3`:** probe **pin 36 against pin 38**. Both are
on the right-hand row, counting from the USB end: 3rd is `GND`, 4th is
`3V3_EN`, 5th is `3V3`. Probing `3V3` against `3V3_EN` gives a difference, not
3.3 V, and probing two `GND` pads gives 0 V by definition. On a castellated
board the pads are also on both faces — if the probe tip sits between two pads
it touches neither.

**No meter at all?** `GP15` (physical pin 20) is driven to a steady 3.3 V by
`pico_screen`. Move the stick's `+5V` wire onto pin 20: if the axes then swing
across 0-4095, the pots and wiper wires are good and the only fault left is the
`3V3` feed.

## Speaker straight onto the Pico (no amplifier)

The best sound the Pico can make with nothing but a speaker. Two GPIOs of the
same PWM slice drive the coil in **anti-phase**: one goes up while the other
goes down, so the speaker sees 6.6 V peak-to-peak instead of 3.3 V and, more
importantly, **0 V DC** - which is why no blocking capacitor is needed.

![Speaker to Pico wiring](wiring/wiring-pico-speaker.svg)

| Speaker leg | Pico pad | Pin number | Series resistor |
| --- | --- | --- | --- |
| `+` | `GP6` | 9 | 100 ohm |
| `-` | `GP7` | 10 | 100 ohm |

`GP6`/`GP7` are slice 3 channels A and B, so they can be driven inverted in
hardware. The resistors are not optional: an 8 ohm coil across a 3.3 V pin
would try to draw 400 mA, and an RP2040 pad sources about 12 mA. With 100 ohm
per leg each pin stays near 15 mA and you get modest but clean volume.

**Do not put the amplifier's `4k7` + `222` filter in this path.** It belongs on
the single-ended input of an amp, where the load is ~20 k and 4k7 costs 2 dB.
Against an 8 ohm coil the same resistor is a 55 dB loss, and the `222` connected
to ground on one leg would unbalance the bridge and put DC through the coil -
exactly what the anti-phase pair exists to prevent. A filter never makes a pin
louder; only a gain stage does.

### A buzzer on GP7 (the piezo from the S3, no amplifier)

![Buzzer on GP7](wiring/wiring-pico-buzzer.svg)

The passive piezo that used to be on the S3 needs no amplifier and no new timer:
**GP7 is the other channel of the speaker's own PWM slice**, so one DMA write
carries both duties - with one extra register write per sample and nothing else.
The two halves are *different mixes*: effects and game notes go to the buzzer,
the music player goes to the speaker (see "Who plays what" in [audio.md](audio.md)).

| Buzzer leg | Pico pad | Pin number |
| --- | --- | --- |
| either one | **GP7** | 10 |
| the other | **GND** | 8 (the pad directly above pin 10) |

- **No resistor, no transistor.** A piezo is a capacitor, not a coil: a GPIO
  drives it directly and the current is a few milliamps. (An 8 ohm *speaker*
  still needs the 100 ohm legs above - do not confuse the two.)
- **Passive only.** If putting it on `3V3` makes it beep on its own it has its
  own oscillator (an *active* buzzer): that one wants a plain on/off pin, not
  this audio pin, and on GP7 it only clicks. The S3 one was passive.
- **No polarity to get wrong** - swap the two legs and nothing changes. A module
  with three pins (`VCC`/`GND`/`I/O`) uses `I/O` as the signal leg.
- **What it plays.** A split by voice, not a copy of the speaker: one-shot
  effects (and a mini-game's own beep, e.g. Simon Squeak's four pitches) go to
  the buzzer, songs stay on the speaker. The piezo has no amplifier behind it,
  so it gets its own trim, `kBuzzerTrimPercent` in `core/mixer.h` - at 12.7x the
  mix it is at its rail (a full-volume effect peaks at 30 800 of 32 767), and the
  speaker's trim sits at 30 % for the opposite reason. Both are set by ear over
  serial: `w`/`W` the speaker +-5 %, `k`/`K` the buzzer +-40 %, `v` prints both.
  Serial `e` cycles the effects' route (buzzer -> buzzer + speaker -> speaker)
  to try it out; the music always stays on the speaker. Loudness is still the
  master volume: `+` / `-` over serial, 35 at boot - start quiet, and note that
  the buzzer has almost no headroom above 35.
- **Check it:** the boot log says `audio: outputs speaker=GP6 buzzer=GP7 (same
  slice); effects -> buzzer, 'e' cycles`. On the board the on-board suite reads
  both halves of the compare register for each route (`audio_engine ...
  buzzer=1 both=133122/133351 buzzer_only=0/145375 speaker_only=151131/0`):
  routed "buzzer" the speaker's half never leaves the centre duty.

Why the pin: GP6/GP7 are slice 3 channels A/B, and GP7 has been free since the
amplifier took over GP6 alone. Any other free pin would need a second timer and
a second DMA channel for a second copy of the mixer; this one is free.

### The pops, and what actually removes them

The click at the start and end of playback is a **DC step**, not a filter
problem. Four things in `src/tests/pico_audio` deal with it:

- **Anti-phase drive** cancels the DC offset, so there is no charge to dump into
  the coil when playback starts.
- **Idle at 50 % duty** (`2048` of `4095`) on both pins means the differential
  is 0 V whenever audio is not playing.
- **20 ms gain ramps** in and out, so the first and last samples are not a step.
  The fade-out ramps the **last sample written**, not mid-scale: an earlier
  version jumped to mid-scale the moment playback stopped, which is a step of
  up to 93 counts out of 512 and is heard as a click on every stop. If you only
  remember one thing about pops: a ramp has to start from where the signal
  actually is.
- **Rounding, not truncation.** `scaled >> shift` always rounds down, biasing
  every sample by half a step - a small DC offset plus crossover distortion at
  low levels. Adding half a step before the shift and clamping at both ends
  removes it.
- **The PWM is never switched off mid-signal** - it stays running at mid-scale.
  Disabling the slice is the usual cause of the "pop people chase with a
  capacitor".

A coupling capacitor is the workaround for a *single-ended* drive. With
anti-phase drive it is solving a problem that no longer exists.

### It is quiet - here is exactly why

A pin sources ~12 mA. Through 100 ohm per leg the pair delivers about **4 mW**
into an 8 ohm coil, while a conversation-level speaker needs around **100 mW**
and a small 1 W speaker needs 2.83 V RMS for its rating. The speaker is not the
weak part; the pin is.

| Series resistor | Peak current per pin | Into an 8 ohm coil | Verdict |
| --- | --- | --- | --- |
| 100 ohm (current) | 32 mA | 4 mW | already ~3x over the pad spec |
| 47 ohm | 65 mA | 17 mW | 4x louder, well outside spec |
| 33 ohm | 89 mA | 32 mW | not advisable |
| 22 ohm | 127 mA | 64 mW | will damage the pad |

So the resistor cannot be the fix. What can be:

- **Software, already done:** the track is soft-clipped and normalised to full
  scale, worth +6 dB (RMS -15 to -9 dBFS). There is nothing left in software -
  the samples already swing the full 12-bit range.
- **An amplifier**, which is the real answer. A PAM8403 gives about +20 dB and
  drives a 1 W speaker to its rating.

### Playing a track from flash

`data/music.wav` is 20 s of original 22.05 kHz 16-bit mono chip music, generated
by [tools/make_chip.py](../tools/make_chip.py) - four voices (16th-note
arpeggios, pulse lead with vibrato, triangle bass, noise percussion) over an
Am-F-C-G loop. [tools/make_music.py](../tools/make_music.py) still makes the
earlier 10 s tune if you want something calmer. `board_build.embed_files` is
ESP32-only and silently does nothing here, so
[tools/embed_wav.py](../tools/embed_wav.py) objcopies the file into `.rodata`
(flash) and appends it to the link line - 861 KB, and the whole image lands at
44 % of the Pico's 2 MB, so there is room for about double this track.

```
pio run -e pico_audio -t upload        # bare pin, full scale
pio run -e pico_audio_amp -t upload    # through an amplifier, 12 %
pio device monitor -b 115200
```

Both play the same track, and both say what they are doing: `[vol] N % of full
scale` at boot, then a status line per second that ends in
`drive +/-N of 2048`. **2047 is full scale, 245 is 12 %.** That number is the
quickest way to know which build is on the board - the boot banner usually
scrolls past before the USB host attaches, the status line does not. `pico_audio` is for the anti-phase
pair on GP6/GP7; `pico_audio_amp` is for anything with gain after it, because
24 dB of gain turns a full-scale signal into 40 V peak-to-peak worth of demand
on a 5 V rail - all clipping, heard as buzz.

It plays once on boot; the stick button replays or stops it. Expect about 74 dB
of range from 12-bit PWM at a 32 kHz carrier - the ESP32's 8-bit PWM is around
50 dB - but do not expect it to be loud on the bare pin. At 12 % the range is
about 22 dB lower, which is the price of not clipping.

### It sounds like garbage through the amplifier

Two faults produce the same complaint - harsh, buzzy, "high tones, no music" -
and they are told apart in about a minute.

**1. The carrier is reaching the amp.** Do the arithmetic before blaming the
parts, because correct parts are not enough on their own. The PWM output is a
3.3 V square whatever the volume setting, so its fundamental at the carrier
frequency is **2.1 V peak** - *louder than full-scale audio at 1.65 V peak*. A
`4k7` + `222` filter is 15.4 kHz, which takes only:

| carrier | filter loss | carrier left | audio at 12 % | music vs carrier |
| --- | --- | --- | --- | --- |
| 32 kHz (12-bit PWM) | -7 dB | 0.91 V | 0.20 V | **-13 dB, buried** |
| 130 kHz (10-bit) | -19 dB | 0.25 V | 0.20 V | -2 dB, still losing |
| 130 kHz, audio at 100 % | -19 dB | 0.25 V | 1.65 V | **+16 dB, music wins** |

So two things have to be true at once: a carrier well above the filter corner,
**and** the samples near full scale rather than turned down in software. The way
to have both is a shunt after the `4k7`, which sets the level in hardware so the
software can stay near full scale:

```
GP6 ----[ 4k7 ]----+----[ 1uF ]---- L
                   |
              [ 222 ]  [ 1k2 ]
                   |      |
                  GND --- GND       <- 4.9:1, and the 222 still filters
```

`4k7` over `1k2` is **4.9 : 1**, which lands full-scale audio right at the amp's
bridge swing; `1k` gives 5.7 : 1 and 1 dB more headroom, either is fine.

`pio run -e pico_audio_amp_div -t upload` is that build. It is set to **30 %** of
full scale, a comfortable listening level; 88 % is close to the ceiling before
the peaks touch the rails, and the percentage is one flag in `platformio.ini` -
`-DAUDIO_VOLUME_PERCENT`. Use `pico_audio_amp` (12 %, no shunt) only while the
shunt is not fitted.

**The same resistor is the cure for hiss.** Ten-bit PWM has 62 dB of range, but
turning the *samples* down to 12 % throws 18 dB of that away: the music sits
only ~44 dB above the quantisation noise, which is audible as a steady hiss on a
3 W speaker. The divider does not change the noise, it puts the music back up
where it belongs - 88 % of full scale instead of 12 % - so the hiss drops by
about 17 dB without touching a component value. If hiss remains *between*
tracks, when the duty is at mid-scale and no audio is playing, then it is not
quantisation: it is the carrier or the amp, and the next lever is a second `222`
in parallel (halving the corner to 7.7 kHz) to push the carrier down another
6 dB.

Sheet: [wiring-pico-amp-quality.svg](wiring/wiring-pico-amp-quality.svg)
([png](wiring/wiring-pico-amp-quality.png)) - the divider drawn out, the
carrier-versus-music table for each build, and the volume table with the status
line reading that proves which one is running.

A missing filter, a `221` where the `222` belongs (220 pF: no filtering at all),
or the capacitor on the **GP6 side** of the resistor still give the same
symptom, so check those first.

**2. The amp is clipping.** A full-scale 3.3 V signal into 24 dB of gain wants
40 V peak-to-peak; the amp has 5 V. The output becomes a square, which is
harmonics - again "high tones". This is what happens when the signal goes in
without the divider, or with the software volume still at 100 %.

Isolate it like this:

1. Unplug the wire into the amp's `L` and listen. It should be near-silent. If
   it is still noisy with nothing on the input, the fault is the amp or the
   supply, not the signal.
2. Reconnect and flash `pio run -e pico_audio_amp -t upload` (12 % of full
   scale). Music becomes clean and recognisable: it was clipping. Still harsh
   and buzzy: the carrier is getting through, so check the capacitor before
   anything else.
3. With the power off and the meter: the resistor should read 4.4-5.0k, and the
   capacitor should be marked `222`. The `222` goes from the node **after** the
   resistor to GND, not on the Pico side of it.
4. If the module has its own volume pot, turn it to half and start again - a pot
   at full with an overdriven input only amplifies the mess.

Do not chase this with the speaker connected to `GND`: a `3 W` speaker across
`L+` and `L-` is the only correct wiring, and one terminal on ground turns the
symptom into heat.

### Screen test

```
pio run -e pico_screen -t upload
pio device monitor -b 115200
```

On boot the panel flashes red, green, blue, white, then draws a frame with a
dot that follows the stick.

**Rotation is not fixed yet:** pressing the stick button cycles 0 → 1 → 2 → 3,
and the console prints the size for each (`[screen] rotation 1: 160x128`). Pick
the one you want on the device, then bake it in by changing the `rotation = 0;`
initialiser in [src/pico_screen/main.cpp](../src/pico_screen/main.cpp).

The Y axis is inverted in `readStick()` (`kInvertY = true`) because this stick
reads lower when pushed away; flip that constant if the next stick behaves the
opposite way. Over
serial you get ten lines a second:

```
VRx=2048 VRy=2046 SW=0  x=   0 y=   0     <- centred
VRx=4095 VRy=2047 SW=0  x= 100 y=   0     <- pushed right
VRx= 197 VRy= 113 SW=0  x=-100 y=-100     <- nothing wired: floating pin
```

A dead-zone of +-250 counts keeps the dot still when you let go. If the colour
test is not red/green/blue/white in that order, change `INITR_BLACKTAB` in
[src/pico_screen/main.cpp](../src/pico_screen/main.cpp) to `INITR_GREENTAB`.

## Speaker through the PAM8403

The amplifier is the answer to the volume problem above: about **+20 dB** over
driving the pin on its own, which is roughly the difference between "I can hear
something" and "that is a toy with sound".

Sheet: [wiring-pico-pam.svg](wiring/wiring-pico-pam.svg) ([png](wiring/wiring-pico-pam.png)).

Only the working channel is wired. The right side of the board is the speaker
pair (`L+`/`L-`, sometimes `OUT+`/`OUT-`).

| Step | Connection |
| --- | --- |
| 5 V | Pico `VBUS` (pin 40) to `VCC` |
| Ground | Pico `GND` (pin 38) to `GND` - power pad or input pad, same net |
| Signal | GP6 (pin 9) to `L`, through the filter below |
| Speaker | across `L+` and `L-`, and nowhere else |

The signal needs a **low-pass and a divider**, not just a wire: the module has
24 dB of gain, so a full-swing 3.3 V square would clip hard, and the 62.5 kHz
PWM carrier must not reach the amp.

```
GP6 ---- [ 1k ] ----+---- [ 10k ] ---- LIN
                    |           |
                 [ 10n ]     [ 2.2k ]
                    |           |
                   GND         GND
```

`1k` + `10n` is a ~16 kHz single-pole filter; `10k` + `2.2k` divides by 5.5.
Only one pin of the anti-phase pair is used now - GP7 becomes free.

### The fewest parts that work

Sheet, magnified: [wiring-pico-gp6-filter.svg](wiring/wiring-pico-gp6-filter.svg)
([png](wiring/wiring-pico-gp6-filter.png)) - the two parts drawn with the values
from the parts box (`4k7` and the `222`), a resistor table, the cap markings,
and the pin next door that gives the short ground return.

Two parts is the floor, and it has to be one of each - a resistor alone does not
filter, a capacitor alone does not either.

| Build | Parts | Result |
| --- | --- | --- |
| GP6 straight to `L`, software at ~10 % | 0 | makes sound, but the 32 kHz carrier enters a 24 dB amp at full amplitude: more current, a warm chip, a little hiss |
| `4k7` + `222`, software at ~10 % | 2 | carrier removed, no clipping - only the digital headroom is lost |
| `1k` + `10n` + `10k` + `2.2k` | 4 | carrier removed and the whole software range usable |

**The filter is not an amplifier.** Putting the speaker on the filter node instead
of on the amp's input puts `4k7` in series with 8 ohm - about 55 dB of loss -
and the pin can only source ~12 mA either way. Without an amplifier the best
this board can do is the anti-phase pair in `pico_audio` (GP6 + GP7, 100 ohm per
leg), roughly 4 mW.

**Software cannot replace the capacitor.** Volume scales the *audio* - the duty
modulation - but the PWM output stays a 3.3 V square at 32 kHz whatever the
setting. The carrier is not in the samples, so no sample scaling touches it; it
has to be filtered out before the gain stage.

**Software can replace the divider.** At about 9-10 % the 3.3 V swing becomes
0.33 V, which is what the 1/5.5 pad delivers. The cost is resolution: 410 of
4096 steps left, roughly 52 dB of SNR instead of 74 - a faint hiss, not a fault.

Value tolerance is wide - any pair with R x C near 1.6e-5 s works. `1k`/`10n`,
`2k2`/`4n7` and `4k7`/`2n2` are equivalent; `22n` is a touch dull. Keep the
series resistor at `1k` or more, or the module's own input capacitor turns into
a high-pass that thins the bass.

### Decoding the marking

Ceramic discs print picofarads: two significant digits, then the number of
zeros. `103` is 10 followed by three zeros - 10 000 pF, or 10 nF. A trailing `K`
is the tolerance (+-10 %), `J` is +-5 %.

One digit is a factor of ten, which is easy to misread: `221` is 220 pF while
`222` is 2.2 nF.

| Marking | Value | For this filter |
| --- | --- | --- |
| `47` | 47 pF | too small - would need ~300 kOhm |
| `221` | 220 pF | too small |
| `471` | 470 pF | too small |
| `222` | 2.2 nF | **use this one**, with a `4k7` resistor |
| `105K` | 1 uF +-10 % | the series DC-blocking cap, not the filter |

With a smaller capacitor the resistor goes **up**, not down: `4k7` with `222`
gives the same ~15 kHz corner as `1k` with `10n`, and a better bass corner into
the module's input capacitor. `3k3` (22 kHz) is the weak end of usable, `10k`
(7 kHz) the dull end. If you only have `222` but several of them, four in
parallel make `8n8`, which pairs with `1k8`.

The `105K` is the other useful disc, but **not** as the filter - `1 uF` would
need a 16 ohm resistor to reach 15 kHz. Put it in series between the filter node
and `L`: with the amp's ~20 k input the high-pass lands near 10 Hz, and the
PWM's DC offset never reaches the input pin, which is what causes the click when
the amp powers up.

### Decoding a resistor

Four bands: digit, digit, multiplier, then tolerance. `yellow violet red gold`
is 4, 7, x100, 5 % - 4k7.

Colour order: black 0, brown 1, red 2, orange 3, yellow 4, green 5, blue 6,
violet 7, grey 8, white 9.

| Bands | Value |
| --- | --- |
| brown black brown | 100 ohm |
| brown black red | 1k |
| red red red | 2k2 |
| orange orange red | 3k3 |
| yellow violet red | 4k7 |
| green blue red | 5k6 |
| blue grey red | 6k8 |
| brown black orange | 10k |

A meter beats an eye: the multiplier band on a 4k7 is **red**, and a red band in
dim light reads as brown or blue. If in doubt, measure - 4k7 should read
between 4.4k and 5.0k.

### The input header: `L` / `GND` / `R`

Two layouts exist and they are wired the same way:

| Board prints | Meaning |
| --- | --- |
| `VCC GND L R` (one 4-pin header) | power and both inputs on one edge |
| `L GND R` (3 pins) plus a separate `VCC`/`GND` | the input is a stereo line connector |

**Two different grounds, two opposite rules.** Mixing them up is what kills
these boards:

| Pin | Is it ground? | Rule |
| --- | --- | --- |
| Input `GND` (the middle pin) | **yes** - the signal reference | **connect it.** It is the same net as the power `GND`, so the wire from the Pico already reaches it |
| Input `L` | no - it is the signal | the filtered audio goes here |
| Output `L+` / `L-` | **neither** - both are driven | **never to ground.** Only a speaker, across the pair |

So: the input ground must be grounded (it usually already is, through the power
ground), and the output must not be. "Do not ground it" applies to the speaker
terminals only.

**And that ground must be the Pico's ground** - not a separate one. The amp is
powered from `VBUS`, so its ground is the Pico's ground by construction, and the
input `GND` pin is the same copper node. One ground, shared. A single-ended
input with no shared reference does not have a return path, and what you hear is
hum and carrier - which is the failure that looks like a wiring mistake but is
really a missing reference.

Either way the middle input pin is **one shared signal ground for both
channels**, not a ground per channel. `L` is single-ended and references that
one pin.

A single ground wire from the Pico closes the loop because that pin is the same
node as the board's power ground. `L` does not need a *separate* ground of its
own - not because ground is forbidden there, but because it is already present.
Two things worth knowing:

- **Short ground = clean sound.** If the ground run from the Pico is more than a
  few centimetres, bring a second wire from the Pico's `GND` (pin 38) straight
  to the input `GND` pad. The amp draws current in pulses, and sharing that
  return with the signal reference is what turns a quiet amp into a buzzing one.
- **`R` stays empty**, along with the `R` speaker terminal. On a board with only
  `L GND R` and no `LIN`/`RIN` labels, `L` is the input the drawing calls `LIN`.

### It got hot: stop and measure

A PAM8403 with nothing on its outputs and no signal draws about **15 mA** and
stays barely warm. Heat means current is going somewhere it should not, and the
cause is usually outside the chip:

1. **The speaker must sit across `L+` and `L-` and touch nothing else.** One
   speaker terminal on GND shorts half of a bridged output - the amp fights
   itself and heats within seconds. This is the usual way these boards die.
2. **Power on the power pads.** `VCC`/`GND` are on the opposite edge from
   `L+`/`L-`. 5 V into an output pad does the same thing.
3. **Look for a solder bridge** between neighbouring pads - especially on a
   board you just soldered. A bridge from `VCC` to `GND`, or from an output to
   ground, explains all of it.

Then measure with the power **off**:

| Between | Healthy | Fault |
| --- | --- | --- |
| `VCC` and `GND` | rises as the caps charge, then tens of kOhm or open | a few ohm, or 0 |
| each output and `GND` | high, no continuity | near 0 |
| `L+` and `L-` | high | near 0 |
| the speaker on its own | 4-8 ohm | 0: shorted wire |

Then put the meter in series with the supply, nothing playing. The expected
numbers are small enough that the range matters: use the **mA range**, not the
10 A one, which resolves only 10 mA steps.

### Expected current at 5 V

| State | Current |
| --- | --- |
| `VCC` and `GND` only, no signal, no speaker | **10-25 mA** |
| speaker connected, still silent | the same, maybe 30 mA |
| quiet playback | 30-60 mA |
| loud playback into 8 ohm | 200-400 mA peaks, 100-200 mA average |
| **over 100 mA while silent** | a fault, not a load |

A power LED on the module adds 2-5 mA of that, so anything in the low twenties
is normal. What matters is the shape: a healthy board settles and stays put. A
fault climbs, or sits at 50 mA and up and gets warm.

**Give the supply a current limit of about 200 mA for the first power-up.** Then
a faulty board cannot cook itself - the supply folds back instead, and you see
it as the voltage sagging below 5 V.

Over 100 mA while silent is a short, internal or external.

A chip that has survived an output short often loses a stage - a blown output
MOSFET reads as a near-short from `VCC` to `GND`, and then it heats with nothing
connected at all. That is not fixable from outside: replace the module, it is a
cheap part.

**A bench supply hides this.** Cool on a separate supply and hot on VBUS does
not prove the board is fine - the bench supply may have been current-limiting,
or the fault is in the wiring added since.

**An unused dead channel is only harmless if it is OPEN.** Measure the dead side
with the power off - `R+` against `R-`, and each against `VCC` and `GND`:

- **Open** (high resistance, both probe polarities): the failed stage draws
  nothing. The good channel still works, so work around it.
- **Shorted** (continuity, or a steady low ohm value the same both ways): the
  blown devices bridge the supply through that stage. It draws current with
  nothing connected at all, heats within seconds, and "I am not using that
  channel" does not save you. Replace the module.

A continuity beeper only speaks below roughly 30-50 ohm, so it is a screen, not
a measurement - confirm with the ohm range, in both polarities. Across `VCC` and
`GND` a healthy board reads open, or a value that climbs as the decoupling
capacitors charge; a blown one reads low and steady.

Before fitting a load, confirm which side is alive: power the module with 5 V
only and measure each output against GND. A healthy channel idles both outputs
near **2.5 V**; ~0 V or ~5 V on one output is the dead side. Never connect a
speaker terminal to GND and never tie `L`/`R` together - that is what kills a
channel, because the outputs are bridged.

### Switching the music off: a mechanical on/off for the amp

Sheet: [wiring-pico-amp-switch.svg](wiring/wiring-pico-amp-switch.svg)
([png](wiring/wiring-pico-amp-switch.png)) - the switch on the Pico, the two ways
to wire it and the one that breaks the toy.

**The trap first.** A switch in the USB 5 V - or in any wire between the power
source and pin 40 - is a power switch for the *whole toy*: both screens go dark
and the Pico boots again when it closes. That is what happened when it was first
tried. The Pico is powered from the USB cable (here, a power bank); its 5 V
arrives at the USB socket and never goes through the switch.

**Option A - switch the amp's 5 V branch.** Works with **any plain 2-tag on/off
switch** (SPST): on joins the wire, off leaves it open, and open is fine here
because an amp with no 5 V is simply dead. The one switched wire is
`pin 40 (VBUS) -> switch -> PAM8403 VCC`. Pin 40 itself stays live: it is a tap
on the board's own 5 V node, not the feed. Pin 38 `GND` goes straight to the
amp's `GND`, never through the switch; `GP6 -> filter -> L` and the speaker are
unchanged. Open = the amp has no power: music and hiss stop, the Pico keeps
running (the pet never notices). One small pop when it closes is the amp's own
bias coming up, not the firmware.

**Option B - mute the signal instead, switch no power at all.** The switch goes
on the **filter node** - the junction after the 4k7 where the 222, the 1k2 and
the 1 uF meet - and **never on the amp's `L` pin itself**. The PAM8403 datasheet
says the input coupling capacitor charges to a quiescent DC of **1/2 VDD** (2.5 V
on a 5 V rail): short that pin to ground and the amp is driven into one rail,
with DC through the speaker - a hot module and possibly a dead channel. The node
on the source side of the 1 uF is the one to ground: the cap then has nothing to
pass and the pin keeps its 2.5 V.

With a **3-tag changeover (SPDT, on-on)** switch: centre on the filter node, one
throw from the 4k7 (the signal, as now), the other throw to `GND`. OFF shorts the
node to ground, so the hiss that lives on the input cannot pass; the amp stays
powered (15 mA idle), so there is no inrush, no pop from the supply and nothing
that can trip a power bank. One cost the 5 V switch does not have: shorting the
node changes the DC across the 1 uF by about 0.34 V (the node was at
1.65 * 1.2/5.9 = 0.34 V), which the amp's 24 dB turns into a clipped step for
one `CI x RI` = 1 uF x 20 kOhm time constant - about 20 ms. A soft low thump
each way, not a click.

A **2-tag switch** does the same mute: wire it from the filter node to `GND`.
Closed = silent, open = music - but the "on" position is the silence, so the
labels read backwards on the switch.

And the chip has a proper one: the PAM8403's **`MUTE` pin (5)** is an active-low
output disable with an internal pull-up ("quick disable ... without a volume
fade"), and pin 12 is `SHDN`, a full shutdown. If the module brings either pad
out, a switch from it to `GND` is the cleanest mute - no thump, no DC games.
Most of the cheap boards only break out `VCC`, `GND`, `L`, `R`, `L+`, `L-`, so
check the board before designing around it.

**If it still restarts when the switch closes**, it is the inrush: the amp's
bulk capacitor (100 uF, 470 uF on some boards) charges like a short off the same
5 V. Put **2.2 ohm, 1/2 W in series with `VCC`, after the switch** - the inrush
peak drops to ~2.3 A and the amp still gets 4.1 V at 400 mA peaks (it runs down
to 2.5 V). Or use option B.

Two power-bank notes. The output of a bank can latch off on the inrush and needs
a replug or its button pressed. And a bank cuts its output on a light load after
a while: leave the amp off for two minutes, and if the pet dies that is the
bank's auto-off, not the wiring.

Never switch the speaker wires: `L+` and `L-` are both driven (bridged), neither
is ground.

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

### Every pin measures ~0.06 V, but the board is clearly running

0.06 V is what a meter reads on a floating node. If the firmware still prints
`[power] VSYS ... 4823 mV` and the onboard LED blinks, the chip is fine and the
probe is not reaching the same copper the chip is driving. In order of
likelihood:

| Observation | Cause | Fix |
| --- | --- | --- |
| 3.3 V at the bare pad, 0.06 V at the soldered pin | cold joint on that header pin | reflow with flux: ~330 °C, 2-3 s, shiny cone |
| 0.06 V at both pad and pin | probe tip in the gap between castellated pads, or meter/lead fault | touch the pad metal; test the meter on a 1.5 V cell |
| 0.06 V everywhere, LED dark | no power at all | check USB cable and VSYS |

`pico_screen` gives two checks that need no meter: the **onboard LED on GP25
blinks twice a second**, and **GP15 (physical pin 20) is driven to a steady
3.3 V**. Measuring GP15 against GND separates a bad joint (0.06 V at the pin,
3.3 V at the pad) from a bad meter (0.06 V at both).

A cold joint on a power pin also explains a dead screen *and* joystick axes
stuck near zero at the same time, because the modules are fed from that pin
while the Pico itself runs from USB.

### Verify a board before wiring anything

```bash
pio run -e selftest -t upload
```

Prints chip model, revision, cores, clock, flash and heap sizes over USB at
115200 baud, then prints `hello tamagnocchi #N` every 500 ms while toggling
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
hello tamagnocchi #110  up=56210 ms
hello tamagnocchi #111  up=56710 ms
```

## The Pico's USB dies with the main loop, taking the 1200-baud reset with it

Confirmed on the bench (RP2040, arduino-pico core, while chasing the SD socket):

- In this core **every** USB service call is `tud_task()`, and it is only reached
  from inside `Serial` methods (`cores/rp2040/SerialUSB.cpp:92-193` and
  `USB.cpp:424`). There is no separate USB interrupt doing the work.
- So a main loop blocked inside a library call stops answering USB **control**
  requests, not just data. Diagnosis is misleading: `lsusb` still shows
  `2e8a:000a`, `/dev/ttyACM0` still opens, and `tcgetattr` still succeeds, so
  the board looks alive. But `tcsetattr`, and even the `TIOCMBIS` that raises
  DTR, hang instead of failing, and not one byte ever arrives.
- The part that costs an evening: the **1200-baud touch cannot fire**, because
  `checkSerialReset()` is called from `tud_cdc_line_coding_cb` and
  `tud_cdc_line_state_cb` - i.e. from inside `tud_task()`. A sketch that hangs
  is therefore unrecoverable in software. Only BOOTSEL + replug brings it back,
  and it will hang again on the next power-up until it is reflashed.
- What hung it here: `SD.begin()` against a TFT socket whose wiring was not yet
  known.

Three rules follow, and they apply to every hardware test in this repo:

1. **Probe before trusting a library.** Ask the device a question whose reply is
   bounded - for an SD card, a hand-written `CMD0` polled for at most 16 bytes -
   and only call the library once the device has answered.
2. **Arm the watchdog** with `rp2040.wdt_begin(ms)` and feed it from the loop, so
   a hang reboots the board instead of stranding it.
3. **Print and `Serial.flush()` before every call that might block.** The last
   line on the terminal is then the last thing that actually ran.

One more trap that cost a run: text printed *before* the host opens the port
sits in the CDC FIFO, and bulk-IN transfers are only scheduled once something
reads. A sketch that prints its banner and then blocks shows nothing at all -
not even the banner - so the log looks like the firmware never started. Wait for
`Serial.dtr()` (which goes up when the host opens the port) before the first
print of any test.

`tools/flash-and-watch.sh [env]` does the whole round trip: it waits for the
bootloader drive, copies the UF2, then opens the port, raises DTR and sends a
newline to release the keypress gate that the SD test starts behind.

## The SD socket on the 1.8" TFT module

Measured on the bench with `src/tests/sd_test` (wiring MISO GP12, CS GP13,
SCK GP14, MOSI GP15 on SPI1). Three cards were tried, and the socket answered
all of them, so the wiring is right - but it is not yet reliable.

What was read off a card:

- 8 GB SDHC, **7,861,174,272 bytes, 15,353,856 sectors**, card type 3. Three
  partitions: type `0x0C` FAT32 at LBA 2048 (3.0 GB), type `0x07` exFAT/NTFS at
  LBA 6305792 (3.3 GB), type `0x83` Linux at LBA 13256704 (1 GB). That is a
  Raspberry Pi card image, which is why it looked like a strange format.
  The FAT32 partition mounted and listed its root directory.
- A 256 MB SDSC card with FAT16 and 16 KB clusters, MBR at LBA 0, partition at
  **LBA 101** whose boot sector reads `EB 00 90 "MSWIN4.1"` and whose FAT starts
  `F8 FF FF FF`. It mounted and listed `.wav` and `.AFM`/`.BFM`/`.BHM`/`.BHS`
  sample banks.

### Why it is not reliable yet

Block reads fail intermittently:

| Symptom | Meaning |
|---|---|
| `sdError 0x19` | `SD_CARD_ERROR_READ_TOKEN`, the `0xFE` data token never arrived |
| `sdError 0x0C` with data `0x04` | `SD_CARD_ERROR_CMD18`, and `0x04` is R1 **illegal command** |
| `sdError 0x0C` with data `0x40` | a mangled response byte |

CMD0, CMD9 (CSD) and CMD10 (CID) succeed, so the card is alive and in SPI mode;
it is the longer transfers that break, and R1 "illegal command" means the
*command bytes themselves* arrived corrupted. That is a signal-integrity
problem on the socket's wiring, and it varies between power cycles: the same
build mounted the FAT32 partition on one run and failed every read on the next.

### Tried, and ruled out: single-block reads (CMD17)

With `ENABLE_DEDICATED_SPI` on - the default - `SdSpiCard::readSector()` does not
issue CMD17 at all; it forwards to `readSectors(..., 1)`, which uses CMD18. So
the obvious theory was "the card hates CMD18, force single-block". Building with
`-DENABLE_DEDICATED_SPI=0` switches that path to CMD17, and the card refused it
identically: `sdError 0x0B` (CMD17) with the same R1 `0x04`, illegal command, on
every one of 100 reads.

That is worth remembering, because it rules out the command itself: the card
accepts CMD0, CMD9 and CMD10 and refuses whichever read command it is sent. The
build flag was reverted since it changed nothing except making reads slower.

### Tried, and ruled out: re-initialising the card on failure

If the card were merely latched mid-transfer, running CMD0/ACMD41 again would
recover it. The test now re-runs the whole `cardBegin` after a read fails and
retries. It does not help: `cardBegin` succeeds every time - it reads the CSD
and CID, so the card is answering - and the very next CMD18 still comes back
R1 `0x04`. Nine attempts per sector, every sector, two passes.

### Confirmed: it is a cold power cycle

Cold start, same card, same wiring, same firmware:

```
stress: 100 reads of LBA 2048, 0 failed (0 retries and 0 card re-inits used)
mounted. volume FAT type 32, cluster 4096 bytes, 785664 clusters
wrote 64 KiB in 3133 ms, read back in 1580 ms, verified 65536 bytes
PASS - the card is readable and writable
```

28 of 28 sweep reads and 100 of 100 stress reads passed with no retries, the
volume mounted on the first attempt, and the directory listed (it is a 3D printer
card: `CE3E3V2_3DBenchy.gcode` and friends). Measured throughput at the ~490 kHz
floor is **39.7 kB/s read, 20.9 kB/s write** - comfortably more than the 8 kB/s
that 8 kHz 8-bit audio needs.

That 39.7 kB/s is **not a driver ceiling** - it is arithmetic. The bus was
deliberately pinned to its slowest setting (~490 kHz), and 490 kHz / 8 bits is
~61 kB/s of theoretical payload, of which 39.7 kB/s (65%) was achieved. The
same card at a normal 12 MHz measured **1036 kB/s write, 1103 kB/s read** from
the `sdprep` sketch, i.e. ~73% of the 1.5 MB/s the bus allows. The earlier
suspicion in the plan that 39.7 kB/s indicated a driver bug was wrong: the clock
was the whole explanation. At 1.1 MB/s a 4 kB sprite atlas loads in 4 ms and a
5 kB chiptune in 5 ms, so neither has to be streamed.

### Why the SPI clock is 12 MHz and not faster

The panels sit on jumper wires, and at the ~21 MHz the library picks by default
the picture tears and shakes. `hal::display::kSpiHz` is therefore 12 MHz, which
measures **31.8 ms per full panel**. That would be too slow to redraw every
frame, so the driver tracks a checksum per row and pushes only the rows that
changed: an unchanged frame pushes nothing, and a typical animated frame costs
13.8 ms instead of 40.5 ms. If the wiring ever moves to a PCB, raising the clock
is a one-line change.

### What actually costs the frame (measured, not estimated)

The assumption above - that the bus is the budget - was measured and it is
wrong for this build. Timing each panel write and the drawing separately, with
`SPLIT` on the serial console:

| Screen | draw | panel A | panel B | tick | frame |
| --- | --- | --- | --- | --- | --- |
| home | 10.5 ms | 2.7 ms | 2.1 ms | 0.07 ms | 15.0 ms |
| fight, before | 26.3 ms | 4.8 ms | 2.1 ms | 0.13 ms | 41 ms |

**Drawing is two thirds of the frame, not the bus.** The bus is also not free in
small pieces: an address window costs about **1.1 ms before a single pixel goes
out**, so a panel written in two runs pays 2.2 ms for nothing. The fight was
paying that twice a frame on panel A and once on panel B.

The fight's 26 ms of drawing was mostly panel B, which changes about once a
second - the clock, the health numbers, the meter - but was being drawn thirty
times a second. `Fight::hudSignature()` now decides whether panel B would come
out identical, and `App::drawMain` skips it if so. That one change took the fight
from **41 ms to 21 ms** and the governor from level 3 (10 fps) back toward
level 0 (30 fps). `testTheHudSkipIsInvisible` compares a skipped panel against a
full redraw, frame by frame, and caught the one thing the signature missed - the
hint line, which changes on its own schedule in the first seconds of a round.

Two follow-ups were found and the first is done:

1. **Every hit redrew both portraits**, because the expression is the joke. That
   redraw frame landed at about 29 ms, right on the governor's 30 ms comfort
   threshold, so mashing the button kept nudging the ladder down. Both portraits
   are now cached (50x52, 5.2 kB each, 10 kB of the 106 kB of spare RAM) and
   blitted when the mood has not changed. Measured: thirty seconds of mashing
   now takes the governor to level 1 instead of level 3, and it is back to
   level 0 within twenty seconds.
2. **`limb()` was 28% of the fight's drawing, and is now most of the way
   fixed.** It stamped an outlined disc every pixel along the limb - 42
   rasterised ellipses for a 20 px arm - when a capsule only needs discs spaced
   by their radius. Done that way: host timings 20.7 -> 15.8 us for a portrait
   and 10.3 -> 9.2 us for her arena sprite, and `draw` on the board during play
   13 -> 10.8 ms. A capsule drawn as one scan of its bounding box would go
   further, but that is a rasteriser rewrite, which is worth doing with eyes on
   the panel rather than blind.

What is left after that is the fixed cost of an address window: panel A sends
about two runs a frame and pays ~2.2 ms for the privilege. Contiguous changed
rows are already merged into one run; merging runs separated by a *few* unchanged
rows would trade 0.2 ms a row for 1.1 ms a window, so it only pays for gaps of
five rows or fewer. Not done - it is about 1 ms of a 33 ms budget, and it makes
`presentChanged` harder to reason about than that is worth.

After formatting from the board (`pio run -e sdprep`) the volume reports
**FAT32, 32 KiB clusters, 7497 MiB total, 7488 MiB free**. SdFat chose 32 KiB
clusters for a volume this size; that is 8x more than the 4 KiB the card shipped
with, which wastes up to 32 KiB per file. Harmless for a few hundred sprites
(<=10 MB of 7.5 GB) but worth revisiting if the content tree ever grows to
thousands of small files.

So the socket, the four wires and the cards are all fine. What breaks is only
this: **after an RP2040 reset without a power cycle, the card answers CMD0, CSD
and CID but refuses CMD17 and CMD18 with R1 `0x04`.** Every real power-on is a
cold start, so for the device itself this is not a problem - it only bites during
development, when a reflash restarts the MCU while the card stays powered. Add a
power cycle (or a MOSFET on the socket's VCC that the firmware can toggle) if
that becomes annoying.

### The earlier correlation

The two runs that worked both happened **within seconds of the card being
physically plugged in**. Every run after that, driven only by an MCU reset,
failed identically. A reset of the RP2040 does not power-cycle the card; a
replug does. So the next thing to test is a cold start: unplug the Pico, plug it
back in, and watch the first run.

### The clock is not the knob to reach for

The RP2040's SPI prescaler is 8 bits, so with the 125 MHz peripheral clock the
**slowest possible SCK is 125/255 ~ 490 kHz**. Requesting 400 kHz, 100 kHz or
50 kHz all produce the same ~490 kHz bus - verified by the identical results at
all three settings. An earlier claim in this file's history that "100 kHz fixed
it" was wrong; the difference was the card reseating, not the clock.

### What to try on the bench

1. Reseat the card and look at the socket contacts - the modules are cheap and
   the springs are the usual culprit.
2. A **10 kOhm pull-up from MISO to 3V3**. The line has read LOW with an
   internal pull-up on some power-ups, which it should never do with a card
   inserted and idle.
3. **100 nF across the socket's VCC and GND**, right at the socket.
4. Confirm the socket's VCC pad is on **3V3, not 5 V**.
5. Keep SCK, MOSI and MISO short, and run a ground return alongside SCK.

## The AI-Thinker ESP32-CAM (a spare board, not part of the pet)

An original AI-Thinker ESP32-CAM, confirmed by the silkscreen. Worth writing
down because it is the only thing on the bench that can *see*, and the Pico
never will.

|  |  |
| --- | --- |
| Chip | ESP32 (ESP32-D0WDQ6), dual-core Xtensa LX6, 240 MHz |
| Memory | 520 KB SRAM, **no PSRAM**; 4 MB SPI flash |
| Radio | Wi-Fi 802.11 b/g/n 2.4 GHz, Bluetooth 4.2 (BR/EDR + BLE) |
| Camera | OV2640, 2 MP, hardware **JPEG** - no encoding needed at either end |
| Storage | microSD socket, 1-bit SD mode (its own driver, unrelated to ours) |
| Power | 5 V in, ~180-310 mA with camera and Wi-Fi bursts |
| USB | **none** - needs a USB-TTL adapter; IO0 to GND plus a power cycle to flash |

### Why it can only ever be a satellite

The camera and the SD socket between them take almost every pin:

- camera: 0, 5, 18, 19, 21, 22, 23, 25, 26, 27, 32, 34, 35, 36, 39
- SD: 2, 4, 12, 13, 14, 15
- lights: flash LED on 4, red LED on 33
- **left for the user: 1 (TX), 3 (RX), 16**

Three pins, and two of them are the UART. So it cannot share the Pico's SPI
buses; it talks over a serial line and sends conclusions, not pictures.

### Four wires to the Pico

Use UART1 on GP8/GP9 so GP4/GP5 stay free for the OLED's I2C. Both boards are
3.3 V logic, so the data lines are direct - no level shifter.

```
        Pico                     AI-Thinker ESP32-CAM
        ----                     --------------------
        GP8  (UART1 TX)  ------> GPIO3  (RX)
        GP9  (UART1 RX)  <------ GPIO1  (TX)
        VBUS (5 V)       ------> 5V
        GND              ------> GND
                                  [100 uF across 5V and GND, at the board]
```

Do **not** power it from the Pico's `3V3` pin. The camera plus a Wi-Fi transmit
burst pulls about 310 mA, and sagging that rail is the classic ESP32-CAM failure:
boot loops, or JPEGs with torn bottoms.

### What it is for: feeding the pet with tags

The one job the Pico cannot do. The camera recognises a QR code or an AprilTag
and sends a single short line at 115200 baud:

```
TAG:apple       the pet is fed an apple
TAG:ball        the pet plays
TAG:            nothing in view
```

One line per event, no acknowledgement: if the Pico misses one, the next frame
repeats it. The Pico needs no parser beyond splitting on `:` and newline, and
the pet keeps running even if the camera board is unplugged.

## The backlight is on 3V3, which is why it is too bright

Both modules come with their `LED` pin tied to 3V3. Nothing can turn it down, so
the panel runs at full glare, the light bleeds out of the sides of the light
guide, and there is no "off" - which a pet toy wants at night.

The fix is in the pin table above: [measure the LED current](#if-you-want-to-dim-the-backlight),
then pick a series resistor for a fixed dim or a transistor for the software
slider. Two panels, so two of whatever you pick.

**What it buys, and what it does not.** The bleed and the glare scale with LED
current, so halving the current halves both - that part is straightforward. The
viewing angle is a property of the liquid crystal, so it does not change at all.
What changes is how bad a bad angle looks: a TN panel leaks its backlight through
the crystal off-axis, and the less light there is to leak, the darker "black"
stays when you tilt it. The measured contrast ratio is identical; what improves
is the absolute amount of stray light, which is what your eye adapts to in a dim
room. So dim it for the glare, and expect the angle to stay annoying.

Firmware side, already done: `hal::backlight` drives **GP8 (panel A)** and
**GP9 (panel B)** with PWM at 20 kHz (above hearing, because a dimmed LED can
buzz), maps level 0-100 to duty with a square curve so the slider feels even
rather than "bright, bright, bright, dim", and persists the level in
`/tama/display.txt`. Controls:

- **hold the action button while plugging in** -> the calibration screen
- stick up / down -> brightness (in 5 % steps)
- or from serial: `P` calibration, `<` / `>` brightness

There is no gamma control: a straight-ramp test table, 38 counts away from the
tuned curve, changed nothing either, so this clone ignores the gamma registers.
The calibration screen stays, because it is how you judge the angle, the
backlight and how badly mid-tones die. See [research.md](research.md).

Until a wire moves, brightness does nothing: the LED is still on 3V3, and the
firmware is writing to a pin nobody is listening to. The calibration screen
prints `pwm gp8 gp9` so you know which pad the wire is meant to land on.

## The viewing angle is what a TN panel is

These are TN panels, not IPS. Expect a narrow cone: roughly 45 degrees from
above, under 20 from below, and colour inversion at the extremes. Nothing in
software fixes that - the gamma registers were tried and are ignored by this
clone, and the mid-grey range is compressed hard enough that a 38-count shift is
invisible. That is why the UI is white and saturated accents only.

What helps, in order of how much:

1. **Look at the calibration screen** (hold the button at power-on). The four
   white corner markers are the test: if they wash out or invert, the panel is
   being viewed from the wrong side.
2. **Try the other rotation.** `t` over serial cycles 0 and 2, which is 180
   degrees. On a TN panel the good cone is not symmetric top-to-bottom, so one
   orientation is always better than the other for how the toy is held.
3. **Turn the brightness down.** Bleed and wash-out both scale with how hard the
   LED is driven, so the one-wire fix above improves the viewing angle
   *perceptually* as well as the glare.
4. **Keep the UI high-contrast.** The interface is already dark-background,
   bright-foreground, which degrades last as the angle worsens.
