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

## T0 — Desktop: the real code, no board

Two things run here.

**1. Core rules** (`tools/check.sh`, already working). Plain `g++`, under a
second, 115 checks today. Pet rules, shop maths and the save codec are all pure
C++, so they never need a Pico.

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
