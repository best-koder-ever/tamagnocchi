# Sound: effects, voice and music

The pet makes noise through an **I2S class-D amplifier**. Nothing else on the
board can drive a speaker directly — a GPIO pin sources ~20 mA and an 8 Ω
speaker at 3.3 V wants 412 mA, so connecting it straight to a pin gives a
distorted whisper and risks the pin. A piezo buzzer is the exception (it is
capacitive, kΩ impedance) and is why `tone()` works on the current build.

## Parts

| Part | Notes |
|---|---|
| **MAX98357A** breakout | Recommended: I²S DAC + 3 W class-D amp in one chip, **no MCLK needed**, 8–96 kHz, 1.8 W into 8 Ω on 5 V, gain pin (3/6/9/12/15 dB, 9 dB default), click/pop suppression |
| PAM8302 | Alternative if you drive it from PWM instead of I²S: analog in, 2.0–5.5 V, 2.5 W into 4–8 Ω, trim pot |
| 8 Ω 1 W speaker | What you have |
| 100 µF electrolytic + 100 nF ceramic | Across the amp's VIN/GND, as close as possible |

Avoid the LM386: noisy, 5 V only, and the PAM8302 is its drop-in upgrade.

## Two ways to drive a speaker

The layer supports both, so you can use whatever amplifier is on the bench:

| Backend | Needs | Input | Quality |
|---|---|---|---|
| `begin(bclk, lrc, din)` | MAX98357A-style I²S chip | digital | best, no filtering |
| `beginPwm(pin)` | *any* analog amp (PAM8403, TDA2822, LM386, the three-pot boards) | one GPIO + RC low-pass | fine for 8-bit effects and voice |

If your amp board has **analog inputs** — trim pots for level/tone are the
giveaway — it is the PWM kind. Wire it like this:

```
   GPIO8 --[1k]--+------ IN (or the volume pot's input lug)
                 |
             [10nF]
                 |
                GND

   amp VCC -> 5V, amp GND -> GND, amp OUT+/- -> speaker
```

1 kΩ + 10 nF gives a ~16 kHz low-pass that strips the 62.5 kHz carrier and
leaves the audio band. Start with the amp's volume pot turned right down, then
bring it up — the ESP32 drives this at CMOS levels, not line level.

The same works on the **Pico** (`beginPwm` uses `analogWrite` there), which is
the lowest-latency place to beep from since the pet logic runs on it.

## Wiring

GPIO 1–13 are the only pins this board breaks out. Taken: `1,2,3` buttons,
`5,6` I²C, `7` buzzer. Audio uses `8,9,10`, which are free.

```
   MAX98357A                ESP32-S3 SuperMini
   +--------+               +------------------+
   | VIN  o-|---------------|o 5V  (or 3V3)    |
   | GND  o-|---------------|o GND              |
   | DIN  o-|---------------|o GPIO8   data     |
   | BCLK o-|---------------|o GPIO9   bit clk  |
   | LRC  o-|---------------|o GPIO10  word clk |
   | GAIN o-|---- GND        -> 15 dB (leave open for 9 dB)
   | SD   o-|---- 3V3        -> (L+R)/2 mono, always enabled
   | L+   o-|------- speaker +                 |
   | L-   o-|------- speaker -                 |
   +--------+               +------------------+
```

Power the amp from **5V** if you have it — that is where the 1.8 W into 8 Ω
figure comes from; on 3V3 expect roughly a third of that, which is still plenty
for a desk toy.

## Passive buzzer (the quickest sound you can make)

A passive buzzer has no oscillator inside: on DC it clicks once and goes quiet.
It needs a **square wave at the note frequency**, so it is driven differently
from a speaker — `ledcWriteTone()` instead of PCM. A piezo disc is loudest near
its resonance, so the test firmware starts with a sweep.

**Two wires are enough on this module.** Measured on two separate units of the
same model: it sounds with `-` on GND and `S` on GPIO7, and sounds *identically*
with the middle pin on 5 V, on 3.3 V, or connected to nothing. The piezo is wired
straight across `S` and GND, so the third pin is decorative here — do not chase
it, and no transistor is needed.

Unit-to-unit quality varies a lot on these modules: one of the two units sounded
buzzy and thin across the range while the other is clean. If yours sounds bad,
suspect the disc before the wiring.

| Module mark | S3 SuperMini | Why |
|---|---|---|
| `-` | `GND` | ground |
| middle | *nothing* | vestigial on this module: no audible difference |
| `S` | `GPIO7` | the signal the buzzer turns into sound |

That also means **no transistor is needed**: sounding painfully loud off a ~20 mA
pin identifies it as a piezo, not a coil. The problem here is attenuation, not
gain.

```bash
pio run -e buzzer_test -t upload     # then press RESET
pio device monitor
```

It runs a nine-section audition, about 39 seconds, then repeats:

| Section | What it proves |
|---|---|
| `range` | A2 → C7 chromatically: where the disc resonates, where it thins out |
| `bass` | A2 → C4: the floor of the usable range; small piezos go quiet or click here |
| `volume` | 2 kHz at 50 → 4 % duty, each step printed with its attenuation in dB |
| `legato` | C4 → C6 and back, connected: should sound like a scale, not a stutter |
| `staccato` | the same scale in 55 ms notes with 70 ms gaps: tests envelope response |
| `arpeggios` | C – F – G – C: fast arpeggios that read as harmony from one voice |
| `speed` | C5 → C6 in 55 ms steps: the fastest clearly articulated note |
| `theme` | the tune twice — as written (G3–A5) then an octave up (G4–A6) — to find where the buzzer lives |
| `tremolo` | two notes alternating at 25 ms: the cheapest way to fake a chord |

The suite prints its total duration, which is a self-check: if a section takes
noticeably longer than the sum of its notes, something is blocking the loop.

**Reading the result.** If `bass` is weak but `range` is loud around 3–4 kHz,
transpose the melodies up an octave. If `staccato` smears into a drone, raise
the gap between notes. If `speed` turns into a buzz, that is the ceiling —
keep melodies at 80 ms per note or slower.

### It is too loud

A piezo at resonance off a 3.3 V square is genuinely painful at 50 % duty.
Options, cheapest first:

| Fix | Cost | Effect |
|---|---|---|
| **Lower the duty cycle** (firmware) | free | 18 % ≈ −4 dB, 4 % ≈ −11 dB re 50 %. Set `kDefaultDuty` in `src/buzzer_test/main.cpp`; the `[volume]` section sweeps it so you can pick by ear |
| **Tape over the sound hole** | free | 5–15 dB, reversible, and softens the harshness |
| **Series capacitor** into `S` | ~€0.05 | divides against the disc's own capacitance: 4.7 nF against ≈18 nF is ≈0.21 → about −13 dB |
| Series resistor into `S` | ~€0.05 | disappointing: 1 kΩ against the disc's ≈4 kΩ reactance at 2 kHz is only −2 dB |

## Hearing it for the first time

`env:beep_test` plays every effect in turn and logs each one, so a new amp can be
checked by ear and by the log at the same time:

```bash
pio run -e beep_test -t upload      # then press RESET on the board
pio device monitor
```

```
tamagnocchi audio test - PWM on GPIO8 -> 1k -> 10nF -> amp IN
pwm ready: carrier 62500 Hz, 8-bit, volume 60/100
turn the amp's pot down first, then up slowly
play hello   id=1 ok (249ms)
play blip    id=2 ok (30ms)
...
```

The durations in brackets are the load-bearing part: each one equals the clip's
sample count ÷ 8000, so if they match, the sample clock is right. Silence with
correct timings means the amp side is wrong (power, input pad, or the pot turned
down); wrong timings mean the timing loop is starving.

## Using the PAM8403 with the S3

The PAM8403 is a stereo 2×3 W class-D amp: 2.5–5.5 V supply, ~90 % efficient,
fixed ≈24 dB gain, analog input. It is a good amp — the honest question is
whether it improves anything, and the answer is: it depends entirely on what
feeds it.

**Status: planned, not yet wired.** Everything below is reasoning from the
datasheet and from how the PWM path is configured, not a measurement on this
board. The three-phase test in `env:beep_test` exists to turn it into one.

### Cheap options compared

| Option | Cost | Bits | Parts | Verdict |
|---|---|---|---|---|
| **MAX98357A** | ~€2–3 | 16 | 1 board, 3 signal wires, no filter | **best all-round** for this project |
| PCM5102A + the PAM8403 you own | ~€2 | 24 | 2 boards, 5 V, analog path, DC blocks | best *sound* per euro, most wiring |
| PWM into the PAM8403 | free | 8 (≈50 dB) | 2 resistors, 2 caps | fine for beeps, hissy for music |
| PWM + software sigma-delta | free | ~10 | same RC filter | middle ground, more code |

The MAX98357A wins on effort, not raw numbers: it takes the I²S stream
directly, so there is no DAC to power, no analog run to shield, no RC filter to
tune and no DC-blocking capacitor to forget. Its dynamic range is far above the
8-bit PWM path, and 16 bits is genuinely enough for a pet's voice.

The PCM5102A route beats it on paper (112 dB SNR against roughly 70 dB) and is
the one to choose if music matters and you do not mind two boards, a 5 V rail
and an analog wire next to a class-D amp. For a handheld toy, that extra wiring
buys nothing audible.

### One channel dead? Use the other one

The PAM8403 is **two independent BTL channels**, not a stereo chip with a mono
mode. Each channel already bridges its own outputs, so a single working channel
drives one speaker at the full per-channel rating (~1.4 W into 8 ohm, ~3 W into
4 ohm at 5 V). Nothing is lost by using only one side - the loss is only that
you cannot drive a second speaker.

**Do not tie `L+`/`R+` or `L-`/`R-` together to "make it mono".** The two
channels are never perfectly identical, so paralleling them makes one channel
fight the other: distortion, overheating, and often the second channel dies
too. That is the usual way a PAM8403 ends up with one dead side in the first
place - most often by connecting a speaker to GND instead of across the two
outputs of one channel.

**But "dead" comes in two kinds, and only one of them can be ignored.** Check
before deciding to work around it, power off, with the ohm range:

| Dead side reads | Meaning | What to do |
| --- | --- | --- |
| open from output to output | the failed device is not conducting | use the good channel |
| continuous / a few ohm | the blown devices bridge the supply through that stage | replace the module |

A shorted unused channel still draws current - it heats with nothing connected,
and no amount of "I am only using `L`" helps. A continuity beeper counts
anything below roughly 30-50 ohm as a short, so it screens but does not measure;
read the actual value in both probe polarities.

#### Finding out which side survived

1. Power the module with 5 V and nothing on the outputs.
2. With a meter, measure each output to GND. A healthy channel idles both of
   its outputs at about **2.5 V** (half the supply).
3. A channel reading ~0 V or ~5 V on one of its outputs is the damaged one -
   and do not connect a speaker to it, since a stuck output puts DC through the
   coil.
4. Feed a signal into `INL` and listen across `L+/L-`; repeat on `INR` and
   `R+/R-`. Keep the working pair.

For this project the signal is mono anyway, so the wiring simplifies: PWM ->
low-pass -> attenuator -> **the one working input**, speaker across
**that channel's** two outputs.

Sheet: [wiring-pico-pam.svg](wiring/wiring-pico-pam.svg) - Pico `VBUS`, `GND`
and `GP6` in, speaker out. On the Pico the 5 V comes from `VBUS` (pin 40), so
the amplifier is only powered while the board is on USB.

### Two sources, one speaker

Once the S3 has music of its own, the Pico's effects and the S3's music share the
same amplifier. That works, but only if the two are summed **after** each has its
own DC block:

```
Pico GP6 --[4k7]--+--+--[1uF]--[4k7]--+
                  |  |                 |
                [222][1k2]             |
                  |  |                 |
                 GND GND               +=== L  (PAM8403)
                                       |
S3 GPIO7 --[4k7]--+--[1uF]--[4k7]------+
                  |
                [222]
                  |
                 GND
```

The 222 and the 1k2 are two separate shunts to ground, not a chain: the 222 is
the filter, the 1k2 sets the divider.

Three rules, in order of how much they cost to get wrong:

1. **Never join the two at `L` directly.** Each 1 uF would then be terminated by
   the other branch's ~1 kΩ divider, moving the coupling corner from ~17 Hz to
   ~160 Hz - the bass walks out - and the two sources pull on each other's level.
   The second 4k7 on each branch is what prevents this.
2. **The S3's carrier must be at least 10x the Pico's.** 130 kHz against PDM at
   1-3 MHz is safe; anything near 130 kHz produces a difference tone that drifts
   through the audio band as the two crystals disagree.
3. **One power source.** Two USB cables into the same host back-feed two
   regulators into one 5 V rail, and that hums. Power the S3 from the Pico's
   VBUS.

With both branches fitted each source reaches about 54 % of the amp (-5.4 dB),
which is the headroom you want when music and effects overlap; make it up in
software (30 % → ~55 %), which also improves the quantisation floor.

Full reasoning, parts list and level numbers: [architecture.md](architecture.md)
section 17. Wiring sheet: [wiring-pico-s3-audio-sum.svg](wiring/wiring-pico-s3-audio-sum.svg).

### Physical assembly: can it be just wires?

Most of these modules ship as a bare board with **plated through-holes and no
header soldered on**. Poking Dupont wires into bare pads works for about thirty
seconds: a class-D amp with a flaky ground whistles, motorboats or cuts out, and
you will spend an evening blaming the firmware. So:

| Approach | Soldering | Reliability |
|---|---|---|
| Crocodile clips onto the pads | none | fine for a five-minute test, not for a build |
| Male header pins soldered in, Dupont jumpers | one header | good, and easy to rewire |
| Wires soldered straight to the pads | yes, small | best for a permanent build |
| A module with **screw terminals** | none | best if you have no iron at all |

Everything in this project is wired to the **pads**, not to a header, so a quick
header is the friendliest step: 3 pins for the input side, 2 for power, 2 per
speaker channel.

Before blaming the wiring, check the **chip itself**: on most PAM8403 boards the
IC sits on the *underside*, and the top side only shows pads. If neither side
carries a chip marked `PAM8403`, the board is blank and needs surface-mount work.

### Testing an I2S amp when it arrives

No code change needed — the same test firmware selects the backend at build
time:

```bash
pio run -e i2s_test -t upload     # BCLK=9, LRC=10, DIN=8 into a MAX98357A
pio run -e beep_test -t upload    # PWM on GPIO8 into an analog amp
```

`i2s_test` is the same three-phase test (silence, volume 60, volume 12), so the
two paths can be judged against each other in the same session.

### Which board makes the better sound?

Neither chip has a DAC (the classic ESP32 does, the S3 and RP2040 do not), so it
comes down to the output peripheral:

| Path | Bits | SNR (theory) | Effort |
|---|---|---|---|
| **S3 → PWM** (`beginPwm`) | 8 | ≈50 dB | LEDC at 62.5 kHz, simple RC |
| **Pico → PWM** (`beginPwm`) | **12** | ≈74 dB | PWM at 30 kHz, needs a two-pole RC |
| **S3 → I²S** (`begin`) | 16 | ≈98 dB | native I²S, one MAX98357A |
| **Pico → I²S via PIO** | 16 | ≈98 dB | PIO program + DMA, most code |

So on the same amplifier and speaker the **Pico is clearly the better PWM
source** — 12 bits against 8, which is 24 dB less quantisation noise. That is
free: `analogWriteRange(4095)` instead of `255`, at the cost of a slower carrier
(30 kHz instead of 62.5 kHz), so the filter has to work harder.

Above that, I²S wins on both boards and the S3 needs no clever code for it,
which is why the recommended build is S3 + MAX98357A.

**Two-pole filter for the 12-bit path**, because 30 kHz is much closer to the
audio band than 62.5 kHz:

```
   GPIO --[1k]--+--[1k]--+-- amp IN
                |        |
             [10nF]   [10nF]
                |        |
               GND      GND
```

That is ≈−12 dB/octave above ~16 kHz, which puts the carrier roughly 20 dB
further down than a single stage.

### It amplifies, it does not convert

The S3 has **no DAC**. The two realistic sources are:

| Source | In-band SNR | Verdict |
|---|---|---|
| LEDC PWM, 8-bit at 62.5 kHz (what `beginPwm` does) | ≈50 dB — roughly AM radio | fine for beeps and voice, hissy on quiet music |
| I²S into a real DAC (MAX98357A, or PCM5102A into this PAM8403) | 90–100 dB | what you want for music |

The PAM8403's own distortion is better than 8-bit PWM, so **the source is the
limit, not the amp**. Feeding it PWM gives you louder, fuller sound with real
bass — and it makes the PWM noise floor audible, especially at volume. Louder,
not automatically better.

### Wiring

```
   GPIO8 --[1k]--+--||10uF--+--[10k]--+-- amp IN L (and IN R)
                 |          |         |
             [10nF]     (DC block)  [10k]
                 |          |         |
                GND        GND       GND   <- optional -6 dB pad
```

- **The 10 µF series capacitor is not optional.** Filtered PWM at "silence" sits
  at mid-rail, 1.65 V DC; class-D amps cannot pass DC and it will offset the
  speaker. The capacitor blocks it.
- The 10 k/10 k divider is an optional pad: PWM swings the full 3.3 V, which is
  hotter than line level and will clip an amp with 24 dB gain on a 5 V rail.
- Tie **IN L and IN R together** for one speaker, or feed only one channel.
- **Never connect the speaker's `-` to GND.** The PAM8403 output is bridge-tied
  (BTL); grounding either side shorts the output stage.
- 100 µF + 100 nF across the amp's VCC/GND, and keep speaker wires short — it is
  a filterless class D and radiates.

### Judging whether it is worth it

`env:beep_test` now runs three phases so the amp can be judged rather than
guessed at:

1. **3 s of silence** — anything you hear is the amplifier's own noise floor,
   because filtered PWM at 50 % duty is a steady mid-rail voltage.
2. **all six clips at volume 60** — the normal case.
3. **all six clips at volume 12** — quiet: if the sound sits in the hiss rather
   than above it, the source is the problem, not the amp.

If phase 1 is silent and phase 3 is clean, the PWM source is good enough. If
phase 1 hisses, move to I²S before buying anything else — a MAX98357A replaces
both the DAC and the amp for about €3.

## Sound sensor modules are not amplifiers

A red board with a black electret capsule, one 8-pin op-amp or comparator
(LM393 / LM358), a sensitivity pot and a 3-pin header is a **microphone**
module, not an amp. The signal flows the wrong way: it turns air pressure into
a small voltage. Its output is a high-impedance analog envelope meant for an ADC
pin, with a few tens of milliamps at most — into an 8 Ω speaker that is
effectively zero, and the op-amp would be loaded into distortion.

What it *is* good for: letting the pet hear you.

```
   module            S3 SuperMini
   VCC  ------------- 3V3
   GND  ------------- GND
   AO   ------------- GPIO4      (ADC1 channel 3, free in the pin map)
   DO   ------------- (optional) GPIO11 for a loudness threshold interrupt
```

`analogRead(GPIO4)` gives 0–4095; track a decaying peak instead of the raw
sample to get a usable "loudness" number:

```cpp
uint16_t peak = 0;
uint16_t level = 0;
void pollSound() {
  const uint16_t sample = analogRead(4);
  const uint16_t deviation = sample > 2048 ? sample - 2048 : 2048 - sample;
  if (deviation > peak) peak = deviation;
  if ((millis() % 20) == 0) {   // 50 Hz envelope update
    level = peak;
    peak = 0;
  }
}
```

The module's pot sets the DO threshold, not the gain you hear. Use ADC1 pins
(GPIO1–10) rather than ADC2 (GPIO11–20), which is unavailable while Wi-Fi is on.

## Ok, so what drives the speaker?

Cheapest working option first:

| Option | Cost | Quality | Notes |
|---|---|---|---|
| The piezo buzzer you already have | free | tones only, quite loud | drive directly from a PWM pin, no amp, no RC filter |
| PAM8302 / PAM8403 module | ~€2 | good, real audio | `beginPwm()` + RC filter, or a MAX98357A for I²S |
| One NPN (2N3904/BC547) + 1 kΩ base resistor | ~€0.05 | crude and buzzy | pin → resistor → base, collector → speaker → 5 V, emitter → GND. Fine for beeps, bad for voice |

The code already supports all of them through the same `play()` call, so the
amplifier choice does not change the firmware.

## What is in flash right now

`include/audio_clips.h` holds six placeholder effects, 8 kHz / 8-bit unsigned
mono, generated by `tools/make_audio_clips.py` (2.38 s and 19 KB in total):

| Id | Name | When |
|---|---|---|
| 1 | `Hello` | boot |
| 2 | `Blip` | button press (30 ms) |
| 3 | `Happy` | fed, played with |
| 4 | `Hungry` | wants attention |
| 5 | `Sleep` | going to sleep |
| 6 | `Death` | game over |

Regenerate them with:

```bash
python3 tools/make_audio_clips.py
```

## Replacing them with your own voice

Record on a PC — far easier than adding a microphone to the board.

```bash
# 1. record in Audacity, trim, normalise, export as mono WAV
# 2. shrink to what flash can hold: mono, 8 kHz, 8-bit unsigned
ffmpeg -i voice.wav -ac 1 -ar 8000 -c:a pcm_u8 voice8k.wav

# 3. turn it into a C array
xxd -i voice8k.wav > voice.h
```

Then add an entry to `kClips` in `src/audio.cpp` and a matching id to
`enum class Sfx` in `include/audio.h`. Keep the ids stable — they travel over
the link.

## Playing a track you already have

The player is not tied to `data/music.wav`. Anything you are entitled to use
can be dropped in its place:

```bash
# 22.05 kHz, mono, 16-bit - what the timer in pico_audio expects
ffmpeg -i yours.wav -ac 1 -ar 22050 -c:a pcm_s16le data/music.wav

pio run -e pico_audio_amp -t upload     # rebuild embeds the new file
```

Keep the filename: [tools/embed_wav.py](../tools/embed_wav.py) looks for exactly
that path. The current 20 s track is 861 KB; the image sits at 44 % of the
Pico's 2 MB, so roughly 40 s fits before the linker complains. Watch the link,
not the filesystem - the samples live in flash next to the code.

If the track is longer than you need, trim it rather than lowering the rate: the
timer, the fade and the filter are all set for 22.05 kHz, and a mismatched rate
plays it at the wrong pitch and speed.

Commercial game music is somebody's composition - use a file you own or one
that is licensed for reuse.

## Flash or SD card?

The board has 4 MB flash. With `default.csv` that is split into two 1.25 MB app
slots (for OTA) and **1 441 792 bytes of SPIFFS**. Audio sizes, mono:

| Content | Format | Bytes per second |
|---|---|---|
| Beep, chirp | 8 kHz, 8-bit | 8 000 |
| Voice | 8 kHz, 4-bit ADPCM | 4 000 |
| Voice, good quality | 16 kHz, 16-bit | 32 000 |
| Music, 3 minutes | 16 kHz, 16-bit | 5 760 000 |
| Music, 3 minutes | MP3 96 kbit/s | 2 160 000 |

So:

- **Under ~10 s → flash.** 1.4 MB is about 80 s of 8-bit PCM or 2.5 minutes of
  ADPCM: dozens of effects and voice lines.
- **Longer → microSD.** The 240×320 ILI9341 module has a **microSD slot** on the
  back; it shares the SPI bus with the display and needs its own CS pin.
  Decode MP3 with `ESP32-audioI2S`; the 2 MB PSRAM makes that comfortable.

### If the Pico plays the music, the card should go with it

The obvious-sounding idea is to keep the card on the S3 and stream the samples
to the Pico. The link cannot carry it:

| Audio | Bytes/s | at 460 800 baud (46 KB/s) | at 921 600 baud (92 KB/s) |
| --- | --- | --- | --- |
| 16-bit mono 22.05 kHz | 44 100 | 96 % — no headroom | 48 % — tight |
| 16-bit mono 11 kHz | 22 050 | 48 % | 24 % |
| 16-bit stereo 44.1 kHz | 176 400 | impossible | impossible |

So streaming caps out around **8-bit 22 kHz or 16-bit 11 kHz**, which is the
quality the S3's own PWM already delivers. The link work buys nothing.

Putting the SD reader on the **Pico** is four wires, because it joins the SPI
bus the TFTs already use and only `MISO` and `CS` are new:

| SD pin | Pico pad | Note |
| --- | --- | --- |
| `VCC` | 3V3 (36) | 3.3 V |
| `GND` | GND (38) | |
| `SCK` | `GP18` (24) | already wired to both TFTs |
| `MOSI` | `GP19` (25) | already wired to both TFTs |
| `MISO` | `GP12` (16) | the one line the TFTs do not use |
| `CS` | `GP13` (17) | must differ from both screens |

A card on SPI moves 1.5-3 MB/s, so it is never the bottleneck. Initialise at
4 MHz then raise the clock, add 10 uF across the module (cards spike on access
and a brown-out looks like a dead card), and let each device's `CS` isolate it
from the two displays.

**One SD card cannot be shared by both boards.** SD is SPI, and two masters on
one bus drive `SCK` and `MOSI` into the same card with no arbitration; they
corrupt each other's commands and can latch the card into a bad state. Pick one
owner.

**Where the bytes come from does not change the sound.** Only the output stage
does: S3 PWM 8-bit (~50 dB), Pico PWM 12-bit (~74 dB), I2S 16-bit (~98 dB). So
Pico + 12-bit PWM + WAV from SD is good, and so is S3 + I2S DAC with the card
left exactly where it is.

## Where it sits in the architecture

Audio runs on the **S3**, not the Pico: it has I²S hardware with DMA, 2 MB of
PSRAM and the SD socket. The Pico asks for a sound over the link:

```
Pico                                        S3
Cmd { id = 0x20, param = Sfx::Happy }  ->   audio::play(3)
                                        <-  Ack
```

`kCmdPlaySfx` is `0x20` in `include/audio.h`; the bridge decodes it and calls
`tama::audio::play()`. Round trip is ~1–2 ms at 921600 baud, so button-press
sounds feel immediate.

## Volume

Two independent controls:

- **`setVolume(0..100)`** — scales the PCM before it reaches I²S. 0 is mute,
  100 is full scale. Default is 70.
- **The GAIN pin** — hardware gain, 3/6/9/12/15 dB. Leave it open for 9 dB.

Set the hardware gain so that "100" is as loud as you ever want it, then use the
software volume for quiet moments; that keeps the signal well above the noise
floor instead of scaling everything down.

### The PWM carrier must be a multiple of the sample rate

On the Pico path the carrier is 32 kHz and the track is 22.05 kHz. Those are not
related, so the duty changes part-way through some carrier periods, and the
resulting error lands at the difference frequency: **32 000 - 22 050 = 9.95 kHz**,
squarely in the middle of the audio band where no low-pass filter can remove it.
It is quiet, but it is a whistle that has no business being there.

Fix, when the noise floor starts to matter: make the carrier an exact multiple
of the sample rate. The cheapest good combination at 133 MHz is

- sample rate **11 025 Hz** (resample the track), carrier **44 100 Hz** - four
  carrier periods per sample, sidebands at 33 kHz and 55 kHz, both inaudible,
- resolution 133e6 / 44 100 = **3015 steps, about 11.6 bits** - half a bit less
  than now, and worth it.

The 12-bit/32 kHz combination is the louder-resolution choice; the 11-bit/44.1 kHz
one is the cleaner. Do not mix an arbitrary carrier with an arbitrary track rate.

## Power

Class D is efficient (~85–90 %), but the speaker still needs real current:

| Output | Draw at 3.7 V | Effect on a 2000 mAh pack |
|---|---|---|
| Silent | ~0 | none |
| Quiet beeps (~50 mW) | ~20 mA | negligible |
| Music at ~1 W | ~330 mA | runtime roughly halves |

Short effects are fine on battery. Continuous music is a plugged-in feature.

## Status

Both backends compile for every ESP32 target (5 I²S symbol references in the build
output, 0 on the RP2040 stub) and its hardware-independent parts are covered by
`test/host/audio.cpp`. **It has not been heard yet** — no MAX98357A on the bench,
so the I²S configuration is unverified on real hardware. First thing to check
when the amp arrives: `audio: i2s ready (BCLK=9 LRC=10 DIN=8)` on the serial
log, then send a `Cmd 0x20` and confirm `audio: play 3 -> ok`.

## The engine that is running now

The RP2040 build does not use a tone generator any more. GP6 is a **PWM DAC**,
and since the streaming pass it is a *modulated* one: an 8-bit PWM clocked at
519.5 kHz, sixteen periods per audio sample, with **second-order error feedback**
(see below for why one period per sample at 12 bits was not good enough).

| | Value | Why |
|---|---|---|
| PWM clock | 133 MHz ÷ 1 | the counter reaches the wrap on its own |
| Wrap | 255 (8 bits) | 133 MHz ÷ 256 = **519.5 kHz** carrier, 16 periods per sample |
| Sample rate | 519.5 kHz ÷ 16 = **32 470 Hz** | the same rate as before, and the rate the whole engine is tuned for |
| Modulator | 2nd-order error feedback, one state per output | pushes the rounding noise out of the band; see the numbers below |
| Idle level | 128 of 256 (50 %) | silence is a constant, and `trimSample(0)` is exactly 0, so an idle engine skips the modulator entirely |
| Buffer | 2 × 512 PWM words, ping-pong | 0.99 ms per buffer; the hardware swaps, the CPU only refills |
| Refill | **~100 µs** per block, 1014 blocks/s | 512 modulated words per block; the drawing cost went from 9.2 ms to 11.6 ms a frame and the frame still fits a 33 ms slot |
| Measured rate | `rate=32470` (derived from the clock), `blocks` 1013/s | 1013 × 512 = 518 692 words/s against 519 531 configured |
| Measured PWM | the wrap-flag and counter-rollover probes both read **433-439 kHz** | a PWM period is 1.9 µs now and the polling loop is not faster than that; the DMA's pace is the honest measurement, and that is what `measuredPwmHz` reports |

### Why the duty is modulated (and the crackle that asked for it)

The user reported a crackle under the streamed music. The cause was arithmetic,
not wiring: with the master at 35 of 256 and the speaker trim at 30 %, a
recording's RMS lands at **17 counts** of the 12-bit duty, whose step is 1 count.
Quantisation error was then a third of the RMS - an in-band SNR of **32 dB**,
roughly six bits. A square wave hides that (its harmonics dominate); a quiet
passage of a real track does not.

Moving the level was not an option - the volume is where the user set it by ear -
so the converter was made finer instead. Same clock, sixteen times the PWM rate,
8 bits of duty per period, and the rounding error carried forward twice:

| Converter (same tone, same level) | in-band SNR, 100 Hz - 8 kHz |
|---|---|
| 12-bit at 32.47 kHz, plain rounding (what it was) | **31.8 dB** |
| 12-bit, 2nd-order error feedback at 32.47 kHz | 34.0 dB - not enough |
| 8-bit at 519 kHz, 1st-order | 42.4 dB |
| **8-bit at 519 kHz, 2nd-order (what it is)** | **67.8 dB** |

The host test `testPwmDac` measures the same claim on a 1 kHz tone at the level
the toy actually plays at, through a 4-pole 8 kHz filter: the modulated duty
comes out **35 dB** quieter in the band than the 12-bit rounding did at the same
signal. The carrier moved from 32 kHz to 519 kHz with it, which is also the
"carrier hiss" problem - 519 kHz is 16 times further into the 15 kHz filter's
stop band.

The cost is CPU: 512 modulator steps per 0.99 ms block. Measured on the board,
the drawing time went from 9.2 ms to 11.6 ms a frame; the governor stayed at
level 0 (30 fps) and the stream ring still held 3840-4032 of 4096 samples with
**0 underruns** over 4 s.

### Why it was 10 bits, then 12, then modulated

The first build used a divider of 4 with a wrap of 1024: the same 32.47 kHz
carrier, the same sample rate, but only 10 bits of duty. The divider was buying
nothing — a wrap of 4095 at divider 1 is a full period in exactly the same
1/32.47 kHz — and the four missing bits were **12 dB of quantisation noise**,
which is what the user heard as a hiss under the music. The conversion also
rounds to the nearest step now (half away from zero) instead of truncating,
which removes a half-step DC bias. The host test `testPwmDac` measures the
difference: at the volume and pitch a melody actually reaches, the in-band
(4 kHz) error is more than 9 dB smaller at 12 bits, and 12.2 dB in theory.

Two more things went with it in the same pass:

- **Master volume 50 % → 35 %** (`kDefaultVolumePercent`): the user said the
  music was too loud, and 35 is that 30 % cut. `+` and `-` over serial still
  step it by ten.
- **Noise is percussion** now: a noise voice fades with a 16 ms time constant
  the way a hi-hat does, instead of holding a whole sixteenth of white noise.
  Held, it was a wall of hiss under the music - and the mixer's third voice,
  the one the track files use for it, was not even wired to the app before.

Two DMA channels alternate: when one finishes its buffer it triggers the other
and interrupts, and the interrupt refills the buffer that was just read. Nothing
in the main loop touches audio, so drawing, the card and USB cannot detune it —
which was the whole point.

Above the DAC sits `core/mixer`: four voices, five waveforms (square, 25 %
pulse, triangle, sine, noise) and a per-voice envelope, 3 ms in and 12 ms out.
Voice 0 is the effects; voices 1–3 carry a song (lead, bass, percussion). It was
three voices, which left a track only two, and the third line of every `.sng` —
the noise hit — was parsed, played and dropped.
The envelope is what stops the click: a note starts from zero and ramps back to
zero, and retriggering a sounding voice ramps from wherever it is. The host
tests measure that — a release may not add a step bigger than the square wave's
own edges, and a muted engine must output exact zeros.

Four things that cost real time here, all worth knowing before touching it:

- **A chain trigger does not reload `TRANS_COUNT`.** Without re-arming the
  channel explicitly on each interrupt, the ping-pong runs at a fifth of the PWM
  rate and burns the CPU. The ISR now rewrites the count and the read address.
- **`dma_channel_is_busy()` is not a liveness test** for ping-pong: one channel
  is always idle waiting for its partner. Liveness is "blocks keep arriving".
- **`uint32_t` overflow**: 50 blocks × 256 samples × 1 000 000 overflows and
  reported a healthy 32.4 kHz engine as 10.5 kHz. The rate maths is 64-bit.
- **`delay()` yields to USB.** In the on-board suite a `delay(500)` took 2.5 s
  with the host not reading, which made the engine look 5× slow. Time-critical
  measurements busy-wait on `micros()`.

Volume is 0–100 in app terms (`+` and `-` over serial step it by ten, starting
at 35); the mixer scales the samples, so the PWM stays a full 12 bits at every
volume. That is exactly why the hiss at low volume is a resolution problem: the
signal sits in the bottom of the range and only the converter's steps are left.

Under the master sit two **trims**, one per output (`core/mixer.h`): the master
is a single knob that moves both outputs together, but the two transducers are
nothing alike and their balance is a property of the hardware. They are set **by
ear**, live: serial `w`/`W` step the speaker 5 % a press, `k`/`K` step the buzzer
40 %, and `v` prints both, so a balance found with the toy in the hand can be
written back into the two constants.

| | Trim | Where it ended up |
| --- | --- | --- |
| Speaker (PAM8403, 24 dB, 3 W) | `kSpeakerTrimPercent` | **30 %** - half of what it was |
| Buzzer (bare piezo on GP7) | `kBuzzerTrimPercent` | **1267 %** - 12.7x the mix |

The history matters, because the first answer was wrong in an instructive way:
the ask was "the buzzer 20 % louder and the speaker 20 % quieter", and 20 %
amplitude is 1.6 dB - below the change anyone notices, so the report came back
"music is the same and the buzzer too low". Bigger steps were then dialled in on
the board (`60 / 960`, then `30 / 1152`, then +10 % on the buzzer) and "that is
ok now". At 1267 the loudest effect (volume 180 square) peaks at **30 800 of
32 767** with the master at 35, so the piezo is at its rail: further gain clips,
which is why the knob is `+`/`-` for both together and the buzzer trim is the
ceiling (`testTheSpeakerAndTheBuzzerAreTrimmedApart` asserts the direction, the
saturation and that peak - not the exact percentages, which a listener may
change tomorrow).

## Who plays what: one PWM word, two mixes

The speaker (GP6, slice 3 channel A) and the piezo on GP7 (channel B) were first
driven with the *same* samples. That is not what the two outputs are good at: the
speaker through its amplifier is the one that can play a melody properly, and the
piezo is a loud, thin thing that makes a beep or a game's four pitches cut
through. Since the user asked for the split - "some sounds are better for buzzer
maybe some system sounds and speaker is more for other types of music" - each
voice carries a **route**:

| `Out` | Where the voice goes |
| --- | --- |
| `Speaker` | the speaker's half of the word only |
| `Buzzer` | the piezo's half only (no amplifier behind it, so it gets the `kBuzzerTrimPercent` drive - 12.7x the mix) |
| `Both` | both halves, at their own gains |

`core/mixer` has `setRoute(voice, out)` / `route(voice)`; `mixTwo(speaker, buzzer,
n)` accumulates each voice into the buffer(s) its route asks for, so the two
outputs are two genuinely different mixes computed in one pass. The HAL's refill
then packs them into the one 32-bit compare word it was already writing:

```cpp
dest[i] = (pwmLevel(trimSample(speaker[i], kSpeakerTrimPercent)) << spShift) |
          (pwmLevel(trimSample(buzzer[i], kBuzzerTrimPercent)) << bzShift);
```

Who is routed where, as defaults (the app decides, the HAL only obeys):

| Voice | What it is | Route |
| --- | --- | --- |
| 0 | `Sfx` one-shots: blip, yes/no, eat, play, coin, win, lose, faint, punches, taunt | **Buzzer** |
| 1 | song lead - or, while a mini-game is on screen, the game's own note | **Speaker** / **Buzzer** |
| 2, 3 | song bass, song percussion | **Speaker** |

So the music is untouched on the speaker, and a game's beep (Simon Squeak's four
pitches are its whole game) is a buzzer sound that can sound *over* the music
instead of stealing a speaker voice for a tune nobody hears. No piezo attached:
`attachSecondOutput` reports false, every route is forced to `Speaker` and the
single-output path runs - nothing breaks, the beep is just a beep on the speaker.

Try it: serial `e` cycles the effects' route through buzzer -> buzzer + speaker
-> speaker (a try-out switch, not saved), and `m` prints the live routes so the
split can be read back rather than guessed at:

```
music: 3 track(s), index 0, playing=1 tone=784/98/0 route=b/s/s/s   -- Music screen
music: 3 track(s), index 0, playing=1 tone=0/0/0 route=b/b/s/s      -- Simon Squeak
```

(A song started from the Music screen keeps counting as `playing`, but the app
zeroes voices 1-3 every frame it is not on that screen, so the lead is the
game's note and it is on the buzzer.)

(`s` = speaker only, `b` = buzzer only, `x` = both; order is fx, voice 1, 2, 3.)

**Measured, not assumed.** The on-board suite holds a note and reads both halves
of the compare register for 60 ms on each route:

| Route | speaker half off centre | buzzer half off centre |
| --- | --- | --- |
| `Both` | 133122 | 133351 |
| `Buzzer` | **0** | 145375 |
| `Speaker` | 151131 | **0** |

Zero is the whole claim: routed alone, the other output's half never leaves the
centre duty (2048) for a single read. The host tests cover the mixer half of the
same contract (`testMixerRouting`: the speaker buffer carries only its 1760 Hz
voice and the buzzer buffer only its 220 Hz voice; `testGameToneGoesToTheBuzzer`:
a running game's wish routes voice 1 to `Buzzer`, the music screen routes 1..3 to
`Speaker`).

Two things the split does *not* do: it does not let any one voice go to a
different level per output (the x4 is the piezo's fixed compensation, not a
mix), and it does not let a song go to the buzzer - that would be a setting, and
nothing has asked for one.

## A recording in the speaker's mix

A `.wav` track is not notes: it is 16-bit samples at the DAC's own rate (32,470 Hz,
mono - see [music.md](music.md) for why those and not anything else). It comes
from the card, not from RAM, so it is added to the speaker's half of the block
separately from the mixer's voices:

| Step | Where | What it does |
| --- | --- | --- |
| read | main loop, `pumpWav` | 512 bytes at a time off the card into `PcmRing` (4096 samples, 126 ms), wrapping to the start of the file at the end |
| mix | `AudioEngine::addStream`, in the DMA interrupt | pops up to one 256-sample block, ramps a one-block gain (256 = fully in, 0 = out), zero-fills the tail on an underrun, then `mixStream` scales it by the master volume and adds it to the speaker's samples |
| trim | the same block | the finished mix goes through `trimSample` with the speaker's trim exactly as a note would - the stream gets no private gain stage |
| report | `buzzer.streamUnderruns()` | blocks that found the ring empty; zero is the claim, and `q` over serial is how you read it (ring level, gain, underruns - six bytes, so polling it cannot starve what it measures) |

Three things this is careful about:

- **The interrupt never touches the card.** It only reads the ring. The ring's
  two indices belong to one side each (main loop pushes, interrupt pops), so
  there is no lock and no state the interrupt can catch half-written.
- **A pause is a fade, not a cut.** `enableStream(false)` ramps the gain to zero
  over one block (7.9 ms) and stops popping; the ring keeps what it held. On
  resume the file is seeked to the sample the audio got to and the ring is reset,
  so nothing is played twice and nothing is lost.
- **The gain follows whether the stream is on**, not whether a block happened to
  get samples. Tied to the samples, an empty ring dropped the gain and the next
  full block ramped it back up, which is a click every time the card drew breath.

The stream's level is matched to the chip tunes at the source rather than in
firmware: `tools/prep_music.py` normalises every recording to -13.5 dBFS RMS with
its peaks at -1 dBFS, so the same master volume means the same loudness whichever
kind of track is playing.
