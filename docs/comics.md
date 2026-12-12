# Comics on the card

A comic is a `.tbc` file in `comics/` on the SD card. It opens from **Menu ->
Comics**, and the stick turns the pages: down or right goes forward, up goes
back, holding left leaves. The page number sits in a strip at the bottom so it
never lands on the art.

## The format, and why it is not just PNGs

| Bytes | What |
| --- | --- |
| 0-3 | `TBC1` or `TBC2` |
| 4-5 | page count (1-64) |
| 6-7 | width, must be 128 |
| 8-9 | height, must be 160 |
| 10-11 | colour count: 0 for TBC1, 1-64 for TBC2 |
| 12... | one `u32` byte offset per page |
| ... | TBC2 only: `colours` RGB565 palette entries |
| ... | the pages |

**TBC1** stores runs of `(u16 RGB565 colour, u16 count)`.

**TBC2** stores runs of `(u8 palette index, u8 run length)`. A length of 0 means
"u8 then u16", for a run too long to count in a byte - so a long flat run costs
the same four bytes TBC1 spends and a busy run costs two instead of four. A page
is **never** bigger than it would have been in TBC1.

The palette exists because a 128x160 page holds far fewer colours than pixels.
The generator builds one palette for the whole file, and quantises if a page
needs more than 64 colours - stacking the pages first, because quantising each
page separately gives 4 x 64 colours, which does not fit a shared palette.

| | |
| --- | --- |
| Sample comic, TBC1 | 12 888 bytes (7.9 % of raw) |
| Sample comic, TBC2 | **6 564 bytes (4.0 % of raw)** - 48 colours |
| Page decode on the board | **1 898 us** standalone, 2 115 us inside a frame |
| Page turn | ~6.5 KB from the card at ~1 MB/s + ~2 ms of decode |

The panels are 128x160 and a raw page is 40 960 bytes, so a twenty-page comic
would be 800 KB and a quarter of a second per turn without any of this.

The reader decodes a page *straight into the panel canvas* (`Canvas::data()`), so
a page of art costs no RAM of its own. The whole file is held in one 32 KB static
buffer while it is open and a bigger one is refused with a printed reason.

Everything is parsed in `core/comic` rather than in the driver, which is what
makes the failure modes testable on the desktop. `testComicFormat` proves both
encodings round-trip and every refusal: a stub, a renamed PNG, a comic with no
pages, a page that is not 128 px wide, an offset past the end of the file, a file
truncated mid-page, a palette with no colours, and an index outside the palette.
Each one has its own sentence, because "cannot read it" tells nobody whether to
reformat the card or to stop renaming PNGs.

## Making one

```sh
tools/make_comic.py --images mypages/ --out data/comics/my-comic.tbc
tools/make_comic.py --demo data/comics/first-day.tbc          # the sample
tools/make_comic.py --emit-c data/comics/first-day.tbc include/app/builtin_comic.h
```

`--images` takes a folder of PNG/JPG/BMP/GIF, sorted by name, letterboxes each
one to 128x160 keeping its aspect ratio, and quantises to RGB565. Anything that
is not already roughly 128x160 will lose detail: this is a 1.8" panel, and a
manga page squeezed onto it is unreadable. **Panel-per-page is the format that
works** - crop a page into panels, one image each, and the stick becomes the
panel timing.

**Only convert what you have the right to use.** The sample comic
(`data/comics/first-day.tbc`) is drawn by `tools/make_comic.py` itself - four
pages of the rat's first day - so it belongs to this project and can be changed
freely. Copyrighted manga (Demon Slayer and friends) is not something this repo
will fetch or ship. Sources that are fine:

- public-domain comics (US works published before 1929, and anything whose
  copyright was not renewed),
- work licensed CC0 or CC-BY - check the licence for the specific title,
- your own drawings, photographs or screenshots.

## What the firmware does with it

The card is on SPI1 and never appears as a host drive, so the toy brings its own
comic the same way it brings its songs: on a card with no `.tbc` in `comics/`, it
writes the built-in sample there at boot, and logs it. Then it loads the first
`.tbc` it finds and hands the bytes to the app, which parses the header and keeps
a borrowed pointer.

Serial, at 115200: `comic: installed /tama/comics/first-day.tbc (12888 of 12888
bytes)` and `comic: loaded first-day.tbc (12888 bytes, 4 pages, error=0)`.

## Testing the chooser without a card reader

The card is on SPI1 and never appears as a host drive, so there is no way to
drop a second `.tbc` on it from the computer. `C` over serial (capital C) writes
a copy of the built-in comic as `copy-N.tbc` and rescans, which is enough to see
the chooser and to prove the request path against real files. It is a development
aid, not a feature: the filename it produces is not a good one, and the way to
get a real second comic there is `tools/make_comic.py` plus a card written by
another machine.

Verified on the board with two comics present: `Menu -> Comics` shows
`screen=comics`, picking the second opens `screen=comic` on page 1 of 4, and
holding left leaves.

## Next

- **More than one comic** is done: the card holds up to eight, `Menu -> Comics`
  lists them when there is a choice, and the app keeps only the *names* - the
  product layer reads the chosen file when the player picks it, so a second comic
  never sits in RAM. With a single comic the list is skipped, because an extra
  tap to reach the only option is not a choice.
- **A second comic on the card**, for the sample: `tools/make_comic.py --demo`
  makes one; copy it into `comics/` as `moon-rat.tbc` and it appears in the list.
- **Panel-by-panel timing.** A `.tbc` variant where each panel also carries how
  long it should stay up, so the toy can play a story at its own pace.
- **Half-panel pages.** 128x160 in portrait is narrow for a full page; two panels
  stacked, or a landscape panel cropped to 128x80, reads better. Both are just
  pages as far as the format is concerned.
