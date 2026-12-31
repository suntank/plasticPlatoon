#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
test_build=$(mktemp -d)
trap 'rm -rf "$test_build"' EXIT HUP INT TERM
${CC:-cc} -std=c11 -D_DEFAULT_SOURCE -DYQ2ARCH='"test"' -DYQ2OSTYPE='"test"' \
    -O2 -g -UNDEBUG -ffunction-sections -fdata-sections ${TEST_CFLAGS:-} \
    tests/input/sdl2_snes_test.c src/client/cl_keyboard.c src/common/shared/shared.c src/client/input/gyro.c \
    -Wl,--gc-sections ${TEST_LDFLAGS:-} -lSDL2 -lm -o "$test_build/gamepads"
if [ -n "${TEST_RUNNER:-}" ]; then
    "$TEST_RUNNER" "$test_build/gamepads"
else
    "$test_build/gamepads"
fi
