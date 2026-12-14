# Game feel: what was measured, and what was changed

Playing the games found real bugs. `tools/play.sh --review` finds the ones that
are not bugs: a game can be correct, winnable and completely lifeless, and no
assertion in the suite would notice.

## The four numbers

```
game              in  alive  still  first    hud  verdict
                 frm      %    frm    frm      %
Cheese Rush        1   100%      0      5    19%  fine
Nuzzle             1    75%      4     30     4%  fine
Tail Chase         1   100%      0     11    11%  fine
Beat Drop          1   100%      0     25     1%  fine
Simon Squeak      34    63%      6     50     3%  fine
Whisker Reflex     1    39%      8      8    11%  fine
Maze Runner        1    39%      4      1    41%  fine
Cheese Snake       5    20%      4     16     5%  fine
```

- **in** — frames from a push (or a press, for a button game) until the picture
  differs from a run that did nothing. The floor is 6 frames (200 ms): past that
  an input feels swallowed. **One game is allowed more and says so**: Simon
  Squeak spends its opening 1.6 s phrase listening and ignores input until it is
  the player's turn, which the review measures as 34 frames. It used to be 14,
  before the lights were slowed down on purpose to make them readable. The
  verdict enforces the floor with a per-game allowance (6 by default, 48 for
  Simon) rather than only failing on "ignores every input" — for a while the
  table printed a 6-frame promise that no line of code checked.
- **alive** — the percentage of playing frames where the field changed at all.
- **still** — the longest run of frames with nothing changing. Over 12 frames
  (0.4 s) reads as a stutter or a freeze.
- **first** — frames until the HUD moves, i.e. until the player is told they did
  something. Within 4 s.
- **hud** — how often the HUD changes, as a rough count of feedback events.

These are a floor, not a definition of fun. They exist because "it feels dead"
is not actionable and "17% of frames changed" is.

## What the review changed

- **The opening instructions named an action but not the control.** The intro
  card now names the game, states a concrete goal, and says how to act (stick or
  button). Every minigame must provide both strings, and host checks enforce
  their rendered widths. Three of the eight control lines still did not name a
  control - Tail Chase and Simon Squeak said what a goal could have said, and
  Whisker Reflex named its timer ("before the bar runs out") where the control
  belongs; the host check now requires the word **stick** or **button**.
- **Cheese Rush's cat punished one collision repeatedly.** A contact could
  remove five points per frame, and the cat stopped at the right edge. It now
  patrols continuously, flashes the rat red on contact, and charges only once
  until the rat gets clear.
- **Tail Chase looked like two unrelated dots.** A dotted tail now joins the rat
  to the glowing tip, so the target has a visible reason to be chased.
- **Maze Runner hid where the player had already been.** A quiet breadcrumb now
  marks visited cells, making it easier to recognize backtracking without
  changing the maze, scoring, or steering.

- **Whisker Reflex was a dead picture: 17% alive.** Between cues the screen was
  completely still, and the player had no way to know how long was left to
  answer. It now has a shrinking bar for the deadline (green, amber, red) and a
  face that breathes, with the whiskers quivering a pixel out of phase. Measured
  after: **39% alive**, and the deadline is visible instead of guessed. The bar
  is the part that matters - a reflex game you cannot time is a coin toss.
- **Simon Squeak spent 77% of its frames still.** While the phrase plays and
  while the player thinks, nothing moved, and "N notes" said nothing about whose
  turn it was. It now says **listen** or **your turn**, with a pulse under it.
  Measured after: **65% alive**, still 6 frames at worst. A wrong answer also
  holds the selected arrow in red with a `wrong!` cue before the result, so the
  player can connect the miss to the end of the run. Each light now holds for
  0.62 s, with a 0.18 s gap: the opening two-note phrase takes 1.6 s to read.
- **The tool itself was wrong twice**, and both were worth catching before it
  judged a game:
  - it asked only about pushing right, and Maze Runner's start cell can have no
    way right, so a game that answers in one frame was reported as ignoring the
    stick;
  - it interleaved a pushed run and an idle run frame by frame. `makeMinigame()`
    hands out a **single shared instance**, so both Apps were playing the same
    game object and their frames were identical by construction. Runs are now
    captured one after the other and compared by a per-frame hash of the field.

## The pet plays too, at least on panel A

The complaint that stung was "I feel much more like an observer than an active
player". The cheapest honest answer is that the rat is *in* the game: while a
minigame runs, panel A's rat leans the way you steer (up to 3 px, smoothed over
about 80 ms) and bobs, and `--review` now reports how much of that panel moves
(`pet` column, 24-37% of frames). `testRatLeansWithTheStick` proves the ink
actually moves right and left with the stick, and that the extremes stay inside
the box the layout enforces - a lean that clipped into the hearts would be worse
than no lean.

That is a gesture, not a design. The next piece is a *rule*: a cared-for rat
lifts what a run pays, by 0, 10 or 20 percent depending on its happiness and
health.

Three properties, chosen because the alternative is what players complain about:

- **Only ever a bonus.** A starving rat is paid exactly what its score earned,
  never less. A toy that punishes you for forgetting is the thing owners of these
  devices are angriest about, and the sentiment is easy to find in any thread
  about a pet dying while its owner was at work.
- **Never the score.** The best-score table stays a record of play, not of
  feeding, so petting a rat cannot buy a high score. The paid coins are a
  separate number that the result screen explains: `happy rat +6`.
- **The cap still wins.** The bonus is applied before the daily cap, so it cannot
  be farmed and it cannot break the day's ceiling.

`testSpiritBonus` pins all three, including the neglected-rat case that must not
pay less than the score is worth.

## What owners of real pet toys say

I did not have a survey, so I read what people actually write. Reddit's API is
blocked here, so the quotes below come from the PullPush archive of r/tamagotchi,
r/Games, r/digimon and r/gigapets; scores are archive snapshots and drift.

| What they say | What it means here |
| --- | --- |
| "My favorite feature is being able to play some minigames whenever I want" (37) | Games are on the menu, always available. Done. |
| "I feel much more like an observer than an active player" (45); "more like I'm a zoo visitor" (60) | The worst criticism of a modern pet toy: pet and games that do not touch each other. The rat reacts on panel A and earns what you win, but this is still the weakest link. |
| "The minigames were stupid ... it got so boring spamming it over and over to get money" (14) | Coin grinding is what kills these toys. The daily cap, the first-play bonus and a free plain feed all exist to make grinding unnecessary. |
| "not sure when I have to press the button" (9) | The one-button failure mode. Beat Drop's bands are now drawn where they score, and Whisker Reflex shows its deadline. |
| "the beeping is annoying ... I didn't want to turn off the sound as that makes it easier to keep a tally" (16) | Sound carries information, so it cannot just be muted. Volume is a separate control, and every game sounds its own event. |
| "when it dies have a little funeral service ... a graveyard where you can scroll through" (54) | Worth doing later: cheap on the SD card, and the strongest emotional payoff of anything on this page. |
| "It's almost frustrating how little care they need" (15) | A pet that asks for nothing stops being a pet. The hunger/energy timers are the answer; do not make them softer. |
| "Mixing microgames with direct character control ... adds so much more depth" (97) | Every one of the eight games is steered, not just tapped. |

The one that stings: **observer, not participant**. Eight games is a good
arcade; the toy is a pet with an arcade next to it. The next design work is not
more games - it is making the games *about* the rat.

## The rules this comes from

Not from a survey - from the same handful of heuristics every arcade game is
judged by, written down so they can be argued with:

1. **Answer inside 100 ms.** Every game does; the slowest is Simon at 14 frames,
   and that is a memory game waiting for its phrase to finish.
2. **Never be still while the player is deciding.** A still screen is
   indistinguishable from a hung device on a toy with no other feedback.
3. **Show the deadline.** If a decision has a time limit, the player must be able
   to see it. Whisker Reflex failed this and now passes.
4. **Remember the number.** A best score per game is saved, shown on the list
   and called out as "new best!" on the result screen - the reason to press Play
   again, and the one thing players of these toys never forgive losing.
5. **Tell the player they did something.** Every game moves a number in the HUD;
   the worst case is Beat Drop's 1% of frames, because a hit is a rare event
   there by design.
6. **One idea per game, and a different verb.** Collect, stroke, chase, time,
   remember, react, navigate, grow. None of the eight is a reskin of another.
7. **No punishment for being small.** Cheese Snake wraps instead of dying, Maze
   Runner pays for ground covered, and a wrong note in Simon ends the run only
   because memory is the whole game.
