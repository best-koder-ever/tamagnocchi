#!/usr/bin/env python3
"""Send converted tracks to the toy's card over the serial port.

The card sits on the Pico's SPI1 and never appears as a host drive, so this is
the only way to put a file on it. The firmware answers 'F' with

    put: send "<name> <bytes> <crc32 hex>"

then reads that header line, exactly <bytes> of payload, and prints

    put: ok /tama/music/<name>, <bytes> bytes, crc <hex>

once every byte has arrived and the CRC-32 matches. The file is written as
<name>.part and only renamed into place on a match, so an interrupted upload
is a file the player never sees rather than a track that plays as noise.

Usage:
  tools/push_music.py                      # every .wav in data/music/wav
  tools/push_music.py --only Bossa.wav
  tools/push_music.py --dir /tmp/wavs --port /dev/ttyACM0
"""

import argparse
import glob
import os
import re
import sys
import time
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WAV_DIR = os.path.join(ROOT, "data", "music", "wav")

CHUNK = 4096


def find_port():
    ports = sorted(glob.glob("/dev/ttyACM*"))
    if not ports:
        raise SystemExit("no /dev/ttyACM* - is the toy plugged in?")
    return ports[-1]


def wait_for(ser, needle, timeout):
    """Reads lines until one contains `needle`; returns that line or None."""
    end = time.time() + timeout
    while time.time() < end:
        line = ser.readline()
        if not line:
            continue
        text = line.decode("utf-8", "replace").strip()
        if text:
            print("  <- %s" % text)
        if needle in text:
            return text
    return None


def wait_verdict(ser, timeout):
    """Reads until the firmware says the file is in or gives up.

    "put: N of M" is progress, not an answer: the first version stopped at the
    first line starting with "put: " and called a good upload failed.
    """
    end = time.time() + timeout
    while time.time() < end:
        line = ser.readline()
        if not line:
            continue
        text = line.decode("utf-8", "replace").strip()
        if not text:
            continue
        print("  <- %s" % text)
        if text.startswith("put: ") and not re.match(r"^put: \d+ of \d+$", text):
            if text.startswith("put: ok"):
                return True
            print("  upload failed")
            return False
        if text.startswith("music: "):
            continue
    print("  no answer from the firmware in %d s" % timeout)
    return False


def push_one(ser, path):
    import serial  # noqa: F401  (only needed for the type, imported by caller)
    data = open(path, "rb").read()
    name = os.path.basename(path)
    crc = zlib.crc32(data) & 0xFFFFFFFF
    print("%s: %d bytes, crc %08x" % (name, len(data), crc))

    ser.reset_input_buffer()
    ser.write(b"F")
    if wait_for(ser, "put: send", 5.0) is None:
        print("  no 'put: send' from the firmware - is it the product build?")
        return False
    ser.write(("%s %d %08x\n" % (name, len(data), crc)).encode())
    if wait_for(ser, "put: ready", 5.0) is None:
        print("  the firmware did not accept the header")
        return False

    sent = 0
    next_report = 0
    t0 = time.time()
    while sent < len(data):
        block = data[sent:sent + CHUNK]
        ser.write(block)
        sent += len(block)
        if sent >= next_report:
            pct = 100.0 * sent / len(data)
            rate = sent / max(0.001, time.time() - t0) / 1e6
            print("  %5.1f%%  %.1f MB  (%.2f MB/s)" % (pct, sent / 1e6, rate))
            next_report = sent + max(CHUNK, len(data) // 20)
    ser.flush()
    return wait_verdict(ser, 600.0)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--dir", default=WAV_DIR)
    ap.add_argument("--port", default=None)
    ap.add_argument("--only", default=None, help="one file by name")
    args = ap.parse_args()

    files = sorted(glob.glob(os.path.join(args.dir, "*.wav")))
    if args.only:
        files = [f for f in files if os.path.basename(f) == args.only]
    if not files:
        raise SystemExit("no .wav files in %s - run tools/prep_music.py first" % args.dir)

    import serial
    port = args.port or find_port()
    print("port %s, %d file(s)" % (port, len(files)))
    ser = serial.Serial(port, 115200, timeout=2.0, write_timeout=60)
    ok = True
    for path in files:
        if not push_one(ser, path):
            ok = False
            break
    ser.close()
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
