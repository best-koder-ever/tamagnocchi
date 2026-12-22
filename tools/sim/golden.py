#!/usr/bin/env python3
"""Golden-image test for the two panels.

Renders each known scene with the simulator and compares it byte-for-byte
against a committed hash. Art and layout changes are then deliberate: either
they are intended and you refresh the hash, or they are accidents and this
fails.

    python3 tools/sim/golden.py            # check every scene
    python3 tools/sim/golden.py --update   # accept the current output
"""
import hashlib
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SIM = ROOT / "build/sim"
GOLDEN_DIR = ROOT / "test/golden"

# scene name -> the screen the simulator should drive the app to. These are the
# real screens of the real app, so a golden change means the product changed.
SCENES = {
    "home": "home",
    "menu": "menu",
    "shop": "shop",
    "stats": "stats",
    "games": "games",
    "game": "game",
    "nuzzle": "minigame-1",
    "tail": "minigame-2",
    "beat": "minigame-3",
    "simon": "simon",
    "simonerror": "simonerror",
    "intro": "intro",
    "reflex": "minigame-5",
    "maze": "minigame-6",
    "mazewall": "mazewall",
    "snake": "minigame-7",
    "littlebook": "littlebook",
    "millipe": "minigame-9",
    "nineteen44": "minigame-10",
    "music": "music",
    "comic": "comic",
    "comics": "comics",
    "result": "result",
    "funeral": "funeral",
    "graveyard": "graveyard",
    "graveyard12": "graveyard12",
    "fight": "fight",
    "fightround": "fightround",
    "fightwon": "fightwon",
    "fightbonus": "fightbonus",
    "fightfinish": "fightfinish",
    "tiles": "tiles",
}


def main():
    update = "--update" in sys.argv
    if not SIM.exists():
        print(f"missing {SIM} - build it first (tools/check.sh does)")
        return 1

    failures = 0
    for scene, arg in SCENES.items():
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp) / f"{scene}.ppm"
            cmd = [str(SIM), str(out)] + ([arg] if arg else [])
            r = subprocess.run(cmd, capture_output=True, text=True)
            if r.returncode != 0:
                print(f"{scene}: simulator failed:", r.stderr)
                return 1
            digest = hashlib.sha256(out.read_bytes()).hexdigest()

        golden = GOLDEN_DIR / f"{scene}.md5"
        if update or not golden.exists():
            golden.parent.mkdir(parents=True, exist_ok=True)
            golden.write_text(digest + "\n")
            print(f"{scene}: golden updated ({digest[:16]}...)")
            continue

        expected = golden.read_text().strip()
        if digest == expected:
            print(f"{scene}: PASS ({digest[:16]}...)")
        else:
            failures += 1
            print(f"{scene}: FAIL - the rendered frame changed")
            print(f"    expected {expected[:16]}...")
            print(f"    got      {digest[:16]}...")
            print("    intended? python3 tools/sim/golden.py --update")

    if failures:
        print(f"\n{failures} scene(s) changed. Review, then --update if intended.")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
