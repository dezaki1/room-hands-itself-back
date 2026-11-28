#!/bin/sh
# Host unit tests for the door-panel brain (firmware/core).
# Needs a C compiler: gcc, clang, or zig (pip install ziglang).
set -e
cd "$(dirname "$0")"
CC="${CC:-python -m ziglang cc}"
mkdir -p ../../build
$CC -std=c99 -Wall -Wextra -Werror -O1 -I../core ../core/room_core.c test_room_core.c -o ../../build/test_room_core.exe
../../build/test_room_core.exe
$CC -std=c99 -Wall -Wextra -Werror -O1 -I../core ../core/room_core.c ../sim/board_emu.c -o ../../build/board_emu.exe && echo "board emulator: build/board_emu.exe"
