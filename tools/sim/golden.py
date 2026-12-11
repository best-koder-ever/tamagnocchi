#!/usr/bin/env python3
"""Golden-image test for the two panels.

Renders a known frame with the simulator and compares it byte-for-byte against
the committed hash. Art and layout changes are then deliberate: either they are
intended and you refresh the hash, or they are accidents and this fails.

    python3 tools/sim/golden.py            # check
    python3 tools/sim/golden.py --update   # accept the current output
"""
import hashlib
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SIM = ROOT / "build/sim"
GOLDEN = ROOT / "test/golden/frame.md5"


def main():
    update = "--update" in sys.argv
    if not SIM.exists():
        print(f"missing {SIM} - build it first (tools/check.sh does)")
        return 1

    with tempfile.TemporaryDirectory() as tmp:
        out = Path(tmp) / "frame.ppm"
        r = subprocess.run([str(SIM), str(out)], capture_output=True, text=True)
        if r.returncode != 0:
            print("simulator failed:", r.stderr)
            return 1
        digest = hashlib.sha256(out.read_bytes()).hexdigest()

    if update or not GOLDEN.exists():
        GOLDEN.parent.mkdir(parents=True, exist_ok=True)
        GOLDEN.write_text(digest + "\n")
        print(f"golden updated: {digest[:16]}...")
        return 0

    expected = GOLDEN.read_text().strip()
    if digest == expected:
        print(f"golden: PASS ({digest[:16]}...)")
        return 0

    print("golden: FAIL - the rendered frame changed")
    print(f"  expected {expected[:16]}...")
    print(f"  got      {digest[:16]}...")
    print("  if the change is intended: python3 tools/sim/golden.py --update")
    return 1


if __name__ == "__main__":
    sys.exit(main())
