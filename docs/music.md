# Music

A track is a short text file on the card. The board plays it through the same
mixer as the sound effects, on its own two voices, so a menu blip never stops
the music.

## Where tracks live

    /tama/music/*.sng

Anything with a `.sng` extension is offered in the player, eight at most. On a
card with no tracks the firmware installs the two built-in ones on first boot
(`meadow.sng`, `sleepy.sng`), because the card is on SPI1 and never appears as a
host drive - there is no other way to put a file on it without a card reader.
Anything you drop in later simply takes precedence by being there.

## The format

A few hundred bytes. Comments start with `#`; blank lines are ignored.

```
title Meadow
bpm 132
v0 triangle 150
v1 pulse 110
v2 noise 45
0 0 G5 2
0 2 E5 2
0 4 C5 2
1 0 C3 8
2 0 C5 1
```

| Line | Meaning |
| --- | --- |
| `title <text>` | what the screen shows (14 characters fit) |
| `bpm <20..400>` | tempo; must come **before** the notes it applies to |
| `v0..v2 <wave> <volume>` | waveform and level for that voice, 0..255 |
| `<voice> <start> <note> <length>` | one note |

Waveforms: `square`, `pulse`, `triangle`, `sine`, `noise`. Notes are `C4`, `F#3`,
`Bb5`, or `R` for a rest. Start and length are in **sixteenths**.

Three voices is what the mixer has. Voice 0 is the effects, so a song uses 1 and
2 - the third is there for the noise tick that most of these tracks carry.

## Playing

Menu, then **Music** (the last item).

| Control | Does |
| --- | --- |
| up / down | next or previous track |
| button | play, or pause |
| hold left | back to the menu |

Pausing goes silent rather than holding the note: the mixer's envelope fades it,
so there is no click on the way down or back up.

## Writing a track

`tools/make_songs.py` is both an example and the generator for the built-ins: it
writes `data/music/*.sng` **and** `include/app/builtin_songs.h`, so the songs the
firmware installs are the same files you can read and edit.

The parser reports what is wrong, by name, on the serial log:

```
music: /tama/music/mine.sng: unknown note name
music: /tama/music/mine.sng: a note needs voice, start, name and length
```

A song that will not play is always one of: a tempo set after the notes, a note
name it cannot read, or a line with the wrong number of fields. The host tests
cover each of those cases so the messages stay truthful.

## What is not there yet

- **No SD streaming.** A track is read and parsed once, then lives in RAM. That is
  right for short loops and would need changing for a five-minute piece.
- **No mixing of music and games.** A game takes voice 1, so the two would fight;
  the player is a menu screen, and nothing currently starts a game from it.
- **No volume per track.** The master volume (serial `+`/`-`) applies to
  everything.
