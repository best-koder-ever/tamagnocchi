# tamagnocchi 🐀

A pocket-sized virtual pet rat on a **Raspberry Pi Pico (RP2040)**, with **two
1.8" TFT screens**, a **joystick**, a **speaker** and a **microSD card**.

> **Status:** the game rules, the economy, the save format and the interface are
> written and tested — **1290 host checks, 20 on-board hardware checks** (plus
> one that needs eyes). The product firmware (`src/product/`) runs on the real
> board: home, menu, shop, stats, eleven minigames, coins, and saves that
> survive a power cut.
>
> **Working with an AI agent?** Point it at [AGENTS.md](AGENTS.md) first — it
> records the verified hardware facts and the flashing failures already hit.

## Why two screens

The upper panel belongs to the rat, the lower one to you. During a minigame the
rat reacts on its own screen while the game runs on the other — it cheers when
you do well and worries when you don't. That single decision is why this project
wants two panels rather than one bigger one.

## What works

- **A pet with a lifecycle:** egg → pinky → fuzz → adult → elder, nine moods,
  five hearts, hygiene, discipline, weight, and a faint you can always recover
  from. There is no permadeath: neglect faints the rat, it does not erase it.
- **Eleven minigames** — Cheese Rush, Nuzzle, Tail Chase, Beat Drop, Simon
  Squeak, Whisker Reflex, Maze Runner, Cheese Snake, Little Book (a branching
  story read off the card), Millipe and Nineteen44 (two ports of Arduboy games,
  waves on the card) — that pay coins, with a 300/day cap and a first-play
  bonus. The economy is asserted by tests, not hoped for, and every game carries
  an autopilot so "can it be won?" is a check on the board rather than an
  opinion (`games=11 winnable=11`).
- **A shop** of 16 items — food, medicine, toys, accessories, scenery — and the
  items are actually spent: Feed uses your cheapest owned food, Heal uses your
  medicine, and an item that would do nothing is never consumed.
- **Saves that cannot be lost:** two alternating slots, magic + version + CRC32,
  and the day's takings stored too, so pulling the cable is not a way to farm
  coins. Tested against real files with a deliberately torn record, which is what
  a dying battery actually leaves behind.
- **Two displays that do not flicker**: panels are updated by dirty row runs, so
  an unchanged frame costs no bus time at all (measured: 0 rows pushed) and a
  typical animated frame is 13.8 ms. The rat is drawn from vector primitives, so
  expressions cost nothing, on a 3×5 font that covers all of printable ASCII.
- **Fourteen sound effects** as note tables rather than sampled clips — a few dozen
  bytes each, no SD read on the hot path, and the sequencer is asserted against
  its own durations on the board (`expected=2876ms measured=2876ms`).
- **Nothing invented:** every pin, timing and capacity in these docs was measured
  on the real board. Where a number was guessed, it says so.

## What it looks like

Both panels for each screen, rendered by the desktop simulator from the real
drawing code — nothing here is a mock-up.

| Screen | Panel A | Panel B |
| --- | --- | --- |
| Home | ![](docs/renders/screen-home.png) | *(same file: left half is A, right half is B)* |
| Menu | ![](docs/renders/screen-menu.png) | |
| Game list | ![](docs/renders/screen-games.png) | |
| Shop | ![](docs/renders/screen-shop.png) | |
| Stats | ![](docs/renders/screen-stats.png) | |
| Minigame | ![](docs/renders/screen-game.png) | |
| Result | ![](docs/renders/screen-result.png) | |

Regenerate them with `./build/sim out.ppm <screen>`, or check them as golden
images with `python3 tools/sim/golden.py`.

## Hardware

| Part | Notes |
| --- | --- |
| RP2040 "Pico" 40-pin clone | 264 kB RAM, 2 MB flash, no radio, no RTC |
| 2× KMR-1.8 TFT, ST7735, 128×160 | shared SPI0, separate chip selects |
| KY-023 joystick | analogue, read and **calibrated at boot** |
| PAM8403 amplifier + 3 W speaker | driven from one PWM pin, one channel; volume in software (`+` / `-` over USB) |
| microSD module | on **SPI1**, so a card read never stalls a pixel |

Full pin table, the traps and the measured numbers: [docs/pins.md](docs/pins.md)
and [docs/hardware.md](docs/hardware.md).

### Wiring

Every wire is drawn as its own numbered sheet below. The authoritative pin table
is [docs/pins.md](docs/pins.md); change it there first and then in
`src/product/main.cpp`.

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
| [Arcade button in parallel with the joystick press](docs/wiring/wiring-pico-button.svg) ([png](docs/wiring/wiring-pico-button.png)) | 2 |
| [Buzzer: a piezo straight on GP7](docs/wiring/wiring-pico-buzzer.svg) ([png](docs/wiring/wiring-pico-buzzer.png)) | 2 |
| [OLED to the ESP32-S3 SuperMini](docs/wiring/wiring-oled-s3.svg) ([png](docs/wiring/wiring-oled-s3.png)) | 4 |

GitHub renders the `.svg` files directly. In VS Code, open one and press
`Shift+Ctrl+V`, or open the `.png` if the SVG preview is not installed. The full
pin tables, the module's own silkscreen names and the traps are in
[docs/hardware.md](docs/hardware.md#pico-tft--joystick-two-separate-sheets).

## Orientation

Both panels are **portrait, 128 wide by 160 tall**, which is the module's native
orientation — and it is the right choice, not a compromise. 128x160 is 4:5, a
near-square portrait rather than a tall strip, and none of the minigames is a
side-scroller, the one genre that really needs width.

Landscape is near-universal in handhelds, but that is heritage from
side-scrolling and 16:9 video: the Analogue Pocket's panel is exactly ten times
the Game Boy's 160x144 in the same ratio. Meanwhile the genres we are building —
maze and chase — were **born on portrait screens**: Pac-Man ran on a 224x288
display "installed 90 degree rotated clockwise", as did Donkey Kong, Galaga and
Space Invaders.

Full evidence, the measured state of every game, and the sizing rules a new game
must follow are in [docs/minigames.md](docs/minigames.md). Landscape is reserved
as a per-game exception if something like a racer ever needs it.

The one thing that must never happen is drawing a portrait canvas into a
landscape panel: the bottom 32 rows wrap onto the top, which is how the rat once
appeared with its feet above its head.

## The two panels

| Panel | Role |
| --- | --- |
| **A** (upper) | the rat: mood, hearts, expression, reactions during a game |
| **B** (lower) | everything else: home status, menu, shop, stats, the minigame itself |

A full frame on both panels is ~30 ms of SPI, so both screens refresh at 15 fps
and nothing animates full-screen on both at once (specs/constitution.md 1.3).

## Getting started

You need [PlatformIO](https://platformio.org/) (the VS Code extension, or `pip install platformio` for the CLI).

```bash
git clone https://github.com/best-koder-ever/tamagnocchi.git
cd tamagnocchi

# the product firmware (dual TFT, joystick, speaker, SD)
pio run -e pico -t upload

# the on-board test suite: flashes and prints one line per check
python3 tools/hwtest.py

# everything that can be checked without the board
bash tools/check.sh
```

## Controls

The joystick is the whole controller: up/down move the cursor, the button
confirms, and **holding left goes back**.

| Screen | Up / down | Button | Hold left |
| --- | --- | --- | --- |
| Home | — | open the menu | — |
| Menu | pick Feed, Play, Clean, Pet, Shop, Stats, Heal | do it | back |
| Games | pick one of the eleven minigames | start it | back |
| Shop | pick an item | buy it | back |
| Game | steer the rat | — | — |
| Result | — | dismiss | back |

### If one panel looks wrong

The two modules are not guaranteed to be the same part, and either can be mounted
the other way up. Fix it **on the device**, no laptop needed:

1. Unplug, then **hold the joystick up** while plugging the USB cable back in.
2. Both screens show a test pattern: a red **T O P** band, a blue **BOTTOM** band
   and an arrow pointing up, so it is obvious what is wrong.
3. **Left / right** picks which panel you are adjusting (A = upper, B = lower).
   **Up** tries the next row offset, **down** flips that panel 180°.
4. Stop touching it for 45 seconds. The setting is saved to
   `/tama/display.txt` and the game comes back.

| What you see | What it is | Key |
| --- | --- | --- |
| Everything upside down, letters included | 180° rotation | `down` |
| Right way up, but the bottom of the picture is at the top (a rat's feet above its head) | row offset — an 80-row module quirk | `up` |

To undo a bad setting, type `R` on the serial port, or hold the stick up and
press `up` until the offset reads `y+0`.

### Driving it over USB

The product firmware accepts single-character commands on the serial port, which
is how the screens were verified without looking at them:

| Key | Effect |
| --- | --- |
| `s` | print one `STATE ...` line: screen, stage, mood, hearts, coins, day, frame time |
| `b` | inject a button press |
| `0`–`5` | play a sound effect (blip, eat, coin, win, lose, faint) |
| `e` | cycle where the effects go: buzzer -> buzzer + speaker -> speaker |
| `+` / `-` | volume up / down (10% steps), because the amplifier is loud |
| `A` / `B` | choose which panel the display tuning keys affect |
| `t` | flip the chosen panel 180° |
| `y` | try the next whole-row offset: 80, 0, −80, +2, +1, ±160 … |
| `x` | try the next whole-column offset |
| `[` `]` | move the chosen panel's image up / down one pixel |
| `{` `}` | move it left / right one pixel |
| `p` | print both panels' rotation and offset |

Every display change is saved to `/tama/display.txt` on the card and reloaded at
boot, so a per-unit quirk only has to be dialled in once.
| `u` / `d` | inject joystick up / down |
| `l` / `r` | inject joystick left / right |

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
docs/wiring/wiring-pico-button.svg arcade button parallel to the stick's SW, 2 wires (vector)
docs/wiring/wiring-pico-button.png same diagram, raster
docs/wiring/wiring-pico-buzzer.svg piezo buzzer on GP7, 2 wires (vector)
docs/wiring/wiring-pico-buzzer.png same diagram, raster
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

## Music credits

The streamed tracks in `data/music/wavs.txt` are by **Kevin MacLeod**
([incompetech.com](https://incompetech.com)), licensed
[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). They are converted
for this device (mono, 32,470 Hz, 16-bit, level-matched, cut to 2:30) and are not
part of the MIT-licensed source:

| File on the card | Title | Artist |
| --- | --- | --- |
| `JazzBrunch.wav` | Jazz Brunch | Kevin MacLeod |
| `Airport.wav` | Airport Lounge | Kevin MacLeod |
| `StudyRelax.wav` | Study And Relax | Kevin MacLeod |
| `CoolVibes.wav` | Cool Vibes | Kevin MacLeod |
| `Bossa.wav` | Bossa Antigua | Kevin MacLeod |

The built-in `.sng` tracks (`meadow`, `sleepy`, `aurora`) are written for this
project by `tools/make_songs.py` and are under the same MIT licence as the code.

## License

MIT — see [LICENSE](LICENSE).
