#!/usr/bin/env python3
"""Generate the built-in tracks: data/music/*.sng and the embedded copies.

The card never appears as a host drive - it is on SPI1 and only the board can
write it - so the product firmware installs these on first boot if the music
folder is empty. That way there is something to hear straight away, and the .sng
files are also written out as plain text so they can be edited by hand.

    python3 tools/make_songs.py

Format (see core/song.h):
    bpm 132                 tempo, before any notes
    title Meadow            what the screen shows
    v0 pulse 125            voice, waveform, volume 0..255
    <voice> <start> <note> <length in sixteenths>

Three voices are the mixer's music voices (the effects own the fourth): a lead,
a bass, and a noise hit. The noise voice is percussion - the mixer fades it with
a 16 ms time constant - so a noise note is a drum, not a note.
"""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

STEPS = 16          # sixteenths in a bar


def laid(voice, bar, *steps):
    """One bar for one voice: (note, length) pairs, which must add up to 16.

    Composing by bar rather than by absolute step number is the only way a
    person can read a score in this file, and the assert is what keeps a bar
    that lost a sixteenth from shifting everything after it.
    """
    pos = bar * STEPS
    out = []
    for note, length in steps:
        if note != "R":
            out.append((voice, pos, note, length))
        pos += length
    assert pos == (bar + 1) * STEPS, f"bar {bar} adds up to {pos - bar * STEPS}, not 16"
    return out


def hits(voice, bar, every):
    """A noise hit every `every` sixteenths through one bar."""
    return [(voice, bar * STEPS + i, "C5", 1) for i in range(0, STEPS, every)]


def build(bars):
    """Flatten {voice: [bars]} into notes, and check no voice overlaps itself."""
    out = []
    for voice, lines in bars.items():
        end = None
        for line in lines:
            for event in line:
                v, start, note, length = event
                assert v == voice
                # Two notes on one voice at once is not an error the parser
                # reports - the earlier one silently wins - so catch it here.
                if end is not None:
                    assert start >= end, f"voice {v} overlaps at step {start}"
                    # A noise hit needs a rest before the next one: the engine
                    # only retriggers a note when the pitch changes, and two hits
                    # in a row at the same pitch would play the first and drop
                    # the second.
                    if v == 2:
                        assert start >= end + 1, f"noise hits at {end} and {start} need a gap"
                end = start + length
                out.append(event)
    return out


# --- Aurora: the full-size track ---------------------------------------------
# 16 bars in C major at 116 bpm: A (bars 1-8, bright and syncopated) then B
# (bars 9-16, softer, sitting higher, ending on a walk back to the top).
LEAD = [
    # A1  C     E5 G5 C6 B5 | G5 . . A5 G5
    [("E5", 2), ("G5", 2), ("C6", 2), ("B5", 2), ("G5", 4), ("A5", 2), ("G5", 2)],
    # A2  Am    E5 A5 C6 B5 | A5 . . G5 E5
    [("E5", 2), ("A5", 2), ("C6", 2), ("B5", 2), ("A5", 4), ("G5", 2), ("E5", 2)],
    # A3  F     F5 A5 C6 D6 | C6 . . A5 F5
    [("F5", 2), ("A5", 2), ("C6", 2), ("D6", 2), ("C6", 4), ("A5", 2), ("F5", 2)],
    # A4  G     G5 B5 D6 E6 | D6 . . B5 . .
    [("G5", 2), ("B5", 2), ("D6", 2), ("E6", 2), ("D6", 4), ("B5", 4)],
    # A5  C     C6 . . B5 A5 | G5 . . E5 G5
    [("C6", 4), ("B5", 2), ("A5", 2), ("G5", 4), ("E5", 2), ("G5", 2)],
    # A6  Am    A5 C6 B5 A5 | G5 . . E5 . .
    [("A5", 2), ("C6", 2), ("B5", 2), ("A5", 2), ("G5", 4), ("E5", 4)],
    # A7  Dm    D5 F5 A5 C6 | B5 . . A5 F5
    [("D5", 2), ("F5", 2), ("A5", 2), ("C6", 2), ("B5", 4), ("A5", 2), ("F5", 2)],
    # A8  G     G5 A5 B5 D6 | E6 . . D6 . .
    [("G5", 2), ("A5", 2), ("B5", 2), ("D6", 2), ("E6", 4), ("D6", 4)],
    # B1  F     A5 . . C6 . . | A5 G5 F5 . .
    [("A5", 4), ("C6", 4), ("A5", 2), ("G5", 2), ("F5", 4)],
    # B2  C     G5 . . E5 . . | C5 D5 E5 . .
    [("G5", 4), ("E5", 4), ("C5", 2), ("D5", 2), ("E5", 4)],
    # B3  G     B5 . . D6 . . | B5 A5 G5 . .
    [("B5", 4), ("D6", 4), ("B5", 2), ("A5", 2), ("G5", 4)],
    # B4  Am    A5 . . C6 . . | E6 . . C6 . .
    [("A5", 4), ("C6", 4), ("E6", 4), ("C6", 4)],
    # B5  F     F5 A5 C6 . . | D6 C6 A5 . .
    [("F5", 2), ("A5", 2), ("C6", 4), ("D6", 2), ("C6", 2), ("A5", 4)],
    # B6  G     G5 B5 D6 G5 | B5 . . D6 . .
    [("G5", 2), ("B5", 2), ("D6", 2), ("G5", 2), ("B5", 4), ("D6", 4)],
    # B7  C     C6 B5 G5 E5 | G5 . . C5 . .
    [("C6", 2), ("B5", 2), ("G5", 2), ("E5", 2), ("G5", 4), ("C5", 4)],
    # B8  G     D5 E5 F5 G5 | A5 . . B5 . .   (the turn back into A1)
    [("D5", 2), ("E5", 2), ("F5", 2), ("G5", 2), ("A5", 4), ("B5", 4)],
]

# The bass is the chord's root then its fifth, with a walk where the harmony
# moves: bars 8 and 16 walk instead of holding.
BASS = [
    [("C3", 8), ("G2", 8)],
    [("A2", 8), ("E2", 8)],
    [("F2", 8), ("C3", 8)],
    [("G2", 8), ("D3", 8)],
    [("C3", 8), ("G2", 8)],
    [("A2", 8), ("E2", 8)],
    [("D3", 8), ("A2", 8)],
    [("G2", 8), ("B2", 4), ("D3", 4)],
    [("F2", 8), ("C3", 8)],
    [("C3", 8), ("G2", 8)],
    [("G2", 8), ("D3", 8)],
    [("A2", 8), ("E2", 8)],
    [("F2", 8), ("C3", 8)],
    [("G2", 8), ("D3", 8)],
    [("C3", 8), ("G2", 8)],
    [("G2", 4), ("A2", 4), ("B2", 4), ("D3", 4)],
]


def aurora_bars():
    lead = [laid(0, b, *LEAD[b]) for b in range(16)]
    bass = [laid(1, b, *BASS[b]) for b in range(16)]
    # Percussion: quarter-note hats through the first half of each section,
    # eighth notes through the second, so the track lifts at bar 5 and bar 13.
    hats = [hits(2, b, 4 if (b % 8) < 4 else 2) for b in range(16)]
    return build({0: lead, 1: bass, 2: hats})


SONGS = {
    "Meadow": {
        "bpm": 132,
        "voices": [(0, "triangle", 150), (1, "pulse", 110), (2, "noise", 45)],
        # a simple C-major skip, four bars, with a hats tick on every beat
        "notes": [
            # bar 1
            (0, 0, "G5", 2), (0, 2, "E5", 2), (0, 4, "C5", 2), (0, 6, "E5", 2),
            (0, 8, "G5", 2), (0, 10, "A5", 2), (0, 12, "G5", 4),
            (1, 0, "C3", 8), (1, 8, "G2", 8),
            # bar 2
            (0, 16, "A5", 2), (0, 18, "G5", 2), (0, 20, "E5", 2), (0, 22, "G5", 2),
            (0, 24, "C6", 2), (0, 26, "A5", 2), (0, 28, "G5", 4),
            (1, 16, "A2", 8), (1, 24, "F2", 8),
            # bar 3
            (0, 32, "E5", 2), (0, 34, "G5", 2), (0, 36, "C6", 2), (0, 38, "G5", 2),
            (0, 40, "E5", 2), (0, 42, "C5", 2), (0, 44, "D5", 4),
            (1, 32, "F2", 8), (1, 40, "G2", 8),
            # bar 4
            (0, 48, "D5", 2), (0, 50, "E5", 2), (0, 52, "G5", 4), (0, 56, "C5", 8),
            (1, 48, "G2", 8), (1, 56, "C3", 8),
        ],
        "hats": list(range(0, 64, 4)),
    },
    "Sleepy": {
        "bpm": 84,
        "voices": [(0, "sine", 160), (1, "triangle", 100), (2, "sine", 30)],
        "notes": [
            (0, 0, "C5", 4), (0, 4, "E5", 4), (0, 8, "G5", 8),
            (1, 0, "C3", 16),
            (0, 16, "F5", 4), (0, 20, "E5", 4), (0, 24, "C5", 8),
            (1, 16, "F2", 16),
            (0, 32, "D5", 4), (0, 36, "F5", 4), (0, 40, "A5", 8),
            (1, 32, "G2", 16),
            (0, 48, "G5", 4), (0, 52, "E5", 4), (0, 56, "C5", 8),
            (1, 48, "C3", 16),
        ],
        "hats": [],
    },
    "Aurora": {
        "bpm": 116,
        "voices": [(0, "pulse", 125), (1, "triangle", 150), (2, "noise", 70)],
        "notes": aurora_bars(),
        "hats": [],
    },
}


def render(spec):
    lines = [f"bpm {spec['bpm']}"]
    for voice, wave, vol in spec["voices"]:
        lines.append(f"v{voice} {wave} {vol}")
    for voice, start, note, length in spec["notes"]:
        lines.append(f"{voice} {start} {note} {length}")
    for start in spec["hats"]:
        # a noise voice ignores the pitch, so any note name works as a hit
        lines.append(f"2 {start} C5 1")
    return "\n".join(lines) + "\n"


def c_escape(text):
    return (text.replace("\\", "\\\\")
                .replace('"', '\\"')
                .replace("\n", "\\n"))


def main():
    checkOnly = "--check" in sys.argv[1:]
    music_dir = ROOT / "data" / "music"
    music_dir.mkdir(parents=True, exist_ok=True)
    stale = []

    out = ["// Generated by tools/make_songs.py - edit that file, not this one.",
           "#pragma once", "", "#include <stdint.h>", "", "namespace tama {", "",
           "struct BuiltinSong {", "  const char* filename;", "  const char* text;", "};", "",
           "inline const BuiltinSong* builtinSongs(uint8_t& count) {", "  static const BuiltinSong kSongs[] = {"]
    for title, spec in SONGS.items():
        text = render(spec)
        n = len(text.encode())
        notes = len(spec["notes"]) + len(spec["hats"])
        # The product reads a track into an 8 KB buffer and the parser accepts
        # 254 events; a track over either limit installs and then refuses to
        # play, so the generator refuses to write one.
        assert n < 8000, f"{title} is {n} bytes of text, too big for the loader"
        assert notes < 255, f"{title} has {notes} notes, past the parser's limit"
        path = music_dir / (title.lower() + ".sng")
        if checkOnly:
            if not path.exists() or path.read_text() != f"title {title}\n" + text:
                stale.append(path.name)
        else:
            path.write_text(f"title {title}\n" + text)
        raw = f"title {title}\n" + text
        # Split the *raw* text first and escape each piece afterwards. Splitting
        # after escaping can cut a \n in half, and then the backslash escapes the
        # closing quote instead - which produced a header that looked fine and
        # would not compile.
        pieces = [raw[i:i + 100] for i in range(0, len(raw), 100)]
        out.append(f'      {{"{title.lower()}.sng",')
        for piece in pieces:
            out.append(f'       "{c_escape(piece)}"')
        out.append("      },")
        if not checkOnly:
            print(f"wrote {path.name} ({n} bytes, {notes} notes)")
    out += ["  };", "  count = sizeof(kSongs) / sizeof(kSongs[0]);", "  return kSongs;",
            "}", "", "}  // namespace tama", ""]

    header = ROOT / "include" / "app" / "builtin_songs.h"
    header.parent.mkdir(parents=True, exist_ok=True)
    if checkOnly:
        # Track files and the embedded copies have to agree: the board installs
        # the embedded text, so a header that was not regenerated plays last
        # week's music while data/music says something else.
        if not header.exists() or header.read_text() != "\n".join(out):
            stale.append(header.name)
        if stale:
            print("stale, run tools/make_songs.py: " + ", ".join(stale))
            raise SystemExit(1)
        print(f"songs: {len(SONGS)} tracks, header up to date")
        return
    header.write_text("\n".join(out))
    print(f"wrote {header.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
