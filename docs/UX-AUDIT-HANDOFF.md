# Gameplay UX audit handoff

This is the working handoff for the minigame and virtual-pet UX review. Read it
before taking the next pass. The user asked for incremental work, real Pico
testing, and notes another AI can continue from. The target board is the single
RP2040 Pico build; the ESP32-S3 is retired.

## First pass completed

- Read `README.md`, `docs/minigames.md`, `docs/game-feel.md`, `TODO.md`, the
  minigame implementation, app screens, simulator, host tests, and hardware
  autotest.
- Ran the desktop game probes across all eight minigames. They all respond and
  finish under their test autopilots. `--review` reports no dead-picture or
  input-response failures. The `eyes` scores are a deliberately unrealistic
  steering diagnostic for most games; do not treat them as normal-player scores.
- Ran the Pico autotest before code changes: **19 PASS, 0 FAIL, 1 MANUAL**. It
  played all eight minigame cores on the board. The manual check is the actual
  display card, which needs a person to look at the TFTs.
- Inspected simulator renders for all eight games plus home, menu, games list,
  stats, shop, Fight, and the candy-machine bonus. This found that the opening
  game hints named goals but did not say how to act, and Tail Chase showed two
  disconnected dots.
- Changed the intro card to show game name, goal, and a concise control/action.
  Each game must now supply both goal and control text; host checks enforce that
  both fit the panel.
- Renamed the main-menu petting action from `Nuzzle` to `Pet`. The old label was
  also a minigame name, so one menu choice referred to two different activities.
- Fixed Cheese Rush: the cat now patrols rather than stopping at the right
  edge, repeated contact only costs five points once until the rat separates,
  and the rat flashes red on a bump. Added a fixed-seed regression check.
- Added a dotted curved tail between the rat and target in Tail Chase and made
  its score larger. Cheese Rush score is also larger for consistency.
- Extended the simulator/golden scenes to render each of the eight minigames
  individually. `test/golden/*.md5` is intentionally updated for the changed
  UI/art.
- Added an on-board App-level autoplay over all eight games, checking that each
  reaches its result screen and earns coins; this complements the existing
  core-only `game_autoplay` check.

## Validation status

Validated on 2026-12-14:

- `bash tools/check.sh`: **1048 host checks passed**, all **24 golden scenes
  passed**, simulator probe/review/bonus passed, palette and pin lint passed,
  Pico product firmware built.
- Updated Pico autotest: **20 passed, 0 failed, 1 manual**. The new
  `app_all_games` reports `results=ff scores=ff paid=ff`, so all eight games
  reached results, scored, and paid coins through the product App on hardware.
  The manual item is `display_visual`, the physical A/B color card.
- Flashed the product firmware back to the Pico after testing. Serial output
  confirmed it is running on `/dev/ttyACM0`, `screen=home`, and the display/audio
  loop is active (`p99=24000us`, `over=0`).
- Used the product firmware's serial input path to open the menu, move to and
  activate `Pet`, and return home. The serial state confirmed each screen
  transition. This exercises the real App loop, though the physical panel still
  needs an eye check.
- PlatformIO's picotool upload could not access the board in BOOTSEL mode on
  this machine. Resetting the Pico with a 1200-baud touch, then copying the
  built UF2 to `/media/m/RPI-RP2/firmware.uf2`, worked. The path may need a
  second copy attempt while the drive remounts.

## Next pass

1. The user confirmed the panel alignment looks correct. Preserve 12 MHz SPI,
   both offsets `(0,0)`, and both portrait rotations; no more display tuning.
2. Latest code and build are complete: `bash tools/check.sh` passed 1049 host
   checks, 24 golden scenes, simulator probes/review/bonus, palette and pin lint,
   and the Pico build. The built UF2 was copied over USB with a matching SHA-256.
   Serial confirms `screen=home`, `sd=yes`, and the product loop is running.
3. The host regression now creates a Cheese Snake self-bite with U-L-D and checks
   for the coral `NIP!` pixels. If possible, confirm the cue on the physical TFT
   during a bite; the display stream is not captured in software.
4. Continue hardware play with Simon Squeak's listen/repeat cycle and Maze
   Runner's held directions; check whether the screen says whose turn it is and
   makes a wrong move or wall bump clear. Follow with the pet-care loop and
   separate `Fight!` activity.
5. After each play session, update this handoff with the input pattern, result,
   score and any user observation. Simulator autoplay proves reachability, not
   that the mechanics feel intuitive.

## 2026-12-14 live-play follow-up

- A mistaken serial `x` command cycled panel B's saved column offset. The earlier
  claim that `(2,0)` was original was wrong: it was printed after `x` changed
  it. B was nudged back to `(0,0)`; A stayed `(0,0)`, both rotations are 0, and
  the diagnostic pattern is off. The user now confirms the picture looks good.
  Keep the known 12 MHz bus and do not touch either panel's offsets or rotation.
- The 6 MHz bus trial was global and did not fix the panel-specific shift; it
  also had a slower `p99=46 ms` diagnostic sample, so the known 12 MHz build was
  restored. The product firmware was left running on the Pico.
- Exploratory product-path results: Cheese Rush 5, Nuzzle 0 on two direction
  sweeps, Tail Chase 0 with a short cardinal sweep, Beat Drop 147 from taps
  about 0.48 s apart, Simon Squeak ended at 0 after guessed directions, and
  Whisker Reflex 312 with a random direction about every 0.42 s. Maze Runner
  ended at 4 after a U/R/D/L cycle. These scores are not calibrated difficulty
  measurements: the operator could not see the TFT, and USB direction commands
  inject one frame each rather than holding an analog stick. The display is now
  readable, but these earlier scores still are not calibrated results.
- Manual Cheese Snake run on the product firmware: restarted from its result
  screen, then sent `up, left, down, right` turns in a repeating square pattern
  about every 2.7 s. It reached the normal result after 30 s with one cheese,
  score 60, and +7 coins. This confirms the live timer, turns, cheese scoring,
  result and payout path; the square pattern was exploratory, not a measure of
  expected skill score.
- After adding `NIP!`, replayed a short up-left-down loop after the instruction
  card, then let the run finish. It reached the normal result with score 0. This
  was intended to bite the tail; no UART field reports the bite, and I cannot
  capture the TFT output here, so the visual cue still needs the user's eye.
- A self-bite previously only flashed the snake's head pink. Added a visible
  coral `NIP!` cue while the flash is active to explain why its length drops. This
  still needs a hardware visual check during a bite.
- Manual Nuzzle run with serial-generated held stick input: held right/left for
  alternating 2 s spans over the 20 s run. It scored 64 and paid 7 coins. The
  held-left tail of the script backed through the result and game list to home;
  neutral input itself does not trigger back. Reworded the intro control to
  `sweep stick back and forth` so the motion is less ambiguous.
- The high-rate serial drive briefly increased the live governor to `p99=28ms`
  and 32 over-budget frames; this was caused by the scripted USB input stream,
  not observed with ordinary stick input. The product firmware was reflashed
  after the wording change and is currently at `screen=home`, SD mounted.

## Current diagnostic baselines

Run `tools/play.sh --review`, `tools/play.sh --probe`, and `tools/play.sh --bonus`
for the current numbers. The review tool's thresholds are minimum indicators,
not proof that a game is fun. Keep notes about which actions a new player tried
and where they hesitated; do not infer fun from a high autopilot score.

## 2026-12-14 continuation

- **Maze Runner breadcrumb:** already-visited cells now keep a small muted
  blue-green dot so a player can recognize backtracking. It reuses the scoring
  `seen_` state. Added a host pixel regression and updated the Maze Runner
  write-up and golden frame.
- **Validation:** `bash tools/check.sh` passed **1051 host checks**, all **24
  golden scenes**, simulator probes/review/bonus, palette and pin lint, and the
  Pico build. The generated `firmware.uf2` was copied over USB with matching
  SHA-256 `45b528a10e339c2d16cbdaa021f13f5668f44fb150bc61338b5a4786702d5909`.
  The re-enumerated app reported `screen=home`, `p50=15000us`, `p99=24000us`,
  `over=0` at boot. No panel offsets, rotations or SPI settings were changed.
- **Maze Runner on the updated Pico:** after the intro, sent one-frame taps
  `up,right,right,down,right,up`; result was `score=2`, coins rose 274→275.
  This verifies the live input/result path, not route-finding or fun: the agent
  cannot read the TFT pixels from USB serial. The earlier unmodified build with
  `up,up,right,right,down,left` ended at score 4.
- **Fight:** opened through `Menu → Fight!`, started a round, chased right and
  tapped punch. A real match status showed both health bars moving and a meter
  building. The user watched and said the Fight game is good. Stop tuning it.
- **Still open:** manually play Simon Squeak while someone can read the two
  lights from the TFT; serial status does not expose the sequence. Then review
  pet care on the actual home/menu screens. Do not repeat display-offset work.

## 2026-12-14 Simon and Nuzzle follow-up

- **Simon Squeak was too quick to read.** The opening two lights used to take
  about 0.88 s; they now take 1.6 s total (0.62 s lit, 0.18 s between lights),
  and a run gets 60 s. The red wrong-direction cue remains visible for 0.85 s.
  The host suite checks that the first light remains on for at least 35 frames.
- Updated the simulator error scene to wait long enough for the slower first
  phrase, then deliberately answer incorrectly. Inspected its rendered frame:
  the selected `left` tile is red and `wrong!` is visible. Golden scene updated.
- **Nuzzle spring-centre bug:** a real joystick sweep crosses centre between
  deflections. The game used to forget the previous direction there, so normal
  back-and-forth strokes did not score. It now remembers the last pushed
  direction through centre while hiding the movement trail when the stick is
  centred. Host regression covers right → centre → left.
- `bash tools/check.sh` passed **1054 host checks**, **25 golden scenes**,
  simulator probes/review/bonus, palette and pin lint, and the Pico build.
- Flashed `.pio/build/pico/firmware.uf2` through BOOTSEL. Source and copied UF2
  SHA-256 both equal
  `ad5c3d21b920b5cc5cb7b588d25d7af4c411e66a4f9a3e2e24b5b3fc1893d6f6`.
  The product app restarted on `/dev/ttyACM0`, `screen=home`, with `p50=15ms`,
  `p99=24ms`, and `over=0` at boot. No panel offset, rotation, or SPI settings
  changed.
- Started a fresh Simon run through the product menu; USB reports `screen=game`.
  The serial path cannot reveal the random arrows and there is no TFT screenshot
  capture here. **Do not record the Simon sequence as manually verified until a
  person confirms what they saw on the panel.** Latest user feedback was that
  the previous attempt was missed; the new slower opening was started for a
  second visual attempt.
- **Next:** obtain the user's visual read of Simon's first two arrows if they
  are still watching; otherwise restart once and coordinate before the first
  phrase. Then exercise Maze wall/backtrack feedback and inspect care actions
  from the home/menu. Preserve the now-confirmed display alignment and stop
  around 90% usage at a clean checkpoint with this handoff updated.

## 2026-12-14 checkpoint near the requested usage limit

- **Maze wall feedback:** an attempted move into a wall now flashes the rat red
  and shows `wall!` for 0.45 s above the grid. The simulator frame is clear and
  unclipped. Added a host pixel check and a dedicated `mazewall` golden scene.
- Final `bash tools/check.sh` after these edits: **1055 host checks passed, 0
  failed; 26 golden scenes; simulator probes/review/bonus passed; palette and
  pin lint passed; Pico build OK.** `git diff --check` was clean.
- Latest product UF2 SHA-256: `6d4f45d37712aa3dc1d1cd2662c3a5a6e4973d7410335e5eed59d8ff0844c687`.
  Copied through BOOTSEL with an identical destination hash. App restarted on
  `/dev/ttyACM0`, `screen=home`, `p50=15ms`, `p99=24ms`, `over=0` at boot.
- On the latest build, navigated to Maze and sent `up` at its start cell's outer
  wall; serial reported `screen=game`, then the normal timer reached
  `screen=result` with score 0. This verifies the live Maze timer/result path;
  the visual cue itself cannot be read over USB, so wait for the user to confirm
  what appeared on the TFT.
- Nuzzle hardware probe: a right-to-left sweep produced result `score=8`, `+1`
  coin. Multiple later sweeps were attempted, but the eventual status had
  returned to `home`; do not claim every stroke was counted or use this as a
  normal-player score. The host test covers right → centre → left directly.
- The slower Simon run was started, then ended at score 0 without a confirmed
  arrow sequence. Do not mark the manual sequence test complete. Its game
  timings, simulator error frame, and wrong-answer cue are checked in code.
- Pet action was reached from the product menu via serial; the app remained on
  the menu and the wallet stayed at 276 coins. Serial does not report the
  happiness delta, so this is navigation evidence only.
- Usage at checkpoint: **88%**. The user asked to stop near 90% at a clean point.
  Keep the TFT offsets/rotation/SPI untouched. Next pass should first collect a
  human visual confirmation of Maze `wall!` and Simon's opening lights, then
  verify the pet-care stat change through a visible state or suitable serial
  diagnostic before adding more changes.

## Handoff for the next AI — start here

Current usage check on 2026-12-14: **89%**. Keep this pass short and stop at a
clean checkpoint near the user's requested 90% limit. No code change is needed
until the visible gameplay checks below reveal a concrete issue.

1. Ask the user what they saw on the real TFT for Maze's `wall!` cue and
   Simon's first two lights; serial cannot verify either image or sequence.
2. If not yet seen, arrange one short hardware run at a time so the user can
   watch. Record only what the user actually reports.
3. Then inspect Pet/care feedback on the physical home/menu screens. Serial
   navigation alone does not prove that the stat changed visibly.
4. Preserve both TFT offsets at `(0,0)`, portrait rotations, and 12 MHz SPI.
   Fight is already approved by the user; leave it alone.
5. Before ending, add a dated note with the observed input/result and any
   verified build or hardware evidence. Do not mark visual checks complete
   without a human confirmation.

## 2026-12-14 follow-up pass (second AI, after the overnight pass)

Read `c64753d` and `fc31976`, then re-ran the gate on the same tree before
changing anything: **1055 host checks, 26 goldens, `--bonus` PASS**, and
`.pio/build/pico/firmware.uf2` sha256 `6d4f45d3…` matched the hash in the note
above, so the board was already running the pass under review.

### The three things that pass left open

1. **Three control lines did not name the control.** Tail Chase said "steer
   toward the glow", Simon Squeak "push each direction", and Whisker Reflex
   "before the bar runs out" (a timer, where the card's third line should say
   how to act). Reworded to `steer stick to the glow` (99 px), `push stick each
   direction` (103 px), `push stick before bar ends` (107 px). The host test now
   requires every `controlHint()` to contain **stick** or **button**; reverting
   one of the old strings fails it.
2. **`--review` printed a 6-frame response threshold it did not enforce**, and
   Simon Squeak had moved from 14 to 34 frames when its lights were slowed on
   purpose. The verdict now fails a value over the allowance: 6 frames by
   default, **48 for Simon Squeak** (its 1.6 s opening listen phrase is measured
   at 34), and the printed threshold names that exception.
3. **The pet-care loop could not be checked over serial**, which was the open
   item in the previous handoff. `STATE` now prints
   `hunger= happy= energy= clean=` (whole percent - the product printf has no
   `%f`).

Also added: an `intro` golden (scene plays Whisker Reflex and stops at frame 40,
inside the 2.5 s card) so the three-line card layout and its wording are a
pixel test. It is now **27 golden scenes**. Before this the card only appeared
incidentally in the `simon` scene, which is also why the Simon control rewording
changed `simon.md5`.

### On the board, after reflashing (UF2 sha256 `804981e0…`)

- `STATE` after boot: `hunger=87 happy=100 energy=0 clean=0 mood=HUNGRY`.
- **Feed** (menu, first item): `hunger 87 -> 72`. **Clean** (third item):
  `clean 0 -> 100`. Both are now numbers on the console rather than a claim.
- **Pet**: `happy 100 -> 100` - the meter is at its ceiling, so nothing can move.
  That is the clamp, not a missing effect; `testPettingRaisesHappiness` asserts
  the host path (80 -> 88). **Play** was not pressed: `energy=0` and play refuses
  below 10.

### Still open (needs a person at the TFT)

- Maze Runner `wall!` + red rat, Simon's first two lights at the new speed,
  Cheese Snake `NIP!`, Cheese Rush red rat on the cat. Serial has no pixels.

### Cheese Rush started on top of the cat (found during the visual checks)

While setting up the bump-flash check, the host harness showed the rat flashing
red on the **first frame of every run, on every seed**: the cat's patrol began at
`x = 64`, exactly the rat's column on the cat's row (`y 118` vs the rat's 120).
Nothing was charged at score 0, but the player saw a red rat the moment the
instruction card cleared and had not touched the stick.

Fixed: the patrol now starts at the far end of its sweep (`x = 112`, `cos`
instead of `sin` about 64). `testCheeseRush` now asserts the run opens on cheese
(score 10 at seed 3) and only then drives the rat into the cat for the single
five-point charge, the red flash and the no-second-charge rule. The `game` and
`result` goldens were refreshed for the cat's new start position; `docs/minigames.md`
records it.

### Confirmed on the real TFT by the user (2026-12-14, this pass)

- **Maze Runner**: the rat turned red and the word `wall!` appeared above the
  maze when held into the top wall. (Sustained while held: the 0.45 s cue is
  refreshed every 0.16 s repeat.)
- **Simon Squeak**: the opening two lights could be read clearly at the new
  speed - "slow enough", which was the reason 14 frames became 34.
- **Cheese Snake**: `NIP!` appeared at the top and the head flashed after a
  U-L-D self-bite.
- **Cheese Rush**: the rat flashed red on contact with the cat, more than once
  across a left-right sweep.

All four are now human-confirmed rather than autopilot-confirmed. The board was
reflashed for the Cheese Rush fix (UF2 sha256 `0d2987e3…`) and left on `home`.

## 2026-12-14 the cat chases the rat (user request)

"In cheese rush the cat chase the mouse, so that needs to be fixed."

The cat used to patrol a fixed wave (`64 + 48 cos 1.4t`) - something the player
could stand next to and read, and the game never punished a rat that hovered on
the floor. It now **chases the rat's column** at `kCatSpeed = 42 px/s` (the rat
is 90 px/s at full deflection) along its own row, clamped to `kCatMin..kCatMax`
= 15..113 so the 9 px body stays on the panel. Start position is the far end
(x = 113), so the run still opens on cheese, not on the cat.

Measured: the probe still puts `hands` at **1105 of 1305 perfect (85%)** - above
the 80% floor - and `--review` stays at 100% alive, 1 frame to answer.

Two test drivers changed with it, and both because the old driver was a rat that
oscillates around one column, i.e. exactly what a chasing cat catches:

- `testCheeseRush`'s "full deflection reaches cheese" now sweeps along the top
  of the field (score 20 over 30 s where the diagonal was 0);
- `testAppActions` and the `result` golden scene drive with the game's own
  autopilot (`gameInputForTest`) instead of the rolling diagonal.

New check: a rat that stands still is caught inside 3 s (the red flash is the
witness - the score clamps at zero). Goldens refreshed: `game`, `result`.

### Save throttle dropped the dirty flag (found while checking persistence)

After reflashing the chase build the board came back on `coins=80 earned=290
hunger=5` where the screen had said `coins=283 earned=283 hunger=78` - the card
held an older record. Saves themselves work (Feed, then a quick reboot, kept
`hunger 6 -> 0`; a Cheese Rush run kept `coins 80 -> 81`).

The cause found by reading the frame loop: `app.consumeDirty()` **clears** the
flag and returns whether it was set, and main.cpp tested it *before* the
3-second throttle:

```cpp
if (app.consumeDirty() && nowMs - g_lastSaveMs >= kSaveIntervalMs) writeSave();
```

so any change that landed inside the interval had its flag eaten and no write -
lost until something else set the flag again. Fixed by testing the throttle
first (short-circuit means the flag is only consumed when a write is allowed,
and otherwise waits for the next frame). Not reproduced on the bench by hand -
it needs a change within 3 s of a write, which is awkward to time over serial -
but the old order cannot be right.

## 2026-12-14 the cat hunts in two dimensions (user feedback)

"The cat does not chase the rat it just moves side to side. Implement some
intelligence so it is harder."

True: the previous version only moved along x at y 118, so a rat anywhere above
that row was safe and the cat just shadowed its column. The cat now hunts:

- **2D**: it steers straight at an aim point = the rat's position + its stick
  velocity times `kCatLead = 0.16 s`, clamped to the field - it cuts the corner
  on a rat that runs rather than following it;
- **speed ramp**: `kCatSpeedStart 30` to `kCatSpeedEnd 54` px/s over the 30 s
  (the rat is 90 at full deflection). The first attempt was 46 -> 88 and the
  player's verdict on the board was **"it follows well but the cat is too fast,
  the rat gets caught all the time almost"** - slow square steering was in
  contact 7% of the run against 1.6% at the slower setting;
- **bounds and start**: `kCatMin..kCatMax` 15..113, `kCatTop..kCatBottom` 27..140,
  starts in the far corner (113, 27), so the run still opens on cheese.

Measured at 30 -> 54: a still rat is caught at 3.03 s; a rat that goes up for
0.5 s and then stops at 1.90 s (the row-only cat never caught that); up-and-right
into the corner bumps at 0.77 s. Greedy autopilot ~1250 a run; probe "hands"
1170 of 1240 perfect (94%, floor 80); review 100% alive. The still-rat check
window had to grow to 4 s for the slower cat.

Tests: the "still rat" check now also checks the vertical chase (up, then stop),
the contact scenario moved to the corner it starts in (bump at frame 45), and
the full-deflection check drives with the game's autopilot since a scripted
sweep is caught. Goldens refreshed: `game`, `result`.

## 2026-12-20 the colour layer, Little Book and two ports

The "more games and cooler graphics" pass is finished and pushed. Eleven games
now, all passing the same gates.

What was built, in the order the plan took it:

- **The colour layer** (`include/gfx/palette.h`, `tilemap.h`, `blitLut`,
  `ditherRect`): the PICO-8 16-colour palette, a 256-entry LUT per palette so a
  sprite or a tile costs one table lookup per pixel, and a 4×4 Bayer dither that
  stays anchored to the canvas rather than to the rectangle. `tools/spritec.py`
  turns PNGs into sprite headers and `--check`s them; a tile field benchmarked at
  50 µs for a full screen on the host.
- **Content on the card** (`include/core/pack.h`, `tools/embed_text.py`): one
  line/word/integer reader for every pack, a copy in flash as the fallback, and
  `/tama/levels/<name>.lvl` + `/tama/stories/<name>.story` installed by the
  product at boot if missing.
- **Little Book** (a branching story of 10 scenes, 2 endings, 179 words, read
  off the card): the format and engine are in `docs/stories.md`, the skeleton in
  `data/stories/little-book.story`. The user fills in the content.
- **Millipe** and **Nineteen44** — two Arduboy ports, both "design only, code and
  art ours" (`docs/game-sources.md` records the licences and what was kept).
- **Eight save slots → sixteen** in the same 128-byte record, so the newer games
  keep their bests too.

The measurements worth knowing before touching these again:

- Nineteen44 took three rounds of balance to become fair, and every one of them
  came from a number: bullets 15 → 10 and rams 25 → 12 (a bot with instant
  reactions died about one run in two at 30 Hz before), fighters fire once on the
  way down instead of reloading every 2–3.8 s, shots cost 3 ammo instead of 4,
  and power-ups drop from every second kill and go to the meter the player is
  shortest of. They used to spawn on a timer, which made "doing nothing scores
  nothing" false — the idle plane was collecting them.
- The autopilots steer with a proportional stick (`lean()`), not bang-bang: at
  3-frame holds a bang-bang stick overshot on every decision and never settled
  on the column.
- On the board, after flashing: `game_autoplay games=11 winnable=11 best=1740`,
  `app_all_games results=07ff scores=07ff paid=07ff`, `boot free=145304B`,
  20 passed 0 failed 1 manual. Nineteen44 loaded
  `/tama/levels/nineteen44.lvl (559 bytes)` from the card and reached Result with
  score 10 on twelve blind presses.
- One stale number on this particular board: `best:` shows Cheese Rush=16179.
  No firmware in the repo can score that (the autopilot's perfect run is 1240
  and `score_ += 10` per cheese), so it is a leftover from an older build's save
  record, not a live bug. Worth clearing the save if it bothers anyone.

Next: the story content (a 10–20 minute book is 1800–3600 words; the skeleton is
179), and whatever the candidate short-list turns up next — `docs/game-sources.md`
has the register and the licences.
