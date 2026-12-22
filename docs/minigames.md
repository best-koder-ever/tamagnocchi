# Minigames: orientation, field and sizing

Answers one question — **will the portrait 128×160 field carry every minigame we
plan?** — with evidence, the measured state of each game, and the rules a new
game has to follow.

## The short answer

**Yes. Portrait is the right choice here, and it is not a compromise.** 128×160
is 4:5, a near-square portrait rather than a tall strip, and none of the six
planned games is a side-scroller, which is the only genre that really needs
width.

## Why landscape looks like the obvious answer, and is not

Every mainstream handheld is landscape:

| Device | Resolution | Orientation |
| --- | --- | --- |
| Game Boy | 160×144 | landscape |
| Game Boy Advance | 240×160 | landscape |
| Nintendo DS | 256×192 ×2 | landscape |
| Nintendo 3DS | 400×240 / 320×240 | landscape |
| PSP | 480×272 | landscape |
| PS Vita | 960×544 | landscape |
| Playdate | 400×240 | landscape |
| Analogue Pocket | 1600×1440 | landscape |
| Evercade | 480×272 | landscape |

That uniformity is **heritage, not ergonomics**: it follows from side-scrolling,
racing, fighting and 16:9 video. The clearest evidence is that the Analogue
Pocket's panel is exactly ten times the Game Boy's 160×144 in the same 10:9
ratio — the ecosystem locks the shape.

## But the genres we are building were born in portrait

The decisive evidence runs the other way. The classic **maze and chase** games
were designed on *vertical* monitors: Pac-Man's screen was "installed 90 degree
rotated clockwise" at 224×288, and Donkey Kong, Galaga, Space Invaders and
Centipede used the same vertical convention. Maze and snake are the two genres
we plan to add, and portrait is where they lived.

Virtual pets are the other relevant precedent, and they are **squarish and
tiny**, with icon chrome framing a small central stage — not tall playfields and
not side-scrollers. (Modern models such as the Tamagotchi Uni are widely
reported as small colour LCDs, but I could not verify their resolution from a
primary source, so no number is claimed here.)

**Portrait helps:** vertical movement, falling objects, stacked lanes, top-down
mazes, one-axis play. **Portrait hurts:** side-scrollers, racing, wide boss
arenas, horizontal shooter waves. We have none of the latter.

## Why not one panel per orientation

No shipping device mixes orientations across screens; the Nintendo DS instead
rotates the *whole unit* for "book mode" in *Hotel Dusk: Room 215*. Rotating
content 90° inside a fixed clamshell would make the player tilt their head, so
both panels stay portrait. Per-panel rotation exists in the driver for the one
legitimate use — a module mounted upside down — not for gameplay.

**Landscape is reserved as a per-game exception** if a future game (a racer, a
wide arena) genuinely needs it. It would be a deliberate, isolated piece of work,
never a default and never for both screens at once.

## The field contract

`include/core/minigame.h`:

```cpp
constexpr int16_t kFieldLeft   = 6;
constexpr int16_t kFieldRight  = gfx::kPanelWidth  - 6;    // 122
constexpr int16_t kFieldTop    = 18;
constexpr int16_t kFieldBottom = gfx::kPanelHeight - 14;   // 146
```

The top rows are the arcade band (score and clock, see below), the bottom 14 for
a floor band, a hint or the level counter. Anything interactive lives inside the
field.

**This was a real bug, not a formality.** Cheese Rush spawned its cheese only in
rows 20–100, so 37% of the portrait panel could never contain anything. Using the
whole field is slightly *harsher* play — the autopilot's score fell from 1760 to
1330, because targets are now spread further apart. That is the honest trade: a
bigger field is harder, not easier, and it stops half the screen being scenery.

## The HUD: one picture per meaning

`include/gfx/hud.h` is the furniture every game draws its numbers with. The rule
is one picture for one meaning, the same picture in every game:

| Picture | Means | Where |
| --- | --- | --- |
| gold star + digits (scale 2) | the score | top left, `hud::score()` |
| draining hourglass + two digits | the clock | top right, `hud::clock()` |
| heart | a life / affection | Millipe's lives, Nuzzle's hearts |
| flame + `xN` | a streak / multiplier | Beat Drop, Whisker Reflex, the fight |
| flag + digits | level, maze, wave | Maze Runner's bottom strip, Millipe's banner |
| pips | a count of something (phrase length, snake length, timed hits) | Simon, Cheese Snake, the fight |

The first pass wrote the HUDs as text - "3 hit 2 miss", "%us", "length 7",
"wave 2", "maze 2", "your turn" - and that is a stats dump, not a game: a child
playing has to parse a sentence while something is moving underneath. Icons plus
numbers are read in a glance and are the same in all eleven games, so the star is
always the score and the hourglass is always the time.

Things that are *not* stats stay words: the hint line, the instruction card at
the start of a game, the fight's `catch him!`, the finish captions. A picture
says a number; a word says what to do.

Two rules came out of the shape of the panel:

- **Millipe and Nineteen44 use the small band** (scale 1): Millipe's grid starts
  at row 12 and Nineteen44's column is 16 px wide, so the same icons are drawn
  smaller rather than dropped.
- **The hourglass is quantised to the whole second** the digits show. The fight
  skips a HUD redraw when nothing on the panel has changed (`hudSignature`), and
  a sand level creeping down inside the same second is a change the digits would
  not announce. Measured: `testTheHudSkipIsInvisible` failed by 4 px before the
  sand was tied to the number.

Panel A gets the same treatment: the rat's reaction to a run is a ring of gold
stars when it is going well and a blue sweat drop when it is not, instead of
`yes!` and `...`. The result screen puts a star, a coin, a sweet or a heart in
front of the number it belongs to.

## Sizing rules for a 128 px width

From the GBA's 8×8 tile convention and WCAG 2.2 target sizes (which require
24×24 CSS px minimum, 44×44 for the enhanced level):

| Thing | Size | Why |
| --- | --- | --- |
| Tile | 8×8 | 16 across in portrait, 20 in landscape — a 4-tile difference |
| Player sprite | 16×16 | 12.5% of the width; 24×24 is the practical ceiling |
| Anything the player must hit | **≥16 px** | 24 px would be 19% of the width |
| Simultaneous targets | ≤5 ideally | with a forgiving hitbox, 6 is acceptable |
| Font | 5×7 at 8 px pitch | 16 characters across 128 px |

A continuous analog stick with velocity movement removes the motor-accuracy
constraint that target sizes exist to solve; what remains is *legibility*, so the
hitboxes are deliberately larger than the art (Cheese Rush: 15 px art, 18 px
radius).

## Measured state of each game

Two numbers per game, both asserted by the host tests:

- **winnable** — the game's own autopilot (`demoInput`) plays it to the buzzer
  and scores, which is how "is this game any good" became an assertion.
- **animates** — the union of pixels that change between frames over a whole
  run, i.e. where the game actually *does* something.

| Game | Genre | Played score | Animates | Note |
| --- | --- | --- | --- | --- |
| Cheese Rush | top-down collect | 1330 | 97% W × 88% H | was confined to rows 20–100 |
| Nuzzle | analog stroke | 800 | 100% W × 82% H | was 16% H — the rat did not move at all |
| Tail Chase | top-down chase | 1045 | 98% W × 91% H | |
| Beat Drop | timing bar | 1560 | 83% W × 74% H | a horizontal meter by design |
| Simon Squeak | memory, 4 quadrants | 1400 | 89% W × 91% H | four notes, four quadrants; the phrase is heard as well as seen |
| Whisker Reflex | reaction | 1740 | 89% W × 95% H | one glowing whisker, one push, 0.7 s to give it |
| Maze Runner | maze, 7×8 cells | 1470 | 89% W × 95% H | a real carved maze; new maze each time you reach the cheese |
| Cheese Snake | grid chase, 16×18 | 1140 | 90% W × 96% H | wraps instead of dying, and a bite costs the back half |
| Little Book | branching story | 130 | 89% W × 96% H | read, not played: text, a drawn picture, choices; the content is a file on the card (docs/stories.md) |
| Millipe | centipede | 300 | see the review table (97% alive) | port of the Arduboy design: 16×18 cells, 30 s, 5 pips; waves from `centipede.lvl` |
| Nineteen44 | vertical shooter | 360 | see the review table (100% alive) | port of the Arduboy design: 112 px field + 16 px instrument column, 30 s, fuel/health/ammo; waves from `nineteen44.lvl` |

The animation coverage check is the one that earns its keep: it caught Nuzzle
being visually dead, where the only thing that changed on screen was the heart
counter.

The desktop golden renderer now captures a live frame for each of the eleven
games, not just Cheese Rush and Simon Squeak. `python3 tools/sim/golden.py`
compares those frames along with the shell screens, so a rendering regression in
one individual game is visible in review.

## Planned games, judged against portrait

| Game | Genre | Verdict |
| --- | --- | --- |
| Simon Squeak | memory, 4 quadrants | done — and now it *squeaks*: the mixer gives each quadrant its own pitch (C5 E5 G5 C6) |
| Whisker Reflex | reaction | done — 89% × 95%, no memory, no reading |
| Maze Runner | top-down maze | done — **portrait was the right shape**: 7×8 cells of 16 px fills the field exactly, 112×128 px |
| Snake | grid chase | done as **Cheese Snake** — 16×18 cells of 7 px |
| Tail Chase | chase | done, 98% × 91% |
| Beat Drop | rhythm | done |

Nothing on that list needs landscape. The rule for a new game: it must declare
its expected animation coverage in `test/host/main.cpp`, so a game that ends up
squeezed into a band — or one that looks frozen — fails the build instead of
looking wrong on the device.

## Every game explains its goal and control when it starts

A short phrase like "eat and grow" can sound like a title and does not tell the
player whether to move the stick or press the button. The intro card now shows
the game name, a concrete goal (`hint()`), and an input/action (`controlHint()`)
for `kGameIntro` (2.5 s):

- it is a card across the middle of the panel, not a strip over the bottom,
  because a strip drew over the bottom 14 px of a field that was already moving;
- **the game does not run while it is up.** Whatever the card hid would be
  something the player never saw, and the clock starting late is invisible;
- the objective must fit 118 px at scale 2 and the control at scale 1; host
  checks enforce both widths for every registered game.

`testEveryGameExplainsItself` holds both ends of it: a hint exists, it fits, and
it goes away. It also checks that the control hint exists and fits.

## Cheese Rush: the cat hunts, and charges once per bump

The cat used to move right until it hit the screen edge and then stay there, and
touching it subtracted five points on every frame - one 0.3 s collision drained
about 45 points. It then patrolled a fixed wave (`64 + 48 cos 1.4t`), then only
slid along one row, which player testing called out as "it just moves side to
side". **It now hunts the rat in two dimensions**:

- it steers straight at where the rat is **heading**, not where it is: the aim
  point is the rat's position plus its stick velocity times `kCatLead = 0.16 s`,
  clamped to the field, so it cuts the corner on a rat that is running;
- it gets faster as the clock runs down, `kCatSpeedStart = 30 px/s` to
  `kCatSpeedEnd = 54 px/s` against the rat's 90 px/s at full deflection - the rat
  is always faster, and the hunt is the price of standing still to line up a
  cheese. (The first cut ran 46 -> 88 and the player said "the cat is too fast,
  the rat gets caught all the time almost": slow square steering was in contact
  7% of the run against 1.6% now.);
- it aims `kCatLead = 0.10 s` ahead of the rat's stick;
- it stays on the panel (`kCatMin..kCatMax` = 15..113, `kCatTop..kCatBottom` =
  27..140 - the drawn body is 9 px either side of its centre and 9 px above it
  at the ears) and starts in the far corner (113, 27), so the run opens on
  cheese and not on the cat.

Measured on the host: a rat that stands still is caught at **3.03 s**; one that
goes up for half a second and then stops is caught at **1.90 s** (the row-only
cat never would have caught that rat at all); holding up-and-right into the
corner is a bump at **0.77 s**. The greedy autopilot, which walks to the nearest
cheese and ignores the cat, finishes a run on about **1250**; the review model
("hands") lands **1170 of 1240** perfect, 94 per cent, against the 80 per cent
floor.

A continuous contact costs five points once; the rat has to separate before a
new bump can count. `testCheeseRush` covers the repeated contact, both chase
directions (still rat, and a rat that went up first), the run opening on cheese,
and the ±1 vs ±100 input scale.

Two test drivers were rewritten as the cat got smarter, both because the old
driver was a rat a hunting cat is bound to catch: the rolling diagonal finished
on 0, and a top-of-field sweep did too once the cat left its row. The
full-deflection check now drives with the game's own autopilot, and the app and
`result` golden do the same.

## Two player models, and what each one is for

`tools/sim/playtest --probe` plays every game with three models and prints the
scores side by side:

| Column | Model | Use it for |
| --- | --- | --- |
| `hands` | sees instantly, stick has weight (2–4 frames) | **the gate.** A game under 80% of `perfect` here is unfair to a slow hand |
| `eyes` | as above plus 300 ms of reaction, no anticipation | a diagnostic only. Steering games cannot be judged by it: this model holds full deflection until it has arrived, so it overshoots for ever, where a person eases off as they close in. A reflex game is the one place it is the number that matters |
| `perfect` | every frame optimal | the baseline |

`testGamesArePlayableByAHand` asserts the `hands` model scores at least 80% of
`perfect` for every game, so a change that quietly makes a game unplayable fails
the build instead of the player finding out.

## Maze Runner: hold the stick, do not tap it

Two things had to change once the probe could measure it.

- **A push used to move one cell, and the stick had to come back to centre before
  the next one.** A 25-step maze was twenty-five deliberate taps, the score
  measured how fast a hand can click, and the slow-hand model scored **30%** of
  the autopilot. Holding now steps once and then repeats every 0.16 s, which is
  how every maze game on a d-pad has ever worked.
- **The score used to arrive in 200-point blocks, one per finished maze.** A
  player 15% slower than the autopilot finished a whole block fewer, so 85% of
  the running scored 70% of the points. It now pays 2 for ground not yet covered
  in this maze plus 120 for arriving: the number moves as you go, a maze you did
  not finish still pays for the part you walked, and walking back and forth pays
  nothing the second time.
- **Backtracking used to leave no visual trace.** Cells already crossed now keep
  a small muted breadcrumb. It uses the same visited-cell state as scoring, so
  it helps the player see where they have been without adding another rule.
- **A wall bump was easy to miss.** The rat now flashes red and `wall!` stays in
  the strip above the grid for 0.45 s. A dedicated golden frame covers the bump.

The floor for this game is 70% rather than 80%, and that is a property of the
game rather than a concession: the autopilot turns on the frame it arrives at a
corner, a hand needs ~100 ms to swing the stick, and a 7×8 maze has six to ten
corners. `testEveryMazeCanBeFinished` plays eight seeds to prove the carve never
produces a maze with no way through — that is the one bug a player would blame
themselves for.

## Cheese Snake: the ring buffer, and a picture that lied

The body is a ring buffer of the path - the head index advances and the tail is
simply "length cells back" - because shifting a 288-byte array every 160 ms is
work for no reason. Two bugs came out of that, and both were invisible to logic
tests:

- **`length_` was incremented on every step**, so the snake grew by one cell per
  move, filled the grid in two seconds and spent the rest of the run biting
  itself. The probe caught it as a score of 100 out of a possible 950.
- **The draw loop read `body_[0..length-1]` instead of walking back from the
  head**, so the picture showed the first four cells the snake ever visited, for
  ever. The game was running, the HUD clock was counting down, and the screen was
  frozen: the "hands" model scored 1140 while `--dump` showed identical frames
  two seconds apart. `diff <(play.sh --dump snake --at 200) <(... --at 210)` is
  what proved it, and it is worth running on any new game that has state.

The lesson is the general one: an animation assertion on *a game* is not enough,
because a frozen picture still has a moving clock in the HUD. Compare two frames
of the same game and look at the field.

A self-bite cuts away the body behind the contact point instead of ending the
run. The head already flashes pink; a short coral `NIP!` cue now appears between
the HUD and grid so the player can tell why its length dropped.

## Tail Chase: make the target read as a tail

The old frame showed a rat and an isolated glowing bead. The game called the
bead a tail tip, but nothing in the picture connected the two. A dotted curved
tail now leads from the rat to the glowing target, and the intro says to steer
toward that glow. Its golden frame is part of the per-game screenshot set.

## What "field pixels moved by a push" means now

It compares the end state after six idle frames with the end state after six
frames of pushing, so it answers "did the push change anything, compared with
doing nothing?". Subtracting pixel *counts* instead was wrong the moment a game
moved by itself: Cheese Snake reported zero in every direction because its own
motion cancelled the number, which reads exactly like the dead joystick this
column exists to catch. Cheese Snake now reports `u=72 d=72` and `l=0` - left is
the opposite of its starting heading, which the game refuses, and that is
information rather than a fault.

## Beat Drop draws the bands it pays for

The track drew a 16 px green patch while paying 30 points for ±0.05 of the
track and 12 points for ±0.14. So it said "press on green" and then rewarded
presses that were visibly off it. Both bands are now drawn where they score:
the bright green is the ±0.05 band, the dim one ±0.14.

## Simon Squeak, and why it needed the mixer

The phrase is played twice: once in light, once in sound. Each quadrant has its
own pitch - C5, E5, G5, C6, a pentatonic fourth apart - so a wrong note is
audible before it is visible and the player can look away while listening.

That is the first game to use `Minigame::toneHz()`: a game names a frequency for
the current frame and the app hands it to the mixer on its own voice, so a coin
sound and a squeak can overlap instead of cutting each other off. A game still
knows nothing about pins, which is what lets the whole thing be tested on the
desktop.

Two rules the test holds it to, both learned the hard way:

- **A push counts once.** The direction must return near centre before the next
  note counts, so a stuck stick cannot answer a whole phrase - and the demo input
  pushes and releases on alternate frames to match.
- **The lights have to be readable.** Each quadrant stays lit for 0.62 s with a
  0.18 s gap, so the first two-note phrase is visible for about 1.6 s. The full
  growing phrase (35 notes across 2..8) takes about 28 s to show; the 60 s run
  leaves room to answer it at a human pace. The first version ran to twenty
  notes, which took 108 seconds to show and could not be finished in one sitting.

A wrong answer still ends the run, as in the Simon memory game, but now the
selected direction flashes red with a short `wrong!` cue before the result card.
That makes a missed note legible instead of looking like the game simply stopped.

## Little Book: a story, not a reflex

The ninth game is a reading one. Its content is a text file (`docs/stories.md`):
scenes, choices, a picture name, and items that gate choices. Three things are
worth knowing about how it meets the same gates as the action games:

- **It has to look alive while you read.** Nothing moves in a book, so the
  cursor (or the "more text" arrow) bobs one pixel on a four-step cycle that
  changes every third frame. That is 35% of frames changing and the longest
  still stretch is 3 frames — the review's floor is 20% and 12.
- **A slow, latched hand must still press it.** The demo autopilot holds each
  action for three frames, and the game takes the press edge from the button
  being *down* (not from the one-frame `pressed` flag alone), so the review's
  hand model — which latches the input once every few frames — cannot miss a
  press between two latches. Both models reach the ending at 130 of 130.
- **The story reaches an ending by itself.** The autopilot plans a shortest
  path to an ending through the choice graph (items included), and only ever
  picks a row that walks that plan; a story with no way to an ending makes it
  press `Put it down` instead of looping, and the tool says so before that
  happens.

The opening page pays nothing and `Put it down` is on every choice page, so
"doing nothing scores nothing" and "the player can always stop reading" are the
same rule: the button that confirms the chosen row finishes the run when that
row is the last one.

## Millipe: the first port, and the rules that came with it

A centipede on a 16×18 grid of 8×8 cells, 30-second clock, 5 health pips, three
shots in the air at most. The rules are the Arduboy original's, the code and the
art are ours (`docs/game-sources.md` has the licence reason):

- a mushroom takes two hits (+5 on the second), a segment dies in one (+30) and
  leaves a mushroom where it was;
- when a segment dies the piece of body behind it grows a new head that sets off
  the other way, so a hit in the middle splits the centipede in two;
- the head walks vertically, bounces (reversing and stepping one column left)
  off the top, the bottom and a mushroom, and when it is closed in on the left
  it looks along its row to the right for a gap. If there is no gap all the way
  to the right edge it has got through: -1 pip;
- a head already sitting at the right edge waits instead of draining a pip a
  second - the original's `x > 119` wrap would have done that here;
- the wave table (segments, step ms, mushrooms) is `/tama/levels/centipede.lvl`
  on the card; a missing or broken file falls back to the built-in it ships.

Two measurements shaped it. The review first said "long still stretch" at 26
frames: the 0.9 s between waves was a still screen, so the pause now runs out
on a bar that shrinks. And the autopilot leads its shots by how long the bullet
needs to cross the field, because the centipede keeps stepping while the shot
is in the air; with that it scores 295-300 (hands vs perfect).

Millipe's hint is `shoot the bug`, 13 characters: "shoot the centipede" is 150 px
at scale 2 and the card holds 118, which the per-game hint test caught at once.

## Nineteen44: the second port

A vertical shooter in 112 px of playfield with a 16 px instrument column on the
right, a 30-second clock, and three meters to keep alive: **fuel** (burns about
3.1 a second, an empty tank costs health), **health** and **ammunition**. The
design is Simon Holmes' Nineteen44 (Arduboy, MIT); the code and art are ours
(`docs/game-sources.md` has the licence note and what was kept):

- fighters come down one after another, 1 hp, 10 points, one aimed shot each;
  bombers are 3 hp, 30 points, and fire a three-shot spread every few seconds;
- shooting one down every second kill drops a power-up, and the drop is always
  the meter the player is shortest of (+40) plus 5 points. Power-ups come out of
  your own shooting, not a timer - a player who never fires is never handed
  health, fuel or points (this is what makes "doing nothing scores nothing"
  true);
- a plane that reaches the player's row is a ram: -12 health, the plane dies;
  an enemy bullet is -10. Both numbers were picked with a reason: at 15 a
  bot with instant reactions died about one run in two at 30 Hz, at 10 it
  finishes the clock on every seed;
- the wave table (fighters, bombers, speed) is `/tama/levels/nineteen44.lvl` on
  the card; a missing or broken file falls back to the built-in it ships.

What the measurements taught it:

- The bot has to dodge two different things. Bullets and descending planes are
  both scored by how much room is left to the left and to the right of the
  player's row, and the side with more room wins; before that it dodged the side
  away from the threat, which put it at the wall with a second threat inbound.
- The stick is analogue and the bot leans it: full tilt from 11 px of error,
  proportionally less when lined up. Bang-bang steering overshot on every
  decision and never settled on the column.
- Fighters fire once, on the way down. While each one reloaded every 2-3.8 s
  the screen carried two aimed shots a second and the plane died at 10-20 s
  whatever it did.
- Measured after the tuning: `--probe` hands 325, eyes 210, perfect 360 (90%);
  `--review` 100% alive, 0 still frames, first score at frame 2, hud 98%.
  The autopilot finishes the 30 s clock at both 1/60 and 1/30 with 245-495
  points.

Nineteen44's hint is `shoot them down`, 15 characters (118 px at scale 2 - the
exact card width, so anything longer fails the hint test).
