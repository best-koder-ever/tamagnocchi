# Death, the funeral, and the graveyard

The one feature in this toy taken straight from what players of the genre ask
for, verbatim from a thread about virtual pets:

> "when it dies have a little funeral service… a graveyard"

That comment is the whole design brief. A pet that is silently replaced teaches
the player the pet did not matter. A row of small graves teaches the opposite,
and it costs one file and twelve records.

## Why it is built this way

**Death must be avoidable, or the funeral is a trap.** Found while building
this: a fainted rat could only be revived with a medicine item from the shop. A
player who had none had no move left but to watch a 24-hour timer run out. The
original plan had three routes back and only one was wired. `Heal` now tries, in
order: the free revive (once per day), then medicine, then the care route. The
toy says `come back tomorrow` when all three are spent, rather than doing
nothing.

**The funeral cannot be skipped.** It takes the screen the moment the rat is
gone, and there is no back, no stick navigation, and no other press but the one
that buries. This is the only screen in the toy that insists on being
acknowledged, and it is deliberate: everything else is optional.

**It waits for a run to finish.** The funeral does not interrupt a game or its
result screen, so a score the player just earned is still seen. It fires as soon
as they leave.

**Burying lands you in the yard**, not back at the pet. Dropping the player
straight onto a brand-new rat makes the old one look replaced, which is the exact
feeling the graveyard exists to avoid. The grave just dug is the top row.

**The name is the biggest thing on the panel.** At scale 3 it is the only word
on that screen that means anything. Names come from a fixed list of 24, chosen
by a counter, because the toy has a joystick and one button and no keyboard. The
name is stored in the **save record** as well as the grave, so a power cycle
cannot rename a living rat — that bug was found on the board, not in a test, and
there is now a test for it.

**Tone.** Three epitaph bands by care quality: `a good life` (70+), `was loved`
(40+), `gone too soon` (below). A neglected rat is not told it had a lovely
time.

## The picture

The first version of the funeral was a screen of text: correct, and with no
feeling in it. A pet toy's saddest moment should be a picture, so panel A is now
a scene drawn from primitives like the rat — a small headstone with a carved
initial, five flowers standing at its foot with their stems on the ground line,
a mound of earth, and the rat's ghost bobbing above with a halo and two sparkles.

Panel A in the graveyard is a yard: two rows of stones, the near row bright and
the far row dim for depth, flowers in front and one that sways. The front row
fills first, because filling the back one first left three graves looking like
three distant dots.

Layout rules that came out of doing it wrong the first time:

- **A flower's base is where its stem ends.** The first version passed a *base*
  far above the ground, so the flowers floated in the sky like they were pinned
  there.
- **Nothing may touch the last row.** An ellipse one pixel too tall wraps around
  the buffer and looks like a display driver fault, so a test measures the ink
  bounding box against the panel edges at 0, 1, 6, 7 and 12 stones.
- **The stone must be far lighter than the sky** (checked as luma), since a
  headstone the same shade as the background is not a headstone. Petals and
  grass have a floor too.
- **The scene must fill the panel.** "It fits" is also true of a bug that draws
  one flower and stops, so a test requires the ink box to cover a quarter of the
  panel.

## The file

`/tama/graves.txt`, one grave per line, newest first:

```
Nutmeg|42|2|3|74
name   |  | |  `--- care quality at death, 0..100
        |  | `----- day it died
        |  `------- stage reached (pet.h's Stage)
        `---------- minutes it lived
```

Parsing is forgiving on purpose. A power cut mid-write leaves a partial line,
and losing that one grave must not lose the other eleven. A line is skipped if it
does not have five fields or its name is empty.

**Written immediately, not on the save throttle.** Everything else waits up to
five seconds to hit the card. A grave does not: this is the one write where
losing a few seconds means losing a rat.

**Its own file, not a save field.** The yard only grows at one end, it is written
once per death rather than every five seconds, and a corrupt yard must not be
able to cost the player their pet. The save record only carries the living rat's
name and the counter.

**Twelve.** When the yard is full the oldest falls off the end: a list that
silently stops recording is worse than one that forgets its beginning.

## Reaching it

- The funeral appears by itself when the rat is gone.
- `Menu → Graves` lists the yard, newest first, ages right-aligned into a column
  so they can be compared at a glance.
- `G` over serial prints the same records as text, so a bug in the drawing
  cannot hide a bug in the data.
- `D` over serial ages the rat to death through the real update path, so the
  funeral can be looked at without waiting the 24 real hours a fainted rat takes
  to become gone.

## Tests that hold it together

`testGraveyard` — round trip, damaged lines, capacity and ordering, name
generation, epitaph bands, age wording.

`testTheFuneralHappensOnce` — the funeral takes the screen unprompted, the stick
and back cannot leave it, one press buries and starts a new rat, the name
differs, the dirty flag fires exactly once, and the funeral does not repeat.

`testAFaintedRatCanBeBroughtBack` — fainting is recoverable from the menu, the
free revive is once a day, and the refusal is spoken.

`testTheRatNameSurvivesAReboot` — the record carries the name, and a record from
before names existed reads as "not named yet" rather than as blank.

`testGraveyardAndFuneralDraw` — both screens fit the panel, draw every string
they ask for, and clear the contrast floor, at zero graves and at twelve.

All of it on the host. The only thing that needs the board is how it feels.
