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

## What to add, in order

| Priority | Tool | Effort | Payoff |
| --- | --- | --- | --- |
| 1 | **Framebuffer simulator** (T0) | small, reuses gfx | see both screens without flashing; golden images for CI |
| 2 | `tools/check.sh` (T0) | **done** | catches logic regressions in <1 s |
| 3 | **Fake HAL** (T0) | small | play the whole game on the desktop |
| 4 | **picotool RAM load** (T2) | trivial | faster, no flash wear |
| 5 | **Wokwi diagram** (T1) | medium | the whole rig, including SPI and audio |
| 6 | **rp2040js in CI** (T1) | medium | boot assertion per push |
| 7 | **picoprobe** (T2) | needs a 2nd Pico | real debugging |

Priority 1 and 3 are ours to build and are the biggest wins, because they run
the *shipping* code rather than a port of it.
