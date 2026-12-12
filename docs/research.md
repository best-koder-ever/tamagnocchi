# Research: what was worth reusing, and what was not

Everything below was checked against the real repository or measured on this
board. Where something could not be verified, it says so instead of guessing.

## The baseline this had to beat

The firmware already ran before this research, so any library proposal was
judged against measurements rather than features:

| | Measured |
| --- | --- |
| Frame rate | 30.0 fps, `GOV p50=14000us p99=24000us over=1/2075 level=0` |
| RAM | 139 640 / 262 144 bytes (53.3 %) |
| Flash | 138 228 bytes of the 2 093 056 budgeted (6.6 %) |
| One full panel redraw | 30.2 ms of bus (`display_blit`, measured) |
| Steady-state frame | 14-15 ms, of which 56 rows of one panel |

The dirty-row driver is why a 52 ms redraw became a 14 ms frame: `presentChanged`
keeps one hash per panel row, and pushes at most `kRowsPerFrame` changed rows per
frame. That is the single most valuable thing in this codebase and no candidate
library had an equivalent.

## `displaylib_16bit_PICO`

| | |
| --- | --- |
| Licence | **GPL-3.0** (root `LICENSE` is GPLv3) |
| Target | bare Pico SDK 2.2.0, C++20 - not Arduino-Pico, which is what this project builds with |
| This panel | yes: `ST7735S Black Tab`, 128x160, `hello_128x160` example, settable offsets |
| Bitmaps | yes, with a doc page |
| Buffer | optional "advanced buffer mode"; off by default |
| Multiple displays | claimed, but the README's list is of *device types*, not two identical panels on one bus |
| Prior use | `Super-Mario-Pico`, a game demo |

**Verdict: not the main display driver.** Direct-write with no dirty-row
equivalent would turn a 14 ms frame into a 30 ms one, and GPL-3.0 would attach
itself to the whole firmware - a decision that cannot be undone after the fact.

**What was taken:** its ST7735S Black Tab gamma tables, to test against
Adafruit's - which turn out to use the *generic* 7735R pair, so the two really
are different tables. That test was run and **the setting has since been
removed**: on this panel neither table changes anything, and neither does a
deliberately extreme control table. See [the gamma section](#the-gamma-registers-tested-and-dropped)
for the measurement. No displaylib code, header or structure was ever copied.

Power-control registers were deliberately **not** taken: displaylib also differs
there, and changing GVDD/VGH blind could dim or destabilise the panel.

## Flash: measured, not assumed

The board file said 2 MB. This is a Pico-format clone whose bootloader reports
only `Model: Raspberry Pi RP2`, with no flash size, and the Arduino-Pico core
exposes no size API - so the size was an assumption inherited from a board
definition.

The firmware now reads the chip's JEDEC ID (command `0x9F`) at boot and on
demand (`f` over serial), through the SDK's `flash_do_cmd`, which parks the SSI,
runs from RAM and restores XIP correctly.

**Measured: `FF 68 40 15`** - the first byte is a turnaround artefact, then
**Boya** (`0x68`), type `0x40`, capacity `0x15` = 2^21 = **2 097 152 bytes
(2048 KB)**. That matches the 2048 KB the build budgets, so nothing overlaps.
`decodeJedec()` is a pure function and the board's own bytes are pinned in
`testFlashIdentity`.

## Comic format: TBC2

The v1 format stored runs of (u16 RGB565, u16 count), 4 bytes per run. A 128x160
page holds far fewer *colours* than pixels, so v2 adds a palette:

| | v1 (TBC1) | v2 (TBC2) |
| --- | --- | --- |
| Page encoding | (u16 colour, u16 count) | (u8 index, u8 count), with count 0 meaning a u16 count follows |
| Palette | none | up to 64 RGB565 entries, shared by the file |
| Sample comic | 12 888 bytes | **6 564 bytes** - 49 % smaller |

The 16-bit count escape is what makes v2 *never* worse than v1: a long flat run
costs the same four bytes, and a busy run costs two instead of four. Both are
asserted (`testComicFormat`): "never bigger than TBC1, even on long runs" and
"half the size on a busy page".

Files with more than 64 colours are quantised by the generator, once for the
whole file (stacking the pages so one palette is shared - quantising each page
separately gives 4 x 64 = 256 colours, which is the bug the first version had).
v1 files still read: the card in this board still had a v1 comic installed and
loaded it without complaint, which is the compatibility test that matters.

**Measured page decode on the board: 1 898 µs** standalone, 2 115 µs inside a
frame. With the 6.5 KB file read at the measured ~1 MB/s, a page turn is about
8.5 ms of work before the panel refresh - and the refresh is spread over frames
by the row budget.

## The gamma registers: tested, and dropped

The plan was to offer the ST7735S "Black Tab" gamma pair from
displaylib_16bit_PICO as a run-time switch, because the two libraries disagree
and only a person looking at the panel can settle it.

**It was tested and it is not worth having. Removed on 12 Dec.**

The first attempt was inconclusive for a reason worth recording: it was judged
against the app's own UI, which is flat, saturated colour. A gamma curve changes
*mid-tones*, and on a solid `0xFFFF` there is nothing to see. So a calibration
screen was built - sixteen grey steps, three colour ramps, five flat patches -
and the switch was retried there.

Still nothing. Two causes were possible and they want opposite responses: the
clone ignores `0xE0`/`0xE1`, or the tuned tables are simply too close to see.
They are close: the two tuned pairs differ by **six counts at most on a 0-63
scale, about 10 %**, in the mid-tones, on a panel that keeps almost no
mid-tones.

So the question was turned into a measurement instead of an opinion. Two
control profiles were added - a straight 0..63 ramp, and the same ramp at 60 % -
whose tables sit **38 counts** from the tuned curve at quarter-grey (17 against
55), which no eye could miss. Flipping to those changed nothing either.

Conclusion: this clone does not honour the gamma registers, or the write never
lands. There is no read path from the ST7735, so those two cannot be told apart,
and it does not matter: the visible result is the same. The switch, the tables
and the `V` key are gone rather than left in the UI pretending.

**What was kept, and why.** The calibration screen stays. It is the only way to
judge the viewing angle, the backlight uniformity and how badly mid-tones die -
which is exactly what the "bright colours only" palette change was about. It is
reachable by holding the action button at power-on.

**What was learned about the panel.** It is not just a narrow cone: the mid-grey
range is compressed hard enough that a deliberate 38-count gamma shift is
invisible. That is the physical reason the UI now uses white and saturated
accents only, and it is worth remembering before adding any subtle shading.

## Not adopted, and why

- **A full-screen framebuffer** (the "advanced buffer mode" idea): two 128x160
  RGB565 buffers are 81 920 bytes, 31 % of RAM, and it would replace dirty rows
  with whole-frame writes. Strictly worse here.
- **PNG/JPEG decoding on the device**: a 128x160 RGB565 page is already 40 960
  bytes of output plus an inflate window; with 123 KB of RAM free that is
  possible but it buys nothing over converting on the host with
  `tools/make_comic.py`, which also lets the palette be chosen once for the file.
  Worth revisiting only if the toy ever needs to read images the owner did not
  prepare.
- **Replacing the SD stack**: SdFat is already in use on SPI1 at 12 MHz with
  measured 1036 kB/s write and 1103 kB/s read. Nothing to gain.

## Defects this research found in the existing tree

- `docs/pins.md` claimed GP18/SPI0 was shared with the SD card. The card is on
  SPI1 (GP12-GP15), and the design depends on that separation. Fixed.
- The autotest environment's source filter did not list `core/comic.cpp`, so the
  self-test stopped linking as soon as the app could open a comic. Fixed.
