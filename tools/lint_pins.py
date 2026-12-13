#!/usr/bin/env python3
"""Fail if docs/pins.md claims one pin twice.

That file's rule is "if a pin is not listed here it is free", which makes a
double claim worse than a gap: the next person to want a pin reads the row that
says free and takes one that is already carrying something. It happened - GP14
was offered as "buttons, buzzer, whatever comes next" while it was, and still is,
the SD card's SCK. A button there would take out every card read: the save file,
the comics and the music, all at once.

Two states per pin: in use, or reserved-and-still-free ("planned"). A pin may
appear in the planned table and in the free list, because that is exactly what
reserved-but-not-soldered means. A pin may not be in use and also offered as
free, and it may not be in use and planned for something else.

A row that really does share a pin - two devices on one I2S clock - says
"shared" in the row, and saying so is how you get an exception.

    python3 tools/lint_pins.py
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PINS = ROOT / "docs/pins.md"

HEADER_WORDS = {"gpio", "pico", "s3", "pad", "#", "pin"}


def sections(lines):
    """Yield (heading, [rows]) for each `## ` section; a row is a list of cells."""
    heading, rows = None, []
    for line in lines:
        if line.startswith("## "):
            if heading:
                yield heading, rows
            heading, rows = line, []
            continue
        if heading is None or not line.startswith("|"):
            continue
        cells = [c.strip() for c in line.strip().strip("|").split("|")]
        if all(set(c) <= set("- :") for c in cells):
            continue
        if cells[0].lower() in HEADER_WORDS:
            continue
        rows.append(cells)
    if heading:
        yield heading, rows


def pico_numbers(cell):
    return [int(n) for n in re.findall(r"GP(\d+)", cell)]


def plain_numbers(cell):
    return [int(n) for n in re.findall(r"\b\d+\b", cell)]


def expand_free(line):
    numbers = set()
    for a, b in re.findall(r"GP(\d+)\s*[\u2013-]\s*GP(\d+)", line):
        numbers.update(range(int(a), int(b) + 1))
    for n in re.findall(r"GP(\d+)", re.sub(r"GP\d+\s*[\u2013-]\s*GP\d+", "", line)):
        numbers.add(int(n))
    return numbers


def main():
    text = PINS.read_text()
    lines = text.splitlines()

    pico_use, pico_plan, s3_use, s3_plan = {}, {}, {}, {}
    for heading, rows in sections(lines):
        where = heading.lower()
        for cells in rows:
            row = " | ".join(cells)
            if where.startswith("## pico"):
                for n in pico_numbers(cells[0]):
                    pico_use.setdefault(n, row)
            elif where.startswith("## esp32-s3"):
                for n in plain_numbers(cells[0]):
                    s3_use.setdefault(n, row)
            elif where.startswith("## planned"):
                if cells[0].startswith("GP"):
                    for n in pico_numbers(cells[0]):
                        pico_plan.setdefault(n, row)
                elif cells[0][:1].isdigit():
                    for n in plain_numbers(cells[0]):
                        s3_plan.setdefault(n, row)

    free_line = next((l for l in lines if l.startswith("Free on the Pico:")), "")
    pico_free = expand_free(free_line)

    problems = []

    def clash(board, pin, row_a, row_b):
        if "shared" in (row_a + row_b).lower():
            return
        problems.append(f"{board} pin {pin} is claimed twice:\n    {row_a}\n    {row_b}")

    for pin in sorted(pico_use):
        if pin in pico_plan:
            clash("Pico", f"GP{pin}", pico_use[pin], pico_plan[pin])
        if pin in pico_free:
            clash("Pico", f"GP{pin}", pico_use[pin], "the free list")
    for pin in sorted(s3_use):
        if pin in s3_plan:
            clash("S3", f"GPIO{pin}", s3_use[pin], s3_plan[pin])

    if problems:
        for p in problems:
            print(f"pins: {p}")
        print(f"\npins: {len(problems)} double claim(s). Fix the table, or say 'shared' in the row.")
        return 1
    print(f"pins: {len(pico_use)} in use, {len(pico_plan)} reserved, "
          f"{len(pico_free)} free on the Pico; {len(s3_use)} assigned on the S3 "
          f"(not in this build) - no double claims")
    return 0


if __name__ == "__main__":
    sys.exit(main())
