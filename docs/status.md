# Status

One page: where the build stands, newest first. Facts that must not be
rediscovered live in [pins.md](pins.md), [hardware.md](hardware.md) and
[audio.md](audio.md); this file is the index of them plus what is blocked.

## 2026-12-24 - streaming music tried, then reverted

Streamed 16-bit mono 32.47 kHz WAV off the microSD (`ec26f97`), five
royalty-free 2:30 tracks on the card, upload by a non-blocking serial state
machine. Then an 8-bit PWM at 519 kHz with second-order error feedback
(`2f90733`) after a crackle report.

**Reverted in `cf1127c` - the tree is byte-identical to `4f14c1b` again**
(verified: same tree hash). The toy is the three .sng chiptunes, 12-bit PWM at
32.47 kHz, no SD streaming. The board reports `AUDIO blocks=403 rate=32470
pwm=29600`, `music: 3 track(s)`, `screen=home`.

**Why, measured:** the stream itself was clean - ring 3840-4032 of 4096, 0
underruns over 4 s, 1018.9 refills/s, and the WAV data is free of clicks, DC
and rail clipping. A +36 dB DAC noise-shaping (host test: +35 dB measured,
1511 checks green) produced **no audible change**. Cause: the PAM8403 input is
wired **straight to GP6** - no `4k7` + `222` RC filter - so the full 3.3 V PWM
carrier arrives at the amp whatever the carrier frequency (the amp's input is
a high-pass, it passes 32 kHz and 519 kHz alike). That cannot be fixed in
firmware; the carrier needs the RC filter (see audio.md, "The PWM carrier
cannot be removed in software").

The 5 `.wav` files are still on the card (48 MB, ignored by this firmware).
Both commits are in history - `git revert cf1127c` brings the feature back.

## 2026-12-03

### Where it stands

| Part | State |
| --- | --- |
| ESP32-S3 SuperMini | working, OLED + buzzer on it |
| Pico | working: two TFTs, joystick, bare-pin speaker verified by ear |
| 1.8" TFT A + B | both wired, `pico_dual_screen` verified live |
| Joystick | centred at 2062/2066, `kInvertY` set |
| Speaker on GP6/GP7 | plays, quiet - about 4 mW, that is the pin's ceiling |
| **Amp path** | **works.** `pico_audio_amp`: 10-bit, 130 kHz carrier, 12 %, `4k7` + `222` + `105K` into `L`, 3 W speaker across `L+`/`L-` |
| Amp, divider build | **fitted and playing.** `pico_audio_amp_div`: `1k2` shunt in place, 4.9:1, 30 % volume, `drive +/-153 of 512` |
| Pops | stop click fixed: the fade now ramps the last sample instead of jumping to mid-scale; duty is rounded, not truncated |
| PAM8403 module (first one) | dead - output stage shorted; replaced, kept as a lesson |
| Sound through the amp | **works**, load is a 3 W speaker |
| Current engine (2026-12-20) | **12-bit PWM DAC at 32.47 kHz** (`div=1, top=4095, cc=2048`), master 35 %, mixer voice 0 = effects and voices 1-3 = a song. Board: `rate=32000 want=32470 idle=2048..2048 refill=186us`. Two outputs, two mixes: effects and a game's note -> the piezo on GP7 (trimmed to 12.7x, at its rail), songs -> the speaker on GP6 (trimmed to 600 %, was 30) (`buzzer=1 both=133122/133351 buzzer_only=0/145375 speaker_only=151131/0`). The 10-bit/130 kHz rows above are the bring-up builds, not this firmware |

### What was learned (the expensive bits)

**The PAM8403 is dead, and how it died is informative.** Continuity from `R+` to
`R-`, and from `VCC` to `GND`. A bridged output reads open when healthy, so that
continuity means the output transistors are blown *on* - a rail short through
the chip. It heats with nothing connected, which is why "just do not use that
channel" was wrong advice: **a dead channel is only harmless when it reads
open**, not when it reads short. See the table in [audio.md](audio.md).

**A bench supply hides a fault.** It was cool on a separate supply and hot on the
Pico's `VBUS`. The bench supply was almost certainly current-limiting, so the
same short had no power to heat anything.

**Idle current at 5 V is 10-25 mA.** Over 100 mA with nothing playing is a
fault, not a load. The shape matters more than the number: healthy settles,
faulted climbs. Put a 200 mA limit on the supply for a first power-up.

**Pin 8 is `GND` and it is next to GP6 (pin 9).** The filter capacitor's return
belongs there, a few millimetres away, not at pin 38 at the far end.

**The Pico's PWM carrier cannot be removed in software.** Volume scales the duty
modulation, not the 3.3 V 32 kHz square, so the carrier arrives at the amp at
full amplitude whatever the volume setting. The filter is the only fix, and it
is the capacitor half of the pair that matters.

**The amp worked once the carrier was moved, not because a part was wrong.** The
PWM square is 3.3 V at any volume, so its carrier fundamental is 2.1 V peak -
louder than full-scale audio at 1.65 V peak. With a 15 kHz filter, a 32 kHz
carrier arrives at the amp 13 dB *above* the music, and the amp amplifies the
carrier: heard as noise with no music, with every component correct. At 130 kHz
the same RC takes 19 dB off and the music comes through. Verified on the board
by reading the PWM registers back: 130.0 kHz.

Doing it again, the cleaner build is `pico_audio_amp_div` with a `1k` shunt after
the `4k7`: the divider sets the level in hardware, the samples stay at full
scale, and the music lands 16 dB above the carrier instead of 2 dB under it.

**Hiss is the price of attenuating in software.** 10-bit PWM has 62 dB of range;
at 12 % volume only ~44 dB of it is left above the noise, which is audible. The
`1k2` shunt moves the attenuation into hardware so the samples run at 88 %, and
the hiss drops ~17 dB with no part change beyond that resistor.

**And the 10-bit DAC was leaving 12 dB on the table (fixed 2026-12-20).** The
engine ran a divider of 4 with a wrap of 1024 to reach 32.47 kHz. A wrap of 4095
at divider 1 reaches the same 32.47 kHz with 12 bits of duty, so the sample rate
and the carrier did not change and the quantisation hiss dropped 12 dB — the
hiss the user still heard under the music. The master volume went 50 % -> 35 %
(the user asked for 30 % less), the converter rounds instead of truncating, and
the noise voice is now percussive (16 ms decay) rather than a held sixteenth of
white noise. See the "Why it was 10 bits, and why it is 12 now" section of
[audio.md](audio.md).

**And the two outputs have their own trims (2026-12-24).** The user asked for
the speaker 20 % quieter and the buzzer 20 % louder. The master volume moves
both, so the balance went in as two output-stage trims next to `pwmLevel`,
`trimSample()` scaling and saturating. **20 % was inaudible** (1.6 dB) and the
report came back "music is the same and the buzzer too low", so the trims were
made live-adjustable over serial (`w`/`W` speaker +-5 %, `k`/`K` buzzer +-40 %,
`v` prints both) and dialled in by ear: **speaker 30 %** (half), **buzzer 1267 %**
(12.7x, peaking at 30 800 of 32 767 at the boot volume - the piezo's rail).
`testTheSpeakerAndTheBuzzerAreTrimmedApart` asserts the direction, the
saturation and that peak rather than the exact percentages.

**Parts on the bench:** the ceramics are `222` (2.2 nF - the only usable filter
cap), `105K` (1 uF - the series DC block), and `221`/`471`/`47` (all far too
small). `221` vs `222` is one digit and a factor of ten. The candidate series
resistor is a `4k7` (yellow violet red) - **not yet confirmed with a meter**.

**A 2.8" mcufriend shield in the box is not a bigger version of the 1.8".** It
is 8-bit parallel with an unknown controller; not usable on the Pico without
moving the speaker and giving up every spare pin. See [screens.md](screens.md).

### Sheets drawn today

| Sheet | What it settles |
| --- | --- |
| [wiring-pico-pam.svg](wiring/wiring-pico-pam.svg) | Pico to PAM to one speaker, the working channel only |
| [wiring-pico-gp6-filter.svg](wiring/wiring-pico-gp6-filter.svg) | GP6 detail with the parts on hand, resistor picker, disc markings |

### Blocked / open

- **Replace the PAM8403.** Until then the best sound is the anti-phase GP6/GP7
  pair, ~4 mW. A single NPN stage (BC547 / 2N2222 / BC337) is the no-purchase
  stopgap at about +12 dB, not drawn yet because no transistor has been
  confirmed in the box.
- **Software volume is now a build choice, not a code edit.** `pico_audio` stays
  at full scale for the bare pin; `pico_audio_amp` is the same player at 12 %,
  which is what an amplifier needs. Both print `[vol] N % of full scale` at
  boot and the per-second status line ends in `drive +/-N of 2048` plus the
  carrier read back from the PWM registers. 2024 is the bare-pin build; the amp
  build reports `+/-61 of 512` at 130.0 kHz. Open: whether the optional `1k`
  shunt (and `pico_audio_amp_div` at full scale) is worth the extra part.
- **Which side of the replacement module is alive** - measure before wiring.
- **Speaker impedance never measured.** 3-4 ohm is a 4 ohm unit, 6-7 ohm is an
  8 ohm unit; it changes the power available.

### Next steps, in order

1. Meter the `4k7` (expect 4.4-5.0k).
2. On the replacement PAM, with no power: `VCC`/`GND` open or climbing, `L+`/`L-`
   open, `R+`/`R-` open.
3. Power it alone at a 200 mA limit, confirm 10-25 mA and stone cold for a minute.
4. Speaker across `L+` and `L-` only - never to `GND` - still cold.
5. Only then: `GP6 -> 4k7 -> node -> 105K -> L`, with `222` from the node to
   pin 8.
6. Then trim software volume to about 10 %.

### Repo state

- Five host suites compile and pass (`g++` per the README): tamagotchi, games,
  protocol, hello_card, audio - re-run on this date.
- `pio run -e pico_audio` and `pio run -e pico_audio_amp` both build clean.
- No firmware source changed today - every commit since the PAM work touches
  `docs/`, `README.md` and the sheets only.
