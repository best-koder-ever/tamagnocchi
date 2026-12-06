# tamagnocchi 🐣

A pocket-sized Tamagotchi-style virtual pet that runs on an **ESP32** with a 128×64 I²C OLED, three buttons and a piezo buzzer.

> **Status:** working firmware skeleton. The game rules are complete and unit-tested; the hardware layer is a first pass that you can extend with sprites, sound effects and persistence.
>
> **Working with an AI agent?** Point it at [AGENTS.md](AGENTS.md) first — it records the verified hardware facts and the flashing failures we already hit.

## Features

- Four stats: **fullness**, **joy**, **power (energy)** and **HP**
- Stats decay in real time — neglect your pet and it gets sick, then dies
- Three-button care loop: feed, play, sleep, each with audible feedback
- Sleep mode recovers energy while hunger only creeps up
- GAME OVER screen; press any button to hatch a new pet
- Pet rules live in a dependency-free C++ class, so they are unit-tested on your PC
- Reproducible builds with PlatformIO for **ESP32**, **ESP32-S3** and **RP2040 (Pico)**
- Debounced buttons plus an analog-stick input layer, ready for mini-games
- Snake mini-game logic (pure grid simulation, host-tested)
- Optional two-board setup: Pico runs the toy, ESP32-S3 adds Wi-Fi time sync and telemetry — see [docs/dual-board.md](docs/dual-board.md)
- Checksummed binary link between the boards (`PET_STATE` 30 Hz, `IMU` 100 Hz) — see [docs/architecture.md](docs/architecture.md)
- Documented plan for running several screens side by side — see [docs/screens.md](docs/screens.md)

## Hardware

| Part | Notes |
| --- | --- |
| ESP32 devkit (ESP32-WROOM-32) | any 30/38-pin DevKitC clone works |
| SSD1306 OLED, 128×64, I²C | address `0x3C` (the usual default) |
| 3× momentary push buttons | wired to GND, internal pull-ups used |
| Piezo buzzer | passive or active, driven by `tone()` |
| Breadboard + jumper wires | |

### Wiring

| Signal | ESP32 pin |
| --- | --- |
| OLED SDA | GPIO 21 |
| OLED SCL | GPIO 22 |
| OLED VCC / GND | 3V3 / GND |
| Button A — feed | GPIO 32 → GND |
| Button B — play | GPIO 33 → GND |
| Button C — sleep | GPIO 25 → GND |
| Buzzer | GPIO 26 → GND |

See [docs/hardware.md](docs/hardware.md) for an ASCII wiring diagram and pin-change notes.

## Wiring diagrams

Two sheets, one per module, so a mistake can only ever involve one device. Each
wire carries the same number at both ends, and the numbers are the order to fit
them in.

| Sheet | Wires |
| --- | --- |
| [Raspberry Pi Pico pinout, top view, all 40 pins](docs/wiring/wiring-pico-pinout.svg) ([png](docs/wiring/wiring-pico-pinout.png)) | 40 pins |
| [Screen: 1.8" KMR-1.8 TFT to the Pico](docs/wiring/wiring-pico-tft.svg) ([png](docs/wiring/wiring-pico-tft.png)) | 9 |
| [Second screen: TFT B on the same bus](docs/wiring/wiring-pico-tft-b.svg) ([png](docs/wiring/wiring-pico-tft-b.png)) | 9 |
| [Speaker: 8 ohm straight onto the Pico](docs/wiring/wiring-pico-speaker.svg) ([png](docs/wiring/wiring-pico-speaker.png)) | 2 |
| [Speaker through the PAM8403 amplifier](docs/wiring/wiring-pico-pam.svg) ([png](docs/wiring/wiring-pico-pam.png)) | 5 |
| [GP6 filter with your parts: 4k7 + 2.2 nF](docs/wiring/wiring-pico-gp6-filter.svg) ([png](docs/wiring/wiring-pico-gp6-filter.png)) | 2 |
| [Amp quality: the divider and the volume](docs/wiring/wiring-pico-amp-quality.svg) ([png](docs/wiring/wiring-pico-amp-quality.png)) | 4 |
| [Two sources into one speaker: summing into L](docs/wiring/wiring-pico-s3-audio-sum.svg) ([png](docs/wiring/wiring-pico-s3-audio-sum.png)) | 4 |
| [SD card module to the Pico: six wires on SPI1](docs/wiring/wiring-pico-sd-module.svg) ([png](docs/wiring/wiring-pico-sd-module.png)) | 6 |
| [Joystick: KY-023 to the Pico](docs/wiring/wiring-pico-stick.svg) ([png](docs/wiring/wiring-pico-stick.png)) | 5 |
| [OLED to the ESP32-S3 SuperMini](docs/wiring/wiring-oled-s3.svg) ([png](docs/wiring/wiring-oled-s3.png)) | 4 |

GitHub renders the `.svg` files directly. In VS Code, open one and press
`Shift+Ctrl+V`, or open the `.png` if the SVG preview is not installed. The full
pin tables, the module's own silkscreen names and the traps are in
[docs/hardware.md](docs/hardware.md#pico-tft--joystick-two-separate-sheets).

## Displays

The firmware drives a 128×64 SSD1306 OLED. Other screens are planned and mapped
out in [docs/screens.md](docs/screens.md):

| Screen | Role |
| --- | --- |
| 0.96" SSD1306 OLED (128×64, I²C) | status HUD — mood, bars, age |
| 1.8" ST7735 TFT (128×160, SPI) | main pet and animation |
| 2.4"/2.8" ILI9341 TFT (240×320, SPI + SD) | dashboard, menus, saves |
| Nokia 5110 (84×48, PCD8544) | retro 1-bit HUD |
| Uno TFT shields (5 V, parallel) | driven by an Uno node over UART |

## Getting started

You need [PlatformIO](https://platformio.org/) (the VS Code extension, or `pip install platformio` for the CLI).

```bash
git clone https://github.com/best-koder-ever/tamagnocchi.git
cd tamagnocchi

pio run -e esp32dev -t upload    # classic ESP32 devkit
pio run -e esp32s3 -t upload     # ESP32-S3 devkit (8 MB flash)
pio run -e esp32s3_supermini -t upload   # ESP32-S3 SuperMini (4 MB flash)
pio run -e selftest -t upload    # board bring-up: chip info + GPIO2 blink
pio run -e hello_screen -t upload # screen bring-up: I2C scan + hello-world card
pio run -e beep_test -t upload    # audio bring-up: plays every effect on GPIO8
pio run -e buzzer_test -t upload  # passive buzzer: resonance sweep + tunes
pio run -e pico                  # RP2040 Pico — then copy firmware.uf2 to RPI-RP2
pio run -e s3_bridge -t upload   # ESP32-S3 companion: Wi-Fi time + telemetry
pio device monitor               # 115200 baud serial log
```

## Controls

| Button | Action | Effect |
| --- | --- | --- |
| A | Feed | −30 hunger, +5 joy (refused while asleep or full) |
| B | Play | +20 joy, −10 energy, +5 hunger (needs ≥10 energy) |
| C | Sleep / wake | Swaps to sleep mode: +8 energy/min, hunger rises slowly |

## Input & mini-games

`tama::Button` (debounce with clean press/release edges) and `tama::Joystick`
(dead zone + rescale) in [include/input.h](include/input.h) turn raw GPIO/ADC
reads into a single `InputState`, which is all a game needs.

Many buttons on few wires: one PCF8574 (8 inputs) or MCP23017 (16 inputs) on
the I²C bus with the OLED. A thumbstick is 2 ADC pins plus its click button.

`tama::Snake` in [include/snake.h](include/snake.h) is a complete, draw-free
mini-game: grid movement, growth, scoring, wall and self collisions. Rendering
is left to whichever display is attached, so the same game runs on an 84×48
Nokia panel or a 320×240 TFT.

## Game rules

Rates come from `tama::Config` in [include/tamagotchi.h](include/tamagotchi.h) — tweak them to make the pet easier or harder.

| Stat | Awake | Asleep |
| --- | --- | --- |
| Hunger | +4 / min | +2 / min |
| Joy | −3 / min | unchanged |
| Energy | −2.5 / min | +8 / min |

HP drains at 1.5 / min while hunger ≥ 90 or joy ≤ 15, and slowly regenerates while hunger ≤ 50 and joy ≥ 50. At 0 HP your pet dies.

## Tests

The pet rules, input layer and mini-game logic have no Arduino dependencies, so
they build and run natively:

```bash
g++ -std=c++17 -Wall -Wextra -Iinclude src/tamagotchi.cpp test/host/main.cpp -o host_test
./host_test

g++ -std=c++17 -Wall -Wextra -Iinclude src/input.cpp src/snake.cpp test/host/games.cpp -o games_test
./games_test

g++ -std=c++17 -Wall -Wextra -Iinclude src/protocol.cpp test/host/protocol.cpp -o protocol_test
./protocol_test

g++ -std=c++17 -Wall -Wextra -Iinclude test/host/hello_card.cpp -o hello_card_test
./hello_card_test

g++ -std=c++17 -Wall -Wextra -Iinclude src/audio.cpp test/host/audio.cpp -o audio_test
./audio_test
```

The same checks run in CI, alongside a full `pio run` firmware build.

## Project layout

```
include/tamagotchi.h   pure pet rules (no Arduino includes)
include/input.h        debounced buttons + analog stick + resistor ladder
include/snake.h        Snake mini-game rules
include/protocol.h     binary link protocol (frames, CRC, typed payloads)
src/tamagotchi.cpp     pet rule implementation
src/input.cpp          input implementation
src/snake.cpp          Snake implementation
src/protocol.cpp       protocol implementation
src/audio.cpp          sound effects + I2S (ESP32) / stub (RP2040)
src/main.cpp           hardware layer: OLED, buttons, buzzer, telemetry
src/selftest/main.cpp  board bring-up: chip info + GPIO2 blink
src/hello_screen/main.cpp  screen bring-up: I2C scan + hello-world card
src/bridge/main.cpp    S3 companion: Wi-Fi time sync + telemetry sink
test/host/main.cpp     host tests for the pet
test/host/games.cpp    host tests for input + Snake
test/host/protocol.cpp host tests for the binary protocol
test/host/hello_card.cpp  host tests for the bring-up card layout
test/host/audio.cpp    host tests for the audio layer
include/hello_card.h   hello-world card, shared by firmware and host test
include/audio.h        sound effects: clip table, volume, I2S or PWM playback
include/audio_clips.h  generated 8 kHz PCM effects
docs/hardware.md       wiring diagram and build notes
docs/status.md         where the build stands right now
TODO.md                what is next, and what is already done
docs/audio.md          sound: amplifier, formats, flash vs SD card
docs/wiring/wiring-oled-s3.svg  OLED to S3 SuperMini wiring (vector)
docs/wiring/wiring-oled-s3.png  same diagram, 3200x2240 raster
docs/wiring/wiring-pico-tft.svg    TFT to Pico, 8 wires (vector)
docs/wiring/wiring-pico-tft.png    same diagram, raster
docs/wiring/wiring-pico-stick.svg  joystick to Pico, 5 wires (vector)
docs/wiring/wiring-pico-stick.png  same diagram, raster
docs/wiring/wiring-pico-pam.svg    Pico to PAM8403 to one speaker (vector)
docs/wiring/wiring-pico-pam.png    same diagram, raster
docs/wiring/wiring-pico-gp6-filter.svg  GP6 filter with 4k7 + the 222 (vector)
docs/wiring/wiring-pico-amp-quality.svg  divider + volume table for the amp (vector)
docs/wiring/wiring-pico-s3-audio-sum.svg  Pico + S3 summed into the amp's L (vector)
docs/wiring/wiring-pico-s3-audio-sum.png  same diagram, raster
docs/wiring/wiring-pico-pinout.svg  Pico top view, all 40 pins (vector)
docs/wiring/wiring-pico-pinout.png  same diagram, raster
docs/wiring/wiring-pico-sd-module.svg  SD card module to the Pico on SPI1 (vector)
docs/wiring/wiring-pico-sd-module.png  same diagram, raster
docs/wiring/wiring-pico-gp6-filter.png  same diagram, raster
docs/screens.md        multi-display plan and pin map
docs/dual-board.md     Pico + S3 architecture, wiring and protocol
docs/architecture.md   full dual-board plan: workload split, pins, power
docs/case.md           the case: FreeCAD + build123d, and how to generate it
tools/case/enclosure.py  parametric case generator, writes base.stl + lid.stl
```

## Roadmap

- [ ] Animated pet sprites and facial expressions instead of text moods
- [ ] TFT renderer (ST7735 / ILI9341) behind a shared `Adafruit_GFX&` interface
- [ ] Snake on screen + more mini-games (Pong, Simon, reaction)
- [ ] Persist stats in NVS so the pet survives a power cycle
- [ ] Age the pet from an RTC/NTP timestamp instead of uptime
- [ ] Uno display node over UART for the 5 V shields
- [ ] Growth stages and evolution
- [ ] Battery, enclosure and a case design

## License

MIT — see [LICENSE](LICENSE).
