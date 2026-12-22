# AURORA VS CALVIN – BIG SIS BATTLE!

A tiny arcade fight on two portrait panels: the arena above, the commentary
below. Aurora punches her little brother; Calvin reacts in the most exaggerated
cartoon way the panel can express. That reaction is the game.

Reached from `Menu → Fight!` (eleventh entry).

## What it deliberately is not

No fighting-game engine. No frame data, no blocking, no parry, no rounds, no
menus, no unlocks. Three states and nothing else:

```
Title --press--> Fight --40 s or a knockout--> Won / Lost --press--> next round
```

The whole design budget went into two things: Aurora reading as a manga
heroine, and Calvin's face.

## Controls

The toy has a stick and one button, so everything is on those:

| Input | Does |
| --- | --- |
| stick left/right | walk — and chase, because he does not stay put (the fighters block each other; he can leap over her) |
| stick up/down | nothing, on purpose |
| button tap | punch |
| button held | punch again as fast as the cooldown allows |
| button, meter full | **BIG SISTER SMACK** – no second button needed |
| hold left, when a round is *not* running | back to the menu |

The smack fires from the same button on purpose: the toy does not have a second
one, and a special that needs a rare input is a special nobody finds. When the
meter fills, the next press is the big one, and the HUD says so as a picture: a
gold fist at the left of the meter and the bar's frame flashing (the words
`smack` and `ready!` were what it said before).

Back is only offered outside a round, because left is how you walk in a fight —
a held-left back would quit every time you retreated.

Up and down used to jump and duck, and they were removed. A fight you cannot
leave the floor in reads as a bug rather than as a move, nothing in the game
asks for a duck, and every press spent on a jump is a press not spent on a
punch. `testTheFightIgnoresUpAndDown` keeps them dead: the same seed has to play
out identically whether the stick is held up, held down, or untouched.

She always turns to face whichever side he is on, and the reach test looks both
ways (`|gap| <= 26`). It used to look only to the right, so a sister who had
walked past her brother punched the air at point-blank range. That looked like a
broken hit test and it was one.

## Calvin

The fight is a **chase with pauses**, not a punching bag. It has two gears.

**Slow.** A case of behaviour chosen every 0.35–0.8 s — taunt, hop, shuffle,
leap over her — plus one swing on its own clock. He shuffles at 26 px/s against
her 62, so he can simply be walked down. He is not trying to win; he is trying to
be annoying, which is why he still spends most of his time dodging rather than
hitting.

**The swing.** One attack, and it has to be readable: he plants his feet and
winds up for 0.18 s with a `HM!` over his head, then swings; 60% of them land, for
9 of her 170. Between swings a 2.2–3.2 s cooldown. Being punched cancels the
wind-up, which is why the wind-up is shorter than her 0.36 s punch cooldown: at a
third of a second every swing was interrupted before it finished and he appeared
never to attack. After landing one he gives ground for 0.35 s rather than standing
in range to be answered, and he waits for her recovery — he commits while
`punchCooldown_` is running, and only takes the swing without that opening after
0.8 s of impatience.

**It is a drawn punch now.** "You never see him punching" was literally true:
the swing was a wind-up clock and a damage roll with nothing drawn on either end.
`CalvinPose` has a `punchReach` (1..14) and a `windup` flag, and the drawing has
three arms — down at his side, cocked up and out beside his head during the
0.18 s wind-up, and a rubber arm thrown straight out in front of him with a fist
on the end for the 0.22 s after the blow (`kFoeSwing`, counting down from 1 to 0,
`reach = 2 + 12·sin(t·π/2)` — full stretch on the frame the blow lands, snapping
in after). The bolt's swipe through her sets the same timer, so the hit-and-run
that costs her 5 is a punch the player sees too. Measured on the host: ink in a
box in front of him where the hanging arm never reaches is **0** standing, **67**
cocked, **134** thrown. Being punched now cancels a swing already in flight, not
just the wind-up.

**She gets angrier every time he lands one.** `Sis::Furious` is the fifth face:
narrow manga eyes, brows in a hard V, bared teeth, the red anger mark on her
temple and two puffs of steam out of her head. One hit puts her `Annoyed`; a
second inside `kSisRageSeconds` (1.8 s) turns her `Furious`; the cross decays on
its own back to `Focused`. Every hit he lands goes through one function,
`Fight::takeSisHit` — health, flash, comic word and mood — because the swipe and
the swing used to set it in two places. A punch she throws does not wipe the
scowl off: while she is still cross, her face stays the rage mood (the big
smack's `Yell` is the one exception). Measured across twelve seeds of the
competent player: her two faces split the round about evenly, 300-odd frames of
Furious and 300-odd of Annoyed, and `testCalvinPunchesBack` holds it — the
first hit leaves her Annoyed, a second inside the window turns her Furious, and
the swing is on screen in every one of six seeds.

**Where his damage actually comes from.** A frame trace of twelve rounds split
his time: **bolting 43%, stunned 25%, out of puff 14%, able to act 13.6%**. Half
his round is spent running — which is the chase, and wanted — so his offence
cannot come from standing and trading. It comes from the swipe he takes as he
goes past: 5 of her health, on a 0.9 s cooldown, whenever the chase brings him
within 24 px of her. That is the hit-and-run that makes him a nuisance rather
than a fleeing child, and it is where most of her damage comes from.

Measured over twelve seeds, twice: **37** of her 170 lost with the polite version
(3–4 swings, swipe worth 3), **81** with this one, worst case 96 — she still wins
every round, in 36–41 s. The band test asserts at least 55 a round so a future
change cannot water him down again by accident.

Two bugs made him look like a punching bag that never fought:

- **The retreat walked him into her half the time.** It was a flat `-1 when close`
  on a signed gap, so whenever he happened to be on her right it shuffled toward
  her. He was within punching distance **74%** of the round; he is not now.
- **The swing was inside the decision table**, where it needed a decision, a
  finished cooldown *and* range to coincide. It managed **1.2 swings a round**,
  and half his rounds it did not swing at all.

And one bug made her look like she was teleporting, which is what it was: the
"he cannot be walked through" clamp had no side test, so holding right with him
on her left snapped her to `foeX - 18`. Measured, **1760 single-frame jumps in
11 049 frames**, the worst **81 px in one thirtieth of a second**. The clamp now
only applies from the side she is on, and any push she takes is capped at one
walking step per frame — a leap can land him deep inside the 18 px she is owed,
and separating that in one frame is the same teleport, just rarer. When it
happens, he gives ground too, so the gap closes in about a tenth of a second.

**Bolting.** Land five punches and he runs: 132 px/s, twice her walking speed, for
3.2 s, with his face frozen in `Shocked`, a `ZOOM!` and a whoosh of his own. The
HUD stops saying `catch him!` for nothing. A punch that lands *after* the first
half second ends the run, and then he is out of puff for 0.8 s and a sitting duck.
That is the reward for the chase, and it is what stops the running away from being
something the player just waits out.

The first half second of a bolt is a grace window, because he bolts from arm's
length — she just punched him, so she is in arm's length — and without it the next
punch ended the chase before it began. Measured before the window existed: a bolt
lasted **0.5 s** and moved him **9 px**. After: **2.2 s** and the full width of the
arena.

Three separate bugs hid in "he runs away", all invisible in the source and obvious
in a frame trace:

- the spring that starts a bolt was set before the ordinary knock-back, which then
  overwrote it, so he bolted from a standstill;
- the run steered him every frame, including mid-leap, so his jump went straight up
  and he landed where he started;
- the "he cannot walk through her" clamp caught him at hip height on the way past
  and zeroed his velocity, stopping the run 16 px from where it began.

`testCalvinRunsAway` now holds all three: a bolt has to last longer than the grace
window, move him more than ten pixels in the first 0.3 s, and end with him out of
puff. There are no speed lines. There were, and they were wrong twice: tied to the floor
they hung in the air under him mid-leap, and at his height they still read as
scratches floating round him rather than as speed. On a 128 px panel with a 50 px
cartoon, motion has to be sold by the pose - the leap arc, the `Shocked` face, the
`catch him!` line - not by drawn streaks.

His hair tufts were the other stray pixels. `Canvas::triangle` tested the
half-space at the integer *corners* of each pixel, so a four-pixel-wide tuft
contained no corner at all and came out as a scatter of separate dots — obvious
against the sky the moment he jumped. The test is evaluated at pixel centres now,
which is the standard rule and fills slivers properly, and
`testNoLoosePixelsOnTheFighters` counts pixels that touch nothing: zero for
Calvin in all six moods, and at most one for Aurora (a lash tip).

He fights back: the telegraphed swing is worth 9 of her 170, and a swipe as he runs
past is worth 5. Across twelve seeds of a competent player **81** health goes on
average — 37 before he was made harder — and she still wins every time, in 36–41 s,
finishing on about half her bar. When one lands it draws an impact star round her head —
which it did not, ever: `sisHurtFlash_` was set on each of his hits and then
decremented and never drawn, so his punches took health off on the other panel and
did nothing on the one the player is watching. `testBeingHitShowsOnHer` counts the
bright pixels in a box round her head before and after his first hit.

His whole personality is a deterministic function of the seed, so a test can
replay a match exactly.

## The two of them, from their photos

Both children are drawn to look like the kids in their photos, in the same
manga-style primitives as before — the drawing style is the game's, the faces
and hair are theirs. Brother and sister share a family of **browns and warm
skin**: his hair `136/88/58`, hers `146/104/78`; both have the same skin
(`240/198/176` — Calvin's photo tan was tried first and read too dark on the
panel, so he took his sister's).

**Calvin:** **dark-brown short crop with a floppy fringe brushed across his
forehead**, brown eyes and no shirt, in the white shorts he is wearing there.
His palette is his own (`kCalvin*` in `fighters.h`), the skin shared.

The hair is the part that had to change shape, not just colour. The old haircut
was a soft cap plus three tufts and a cowlick, and read as a different child. It
is now one per-column fill (`calvinHair`): the skull curve at that column, down
to a hairline that is **high at the back of his head and comes down across the
brow at the front** (that sweep is the fringe), the short sides hanging to the
temples, and a band of lighter brown on the crown where the light hits. Column
by column so the highlight cannot spill outside the cap at an angle; measured in
head radii so the arena (S 1.3) and the panel B portrait (S 2.0) get the same
haircut. It is also slightly cheaper than what it replaced (4.2 µs vs 5.0 µs a
draw on the host — the cowlick's `limb()` discs were the expensive part), and
the four fight goldens were refreshed for it.

**Aurora:** **long straight brown hair with a straight fringe**, fair rosy skin,
her eyes the brother's brown (`kAuroraEye`), a **light-pink top with white
trim** (`kDress` 246/170/214 — the photo's ribbed pink) and the **navy of her
backpack straps** as the cropped jacket (`kJacket` 72/76/114, was cyan).

Her hair is the part that changed shape: the spiky ponytail and swept fringe
triangles are gone. Three pieces, all in head radii so the arena (S 1.3) and the
portrait (S 2.0) match:
- `auroraHairFall` — the long fall down her back, drawn **before** the legs and
  the dress so it sits behind everything: 1.16 head-radii wide at the top
  (a rim of hair frames the face) closing to a soft point at the waist, the
  tips drifting with `pose.anim`.
- the **fringe** — one per-column fill from the crown to a straight line
  `headY - 0.36hr` across the brow (just above the eyes, `ey - er·0.95`), with
  the outer columns (`|u| > 0.72`) carrying on down the side of the face to the
  jaw, and the lit band on the crown.
- `hairLock` ×2 — the two long locks **in front of her shoulders**, drawn after
  the arms and over the dress, tapering to a point at mid-chest.

The manga eyes, the lash flicks, the blush and all five moods are unchanged.
## The reactions

Everything is drawn from primitives, not sprite sheets. That is the same choice
the rat makes, and here it is not a compromise: the joke is squash-and-stretch,
and a drawn ellipse can inflate a head in one expression where a sprite sheet
needs a frame per stage. It also costs no RAM.

On every hit: the head inflates to 1.45×, the body squashes, he is thrown
backwards, bounces off the floor once (`Boing`), and the face goes to `Surprised`
or, for the smack, `Shocked` with a sweat bead. While dizzy, five stars orbit his
head. Comic words (`WHAM!`, `BONK!`, `POW!`, `OOPS!`, `THWAP!`, `BOP!`) float up
outlined in white so they read over anything.

Aurora's four-plus-one faces are `Focused` (default), `Yell` (the smack), `Smug`
(title card, victory), `Annoyed` (her whiff, or the first hit he lands) and
`Furious` (a second hit inside the window). The same face is drawn on panel A and
in the panel B portrait, and the portrait cache and `hudSignature()` both key off
the mood, so the panel redraws on the frame it changes.

Serial `s` prints the fight state, including the new bits:
`FIGHT ... windup=0 swing=1 mood=annoyed/smirk taken=1`.

The winning frame has him on his back with his legs in the air.

## What the fuzz found

`testTheFightSurvivesSillyInput` plays six rounds of nonsense - stick slammed into
every corner, button mashed, and a frame that took a tenth of a second because the
governor was at the bottom of its ladder - checks that neither fighter is ever
outside `16..112`, and paints both panels while doing it, because a coordinate
outside the panel is a crash on the toy rather than a cosmetic bug.

It found one: his "he cannot walk through her" clamp set him to `sisX_ - 16`
wherever she stood, so with her in the left corner he was teleported nine pixels
inside the scenery for one frame before the wall clamp put him back. Her half of
the same move re-clamped; his did not. The clamp now only applies when there is
arena behind her to be blocked into.

## Sound

Seven effects, one owner. `Fight::hitFoe` decides the sound of a hit and nothing
else does, because for a while two places did and they disagreed:

- `punch()` queued `Special` *before* calling `hitFoe`, which queued `Bonk` over
  the top. The big attack therefore sounded like an ordinary jab when it landed
  and like the big attack only when it missed - exactly backwards.
- `punch()` also queued `Punch` *after* `hitFoe` returned, which overwrote the
  whoosh the bolt had just asked for. The one moment the whole chase hangs on -
  he gets up and leaves - was silent, or worse, sounded like the punch that
  caused it.

So: a hit is `Special` if it is the smack, `Punch` if it is a jab, and `Boing` if
that same hit is the one that sent him running. `Bonk` is Calvin's sound - the
noise of him landing one on her. `testEachHitSoundsLikeItself` holds the first
half of that, `testCalvinRunsAway` the whoosh.

## Balance

Measured, not guessed. With a competent player — closes the distance, turns
around, punches on a rhythm — a round runs **27–32 s** across twelve seeds, so a
human is a little slower and lands in the requested 30–45 s. The test asserts the
fastest win is over 18 s (below that there is nothing to watch) and the slowest
under 45 (the clock).

Health is 170 each, a punch is 3, the smack is 26. The numbers were chosen by
tuning against that measurement, not by feel: the first pass killed him in 8 s,
and at 240 health every one of twelve seeds ran the full 45 s clock instead.

## The candy machine

Win a fight and the press takes you to ten seconds of vandalism: a vending
machine in the middle of the alley, Aurora on its left, Calvin on its right, both
hitting it. **Only her punches take its health down** - his are drawn, sounded and
comic-lettered and do nothing at all, which is the joke and the rule.

It has 100 health and a punch is worth 7, so the fifteenth punch wrecks it.

### The timing gate

A press is not a hit by itself. A marker sweeps a track along the top of the
arena (panel A, 88 px wide at x = 20, y = 32) and only a press while it is over
the **green** counts - the mechanic from Beat Drop, in the bonus stage. The green
is the middle 18% of the track (`kBonusGreen` = ±0.09) and the sweep is 0.80 to
1.05 sweeps a second, re-rolled each stage, so the marker crosses the cabinet
about nine times in the ten seconds.

| Press | Hit? | Health | Sweets |
| --- | --- | --- | --- |
| marker on the green | yes, +1 | −7 | +1 credit |
| marker off the green | no, `miss!` | −7 | none |
| button held down | no - one edge only | −7 once | none |

So mashing is not a shortcut, it is the danger: every press dents the cabinet
whether it was timed or not, and the fifteenth wreck costs **everything**. A
punch that misses earns nothing but still cracks the steel, which is the rule
that makes the wreck reachable at all - with green-only damage the cabinet took at
most eleven hits in ten seconds and could never break.

| Timed hits | Sweets | Coins |
| --- | --- | --- |
| 0–2 | 0 | kept |
| 3–5 | 1 | kept |
| 6–8 | 2 | kept |
| 9+ | 3 | kept |
| wrecked (15 punches) | **none** | **none** |

Panel B says what is at stake as pictures. Across the top: a little cabinet and
its bar (the cabinet is the label - the word `machine` used to do that job), and
the draining hourglass with the clock, the same two pieces of furniture every
minigame has. Below them **three sockets**: one sweet for each sweet the timed
hits are worth right now, dark while it is not earned, popping when it is.
Under the sockets, the timed hits as nine pips (nine is all three sweets), so
the row fills as the sockets do. The sockets and the pips both come from the
same `sweetsFor()` table the payout uses, so the screen cannot promise a tier
the payout will not pay. A tally of misses is gone: the arena flashes the miss
on the frame it happens, which is when the player needs to see it.

### The candy row and the finish scene

**While playing**, panel A carries the sweets in hand: up to **three wrapped
candies in a row at the top right** (x = 119, 106, 93 at y = 18, clear of the
two-digit clock at x 53-75). The count is `Fight::candySoFar()` = `sweetsFor(timed
hits)`, the same table that pays out, so the row cannot show a sweet the payout
will not give. The newest one pops for 0.45 s when it is earned (`sweetFlash_`)
and a `Coin` plays over the punch.

**After the tenth second** the panel belongs to the finish scene (`kBonusHold`
= 2.6 s; it was 1.1 s and the result screen followed so fast the win was gone
before it read as anything). The clock, the track and the health bar are hidden
and the top band, over the sky, carries the caption in outlined text - amber for
a win, amber-red for a wreck:

- **Win.** Each sweet leaves the flap a beat after the one before it (0.26 s
  apart), arcs up out of the machine and settles into a row at the top
  (y = 34), bouncing twice as it lands; then `3 SWEETS!` appears above it
  (y = 5) and five stars orbit the row. With no timed hits the caption says
  `no sweets`.
- **Wreck.** The cabinet came apart and the blast plays: one white impact frame,
  then a fireball that blooms and cools (white core → amber → red, twelve spikes
  turning as it dies), a ring of 24 dots shockwaving out, fourteen bits of
  cabinet on ballistic arcs that land on the floor, and three smoke puffs
  climbing off the wreck; then `WRECKED!`, `no sweets`, `no coins`.
  The angles and speeds come from each bit's **index**, not the RNG, so the
  burst is the same every time.
- A break now ends the stage **at once**: `machineHealth_ == 0` sets
  `bonusLeft_ = 0` so the blast *is* the finish scene. Before, a wreck in the
  first seconds left the player watching a dead cabinet until the clock ran out.

The number: `testTheCandyFinishIsShown` reads the caption back off the text
guard (`widestText == "3 SWEETS!"`, nothing clipped), checks the row follows
0-1-2-3 hit by hit, checks the scene is still up two seconds in and finished
afterwards - and for the blast counts the amber pixels in the middle of the
panel: **18 before, thousands at the bloom** (`boom > before + 500`).

Panel B gets the same verdict in the same words ("3 SWEETS!" / "for your rat",
or "it blew up!" / "no sweets"), so the two panels do not tell different stories
on the way to the result screen - and its three sockets are lit to `candy_`, so
the count is a picture there too.

### Can a hand actually hit it?

`tools/play.sh --bonus` asks that, with six player models over eight seeds - and
`check.sh` fails if any of them goes wrong. Measured:

| Hand | Green hits in 10 s | Broke | Candy | What it proves |
| --- | --- | --- | --- | --- |
| instant (presses the frame it sees the green) | 9–11 | 0/8 | 3.0 | the top tier is reachable without being free |
| 2-frame hand (66 ms of stick weight) | 9–11 | 0/8 | 3.0 | a real thumb still gets three sweets |
| 9-frame eyes (300 ms reaction, no anticipation) | 1 | 0/8 | 0.0 | sluggish loses sweets, **not** the payout |
| off-green (presses away from the green) | 0 | 0/8 | 0.0 | the green is the gate, not the cabinet |
| mash (every other frame) | 2–3 | 8/8 | 0.0 | the wreck is always reachable with the button, and pays nothing |
| hold (button down all ten seconds) | 1 | 0/8 | 0.0 | holding is one punch |

The `9f eyes` row is the diagnostic, not the gate: it is the same model that
scores 10% of a perfect run on **Beat Drop** (72 against 720), so the timing gate
has the same difficulty profile as the game it was copied from. The other five
rows are assertions; two mutations confirm they bite - making `edge = down`
(holding repeats) fails `hold` and breaks the cabinet for a slow hand, and
removing the green test fails `off-green` with 8–10 hits.

Two details that were wrong the first time and are now tests
(`testTheBonusStageIsTimed`):

- **The press is judged on the frame the player saw.** The marker used to be
  advanced before the press was tested, which is a 33 ms bias: at the fast sweep
  that is 39% of a green half-width, so the green was narrower on the way in and
  wider on the way out and the game ate presses that were visibly good.
- **Holding the button is one punch.** Four seconds of a held button is exactly
  one hit, the same "an edge is consumed" rule Beat Drop has; otherwise resting a
  thumb on the button would be the best strategy on the stage.

And one the palette forced: the needle is **white with a dark edge, not amber**.
Amber - the obvious arcade colour - measures 214 luma, which is *exactly* the
luma of the green band it has to be seen against, so the marker disappeared into
the band that was scoring. It is also 5 px taller than the track on both sides,
so its position reads even where the colours do not.

Three things the panels dictated:

- **The glass front cannot be dark.** Drawn the obvious way, with dark glass and
  bright sweets behind it, 37% of the machine measured below luma 60 on a panel
  where anything under 100 is a smudge. Pale blue glass with bright sweets on it
  is the same information the other way round, and 7% dark - the coin slot and the
  flap mouth, which are meant to be.
- **It has to be taller than her**, or it is a cupboard: 90 px against her 62, and
  `testTheBonusStage` asserts it from the shared geometry constants rather than
  from a comment.
- **Sweets are one item.** `Wallet::inventory` is eight bytes and seven are mapped,
  so `Candy` (catalogue id 17) took the free slot 7. The machine draws three
  different sweets and they all count as Candy: three tracked candies would mean a
  new save record, which is the same reason the fight has no best-score slot.

## What a fight pays

`Fight::score()` is hits × 4 plus 30 for the win, and it goes through the same
`Session::award` every minigame uses: a coin per ten points, +50% the first fight
of the day, + the rat's spirit percentage, inside the 300-a-day cap. Measured: a
win scores **166**, which pays **28** coins first thing and **19** after that.

A loss pays nothing, and neither does a fight whose machine ended up in pieces:
the win's payout is exactly what the bonus stage puts at risk. The score is still
shown, because it is what she did.

Two honest wrinkles:

- **The fight has no best-score slot.** `save::kMaxGames` is 8 and there are
  exactly eight minigames, so the best-score table is full. The payout works —
  the session has its own limit of 32 ids and a persisted mask — but the result
  screen never says "new best!", because there is nowhere to record one. A ninth
  slot means a v3 save record.
- **Nothing was paid at all before this.** The fight ended with a press that
  silently restarted it, so a run that had earned coins minted none. The press now
  goes to the payout screen, and leaving that screen returns to the menu with the
  cursor on `Fight!` rather than dumping the player in the games list.

## Playing it without a board

```
./build/sim /tmp/a.ppm fight        # the title card
./build/sim /tmp/b.ppm fightround   # mid-fight, driven by demoInput
./build/sim /tmp/c.ppm fightwon     # the victory pose
./build/sim /tmp/d.ppm fightbonus   # the machine, seven seconds into timed play
tools/play.sh --bonus               # six hands through the timing gate, gated
```

`Fight::demoInput()` is also what the host tests use to measure round length, so
"the game is playable" is an assertion rather than an opinion.

## Performance

The heaviest screen in the toy: two animated characters, effects and a floating
word list on panel A, two portraits and a HUD on panel B.

It used to sit at `p50 ≈ 41 ms` with the governor at level 3, which is ten
frames a second - it could not hold the budget at all. Measuring where the time
went (`SPLIT` on the serial console) showed that the **bus was not the problem**:
26 ms of the 41 was drawing, and half of that was panel B - the HUD, redrawn
thirty times a second although it changes about once.

So panel B is now drawn only when it would come out different
(`Fight::hudSignature`), and each portrait is rasterised once per mood and
blitted after that. The frame went to `p50 ≈ 21 ms`, mashing the button for
thirty seconds only costs one rung of the governor's ladder, and it is back at
level 0 - thirty frames a second - within twenty seconds. See `docs/hardware.md`
for the measurements and what is left.

The limbs are the other saving, and it is in `fighters.cpp` rather than in the
fight: an arm used to be one circle stamped per pixel of its length, which is far
more discs than a capsule needs. A capsule is the union of discs of radius r, so
discs spaced 0.9 r apart still join up and the scallop left between them is
0.13 r - a quarter of a pixel at r = 2. Measured on the host: the portrait draw
20.7 -> 15.8 us, her arena sprite 10.3 -> 9.2 us, and `draw` on the board during
play 13 -> 10.8 ms. Forty-three pixels of the whole two-panel frame moved by one
pixel; ink coverage changed by four.

Other changes made because of the cost: the sky is four flat bands instead of a
96-row lerped gradient (about 3 ms a frame, and the panels crush subtle ramps
anyway), the portraits on panel B are still pictures, and the portraits are
drawn inside a clip box rather than drawn whole and wiped back off.
