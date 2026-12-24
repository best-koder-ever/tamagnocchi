#!/usr/bin/env python3
"""Download the streamed tracks and convert them to what the toy can play.

A .sng is notes; a .wav is a recording the toy streams off the card through a
12-bit PWM DAC at 32,470 Hz, mono, 16-bit. Anything else has to be converted
before it goes anywhere near the card, and that is this script:

  decode with ffmpeg -> one channel -> 32,470 Hz -> 16-bit signed

  32,470 Hz is not a taste: it is 133 MHz / 4096, the only sample rate the PWM
  DAC on GP6 has. A file at 44.1 kHz plays 1.37x too slow and flat because the
  firmware has no samplerate converter (and should not: it has a card to read).

  mono because the toy has one speaker, and a stereo file would be half
  ignored.

  Then the level: every track is brought to the same loudness, peak-normalised
  to -1 dBFS with an RMS ceiling of -9 dBFS. The toy's master volume is digital,
  and the master at boot is 35 of 256, so a track mastered hotter than this
  would be clipping by the time the volume had to be turned back down. The
  numbers printed per track are the ones a listener would otherwise have to
  guess at.

Usage:
  tools/prep_music.py                 # every entry in data/music/wavs.txt
  tools/prep_music.py --only Bossa    # one of them
  tools/prep_music.py --out DIR       # where the .wav files go (default data/music/wav)

The downloads are cached under data/music/cache/ so a re-run offline still works.
Then tools/push_music.py sends the output to the card over the serial port.
"""

import argparse
import math
import os
import subprocess
import sys
import urllib.request
import wave

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MANIFEST = os.path.join(ROOT, "data", "music", "wavs.txt")
CACHE = os.path.join(ROOT, "data", "music", "cache")
OUT = os.path.join(ROOT, "data", "music", "wav")

RATE = 32470          # 133 MHz / 4096: the DAC's only rate
PEAK_DB = -1.0        # the limiter's ceiling: no sample sits closer than this
SECONDS = 150.0       # a track is cut to this, so one upload is a few minutes
FADE_OUT_MS = 2500    # and it ends on a fade rather than mid-note
RMS_DB = -13.5        # every track is brought to this loudness
FADE_MS = 40          # so a looped track does not click at the seam


def read_manifest(path):
    entries = []
    with open(path) as f:
        for line in f:
            line = line.rstrip("\n")
            if not line or line.startswith("#"):
                continue
            parts = line.split("\t")
            if len(parts) != 5:
                raise SystemExit("%s: need 5 tab-separated fields: %s" % (path, line))
            entries.append(dict(zip(("name", "title", "artist", "licence", "source"), parts)))
    return entries


def fetch(entry):
    os.makedirs(CACHE, exist_ok=True)
    cached = os.path.join(CACHE, entry["name"] + ".mp3")
    if os.path.exists(cached) and os.path.getsize(cached) > 10000:
        return cached
    print("  downloading %s" % entry["source"])
    req = urllib.request.Request(entry["source"], headers={"User-Agent": "Mozilla/5.0"})
    with urllib.request.urlopen(req, timeout=120) as r, open(cached + ".part", "wb") as f:
        while True:
            block = r.read(64 * 1024)
            if not block:
                break
            f.write(block)
    os.replace(cached + ".part", cached)
    return cached


def decode_to_pcm(path, af=None, seconds=None):
    """ffmpeg -> one channel, 32,470 Hz, signed 16-bit, raw on stdout."""
    cmd = ["ffmpeg", "-v", "error", "-i", path, "-ac", "1", "-ar", str(RATE)]
    if seconds:
        cmd += ["-t", "%.3f" % seconds]
    if af:
        cmd += ["-af", af]
    cmd += ["-f", "s16le", "-"]
    raw = subprocess.run(cmd, check=True, stdout=subprocess.PIPE).stdout
    if len(raw) < 2 or len(raw) % 2:
        raise SystemExit("ffmpeg gave no usable samples for %s" % path)
    return raw


def levels(raw):
    """rms and peak of signed 16-bit PCM, both in dBFS."""
    import numpy as np
    x = np.frombuffer(raw, dtype="<i2").astype(np.float64)
    peak = float(np.max(np.abs(x))) / 32768.0
    rms = float(np.sqrt(np.mean(x * x))) / 32768.0
    return (20 * math.log10(rms) if rms > 0 else -120.0,
            20 * math.log10(peak) if peak > 0 else -120.0)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--manifest", default=MANIFEST)
    ap.add_argument("--out", default=OUT)
    ap.add_argument("--only", default=None, help="one track by name, without the .wav")
    ap.add_argument("--rms", type=float, default=RMS_DB, help="target loudness in dBFS")
    ap.add_argument("--seconds", type=float, default=SECONDS,
                    help="cut every track to this long; 0 keeps the whole thing")
    args = ap.parse_args()

    entries = read_manifest(args.manifest)
    if args.only:
        entries = [e for e in entries if e["name"].rsplit(".", 1)[0] == args.only]
        if not entries:
            raise SystemExit("no track called %s in %s" % (args.only, args.manifest))
    os.makedirs(args.out, exist_ok=True)

    for entry in entries:
        print("%s  (%s - %s, %s)" % (entry["name"], entry["title"], entry["artist"], entry["licence"]))
        src = fetch(entry)
        raw = decode_to_pcm(src, seconds=args.seconds or None)
        rms_in, peak_in = levels(raw)
        if peak_in <= -100.0:
            raise SystemExit("%s decoded to silence" % entry["name"])

        # Level: bring every track to the same loudness, and use the limiter for
        # the peaks rather than letting them clip. The target is picked against
        # the built-in chip tunes, whose square waves have a crest factor of
        # 1.7 where a recording has 12: at the same peak the recording is about
        # 5 dB quieter, and at the same loudness its peaks would be over the
        # rails. -13.5 dBFS RMS with the peaks held at -1 dBFS is the loudest
        # that fits, and it is what "as loud as the .sng tracks" can mean.
        # The limiter takes a little off the peaks, so the first gain lands a
        # touch low: measure and correct, twice, rather than ship the guess.
        gain_db = args.rms - rms_in
        for _ in range(4):
            chain = "volume=%.2fdB,alimiter=limit=%.3f:attack=5:release=80:level=disabled" % (
                gain_db, 10.0 ** (PEAK_DB / 20.0))
            raw = decode_to_pcm(src, af=chain, seconds=args.seconds or None)
            rms_out, peak_out = levels(raw)
            if abs(rms_out - args.rms) <= 0.3:
                break
            gain_db += args.rms - rms_out
        if peak_out > PEAK_DB + 0.1:
            raise SystemExit("%s: the limiter did not hold (peak %.1f dBFS)" % (entry["name"], peak_out))

        import numpy as np
        y = np.frombuffer(raw, dtype="<i2").copy()

        # A cut at the target length would end mid-note, so a track that was
        # longer than `seconds` is given a fade-out to end on. It is measured on
        # the trimmed length, so a track that was already short enough is left
        # exactly as it is.
        if args.seconds and len(y) >= int(RATE * args.seconds) - 2:
            m = min(len(y), int(RATE * FADE_OUT_MS / 1000))
            ramp = (np.arange(m) / (m - 1.0))
            ramp = (1.0 + np.cos(np.pi * ramp)) * 0.5   # cosine, so both ends are smooth
            y[-m:] = np.rint(y[-m:].astype(np.float64) * ramp).astype("<i2")

        # A short fade at each end: the toy loops the file, and a hard cut at the
        # seam is the one click a stream must not have.
        n = min(len(y), int(RATE * FADE_MS / 1000))
        if n > 1:
            ramp = (np.arange(n) / (n - 1.0))
            head = y[:n].astype(np.float64) * ramp
            tail = y[-n:].astype(np.float64) * ramp[::-1]
            y[:n] = np.rint(head).astype("<i2")
            y[-n:] = np.rint(tail).astype("<i2")

        dst = os.path.join(args.out, entry["name"])
        with wave.open(dst, "wb") as w:
            w.setnchannels(1)
            w.setsampwidth(2)
            w.setframerate(RATE)
            w.writeframes(y.tobytes())
        seconds = len(y) / float(RATE)
        print("  source rms %.1f dBFS, peak %.1f dBFS" % (rms_in, peak_in))
        print("  -> %.1f s, %d samples, %.1f MB, rms %.1f dBFS, peak %.1f dBFS"
              % (seconds, len(y), os.path.getsize(dst) / 1e6, rms_out, peak_out))
        print("  %s" % dst)


if __name__ == "__main__":
    main()
