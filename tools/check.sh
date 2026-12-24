#!/usr/bin/env bash
# The gate. Run before every commit and before calling a milestone done.
#   1. core tests on the host (fast, catches almost everything)
#   2. the firmware still builds for the real board
set -euo pipefail
cd "$(dirname "$0")/.."

echo "== core tests =="
g++ -std=c++17 -Wall -Wextra -Werror -Iinclude \
    src/core/pet.cpp src/core/shop.cpp src/core/save.cpp src/core/minigame.cpp src/core/story.cpp src/core/millipe.cpp src/core/nineteen44.cpp \
    src/core/session.cpp src/core/graveyard.cpp src/core/sfx.cpp src/core/mixer.cpp src/core/song.cpp src/core/wav.cpp src/core/governor.cpp src/core/comic.cpp src/app/app.cpp src/app/rat.cpp src/app/grave.cpp src/app/fighters.cpp src/app/fight.cpp \
    test/host/main.cpp -o build/host_test
./build/host_test

echo
echo "== simulator + golden image =="
g++ -std=c++17 -Wall -Wextra -Iinclude \
    src/app/app.cpp src/app/rat.cpp src/app/grave.cpp src/app/fighters.cpp src/app/fight.cpp src/core/pet.cpp src/core/minigame.cpp \
    src/core/shop.cpp src/core/save.cpp src/core/session.cpp src/core/song.cpp \
    src/core/graveyard.cpp src/core/comic.cpp src/core/story.cpp src/core/millipe.cpp src/core/nineteen44.cpp tools/sim/render_frame.cpp -o build/sim
python3 tools/sim/golden.py

echo
echo "== playable simulator =="
# Built here so it cannot go stale: a tool that silently stops matching the
# firmware is worse than no tool, because it reports yesterday's game.
g++ -std=c++17 -Wall -Wextra -Iinclude \
    src/app/app.cpp src/app/rat.cpp src/app/grave.cpp src/app/fighters.cpp src/app/fight.cpp src/core/pet.cpp src/core/minigame.cpp \
    src/core/shop.cpp src/core/save.cpp src/core/session.cpp src/core/song.cpp \
    src/core/graveyard.cpp src/core/comic.cpp src/core/story.cpp src/core/millipe.cpp src/core/nineteen44.cpp tools/sim/playtest.cpp -o build/playtest
./build/playtest --probe
./build/playtest --review
# The fight is an App screen, not a Minigame, so the two probes above cannot see
# it - this one walks the real app to the candy machine and measures the timing
# gate with the same hands the review models. It exits non-zero on a failure.
./build/playtest --bonus

echo
echo "== generated art =="
# The generated sprite headers are committed; this fails if the PNG changed and
# the header did not. Cheap, and it is the only thing that keeps them in step.
python3 tools/spritec.py data/art/demo-tiles.png --tile 8x8 --name kDemoTiles \
    --out include/gfx/demo_tiles.h --check
python3 tools/spritec.py data/art/demo-hero.png --name kDemoHero \
    --out include/gfx/demo_hero.h --check

echo "== story check =="
# The built-in story in flash is generated from the .story file; a stale header
# means the firmware plays an older book than the one in the repo.
python3 tools/story.py data/stories/little-book.story --header include/core/builtin_story.h --check
python3 tools/embed_text.py data/levels/centipede.lvl --symbol kBuiltinCentipedeLevels \
    --out include/core/builtin_centipede_levels.h --check
python3 tools/embed_text.py data/levels/nineteen44.lvl --symbol kBuiltinNineteen44Levels \
    --out include/core/builtin_nineteen44_levels.h --check
# The built-in tracks ship in flash and are what the board installs on a blank
# card; the header has to match the .sng files in the repo.
python3 tools/make_songs.py --check

echo "== palette lint =="
# src/product/main.cpp is device-only, so its screens never meet TextGuard.
tools/lint_palette.py

echo "== pin lint =="
# docs/pins.md is the only record of what is wired; a pin claimed twice there is
# a pin somebody will double-book on the bench.
python3 tools/lint_pins.py

echo
echo "== pico build =="
pio run -e pico >/dev/null
echo "pico: OK"
