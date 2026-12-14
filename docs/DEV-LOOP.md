# The development loop — how not to flash the board for every change

Flashing takes ~10 s and wears the flash a little. Almost nothing we write needs
the real board to be *correct* — it needs the board to be *verified*, which is a
much rarer event. So the loop is layered, cheapest first, and we only walk down
a layer when the one above cannot answer the question.

```
T0  desktop simulator        seconds    no hardware, no emulator
T1  emulated device          ~1 min     Wokwi / rp2040js
T2  real board               ~10 s      picotool / picoprobe
T3  soak + power-loss        24 h       the board, once per milestone
```

The product firmware is `src/product/`. `pico` builds it; every other env builds
the older single-OLED prototype in `src/main.cpp`, which is kept only because the
ESP32 targets still point at that hardware.

## T0 — Desktop: the real code, no board

Two things run here.

**1. Core rules** (`tools/check.sh`, already working). Plain `g++`, under a
second. Pet rules, shop maths, the save codec and the fight are all pure C++, so
they never need a Pico. The same script runs two lints that guard things the
compiler cannot see: every text colour against the panel's contrast floor
(`tools/lint_palette.py`), and every pin in `docs/pins.md` against being claimed
twice (`tools/lint_pins.py` - a pin listed as spare that is already wired is how
the next change breaks the SD card).

**2. The framebuffer simulator.** The graphics layer writes into a plain RAM
buffer and knows nothing about SPI. That means the *actual drawing code* can run
on a PC and dump PNGs:

```
same gfx/canvas.cpp  ->  on Pico: blitted to ST7735
                     ->  on PC:   written to renders/frame_0001.png
```

What this buys: you see exactly what the screens will show, frame by frame,
without a flash cycle — and the PNGs become **golden images** in CI, so an art
or layout change that breaks the look fails the build instead of being noticed
three milestones later.

Paired with a fake HAL (`FakeInput` playing a script, `FakeClock` stepping time,
`MemSD` for storage), the *whole game* is playable on the desktop. Bugs in
menus, economy and minigame logic are found here, not on the bench.

**3. The playable simulator** (`tools/play.sh`, built by `tools/check.sh`). The
real `App` and the real minigames, at the real 30 fps frame step, with the
keyboard as the stick and the panel as ASCII (two pixels per character on a
luminance ramp):

```sh
tools/play.sh                  # play: arrows/WASD, space, 1-8 pick a game, r, q
tools/play.sh --dump cheese    # one frame of one game, as text
tools/play.sh --script cheese "r:60 u:8 r:8"   # drive it, then dump
tools/play.sh --probe          # three player models, see below
tools/play.sh --list
tools/play.sh --review   # how it feels: input latency, dead air, feedback
tools/play.sh --bonus    # the fight's candy machine: six player models, gated
```

This exists because the host tests played the games with a perfect autopilot and
every one of them passed, while a person found that they "didn't seem to work".
An autopilot proves a game is winnable in principle; it cannot tell you whether
it *feels* like anything. `--probe` prints, for every game:

| Column | Model | Use it for |
| --- | --- | --- |
| field pixels moved by a push | the end state after six idle frames versus six frames of pushing | all four non-zero means a push changes the game — **this is the column that would have caught the dead joystick**. A direction can honestly be 0: Cheese Snake refuses to reverse into itself, so `l=0` is correct for a snake heading right |
| `hands` | sees instantly, stick has weight (2-4 frames) | the fairness gate: under 80% of `perfect` means an ordinary hand cannot play it; asserted by `testGamesArePlayableByAHand` |
| `eyes` | as above plus 300 ms of reaction, no anticipation | diagnostic only: this model holds full deflection until it arrives, so it overshoots a steering game for ever where a person eases off. For a reflex game it is the number that matters |
| `perfect` | every frame optimal | the baseline |

`--review` asks the other question: not "does it work" but "is it alive". It
measures how long a push takes to show, what fraction of frames change at all,
the longest still stretch, and how soon the score moves. It is what caught
Whisker Reflex being a dead picture and Simon Squeak sitting still for
three-quarters of its run. The thresholds and the changes they produced are in
[game-feel.md](game-feel.md).

The probe measures after the instruction card clears, because the game is paused
while it is up: measuring before that reports that a push moves nothing.

`--bonus` exists because the fight is an `App` screen and not a `Minigame`, so
neither probe above can see it - the gate was running over eight games with the
newest one unseen. It walks the real app through a won fight to the candy machine
and measures the timing gate with the same hands: `instant` and `2f hand` must
reach the top tier (9 green hits) and leave the cabinet standing, `9f eyes` is
the diagnostic, and three rules are asserted rather than tuned - a press away
from the green earns no sweet, mashing wrecks the cabinet, and a held button is
one punch. It exits non-zero, so `check.sh` gates on it. Measured: 9-11 green
hits for a hand, 1 for 300 ms of reaction (Beat Drop scores 10% on that model
too), 0 hits off the green, wreck on every seed when mashing.

## T1 — Emulated device: the whole rig, no soldering

### Wokwi — the best fit

Verified against the Wokwi Pico documentation:

| Feature | Status | Why it matters to us |
| --- | --- | --- |
| ARM core (single) | simulated | we use one core |
| GPIO | simulated | buttons, chip selects |
| **SPI (master)** | simulated | **both TFTs** |
| PWM | simulated | the PAM8403 audio path |
| ADC | simulated | the joystick axes |
| Watchdog | simulated | our reset path |
| USB CDC serial | supported | `Serial` debug output |
| GDB | supported | breakpoints over the emulator |
| DMA | PIO only | we do not use DMA |

Critically, Wokwi's Pico runs the **Arduino-Pico core** — the same core
`platformio.ini` already selects for `env:pico`. So the firmware we build is the
firmware it runs; there is no second port to maintain.

What to wire in `diagram.json`: one Pico, two SPI displays, two potentiometers
for the joystick, a buzzer, and a microSD card part. A `wokwi.toml` points at
the PlatformIO build output.

**Honest caveat:** ST7735 support should be confirmed when we set it up. Wokwi
definitely has an ILI9341 SPI display part; if ST7735 is missing, ILI9341 is a
near drop-in for *layout* work (the init sequence differs, the plumbing does
not). Verify before relying on it.

### rp2040js — the headless one, for CI

`wokwi/rp2040js` is the library under Wokwi, and it runs standalone:

```bash
npm run start -- --image ./my-pico-project.uf2        # headless
npm run start -- --image x.uf2 --gdb                  # GDB on :3333
npm run start -- --image x.uf2 --expect-text "READY"  # CI assertion, exit code
```

`--expect-text` is the interesting one: it turns "did the firmware boot and
print READY?" into a CI assertion with an exit code. That is a genuine
regression gate for firmware that unit tests cannot reach.

## T2 — The real board, but fast

When only silicon will do, make it quick:

* **`picotool`** — the official tool. `picotool load -x firmware.elf` loads into
  **RAM and runs it**, skipping the flash write entirely. Faster, and no flash
  wear. Use it for the tight iteration loop; write flash only when you need it
  to survive a power cycle.
* **`picoprobe`** (a second Pico as an SWD debugger) + OpenOCD/GDB — real
  breakpoints and live variable inspection without reflashing. The single
  biggest quality-of-life gain when chasing a hardware bug.
* **`pio run -t upload -t monitor`** — one command, no manual steps.
* The **1200-baud touch** already works on this board (it is how the SD tests
  were flashed).

## T3 — The things only reality proves

Once per milestone: the 24-hour soak, the cable-pull tests, brown-out on a bench
supply, and the SD card actually in the socket. No simulator will ever catch
these, and they are exactly the failures that destroy a player's pet.

---

## The scenario suite — testing the whole game, not just the code

`src/tests/autotest` is firmware whose job is to run every scenario the hardware
can judge by itself, then print one machine-readable line per check:

```
TEST <name> PASS|FAIL|MANUAL <detail>
AUTOTEST SUMMARY <n> passed <n> failed <n> manual
```

`tools/hwtest.py` flashes it, reads the serial port and returns an **exit code**,
so "does the device still work?" becomes a command instead of a manual poke.

What it covers today:

| Check | What it proves |
| --- | --- |
| `boot` | runtime sane, and how much RAM is actually free |
| `display_blit` | a full frame on **both** panels, timed (catches a slow bus or a dead CS line) |
| `display_visual` | **MANUAL** — a labelled colour card; a check that needs eyes is never counted as a pass |
| `input_rails` | the joystick reads inside 8..4087, i.e. not a shorted or floating input |
| `audio_tone` | the tone path returns instead of hanging |
| `sd_mount` / `sd_roundtrip` | a real card mounts and a real file round-trips byte-for-byte |
| `save_roundtrip` | the 128-byte save encodes, writes, reads, decodes, **rejects a flipped byte**, and keeps the day's coin takings (so a power cut cannot refund the daily cap) |
| `pet_fuzz` | 3 000 random actions; every stat stays in range (NaN included) and hearts never exceed 5 |
| `sim_days` | three in-game days of care, saving and reloading every 12 h; must still be alive and at least Adult (it reaches Elder, since Adult starts at 48 h and Elder at 54.5 h) |
| `display_geometry` | both panels report the same 128x160 the canvas is, because a landscape rotation silently wraps the bottom of the picture onto the top |
| `display_dirty` | an unchanged frame pushes **0** rows and a two-row change pushes 2, which is what stopped the screens flickering |
| `power_loss` | two real files, the newest torn mid-record as a dying battery would: the older copy must still be chosen, and two torn copies must report *no save* rather than nonsense |
| `game_autoplay` | every minigame played by its own autopilot on the device: each one terminates and scores |
| `sfx_playback` | every effect through the real buzzer: the sequencer terminates, the pin is released, and the time taken matches the tables |
| `app_screens` | the real `app::App` driven through home → menu → game list → game → result on the device, and a real UI frame timed (it costs ~10 ms of drawing; the bus adds ~30 ms) |
| `session_award` | the whole chain on the device: play Cheese Rush to the buzzer, award the score, and see coins in the wallet and joy on the rat |
| `frame_budget` | drawing a frame costs the CPU microseconds, not milliseconds |

One contract that has already cost two flash cycles: `tama::Input` is
**-100..100**, where 100 units is ~90 px/s. Feeding `+-1` moves the rat
0.9 px/s, so a game looks broken when it is not. `test/host/main.cpp` pins both
halves of that (`+-1` scores nothing, full deflection scores).

The MANUAL rule matters: a visual check that silently "passes" is worse than no
check, because it buys false confidence.

### The same scenarios run three ways

The scenario *logic* is deliberately in `core/`, which has no Arduino in it. So
identical scenarios run:

| Where | How | Catches |
| --- | --- | --- |
| **CI (host)** | `test/host/main.cpp` has the fuzz, three-day and neglect scenarios | logic regressions, in under a second |
| **Emulator** | the firmware builds and runs in Wokwi | boot failures, peripheral init |
| **Real board** | `tools/hwtest.py` | wiring, bus speed, card, audio, timing |

A bug found at the lowest level costs seconds; the same bug found on the bench
after three milestones costs an evening.

### Seeing a screen without looking at it

`build/sim` renders the real app — the same `app::App`, `core::Pet` and
`gfx::Canvas` the board runs — after driving it with synthetic joystick frames:

```bash
./build/sim out.ppm            # home
./build/sim out.ppm shop       # home menu shop stats game result
```

The six screens are also golden-image tests (`tools/sim/golden.py`), so a change
that alters what the player sees has to be accepted on purpose.

Two things this caught that a hash cannot:

- **Every lowercase letter was a blank glyph.** The font had uppercase, digits
  and punctuation only; a-z emitted zeros, so most of the interface was invisible
  and the goldens happily hashed empty space. `tools/make_font.py` now refuses to
  emit a missing glyph and `test/host/main.cpp` asserts every printable character
  has one.
- **The joystick rests near 512, not 2048.** Assuming mid-scale made a resting
  stick read as "held hard left", which the app correctly took as "go back", so
  every screen exited the instant it opened. `src/product/main.cpp` now measures
  the rest position at boot.

### When one panel looks wrong and the other does not

The two modules are not necessarily identical, and either can be mounted upside
down. Both are adjustable at runtime from the serial port — `A`/`B` select the
panel, `t` flips it 180°, `[` `]` `{` `}` nudge its image by a pixel, `p` prints
the current values — and the result is saved to `/tama/display.txt`, so a
per-unit quirk is dialled in once and survives every reflash.

All of it is reachable **without a serial monitor**: hold the joystick up while
powering on and the device enters display tuning, showing the test pattern and
taking left/right to pick a panel, up for the next row offset and down to flip it.
Changes are saved immediately and it stops after 45 s idle.

Two faults look similar and need different keys:

- **Inverted** — the whole picture, text included, is upside down. That is a 180°
  rotation: `t`.
- **Wrapped** — the picture is the right way up but the rows are rotated, so the
  bottom of the image (a rat's feet, a mood bar) appears at the top and the top
  appears at the bottom. Text stays legible and in order. That is an
  address-window offset, and it is a whole-module quirk: 128x160 ST7735s come in
  variants that are 80 rows out. `y` walks through the plausible values
  (80, 0, −80, +2, +1, ±160) one press at a time so nobody has to press a key
  eighty times; `[` `]` then nudge a pixel at a time to finish it.

### Driving the device over USB

The product firmware answers single characters, which is how the screens were
verified without a camera: `s` prints one `STATE ...` line (screen, stage, mood,
hearts, coins, day, frame time), and `b` / `u` / `d` / `l` / `r` inject a button
press or a joystick deflection.

---

## Preparing the SD card

The product's card is on the Pico's SPI1. It never appears as a host block
device, so `tools/prepare-sd.sh` cannot reach it without a card reader - and
formatting from the board is better anyway: no `sudo`, reproducible, and it
proves the wiring at the same time.

```bash
pio run -e sdprep -t upload          # or the 1200-baud touch + copy the UF2
python3 - <<'EOF'
import serial, time
ser = serial.Serial('/dev/ttyACM0', 115200, timeout=0.3)
sent = False
while True:
    line = ser.readline().decode('utf-8','replace').rstrip()
    if line:
        print(line, flush=True)
        if not sent and ("Send 'Y'" in line or "still waiting" in line):
            ser.write(b'Y'); ser.flush(); sent = True
    if line.startswith("===") and "done" in line: break
EOF
```

It prints the volume before and after, formats, builds
`/tama/{backup,sprites,levels,music,comics,svg,themes}`, proves each directory can
actually hold a file, and measures throughput. **Destructive** - it waits up to
120 s for a `Y`, re-prompting every 5 s so a serial monitor that connects late
can still answer, and exits without touching the card if it never gets one.

Last real run:

```
before:  FAT32, 4096 B clusters, 7497 MiB total, 7488 MiB free
after:   FAT32, 32768 B clusters, 7497 MiB total, 7488 MiB free
/tama           ok (created)      /tama/levels    ok (created)
/tama/backup    ok (created)      /tama/music     ok (created)
/tama/sprites   ok (created)      /tama/comics    ok (created)
/tama/svg       ok (created)      /tama/themes    ok (created)
throughput: write 1036 kB/s, read 1103 kB/s (32768 B verified, 29683 us each way)
PREPARE PASS 8/8 dirs writable
```

Afterwards, reflash the firmware - `sdprep` is not the product. A newly built
card needs no preparation on later runs: the firmware creates `/tama` itself if
it is missing, which is what `sd_roundtrip` now exercises.

Add `-e sdprep` to `pio run` builds when a change touches the tree layout, the
SD wiring, or the SdFat version.

---

## What to add, in order

| Priority | Tool | Effort | Payoff |
| --- | --- | --- | --- |
| 1 | **Framebuffer simulator** (T0) | small, reuses gfx | see both screens without flashing; golden images for CI |
| 2 | `tools/check.sh` (T0) | **done** | catches logic regressions in <1 s |
| 2b | **Scenario suite + `hwtest.py`** | **done** | flashes once, returns an exit code; MANUAL checks never fake a pass |
| 3 | **Fake HAL** (T0) | small | play the whole game on the desktop |
| 4 | **picotool RAM load** (T2) | trivial | faster, no flash wear |
| 5 | **Wokwi diagram** (T1) | medium | the whole rig, including SPI and audio |
| 6 | **rp2040js in CI** (T1) | medium | boot assertion per push |
| 7 | **picoprobe** (T2) | needs a 2nd Pico | real debugging |

Priority 1 and 3 are ours to build and are the biggest wins, because they run
the *shipping* code rather than a port of it.
