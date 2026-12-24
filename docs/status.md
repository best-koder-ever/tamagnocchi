# Status

One page: where the build stands, newest first. Facts that must not be
rediscovered live in [pins.md](pins.md), [hardware.md](hardware.md) and
[audio.md](audio.md); this file is the index of them plus what is blocked.

## 2026-12-24 (second pass)

### Where it stands

| Part | State |
| --- | --- |
| DAC | **8-bit PWM at 519.5 kHz, 16 periods per sample, 2nd-order error feedback.** Sample rate unchanged at 32,470 Hz. In-band SNR at the level the toy plays at: **67.8 dB** against 31.8 dB for the old 12-bit DAC (simulated on a real track; the host test measures +35 dB on a 1 kHz tone at the same level) |
| Carrier | 519.5 kHz now, not 32 kHz - 16x further into the 15 kHz filter's stop band, which is also the hiss |
| Cost | drawing 9.2 ms -> 11.6 ms a frame, governor still level 0 (30 fps), stream ring 3840-4032 of 4096, 0 underruns over 4 s |

### What was learned

**"Crackle" under the streamed music was the DAC's resolution, not the stream.**
The stream was already clean - 0 underruns, ring full, gain steady - so the noise
had to be downstream of the ring. It was arithmetic: master 35 of 256 then the
speaker trim at 30 % leaves a recording's RMS at 17 counts of the 12-bit duty,
and the step is 1 count. In-band SNR 32 dB, about six bits. Moving the level was
not allowed (the volume is where the user set it by ear), so the converter was
made finer instead: 8 bits of duty at 519.5 kHz with the rounding error carried
forward twice. 67.8 dB in band, same loudness.

**Noise shaping at the sample rate does not work.** 12-bit with 2nd-order error
feedback at 32.47 kHz only reached 34 dB: the shaping gain scales with the
oversampling ratio, and there is none when one period carries one sample. The
oversampling has to come from the PWM rate.

**A probe that polls a hardware flag at 519 kHz measures itself.** Both the old
counter-rollover probe and the new wrap-flag probe read 433-439 kHz against
519.5 kHz; a PWM period is 1.9 us and the loop is slower than that. The honest
measurement is the DMA's own pace (1013 blocks/s x 512 words = 518,692 words/s),
which is what `measuredPwmHz` now reports. A first attempt at that reported 0,
because the compiler cached a non-volatile `blocksFilled_` across the busy-wait:
the counter is written by the interrupt and read by the loop, so it is volatile.

**A test can lie about the converter it is measuring.** Comparing the modulated
output against the *unrounded* sine charged it for the 16-bit input's own
rounding - a bigger error than the shaped noise it was supposed to show. Both
converters are now compared against the same 16-bit sample the DAC is given.

## 2026-12-24

### Where it stands

| Part | State |
| --- | --- |
| SD streaming | **works.** `.wav` tracks are read off the card while they play: 16-bit mono 32,470 Hz, 4096-sample ring (126 ms), refilled from the idle part of the frame in 2 ms slices. Ring 3840-4096, gain 256, **0 underruns** over 3 s of `q` polling |
| Music library | 5 streamed recordings (Kevin MacLeod, CC BY 4.0), 2:30 each, 9.7 MB each, normalised to -13.5 dBFS RMS / -1 dBFS peak - same loudness as the `.sng` tunes at the same master volume |
| Upload over serial | `F` protocol, non-blocking, ~100 kB/s, CRC-32 checked, `<name>.part` renamed only on a match. The toy keeps drawing (and playing) while a track arrives |
| Card | 7.3 GB free of 7.5 GB, 32 KB clusters. `m` prints the free space, `X` deletes the track the player is pointing at |

### What was learned

**"The music stutters" was the upload, not the music.** The first upload read
the whole file in one blocking loop on the serial port: the toy stopped
drawing, the ring ran dry, and it froze for the ~3 minutes a 21 MB track took.
Two separate faults, both found by measuring:

- the upload now pumps from the main loop *and* from the idle part of the frame,
  with a 4 kB slice per call - without the slice it read the entire file inside
  one frame and froze the toy in the same way, just inside a "non-blocking" pump;
- the ring is refilled from the idle part of the frame too, in 2 ms slices.
  Filling it once per frame left it starving whenever a frame ran long.

**The diagnostic was the other stall.** `m` prints ~600 bytes and the USB CDC
buffer is 256: an `m` the host is not draining blocks the device in `printf`
(its 1 s timeout is the 891 ms "frame" the governor had been reporting). So a
full `m` polled fast enough *is* the stall it is asking about. `q` is six bytes
(ring level, gain, underruns) and can be polled hundreds of times a second.

**A fade must follow whether the stream is on, not whether a block got samples.**
Tied to the samples, an empty ring dropped the gain to zero and the next full
block ramped it back - a click every time the card drew breath.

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
| Current engine (2026-12-20) | **12-bit PWM DAC at 32.47 kHz** (`div=1, top=4095, cc=2048`), master 35 %, mixer voice 0 = effects and voices 1-3 = a song. Board: `rate=32000 want=32470 idle=2048..2048 refill=186us`. Two outputs, two mixes: effects and a game's note -> the piezo on GP7 (trimmed to 12.7x, at its rail), songs -> the speaker on GP6 (trimmed to 30 %, half) (`buzzer=1 both=133122/133351 buzzer_only=0/145375 speaker_only=151131/0`). The 10-bit/130 kHz rows above are the bring-up builds, not this firmware |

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
