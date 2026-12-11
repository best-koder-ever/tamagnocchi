#!/bin/sh
# Play tamagnocchi at the desk: the real app, the real minigames, ASCII out.
# Builds first if the binary is older than the sources it uses.
set -e
cd "$(dirname "$0")/.."
if [ ! -x build/playtest ] || [ -n "$(find src include tools/sim/playtest.cpp -newer build/playtest 2>/dev/null)" ]; then
  g++ -std=c++17 -Wall -Wextra -Iinclude \
    src/app/app.cpp src/app/rat.cpp src/core/pet.cpp src/core/minigame.cpp \
    src/core/shop.cpp src/core/save.cpp src/core/session.cpp src/core/song.cpp \
    tools/sim/playtest.cpp -o build/playtest
fi
exec ./build/playtest "$@"
