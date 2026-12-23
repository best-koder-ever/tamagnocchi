# TODO

Working list. Pins for every planned item are reserved in
[pins.md](docs/pins.md#planned-not-wired-yet), and the architecture behind the
ordering is in [architecture.md](docs/architecture.md) section 14.

## Upgrades done (12 Dec, second session)

- **Flash size measured, not assumed.** `Boya 0x68`, capacity `0x15` =
  2 097 152 bytes, matching what the build budgets. `f` over serial re-reads it.
- **Comic pages halved.** `.tbc` v2 (shared 64-colour palette) takes the sample
  from 12 888 to 6 564 bytes and the decode from 2 063 us to 1 569 us on the
  board. v1 files still load. Details in [research.md](docs/research.md).
- **Gamma is a switch.** `V` toggles between Adafruit's generic table and the
  ST7735S Black Tab table taken from displaylib_16bit_PICO (GPL-3.0, so only the
  sixteen data bytes, source named). Left at `generic` - the known-good one -
  because only eyes can judge the other.
- **Research written up**: [research.md](docs/research.md) has the licence table,
  the verdicts and the baseline. displaylib is not the driver: direct-write with
  no dirty-row equivalent would halve the frame rate.

## The fight, second pass — the plan (13 Dec)

Asked for: Calvin fights back harder and a little smarter, a one-minute clock,
coins for a win, and a bonus stage where the two of them beat up a candy vending
machine. Broken into steps that each end somewhere testable, because the last
round of fight work found three bugs that only a measurement surfaced.

Two constraints the code imposes, found before planning rather than during:

- **`save::kMaxGames` is 8 and there are exactly 8 minigames**, so there is no
  free best-score slot for the fight. It pays coins through `Session::award()`
  with its own id (8, inside the session's own limit of 32) but keeps no best
  score. Giving it one means save format v3; not in this pass.
- **`Wallet::inventory` has 8 slots and 7 are mapped** (food 1-4, health 5-7).
  Slot 7 is free, so the machine can award exactly **one** consumable without a
  save change: `Candy` (id 17). The machine will still *draw* three different
  sweets, and they all count as Candy. Three separately tracked candies is v3
  territory as well.

### Steps

| # | Step | Done when |
| --- | --- | --- |
| 1 | Clock to 60 s, countdown drawn in the arena, timeout decided on health | a round that runs out ends with the healthier fighter winning, and the seconds are legible on panel A |
| 2 | Calvin harder and smarter | her health loss per round roughly doubles; he punishes her punch recovery; every round still ends in a win for a competent line |
| 3 | Fight pays coins | `Session::award` is called with a fight score, and a good win is worth ~20 coins like the other games |
| 4 | Bonus stage skeleton | 10 s after a win, machine centred and taller than Aurora, her on the left, him on the right, both animated, her punches the only ones that count |
| 5 | Machine health, candy and the explosion | damage tiers drop 1-3 sweets; breaking it pays nothing; leaving it standing pays coins plus Candy |
| 6 | Candy reaches the rat | Candy lands in inventory slot 7 and the result screen says what was won |
| 7 | Verified and documented | host tests for each of the above, goldens refreshed, played on the board, `docs/fight.md` updated |

Order matters: 2 before 3, because the payout follows the difficulty; 4 before
5, because the scoring is meaningless until there is a machine to hit.

### Done (13 Dec, third session)

All seven steps, in order. Measured where it matters:

- **The clock** is 60 s, drawn on the *arena* panel in the well between the health
  bars (46 px bars either side leave 28 px, which is what two digits at scale 2
  need). A timeout says `time up!` rather than pretending it was a knockout.
- **Calvin** went from 37 of her 170 a round to **81**, and her rounds are still
  all wins in 36–41 s. The lesson is in `docs/fight.md`: a frame trace showed him
  bolting 43% of the round, stunned 25%, out of puff 14%, and **able to act only
  13.6%** — so his damage had to come from the bolt's swipe, not from standing and
  trading. Halving his cooldown had moved his swing count by 0.1 a round.
- **The payout** is hits × 4 + 30 through `Session::award`, measured at 28 coins
  first thing and 19 after. The fight still has no best-score slot (8 saved slots,
  8 minigames), so it never claims one.
- **The machine** is 90 px tall against her 62, in bright colours because dark
  glass measured 37% of its area below luma 60. Survival pays; breaking it costs
  the coins *and* the sweets. Candy is catalogue id 17 in inventory slot 7, the
  only free byte there was.
- **Verified on the board**: a round won on time, a press into the bonus, and the
  result screen showing 106 coins from 88 — score 102 = 18 hits × 4 + 30, paid at
  ten a hundred with the rat's 20% and the first-of-the-day 50%.

Two bugs only the board found, both now tested:

- the debug dump's phase-name table had four entries for five phases, so the bonus
  stage printed `phase=none` by reading past the end of the array;
- the attack cooldown stopped counting at zero, and the "he attacks a player who
  never punches" rule was `cool < -0.8`, so it could never fire: an idle round ran
  a full minute with **zero swings**.

Still open, deliberately: **save v3** for a ninth best-score slot and three
separately tracked candies. Neither is needed for the game to work, and both
rewrite the 128-byte record.

### Done (14 Dec, fourth session): the machine is a timing game now

Asked for: take Beat Drop's mechanic into the bonus stage, so a press on the
green square is the hit and the stage is about timing rather than filling it in.

- **A marker sweeps an 88 px track** along the top of the arena, bouncing off the
  ends (0.80–1.05 sweeps a second, re-rolled per stage), and only a press while it
  is over the middle 18% counts as a hit. Only a fresh press: four seconds of a
  held button is one punch.
- **The press is judged on the frame the player saw.** Judged after the marker
  moved, the window was shifted by 33 ms — 39% of a green half-width at the fast
  sweep — and the game ate presses that were visibly on the green.
- **A miss still dents the steel.** Green-only damage meant at most eleven hits
  in ten seconds against a cabinet that took fifteen to break, so the explosion
  and the top tier were unreachable. Now every press costs 7 health and only
  timed ones earn a sweet: a mash wrecks it in a second and pays nothing, which
  is the risk the stage exists for.
- **Sweets come from timed hits**: 3 / 6 / 9 for one / two / three. Measured on
  the sim, a player who never misses gets 9–11.
- One table, `sweetsFor()`, feeds both the payout and panel B's "N sweets if you
  stop", so the screen cannot promise a tier the payout will not pay.
- `testTheBonusStageIsTimed` covers the green, the miss, the held button and the
  mash-to-wreck; `fightbonus` golden refreshed and now played by a timed player.

## Paused here (12 Dec)

Where things stand, so tomorrow does not start by guessing.

- **Everything is committed.** `tools/check.sh` is green: 743 host checks, eleven
  golden images (including the comic reader and its chooser), the playable
  simulator, its probe and its feel review, and the pico build.
- **The board is on the product firmware**, on the home screen, at 30 fps:
  `GOV p50=14000us p99=24000us over=1/2075 level=0`.
- **Eight minigames and a comic reader**, all measured. `tools/play.sh --probe`
  is the fastest way to see whether a game is still playable; the numbers are in
  [minigames.md](docs/minigames.md).
- **The S3 is gone.** Single Pico: two TFTs, stick, button, PAM8403, SD card.
  Everything in this list assumes that.
- **Feel review:** `tools/play.sh --review` prints input latency, how much of the
  screen moves, the longest still stretch and how soon the score moves. Two games
  were fixed from it (docs/game-feel.md) and it now runs inside `check.sh`.
- **Best scores** are per game, in the save record, shown on the games list title
  and as "new best!" on the result. `g` over serial prints the table - verified on
  the board that Beat Drop=90 survives a reboot.
- **The rat plays too:** panel A leans with the stick, and a happy rat lifts a
  run's pay by up to 20% - only ever a bonus, and never the score, so petting
  cannot buy a high score. The result screen says where the extra coins came
  from.
- **Comics:** up to eight on the card, a chooser when there is more than one, and
  `C` over serial copies the built-in one so the chooser can be tested without a
  card reader.
- **Serial quick reference:** `s` state (+`GOV`), `g` bests, `c` comic, `C` copy a comic, `m` music, `j` stick
  watch, `b` button, `u d l r` stick, `0`-`5` effects, `+`/`-` volume, `R` reset.
  Holding left needs a burst: `s.write(b'l'*45)`.
- **Flashing:** `pio run -e pico`, then a 1200-baud touch on `/dev/ttyACM0` and
  copy the UF2 to `/media/m/RPI-RP2`. `pio run -e X` prunes the other envs, so
  build `pico` again after running the `autotest` env.

### Tomorrow, in order

1. **Make the games be about the rat.** Partly done: the rat leans with the stick
   on panel A, and a cared-for rat lifts a run's pay by up to 20% (never less,
   never the score). Still missing: a game whose *rules* change with the pet.
2. ~~A chooser for comics.~~ Done: up to eight, `Menu -> Comics` lists them and
   the app keeps only the names.
3. **Panel-by-panel timing** for comics, so the toy can play a story itself.
4. A **funeral and a graveyard** of past rats, if there is time: the most
   up-voted wish from the same threads (54 points) and cheap on the card.
5. Then the SVG sprite compiler (`tools/svgc.py`) so the rat is drawn from a file
   instead of `Circle` calls.

### Still needs a human, not a test

- Whether the physical stick feels right. `j` over serial prints the raw counts
  and the learned span; that says wiring and scaling, not feel.
- Whether it *sounds* nice. Nobody has listened to the mixer, the effects or the
  music player. Every measurement says the engine is clean; no measurement can
  hear it.

## Next up

- [ ] ~~**M1 - the 3-wire link.** Pico GP0/GP1 to S3 GPIO12/11 plus GND, 115200.~~
      Dropped with the S3.
      `HELLO` + `PING`, CRC counter on the OLED. Gate: 1000 frames, zero errors,
      survives unplug and replug without a reset.
- [ ] **M2 - the pet moves to the Pico.** Screens, joystick and speaker are
      already there. Gate: 30 fps on TFT A, the card survives a link loss.
- [x] **M2 - coins from play.** `core/session` bridges a finished run to the
      wallet and the pet: the daily cap, the per-game first-play bonus and the
      happiness reward all live in tested code. The payout rate was wrong and is
      fixed - 1 coin/100 points paid 2 coins for a good 200-point run against
      food priced 5-40, so the catalogue was unreachable; it is now 1/10.
      The day's takings and the bonus mask are in the save record (format v2,
      still 128 bytes - the payload had 56 spare), so a power cut cannot refund
      the cap and pulling the cable is not a way to farm coins.
      Gate met: 191 host checks, `session_award` on the board plays Cheese Rush
      to the buzzer showing `score=60 coins=9 joy=5/9`, and `save_roundtrip`
      reports `cap=1`.
- [x] **M2 - the product firmware.** `src/app/` holds the whole interface as
      pure logic and drawing; `src/product/main.cpp` is only pins, clock and SD.
      That is why the simulator, the host tests and the board run the same code.
      Six screens, a joystick-driven menu, shop, stats, two minigames, coins,
      and saves that survive a reset - verified on the board at `app_screens
      menu=1 play=1 done=1 coins=6 draw=10110us`, with a real frame costing
      10.1 ms of drawing plus 30.5 ms of bus, matching the 40.5 ms measured.
      Three bugs the board found: the joystick rests at 512 not 2048; `dt` was
      the blit time rather than the frame interval, so the game clock ran at
      ~60% of real time; and every lowercase glyph was blank.
- [x] **M2 - four minigames, and a hook that proves they work.** Cheese Rush,
      Nuzzle, Tail Chase and Beat Drop, chosen from a game list. Each game
      implements `demoInput()` - the input a competent player would give - so the
      simulator, the host tests and the on-board suite can *play* rather than
      flail. That turned two real design bugs into failing assertions: Tail
      Chase paid 144 points for standing still, and the game list had no way to
      prove any game was winnable at all. Gate met on the board:
      `game_autoplay games=4 winnable=4 best=1760 total=5165`.
- [x] **M2 - shop items that do something.** Feed spends your cheapest owned
      food (falling back to a plain feed, so care is never impossible) and Heal
      spends medicine; an item whose effect would not land is refused rather
      than wasted, and a fainted rat refuses both until it is revived. Tests pin
      that, including "Heal with no medicine spends nothing".
- [x] **M2.5 - the frame governor.** `core/governor` holds a 64-bucket
      histogram (1 ms steps), a recent window for decisions and a lifetime
      histogram for reporting, a four-step quality ladder and one `lastSection`
      byte for attribution. Wired into the product, where it owns the frame
      interval. Gate met, measured over five minutes with both panels animating,
      a sound every 20 s and a screen change every 45 s:
      `GOV p50=13000us p99=22000us max=22813us over=0/10139 level=0`.
      Raising the frame rate to 30 fps came out of the same measurement: the
      loop was pacing to 15 fps (66 ms) on a frame budget reasoning that
      stopped being true when dirty rows halved the cost, so half of every
      frame was idle. Measured 30.00 fps afterwards with unchanged percentiles.
      Lowering the row budget from 76 to 56 per panel removed the only
      over-budget frames seen (2 in 6202, `max=35975us`). Three defects the gate
      exposed, all fixed: the section marker was cleared so `culprit` was always
      `none`; the card save was timed outside the frame, so an SD stall was
      invisible; and a recovery threshold of 20 ms sat *below* the 23 ms steady
      state, so quality could never climb back.
      The board now also proves it: on-board check `frame_gate` runs 150 real
      frames plus a screen-navigation phase and reports
      `p50=13000us p99=23000us max=22660us over=0/150 level=0 cold=52060us
      navmax=27909us`, i.e. a warm screen change costs 27.9 ms and fits the
      budget, while a *cold* full draw costs 52 ms - a boot-class frame, which
      is why the governor's warm-up skips the first frames. See
      [architecture.md](docs/architecture.md) section 16.
- [x] **M3 - SD card on GP12/13/14/15 (SPI1).** Reading, mounting and writing
      all work: 100/100 reads, FAT32 mount, 64 KiB write verified, 1036 kB/s
      write / 1103 kB/s read at 12 MHz (the 39.7 kB/s first reported was the
      ~490 kHz floor, not a driver bug). Caveat: after an RP2040 reset without a power
      cycle the card refuses CMD17/CMD18 with R1 0x04, so a reflash needs a
      replug. See docs/hardware.md, "The SD socket on the 1.8\" TFT module".
      Gives saves that survive power-off, and music chosen at runtime instead of
      compiled in.
- [x] **M4a - sound effects in the product.** `core/sfx` holds each effect as a
      note table (a few dozen bytes, no SD read), `hal/audio` only turns a
      frequency into `tone()`. The board runs all nine in 1996 ms against 1996 ms
      predicted and releases the pin. What this does *not* prove is that they
      sound nice - that needs ears, like `display_visual` needs eyes.
- [x] **M4 - the audio engine into the product.** GP6 is a 10-bit PWM DAC: one
      sample per PWM period, 133 MHz / 4 / 1024 = **32.47 kHz**, two DMA channels
      ping-ponging so the buffer swap is gapless and the loop never touches
      audio. Above it, `core/mixer` gives three voices, five waveforms and a
      3 ms / 12 ms envelope so a note can only ever ramp from zero and back.
      Gate met and measured on the board: **32 462 Hz** against 32 470
      configured, PWM measured at 32 400 Hz, one refill costs 149 us (2 % CPU),
      idle duty a constant 512 so there is nothing to hear at rest, and 30.0 fps
      with **zero frames over budget** while effects played.
      "No click" is an assertion rather than an opinion: the host tests reject a
      release step bigger than the square wave's own edges, and require exact
      zeros when idle. What this still cannot prove is that it *sounds* nice -
      that needs ears, like `display_visual` needs eyes.
      Four traps are written up in [audio.md](docs/audio.md): a chained DMA does
      not reload its transfer count, `dma_channel_is_busy()` is not a liveness
      test for ping-pong, a uint32 overflow faked a 3x rate error, and `delay()`
      yields to USB and made a good engine look five times slow.

## The S3 is not part of this build

The ESP32-S3 companion (its OLED, its microphone, music streamed over the link)
was dropped: the toy is the Pico, two TFTs, the joystick, the button, the PAM and
the SD card, all in one box. Any plan line that still mentions the S3 is history,
not a to-do. [architecture.md](docs/architecture.md) keeps the old design notes
because the reasoning is still useful, but nothing in this list depends on that
board any more.

## Hardware to add

Ordered by fun per hour of work. Costs are rough and all small.

- [ ] **Shake sensor** - already owned.
      Digital output to **Pico GP3** (`INPUT_PULLUP`, closes to GND).
      If it is an analogue-only module that will not work: every ADC pin on both
      boards is taken, so use the module's `DO` pin, or swap the sensor.
      Unlocks: shake it awake, "put down" and "picked up" states.
- [ ] **Vibration motor** - coin ERM through one transistor on **Pico GP2**.
      PWM so the strength can vary; flyback diode across the motor.
      Unlocks: a heartbeat you can feel, feeding, alarms.
- [ ] ~~**S3 music into the PAM**~~ - dropped with the S3. Music is the card's,
      played by `core/song` through the same mixer as everything else.
      (Original note: GPIO7, hardware PDM at 1-3 MHz, summed into
      `L` through its own 4k7 + 1 uF. Four parts, all already owned. Do it after
      M4 and the link. Sheet:
      [wiring-pico-s3-audio-sum.svg](docs/wiring/wiring-pico-s3-audio-sum.svg),
      reasoning in [architecture.md](docs/architecture.md) section 17.
      Unlocks: music that is not limited by the Pico's flash, and effects on top
      of it.
- [ ] **I2S microphone** (INMP441) - no pins reserved for it on the Pico any
      more; it would need the free ADC/PIO pins listed in pins.md.
      Unlocks: the pet hears you - noise level now, clap or whistle later.
- [ ] **IMU** (MPU6050 / LSM6DS3) on the sensor I2C bus, **Pico GP4/5**.
      Unlocks: tilt to play, turn it over, step counting.
- [ ] **Light sensor** (BH1750, I2C) on the same bus.
      Unlocks: sleeps in the dark, wakes at sunrise.
- [ ] **Barometer/temperature** (BME280, I2C) on the same bus.
      Unlocks: the pet notices the room.
- [ ] **NeoPixel ring** on **Pico GP8** (PIO driven).
      Unlocks: mood glow through the case.
- [ ] **Fuel gauge** (MAX17048, I2C on the Pico's free pins) - with M5.
      Unlocks: a battery percentage that is actually true.
- [ ] **NFC reader** (RC522 or PN532) - *maybe, much later, if at all*.
      Unlocks: feed the pet with cards or tags.
- [ ] **Tag feeding with the spare AI-Thinker ESP32-CAM.** Already on the bench,
      no purchase needed: QR/AprilTag recognition on the camera, one
      `TAG:apple` line over UART1 to GP8/GP9. Cheaper than NFC and it reads a
      printed card rather than a fob. See docs/hardware.md.

## Power and case

- [ ] **M5 - LiPo + boost + Schottky**, battery sense on a free ADC pin.
      Gate: two hours unplugged, believable percentage, USB does not fight the
      battery.
- [ ] **M6 - the case.** TFT bezel, joystick cap, speaker grille, USB access.

## Gameplay and software

- [ ] Continue the minigame and pet UX review from
      [docs/UX-AUDIT-HANDOFF.md](docs/UX-AUDIT-HANDOFF.md).

- [ ] Two pets notice each other over BLE and swap a mood byte - no hardware.
- [ ] Seven-day mood sparkline in `Screen::Stats`, from the stored history.
- [ ] Web dashboard with a "feed" button (phase P2).
- [ ] OTA updates once Wi-Fi is up: the toy can ship before it is finished.
- [ ] Voice: record a phrase on the phone, store on the SD, play it through the
      PAM so the pet speaks in your voice.
- [x] **Eight mini-games, and a way to tell whether they work.**
      Cheese Rush, Nuzzle, Tail Chase, Beat Drop, Simon Squeak, Whisker Reflex,
      Maze Runner and Cheese Snake. The autopilot in the tests proved they were winnable and said
      nothing about whether they were playable - the dead joystick left every
      one of them scoring zero while all the checks passed. So: a playable
      terminal simulator (`tools/play.sh`), an instruction card at the start of
      each run with the game paused under it, a two-model player in `--probe`
      (slow hands = the gate, 300 ms eyes = a diagnostic), and
      `testGamesArePlayableByAHand` to keep it that way. Details in
      [minigames.md](docs/minigames.md) and
      [DEV-LOOP.md](docs/DEV-LOOP.md).
- [x] **Comics on the card.** `.tbc` in `comics/`, opened from Menu -> Comics,
      RLE pages decoded straight into the panel canvas, a sample comic drawn by
      the generator and installed to the card on first boot. Format, licence
      rules and limits in [comics.md](docs/comics.md).
- [x] A chooser for several comics, from Menu -> Comics.
- [x] High scores kept per game in the save record, shown on the game list.
- [x] More mini-games. What the toy is missing and where new games can come
      from - the console survey, the licence register and the candidate list -
      is in [docs/game-sources.md](docs/game-sources.md). Eleven games now: the
      colour layer (`include/gfx/palette.h`), content packs on the card, Little
      Book, and the two Arduboy ports Millipe and Nineteen44.
- [ ] **Little Book: the content.** The engine and the format are done (the
      ninth game; `docs/stories.md`); `data/stories/little-book.story` is a
      10-scene, 1-minute skeleton waiting to be written out into a 10-20 minute
      book. Edit `/tama/stories/little-book.story` on the card to play-test
      without a rebuild; `tools/story.py` checks the file and counts minutes.
- [ ] **The next port** off the short-list in
      [docs/game-sources.md](docs/game-sources.md): `Twotris` (a 10x20 board is
      portrait exactly), `Tres` (4x4) and `Ardu-man` (needs a portrait maze) are
      the closest fits. The pattern to copy is `src/core/nineteen44.cpp` with
      its `data/levels/nineteen44.lvl`, and `tools/embed_text.py --check` in
      `tools/check.sh`.
- [ ] **The SVG sprite compiler** (`tools/svgc.py`) - draw the rat once, in a
      file, instead of in `Circle` calls.

## Aurora vs Calvin: done

A tiny arcade fight on the two panels, from `Menu -> Fight!`. Design, controls,
balance measurements and the performance notes are in [docs/fight.md](docs/fight.md).

- Three states only: title, fight, result. A press after the result starts the
  next round immediately.
- The BIG SISTER SMACK fires from the same button when the meter is full, because
  the toy has one button and a special nobody can find is not a special.
- Calvin is six cases of behaviour - taunt, hop, flail, shuffle, leap - and leaps
  over Aurora when cornered, which is the only thing that stops the player pinning
  him against a wall.
- Everything drawn from primitives, so a head can inflate to 1.45x on impact
  without a sprite sheet or any RAM.
- The toy car: out of her reach he lobs it in an arc, twice a punch (18), with a
  gold dotted arc and a red ring on the floor from the moment he raises it. The
  ring is where it lands and where it hurts, so a step sideways is the dodge and
  the same step answers the whole 1.7 s. The arc peaks at 95 px (a third of the
  way up the alley) and the flight is 1.15 s, so it hangs up there long enough to
  be watched. Thrown twice a round against a competent player, who dodges all of
  them; a player who stands still wears 36 of 36 and loses 144 of 170.
  `testCalvinThrowsTheToyCar`.
- Thirty percent crosser, as asked: swing cooldown 2.2-3.2 s -> 1.5-2.2 s,
  patience 0.8 -> 0.55 s, the distance he backs off to 44 -> 34 px, plus the car.
  Against a player who never presses anything that is 1.7 swings -> 5.0 swings and
  her health left after 40 s goes 155 -> 53.
- Her face on a hit is now `Sis::Hurt` first - eyes screwed shut, brows up, mouth
  open - for 0.30 s, and only then `Annoyed` or `Furious`. The red cross on her
  temple is gone (it read as a plus sign rather than as an emotion) and so is the
  red flush that replaced it (it turned her eyes red); `Furious` is now the face
  alone - narrow eyes, V brows, bared teeth - plus two outlined steam clouds.
- Tuned against a measurement: a competent player wins in 27-32 s across twelve
  seeds, so a human lands in the 30-45 s the brief asked for.

### The chase

He is slow enough to walk down, and five punches send him running at twice her
speed for three seconds. A punch that lands after he has got clear ends the run,
and then he is out of puff and hittable - which is the reward for the chase and
the reason running away is not just a wait. Measured with the chase in place: a
competent player wins in 27-35 s, spends about 40% of the round chasing, and takes
21-45 damage of 170 from his flails. `testCalvinRunsAway`.

### The second pass, from playing it

- She turned to face him and the reach test looks both ways. It only looked right
  at first, so a sister who had walked past her brother hit the air at
  point-blank range while a punch from the other side counted anyway.
- Jump and duck are gone; up and down on the stick do nothing in a fight.
- Both of them were redrawn. Calvin was a 1.1-head figure - a baby - with
  shoulders wider than his head; he is 2.8 heads now with the round head, huge
  eyes, blush and soft hair that make a six-year-old, and a much smaller chin.
  Aurora got long legs (her dress used to hang to her knees), a cropped
  jacket over the pink dress and slanted manga eyes with lash flicks. (The
  spiky cyan-and-gold build was the first pass; both children have since been
  redrawn from photos: see "from their photos" in docs/fight.md.)
- The HUD portraits are head-and-shoulders crops at scale 2 now. They used to be
  whole figures at 1.55 crammed into a 50x52 box, and since Canvas has no
  clipping the shoulders ran down over the health numbers - the contrast guard
  measured 29 on white text. `testThePortraitsStayInTheirBoxes` keeps the wipe in
  place.

## The graveyard: done

Design notes, format and tests: [docs/graveyard.md](docs/graveyard.md).

The one feature taken straight from player comments - "when it dies have a little
funeral service... a graveyard". Every rat that dies leaves a record: name, how
long it lived, the stage it reached, the day, and how well it was cared for.

- The funeral takes the screen when the rat is gone, and cannot be walked past:
  no back, no stick, one press to bury.
- A fresh rat starts immediately, with a new name from a fixed list, chosen from
  the save counter so a power cycle cannot rename it.
- The yard lives in `/tama/graves.txt`, written the moment a grave is dug rather
  than on the save throttle. It holds the newest twelve.
- `Menu -> Graves` lists them, newest first, ages right-aligned.
- `G` over serial prints the same records as text, so a drawing bug cannot hide a
  data bug.
- **Heal now actually revives.** A fainted rat could previously only be brought
  back with a shop item; the plan always had three routes, and the missing two
  are now wired: one free revive per day, then medicine. Without this the funeral
  was a trap rather than a loss.

- [ ] **One 56 ms frame at a burial.** The grave file and the save are written
      back to back when a rat is buried, and the governor records
      `max=56365us over=2`. It happens on a static screen, so nothing is seen,
      but it is the worst frame in the toy and the two writes could be one.

## Bright colours only

Both panels are cheap TN. Off-axis the mid-tones wash out long before white
does, so the app no longer uses grey text or dark grey fills anywhere: text is
white, panels are black, and every accent is saturated. `TextGuard` samples the
canvas under each text box and records the worst contrast it actually drew, and
a test fails below 140. That check caught three real overlaps.

- [ ] **Move the backlight wire.** The module `LED` pin is tied to 3V3, so the
      brightness setting changes the PWM duty and nothing else - which is why
      the stick looks dead on the calibration screen. TFT A `LED` -> GP8,
      TFT B `LED` -> GP9. The screen now says `led on 3v3` for as long as this
      is true.
- [x] **Gamma settled and deleted.** A straight-ramp control table, 38 counts
      from the tuned curve at quarter-grey, changed nothing - so this clone
      ignores the registers and the switch came out of the firmware instead of
      staying in as a control that does nothing. The calibration screen stays.
      Numbers in [docs/research.md](docs/research.md).

## Small jobs that keep biting

- [ ] Measure the speaker's DC resistance - 3-4 ohm or 6-7 ohm decides how much
      power is really available.
- [ ] Mark the PAM8403's pot position with paint once it sounds right.
- [ ] A second `222` in parallel halves the filter corner to 7.7 kHz and takes
      another 6 dB off the carrier - only if hiss survives at 30 %.

## Done

- [x] Two 1.8" TFTs on one SPI bus, both verified live.
- [x] KY-023 joystick, centred and de-inverted.
- [x] ~~SSD1306 OLED on the S3 with a status card.~~ Went with the S3.
- [x] Passive piezo with an anti-pop duty limit.
- [x] Bare-pin speaker on GP6/GP7, 12-bit PWM.
- [x] Amplified audio: PAM8403, 130 kHz carrier, divider, 20 s original track.
- [x] Stop-click fixed and duty rounded.
