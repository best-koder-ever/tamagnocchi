#!/usr/bin/env python3
"""Generate data/music.wav - an original 20 s chiptune, no third-party audio.

Four voices in the C64 tradition: 16th-note arpeggios through the chord, a
pulse lead with vibrato, a driving bass and noise percussion. Am - F - C - G,
150 BPM, which is the tempo those soundtracks lived at.

    python3 tools/make_chip.py

Everything here is synthesised from scratch: the chord progression is a
four-chord loop and the melody is written in this file, so the result is
original and carries no sample of anybody else's recording.
"""
import math, struct, wave

SR = 22050
BPM = 150.0
SIXTEENTH = 60.0 / BPM / 4          # 0.1 s
BARS = 12
DUR = BARS * 16 * SIXTEENTH         # 19.2 s
TAIL = 0.8
TOTAL = DUR + TAIL

def hz(n):
    return 440.0 * 2 ** ((n - 69) / 12)

# Am, F, C, G - the loop, repeated three times with a different last bar.
CHORDS = [
    (57, [57, 60, 64]),   # Am
    (53, [53, 57, 60]),   # F
    (48, [48, 52, 55]),   # C
    (55, [55, 59, 62]),   # G
]
LAST = (52, [52, 55, 59])  # Em, to turn the loop around

# Original melody, 16th-note grid, (start, length, midi). Four bars, then a
# variation an octave up for the second half.
MOTIF = [
    (0, 2, 76), (2, 2, 76), (4, 2, 79), (6, 2, 76), (8, 2, 74), (10, 2, 72), (12, 4, 74),
    (16, 2, 72), (18, 2, 72), (20, 2, 76), (22, 2, 79), (24, 4, 81), (28, 4, 79),
    (32, 2, 81), (34, 2, 79), (36, 2, 76), (38, 2, 74), (40, 2, 72), (42, 2, 74), (44, 4, 76),
    (48, 2, 74), (50, 2, 76), (52, 2, 74), (54, 2, 72), (56, 4, 71), (60, 4, 69),
]

def pulse(t, freq, duty, phase=0.0):
    # A pulse narrower than 50 % carries DC - 2*duty - 1 of it. Subtracting that
    # keeps every voice centred, or the mix sits off mid-scale and wastes
    # headroom (and thumps when the coupling cap charges).
    p = (freq * t + phase) % 1.0
    return (1.0 if p < duty else -1.0) - (2.0 * duty - 1.0)

def env(i, n, a=0.004, d=0.10):
    """Short attack, exponential decay - keeps 16ths articulate."""
    t = i / SR
    length = n / SR
    if t < a:
        return t / a
    return max(0.0, (1.0 - (t - a) / length) ** 1.6)

buf = [0.0] * int(TOTAL * SR)

def add_note(start, length, freq, amp, duty, vib=0.0, wave_kind="pulse"):
    s0 = int(start * SR)
    n = int(length * SR)
    for i in range(n):
        idx = s0 + i
        if idx >= len(buf):
            break
        e = env(i, n)
        if e <= 0.0:
            continue
        f = freq
        if vib:
            f *= 1.0 + vib * math.sin(2 * math.pi * 5.5 * i / SR)
        if wave_kind == "pulse":
            v = pulse(i / SR, f, duty)
        elif wave_kind == "tri":
            p = (f * i / SR) % 1.0
            v = 4.0 * abs(p - 0.5) - 1.0
        else:                                   # sine
            v = math.sin(2 * math.pi * f * i / SR)
        buf[idx] += amp * e * v

def kick(start, amp=0.55):
    s0 = int(start * SR)
    n = int(0.09 * SR)
    for i in range(n):
        idx = s0 + i
        if idx >= len(buf):
            break
        t = i / SR
        f = 110.0 * math.exp(-t * 22.0) + 38.0
        buf[idx] += amp * math.exp(-t * 26.0) * math.sin(2 * math.pi * f * t)

def hat(start, amp=0.13):
    s0 = int(start * SR)
    n = int(0.028 * SR)
    prev = 0.0
    for i in range(n):
        idx = s0 + i
        if idx >= len(buf):
            break
        r = math.sin(idx * 12.9898) * 43758.5453
        noise = (r - math.floor(r)) * 2.0 - 1.0
        hp = noise - prev * 0.6              # cheap high-pass: hiss, not thump
        prev = noise
        buf[idx] += amp * math.exp(-i / SR * 90.0) * hp

# ---------------------------------------------------------------- arrange
for bar in range(BARS):
    t0 = bar * 16 * SIXTEENTH
    if bar == 11:
        root, tones = LAST
    else:
        root, tones = CHORDS[bar % 4]

    # bass: root on every 8th, octave jump on the off-beats
    for k in range(8):
        note = root - 12 + (12 if k % 2 else 0)
        add_note(t0 + k * 2 * SIXTEENTH, 2 * SIXTEENTH * 0.92,
                 hz(note), 0.55, 0.5, wave_kind="tri")

    # arpeggio: 16ths through the chord, two octaves
    seq = [tones[0], tones[1], tones[2], tones[0] + 12,
           tones[1] + 12, tones[2] + 12, tones[1], tones[2]]
    for k in range(16):
        add_note(t0 + k * SIXTEENTH, SIXTEENTH * 0.85,
                 hz(seq[k % len(seq)] + 12), 0.22, 0.125)

    # percussion
    kick(t0)
    kick(t0 + 8 * SIXTEENTH)
    for k in range(0, 16, 2):
        hat(t0 + k * SIXTEENTH)

# lead: the motif twice, the second time an octave up
for rep, octave in ((0, 0), (1, 12), (2, 0)):
    base = rep * 64 * SIXTEENTH
    if base >= BARS * 16 * SIXTEENTH:
        break
    for start, length, note in MOTIF:
        if base + start * SIXTEENTH >= DUR:
            break
        add_note(base + start * SIXTEENTH,
                 min(length, 8) * SIXTEENTH * 0.9,
                 hz(note + octave), 0.42, 0.25, vib=0.004)

# ---------------------------------------------------------------- master
peak = max(abs(v) for v in buf) or 1.0
drive = 1.8                              # one gentle pass: punch, not crunch
buf = [math.tanh(drive * v / peak) for v in buf]
peak = max(abs(v) for v in buf) or 1.0
scale = 0.92 / peak
frames = bytearray()
for v in buf:
    s = int(max(-32768, min(32767, v * scale * 32767)))
    frames += struct.pack("<h", s)

with wave.open("data/music.wav", "wb") as w:
    w.setnchannels(1)
    w.setsampwidth(2)
    w.setframerate(SR)
    w.writeframes(bytes(frames))

rms = math.sqrt(sum(v * v for v in buf) / len(buf)) * scale
print(f"data/music.wav  {TOTAL:.2f} s  {SR} Hz mono 16-bit  "
      f"{len(frames)//1024} KB  peak {max(abs(v) for v in buf)*scale:.2f}  "
      f"RMS {20*math.log10(rms):.1f} dBFS")
