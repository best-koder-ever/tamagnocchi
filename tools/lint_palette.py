#!/usr/bin/env python3
"""Fail if any text is drawn in a colour that disappears on these panels.

The runtime TextGuard test covers everything the host can draw, but
src/product/main.cpp is device-only (it owns the pins), so its screens - the
calibration pattern, the diagnostic card, the tuner overlay - never run in the
sim and never meet that guard. This is the cheap stand-in: a literal, structural
rule, no pixels needed.

Two identical panels at an angle keep white and lose grey, so the threshold is
high on purpose. Shading in artwork is fine; this only looks at text calls.
"""

import glob
import re
import sys

# 180 is not a round guess: rgb565(206,206,220) - the dimmest ink that survived
# being looked at on the real board - sits at 207, and the grey that failed was
# 139. Anything below 180 is in the dead zone.
MIN_TEXT_LUMA = 180

TEXT_CALL = re.compile(r"\b(?:drawText|drawTextCentred|drawTextOutlined)\b")
LITERAL = re.compile(r"rgb565\(\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*\)")


def luma(r, g, b):
    return (r * 299 + g * 587 + b * 114) // 1000


def main():
    bad = []
    for path in sorted(glob.glob("src/**/*.cpp", recursive=True)):
        with open(path) as f:
            for number, line in enumerate(f, 1):
                if not TEXT_CALL.search(line):
                    continue
                for match in LITERAL.finditer(line):
                    lit = luma(*map(int, match.groups()))
                    if lit < MIN_TEXT_LUMA:
                        bad.append((path, number, lit, match.group(0)))

    for path, number, lit, code in bad:
        print(f"{path}:{number}: {code} luma {lit} < {MIN_TEXT_LUMA}")
    print(f"palette lint: {len(bad)} dark text colours")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
