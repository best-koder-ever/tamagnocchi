#!/usr/bin/env python3
"""Run the on-board scenario suite and turn it into an exit code.

    tools/hwtest.py                    # build, flash, run, report
    tools/hwtest.py --no-flash         # just listen to a board already running it
    tools/hwtest.py --parse-only f.log # parse a saved log (works with no board)

The firmware (src/tests/autotest) prints one line per check:

    TEST <name> PASS|FAIL|MANUAL <detail>
    AUTOTEST SUMMARY <n> passed <n> failed <n> manual

MANUAL checks are shown but never counted as passes - a check that needs eyes
should not look like a green tick.
"""
import argparse
import glob
import re
import subprocess
import sys
import time

TEST_RE = re.compile(r"^TEST\s+(\S+)\s+(PASS|FAIL|MANUAL)\s*(.*)$")
DONE_RE = re.compile(r"^AUTOTEST SUMMARY (\d+) passed (\d+) failed (\d+) manual")


def parse(lines):
    results, summary = [], None
    for line in lines:
        line = line.strip()
        m = TEST_RE.match(line)
        if m:
            results.append((m.group(1), m.group(2), m.group(3)))
            continue
        m = DONE_RE.match(line)
        if m:
            summary = tuple(int(g) for g in m.groups())
    return results, summary


def show(results, summary):
    marks = {"PASS": "ok  ", "FAIL": "FAIL", "MANUAL": "??  "}
    width = max([len(r[0]) for r in results] + [4])
    for name, status, detail in results:
        print(f"  {marks[status]} {name:<{width}}  {detail}")
    print()
    if summary is None:
        print("no AUTOTEST SUMMARY line - the board did not finish")
        return 1
    p, f, m = summary
    print(f"{p} passed, {f} failed, {m} manual")
    if f:
        print("\nFAILURES:")
        for name, status, detail in results:
            if status == "FAIL":
                print(f"  {name}: {detail}")
    return 0 if f == 0 and p > 0 else 1


def read_serial(port, timeout_s):
    try:
        import serial
    except ImportError:
        print("pyserial is not installed: pip install pyserial", file=sys.stderr)
        return []
    lines, deadline = [], time.time() + timeout_s
    with serial.Serial(port, 115200, timeout=0.5) as ser:
        ser.setDTR(True)
        while time.time() < deadline:
            raw = ser.readline()
            if not raw:
                continue
            line = raw.decode("utf-8", "replace").rstrip()
            print("  | " + line)
            lines.append(line)
            if DONE_RE.match(line.strip()):
                break
    return lines


def find_port():
    for pattern in ("/dev/ttyACM*", "/dev/ttyUSB*"):
        found = sorted(glob.glob(pattern))
        if found:
            return found[0]
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--parse-only", metavar="LOG")
    ap.add_argument("--no-flash", action="store_true")
    ap.add_argument("--port")
    ap.add_argument("--timeout", type=float, default=90.0)
    args = ap.parse_args()

    if args.parse_only:
        with open(args.parse_only, encoding="utf-8") as fh:
            results, summary = parse(fh.readlines())
        return show(results, summary)

    if not args.no_flash:
        print("building and flashing env:autotest ...")
        r = subprocess.run(["pio", "run", "-e", "autotest", "-t", "upload"])
        if r.returncode != 0:
            print("flash failed", file=sys.stderr)
            return 1

    port = args.port or find_port()
    if not port:
        print("no serial port found; is the board plugged in?", file=sys.stderr)
        return 1
    print(f"listening on {port} ...")
    lines = read_serial(port, args.timeout)
    results, summary = parse(lines)
    print()
    return show(results, summary)


if __name__ == "__main__":
    sys.exit(main())
