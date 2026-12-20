# Where new games come from — the survey and the licence register

Read this before adding a game that was not written here. It answers two
questions: **which small consoles have games we could use**, and **what we are
allowed to take**. The measurements that decide the graphics are in
[minigames.md](minigames.md) and [game-feel.md](game-feel.md); this file is the
source pool.

## The rule that decides everything: screen width

The panels are 128×160 portrait. Every mainstream handheld is landscape, so a
console's own resolution rarely survives the trip: the **128 px width is the
binding constraint**.

| Console | Screen | Language / runtime | Verdict for our 128×160, stick + 1 button |
| --- | --- | --- | --- |
| **Arduboy / FX** | 128×64, 1 bit | C++ (Arduino), Arduboy2 library BSD-3 ([repo](https://github.com/MLXXXp/Arduboy2)) | **The pool.** Same 128 px width; games are built for 2.5 KB RAM and 16 MHz, so logic is tiny; a third of the collection is permissive |
| PICO-8 | 128×128, 16 colours | Lua, **proprietary runtime, 2 MB Lua RAM** ([manual](https://www.lexaloffle.com/dl/docs/pico-8_manual.html#Specifications)) | Runtime cannot fit 264 KB (PicoPico was abandoned over RAM: [repo](https://github.com/DavidVentura/PicoPico)). A few MIT carts can be hand-ported; palette + font are **CC0** ([FAQ](https://www.lexaloffle.com/pico-8.php?page=faq)) |
| TIC-80 | 240×136, 16 colours | Lua/Wren/…, runtime MIT ([repo](https://github.com/nesbox/TIC-80)) | 96 KB VM, 60 fps, no RP2040 port found; 0.53× scaling needed |
| Game Boy (DMG) | 160×144, 4 shades | Peanut-GB, MIT ([header](https://github.com/deltabeard/Peanut-GB)) | RP2040 ports run it at 264–266 MHz ([RP2040-GB](https://github.com/deltabeard/RP2040-GB)); 160 px does not fit 128; needs A/B/Start/Select; ROMs copyrighted |
| Game & Watch | segment LCD | 4-bit | lives on as Arduboy remakes (Kong, Kong II) |
| Playdate | 400×240, 1 bit | proprietary SDK | no |
| MicroW8 | 320×240, 256 colours | WASM, Unlicense | 256 KB guest memory alone; scaling |
| LowRes NX | 160×128 | BASIC | no RP2040 port; 0.8× scaling |
| CHIP-8 | 64×32, 1 bit | anyone; 104 **CC0** programs ([chip8Archive](https://github.com/JohnEarnest/chip8Archive)) | a VM is a day's work; the games are very crude |

Other RP2040 handheld work worth reading (not for code): Pimoroni PicoSystem
([MIT](https://github.com/pimoroni/picosystem)), PicoConsole — a 128×160 ST7735
handheld, but **no licence file** so it is a reference only.

## The Arduboy pool, counted

[Erwin's Arduboy Collection](https://github.com/eried/ArduboyCollection) is a
catalogue of compiled games with optional source links and a `license=` field per
game ([repo.json](https://arduboy.ried.cl/repo.json), counted 2026-12-20):

- **317** games / apps / demos, **299** with a source URL;
- by declared licence: 93 MIT, 34 BSD-3, 10 Apache-2.0, 4 CC0, 3 Unlicense,
  1 BSD-2, 1 Zlib → **146 permissive**, of which **129** also carry a source URL;
- the rest: 108 Proprietary, 47 GPL-family, a few CC-BY-NC, unspecified.

## Licence rules

1. **Only** MIT, BSD-2/3, Apache-2.0, CC0, Zlib or Unlicense.
2. **Check the repo's LICENSE file**, not the collection's `license=` field and
   not a README. Two things that already bit:
   - **Kong** is `license=MIT` in the collection, but its repo is **BSD-3**
     ([LICENSE](https://github.com/Press-Play-On-Tape/Kong));
   - **Celeste Classic** (128×128, fits our panel exactly) has **no licence at
     all** — said so by the C port's issue tracker
     ([ccleste #11](https://github.com/lemon32767/ccleste/issues/11)). It is read,
     never copied.
   - **Millipe** — the first port — is `license=MIT` *only* in the collection's
     `game.ini`; the source repo has no LICENSE file. Its *design* is taken (a
     Centipede) and the code written fresh on our tile engine, credited. Literal
     code reuse would need the author's word.
3. **Mechanics are not copyrightable; names, characters, art and music are.**
   A permissive code licence does not lend the original game's title or sprites:
   our art, our name.
4. Every port adds a row to the register below.

## Ported games register

| Game | Author | Source | Licence | What was changed |
| --- | --- | --- | --- | --- |
| *(none yet)* | | | | |

## Candidate short-list

Read from the collection and the repos on 2026-12-20. Lines = the source files
counted, as a rough size.

| Game | Genre | Licence (source) | Size | Fit |
| --- | --- | --- | --- | --- |
| **Millipe** | Centipede clone | MIT by collection metadata only; no LICENSE in repo | 499 | **port #1** — portrait-friendly, tiny |
| **Nineteen44** | 1943-style vertical shooter | **MIT**, LICENSE in repo | ~7k | **port #2, taken** — portrait 128×160 is the right shape; fuel/health/power-ups |
| Ardu-man | Pac-Man clone | MIT, LICENSE.md in repo | 2,138 | needs a portrait maze |
| Tres | Threes! clone | MIT, LICENSE in repo | 1,467 | 4×4 — fits portrait well |
| Glove | top-down action-adventure | MIT, LICENSE in repo | 2,773 | portrait quadrants OK |
| Kong / Kong II | Game & Watch Donkey Kong | BSD-3 / MIT, LICENSE in repo | 7,844 | one tall screen = the two screens stacked |
| CastleBoy | Castlevania-like | MIT | — | side-view: awkward in portrait |
| Twotris | two-player Tetris | MIT by collection only; no LICENSE in repo | 1,660 | a 10×20 board is portrait exactly |
| 2048.c | 2048 | MIT ([repo](https://github.com/mevdschee/2048.c)) | small | joystick only; trivial logic |
| Sokoban (sdl2) | Sokoban | MIT-style ([repo](https://github.com/howprice/sdl2-sokoban)) | small | 8 px tiles |
| Elephant In The Room | PICO-8 cart | MIT ([repo](https://github.com/ekaktusz/elephant)) | 43 KB | hand-port |
| Pico-8 Sokoban Framework | PICO-8 cart | MIT ([repo](https://github.com/Woj-Rak/Pico8-Sokoban-Framework)) | — | hand-port |
| chip8Archive | 104 CHIP-8/SCHIP/XO-CHIP programs | **CC0** ([repo](https://github.com/JohnEarnest/chip8Archive)) | — | needs a VM first |

## How a port is taken

1. Read the rules from the source; write our own code on the minigame interface
   (`include/core/minigame.h`) — a literal translation is only done where the
   repo's LICENSE file allows it, and is noted in the register.
2. New art in our 16-colour palette (PICO-8's palette is CC0); the original's
   sprites, names and music stay behind.
3. Levels go on the SD card (`tama/levels/<game>.lvl`) with a built-in default.
4. The game passes the same gates as every other: hint + control hint, a
   `demoInput` autopilot, `--probe` hands ≥ 80 % of perfect, `--review` fine,
   a golden scene, host tests.

## Ports taken

| Game | Taken | Code | Content | Notes |
| --- | --- | --- | --- | --- |
| **Millipe** (`src/core/millipe.cpp`, game list "Millipe") | 2026-12-20 | fresh, our own | art drawn in code (16-colour palette), waves in `data/levels/centipede.lvl` | design only: the repo has no LICENSE file, so the MIT is the collection's word, not the author's grant. Rules kept: two-hit mushrooms, a shot segment becomes a mushroom and the body behind it grows a new head the other way, the centipede bounces off the top/bottom/mushrooms and gets through the right edge for a pip. 16×18 cells of 8×8, 30 s clock, 5 pips (the Arduboy original had 128×64 and no clock). |
| **Nineteen44** (`src/core/nineteen44.cpp`, game list "Nineteen44") | 2026-12-20 | fresh, our own | art drawn in code (16-colour palette), waves in `data/levels/nineteen44.lvl` | design only, although the repo's LICENSE is MIT and would allow more. Rules kept: a vertical shooter where the plane never stops, fighters (1 hit, 10 pts) and bombers (3 hits, 30 pts, three-shot spread) come down in waves, and the plane is kept alive by three meters — fuel, health, ammunition — that power-ups refill. 112 px playfield + a 16 px instrument column, 30 s clock rather than the original's run-until-dead (every game here has a clock), no screen shake or music. |

Credit: inspired by Simon Holmes' Nineteen44 (Arduboy, MIT; the earlier Nineteen43 is
the same game under a previous name).
