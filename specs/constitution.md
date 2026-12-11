# Constitution — tamagnocchi firmware

Invariants that every change must respect. If a change would violate one of
these, the change is wrong or this document needs amending **in the same
commit**. Numbers here are measured or derived; none are invented.

## Article 1 — The board and its bus

1.1 Target is an **RP2040, 40-pin Pico-format clone**, 2 MB flash, **264 kB
RAM**. It has **no radio** and **no RTC**. Anything needing Wi-Fi or wall-clock
time must go through the ESP32-S3 bridge.

1.2 Both ST7735 panels share **SPI0** (`SCK=GP18`, `MOSI=GP19`, `DC=GP16`,
`CS_A=GP17`, `CS_B=GP21`, `RST_A=GP20`, `RST_B=GP28`). The SD card is on
**SPI1** (`GP12..GP15`) so a card read can never stall a pixel. `docs/pins.md`
is authoritative; update it in the same commit as any wiring change.

1.3 **Orientation is portrait, 128 wide by 160 tall.** The panels' rotations 1
and 3 are 160x128 landscape: they accept a portrait canvas without complaining
and silently wrap rows 128..159 back onto rows 0..31, which looks like a drawing
bug and is not. Only rotations 0 and 2 are valid, and `hal::Panel::begin()`
refuses anything else out loud. `display_geometry` on the board asserts the
panel reports the same size as the canvas.

1.4 A full 128x160 16-bit blit is **40.9 kB**. Measured on hardware: **31.8 ms
per panel at 12 MHz** SPI (`display_dirty` in the on-board suite). The bus runs
at 12 MHz, not as fast as it will go, because jumper wires on a breadboard are
not a PCB - above about 16 MHz the picture tears and shakes. Therefore:
**never push a full frame if only part of it changed**, and never animate
full-screen content on both panels at once. Panels are updated by **dirty row
runs** only; an unchanged frame pushes **zero rows** (measured: 0 rows, 1.9 ms
of checksum work). A typical animated frame is now **13.8 ms**, down from
40.5 ms when every frame rewrote both panels in full.

1.5 Adding a second full-screen framebuffer requires showing the RAM arithmetic
here first. Two canvases = 80 kB of 264 kB — affordable **only** because there
is no radio. Any port to a Wi-Fi part must revisit this article.

## Article 2 — Memory and flash budget

2.1 Steady-state budget, measured by hand before M1 is called done:

```
two 16-bit canvases   80.0 kB
40 sprites @ 8-bit    40.0 kB
FATFS + buffers        4.0 kB
audio buffers          8.0 kB
graphics engine       12.0 kB   (scratch 4 + shape cache 4 + palettes 4)
--------------------------------
total                144.0 kB   of 264 kB
```

2.2 No dynamic allocation after init. If an allocation can fail, it must fail
loudly at boot, not silently at hour six.

2.3 Sprites are **8-bit indexed**, never RGB565 in RAM.

## Article 3 — Time

3.1 `core/` never reads a clock. Time arrives as a `dt` from the caller.

3.2 Offline time is **capped**: at most 6 simulated hours per catch-up, and a
reviving pet must never be dropped below 1 heart by a catch-up (§8.3 of the
plan). This prevents both "came back to a dead rat" and "turn it off to cheat".

3.3 A single `update(dt)` is internally split into steps of at most 30 simulated
minutes, so a huge `dt` cannot skip stages in one lurch.

## Article 4 — The pet never dies permanently

4.1 Health is 0..100 and is **displayed as 5 hearts** (health/20, rounded up).

4.2 At 0 health the pet **faints**, it does not die. A fainted pet does not
decay and does not age.

4.3 Three revival routes must always exist: **care**, **medicine**, and **one
free revive per calendar day**. A player with zero coins must still be able to
keep a pet alive indefinitely.

4.4 Only after **24 h unrevived** does a pet become `Gone`, and a memorial is
kept. `Gone` is not reversible; a new egg is offered instead.

## Article 5 — Saving

5.1 The player chooses *which* rat, never *whether* to save. **Autosave is not
a setting.**

5.2 Two alternating slots (`save.a` / `save.b`), each **128 bytes**, each with
magic + version + sequence + **CRC32**. Always write the *older* slot.

5.3 A purchase is a transaction: compute → **save** → commit the UI. Never
deduct coins for something that was not persisted.

5.4 A corrupt, truncated or garbage save must **never** crash the loader and
must never produce a half-valid pet. Fuzzing every byte offset is a required
test.

5.5 No SD writes during gameplay; saves happen between states.

## Article 6 — Content is data

6.1 Every content file starts with a **4-byte magic + version byte**. An
unknown version is logged and skipped, never guessed at.

6.2 Every content type has a hard cap on file count and file size, so a bad card
cannot wedge the device.

6.3 Bad content is **listed as broken** in diagnostics — never silently skipped.

6.4 Adding content of an existing type must not require a firmware rebuild.

## Article 7 — Graphics

7.1 The SVG subset is **SVG-Tiny** (`specs/gfx/svg-subset.md`). No gradients,
filters, masks, `<text>`, CSS, arcs or relative path commands. Text uses the
bitmap font atlas.

7.2 Nothing is interpreted twice: runtime-rasterised art is cached as a baked
sprite immediately.

7.3 AI-generated art is authored **at build time** and compiled to bytes. No
model ever runs on the device.

## Article 8 — Licensing

8.1 Only MIT-licensed sources may be referenced for code. `tamalib`,
`ArduinoGotchi` and `Mikuru_Tamagotchi_ESP32` are GPL and must not be copied.

8.2 Behaviour knowledge (decay rates, stage names) may be learned from any
source; **code may not**.

## Article 9 — Definition of done

A milestone is done when:

1. `g++ -std=c++17 -Iinclude src/core/*.cpp test/host/main.cpp` passes with
   **0 failures**, and the new tests are committed.
2. `pio run -e pico` succeeds.
3. Any new hardware behaviour was **measured on the bench** and the number
   recorded, not estimated.
4. `docs/pins.md` and this document are updated if either was affected.
