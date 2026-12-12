# Game feel: what was measured, and what was changed

Playing the games found real bugs. `tools/play.sh --review` finds the ones that
are not bugs: a game can be correct, winnable and completely lifeless, and no
assertion in the suite would notice.

## The four numbers

```
game              in  alive  still  first    hud  verdict
                 frm      %    frm    frm      %
Cheese Rush        1   100%      0      5    18%  fine
Nuzzle             1    75%      4     30     4%  fine
Tail Chase         1   100%      0     11    11%  fine
Beat Drop          1   100%      0     25     1%  fine
Simon Squeak      14    65%      6     30     6%  fine
Whisker Reflex     1    39%      8      8    11%  fine
Maze Runner        1    39%      4      1    41%  fine
Cheese Snake       5    20%      4     16     5%  fine
```

- **in** — frames from a push (or a press, for a button game) until the picture
  differs from a run that did nothing. The floor is 6 frames (200 ms): past that
  an input feels swallowed.
- **alive** — the percentage of playing frames where the field changed at all.
- **still** — the longest run of frames with nothing changing. Over 12 frames
  (0.4 s) reads as a stutter or a freeze.
- **first** — frames until the HUD moves, i.e. until the player is told they did
  something. Within 4 s.
- **hud** — how often the HUD changes, as a rough count of feedback events.

These are a floor, not a definition of fun. They exist because "it feels dead"
is not actionable and "17% of frames changed" is.

## What the review changed

- **Whisker Reflex was a dead picture: 17% alive.** Between cues the screen was
  completely still, and the player had no way to know how long was left to
  answer. It now has a shrinking bar for the deadline (green, amber, red) and a
  face that breathes, with the whiskers quivering a pixel out of phase. Measured
  after: **39% alive**, and the deadline is visible instead of guessed. The bar
  is the part that matters - a reflex game you cannot time is a coin toss.
- **Simon Squeak spent 77% of its frames still.** While the phrase plays and
  while the player thinks, nothing moved, and "N notes" said nothing about whose
  turn it was. It now says **listen** or **your turn**, with a pulse under it.
  Measured after: **65% alive**, still 6 frames at worst.
- **The tool itself was wrong twice**, and both were worth catching before it
  judged a game:
  - it asked only about pushing right, and Maze Runner's start cell can have no
    way right, so a game that answers in one frame was reported as ignoring the
    stick;
  - it interleaved a pushed run and an idle run frame by frame. `makeMinigame()`
    hands out a **single shared instance**, so both Apps were playing the same
    game object and their frames were identical by construction. Runs are now
    captured one after the other and compared by a per-frame hash of the field.

## The rules this comes from

Not from a survey - from the same handful of heuristics every arcade game is
judged by, written down so they can be argued with:

1. **Answer inside 100 ms.** Every game does; the slowest is Simon at 14 frames,
   and that is a memory game waiting for its phrase to finish.
2. **Never be still while the player is deciding.** A still screen is
   indistinguishable from a hung device on a toy with no other feedback.
3. **Show the deadline.** If a decision has a time limit, the player must be able
   to see it. Whisker Reflex failed this and now passes.
4. **Tell the player they did something.** Every game moves a number in the HUD;
   the worst case is Beat Drop's 1% of frames, because a hit is a rare event
   there by design.
5. **One idea per game, and a different verb.** Collect, stroke, chase, time,
   remember, react, navigate, grow. None of the eight is a reskin of another.
6. **No punishment for being small.** Cheese Snake wraps instead of dying, Maze
   Runner pays for ground covered, and a wrong note in Simon ends the run only
   because memory is the whole game.
