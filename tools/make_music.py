#!/usr/bin/env python3
"""Generate data/music_10s.wav - an original 10 s tune for the Pico speaker test.

Mono, 16-bit, 22.05 kHz: the best a 12-bit PWM output can show off, and small
enough to embed in flash. Everything is synthesised here, so the file carries
no third-party audio.

    python3 tools/make_music.py
"""
import math, struct, wave

SR = 22050
DURATION = 10.0
BPM = 100.0
BEAT = 60.0 / BPM          # 0.6 s
BAR = 4 * BEAT             # 2.4 s
TAIL = DURATION - 4 * BAR  # 0.4 s ring-out

def midi_hz(n):
    return 440.0 * 2 ** ((n - 69) / 12)

# A minor: i - VI - III - VII, four bars
CHORDS = [
    [57, 60, 64],  # Am
    [53, 57, 60],  # F
    [48, 52, 55],  # C
    [55, 59, 62],  # G
]
# melody: (bar, beat offset, beats long, midi)
MELODY = [
    (0, 0.0, 1.0, 76), (0, 1.0, 0.5, 72), (0, 1.5, 0.5, 74), (0, 2.0, 1.0, 76), (0, 3.0, 1.0, 79),
    (1, 0.0, 1.0, 77), (1, 1.0, 0.5, 76), (1, 1.5, 0.5, 74), (1, 2.0, 2.0, 72),
    (2, 0.0, 1.0, 76), (2, 1.0, 0.5, 79), (2, 1.5, 0.5, 81), (2, 2.0, 1.0, 79), (2, 3.0, 1.0, 76),
    (3, 0.0, 1.5, 74), (3, 1.5, 0.5, 71), (3, 2.0, 2.0, 69),
]

def env(i, n, a=0.01, d=0.08, s=0.6, r=0.18):
    """Attack/decay/sustain/release in samples, no clicks at either edge."""
    t = i / SR
    dur = n / SR
    if t < a:
        return t / a
    if t < a + d:
        return 1.0 - (1.0 - s) * (t - a) / d
    if t < dur - r:
        return s
    return s * max(0.0, (dur - t) / r)

def tri(ph):
    return 4.0 * abs(ph - math.floor(ph + 0.5)) - 1.0

buf = [0.0] * int(SR * DURATION)

def add(start, dur, hz, amp, kind, detune=0.0):
    n = int(dur * SR)
    i0 = int(start * SR)
    ph = 0.0
    for i in range(n):
        j = i0 + i
        if j >= len(buf):
            break
        f = hz * (1.0 + detune * math.sin(2 * math.pi * 5.5 * i / SR))
        ph += f / SR
        if kind == 'lead':
            v = 0.6 * tri(ph) + 0.4 * math.sin(2 * math.pi * ph)
        elif kind == 'bass':
            v = math.sin(2 * math.pi * ph) + 0.3 * tri(ph)
        else:  # pad
            v = math.sin(2 * math.pi * ph) + 0.5 * math.sin(4 * math.pi * ph)
        e = env(i, n, a=0.012 if kind == 'lead' else 0.05,
                d=0.10, s=0.55 if kind == 'lead' else 0.7,
                r=0.20 if kind == 'lead' else 0.35)
        buf[j] += amp * v * e

for bar, chord in enumerate(CHORDS):
    t = bar * BAR
    for k, note in enumerate(chord):
        add(t, BAR * 0.95, midi_hz(note), 0.085, 'pad')
    add(t, BEAT * 1.9, midi_hz(chord[0] - 12), 0.32, 'bass')
    add(t + BEAT * 2, BEAT * 1.9, midi_hz(chord[0] - 12), 0.32, 'bass')

for bar, off, length, note in MELODY:
    add(bar * BAR + off * BEAT, length * BEAT, midi_hz(note), 0.30, 'lead', detune=0.004)

def rms_db(sig):
    import math
    r = math.sqrt(sum(v * v for v in sig) / len(sig)) or 1e-9
    return 20 * math.log10(min(1.0, r))

before = rms_db(buf)
# A bare pin cannot be driven harder, so spend the headroom the file has left:
# gentle soft-clip raises the average level without hard distortion.
drive = 2.2
buf = [__import__("math").tanh(v * drive) / __import__("math").tanh(drive) for v in buf]
after = rms_db(buf)

peak = max(abs(v) for v in buf) or 1.0
norm = 0.98 / peak
n_in, n_out = int(0.030 * SR), int(0.400 * SR)
for i in range(len(buf)):
    v = buf[i] * norm
    if i < n_in:
        v *= i / n_in                       # 30 ms fade in
    if i > len(buf) - n_out:
        v *= (len(buf) - i) / n_out         # 400 ms fade out
    buf[i] = v

with wave.open('data/music_10s.wav', 'w') as w:
    w.setnchannels(1)
    w.setsampwidth(2)
    w.setframerate(SR)
    w.writeframes(b''.join(struct.pack('<h', int(max(-1.0, min(1.0, v)) * 32767)) for v in buf))

print(f'wrote data/music_10s.wav: {len(buf)} samples, {len(buf)/SR:.2f} s, '
      f'peak {max(abs(v) for v in buf):.2f}, first {buf[0]:+.4f}, last {buf[-1]:+.4f}')
print(f'loudness: {before:+.1f} dBFS RMS -> {after:+.1f} dBFS RMS '
      f'({after - before:+.1f} dB from soft-clip and full-scale normalisation)')
