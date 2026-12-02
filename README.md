# tamagnochi 🐣

A pocket-sized Tamagotchi-style virtual pet that runs on an **ESP32** with a 128×64 I²C OLED, three buttons and a piezo buzzer.

> **Status:** working firmware skeleton. The game rules are complete and unit-tested; the hardware layer is a first pass that you can extend with sprites, sound effects and persistence.

## Features

- Four stats: **fullness**, **joy**, **power (energy)** and **HP**
- Stats decay in real time — neglect your pet and it gets sick, then dies
- Three-button care loop: feed, play, sleep, each with audible feedback
- Sleep mode recovers energy while hunger only creeps up
- GAME OVER screen; press any button to hatch a new pet
- Pet rules live in a dependency-free C++ class, so they are unit-tested on your PC
- Reproducible builds with PlatformIO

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

## Getting started

You need [PlatformIO](https://platformio.org/) (the VS Code extension, or `pip install platformio` for the CLI).

```bash
git clone https://github.com/best-koder-ever/tamagnochi.git
cd tamagnochi

pio run -t upload      # compile + flash
pio device monitor     # 115200 baud serial log
```

## Controls

| Button | Action | Effect |
| --- | --- | --- |
| A | Feed | −30 hunger, +5 joy (refused while asleep or full) |
| B | Play | +20 joy, −10 energy, +5 hunger (needs ≥10 energy) |
| C | Sleep / wake | Swaps to sleep mode: +8 energy/min, hunger rises slowly |

## Game rules

Rates come from `tama::Config` in [include/tamagotchi.h](include/tamagotchi.h) — tweak them to make the pet easier or harder.

| Stat | Awake | Asleep |
| --- | --- | --- |
| Hunger | +4 / min | +2 / min |
| Joy | −3 / min | unchanged |
| Energy | −2.5 / min | +8 / min |

HP drains at 1.5 / min while hunger ≥ 90 or joy ≤ 15, and slowly regenerates while hunger ≤ 50 and joy ≥ 50. At 0 HP your pet dies.

## Tests

The pet logic has no Arduino dependencies, so it builds and runs natively:

```bash
g++ -std=c++17 -Wall -Wextra -Iinclude src/tamagotchi.cpp test/host/main.cpp -o host_test
./host_test
```

The same checks run in CI, alongside a full `pio run` firmware build.

## Project layout

```
include/tamagotchi.h   pure game rules (no Arduino includes)
src/tamagotchi.cpp     rule implementation
src/main.cpp           ESP32 hardware layer: OLED, buttons, buzzer
test/host/main.cpp     host-side unit tests for the rules
docs/hardware.md       wiring diagram and build notes
```

## Roadmap

- [ ] Animated pet sprites and facial expressions instead of text moods
- [ ] Persist stats in NVS so the pet survives a power cycle
- [ ] Age the pet from an RTC/NTP timestamp instead of uptime
- [ ] Growth stages and evolution
- [ ] Battery, enclosure and a case design

## License

MIT — see [LICENSE](LICENSE).
