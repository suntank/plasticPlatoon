#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
test_build=$(mktemp -d)
trap 'rm -rf "$test_build"' EXIT HUP INT TERM
${CC:-cc} -std=c11 -D_DEFAULT_SOURCE -DYQ2ARCH='"test"' -DYQ2OSTYPE='"test"' \
    -O2 -g -UNDEBUG -ffunction-sections -fdata-sections ${TEST_CFLAGS:-} \
    tests/input/gamepad_events_test.c src/client/cl_keyboard.c \
    src/common/shared/shared.c -Wl,--gc-sections -lm -o "$test_build/gamepad_events_test"
"$test_build/gamepad_events_test"

if printf '#include <SDL2/SDL.h>\n' | ${CC:-cc} ${TEST_CFLAGS:-} -E - >/dev/null 2>&1; then
    ${CC:-cc} -std=c11 -D_DEFAULT_SOURCE -DYQ2ARCH='"test"' -DYQ2OSTYPE='"test"' \
        -O2 -g -UNDEBUG -ffunction-sections -fdata-sections ${TEST_CFLAGS:-} \
        tests/input/menu_stick_test.c -Wl,--gc-sections -lm -o "$test_build/menu_stick_test"
    "$test_build/menu_stick_test"
else
    echo 'SDL2 headers unavailable, skipping SDL2 menu stick tests'
fi

if printf '#include <SDL3/SDL.h>\n' | ${CC:-cc} ${TEST_CFLAGS:-} -E - >/dev/null 2>&1; then
    ${CC:-cc} -std=c11 -D_DEFAULT_SOURCE -DYQ2ARCH='"test"' -DYQ2OSTYPE='"test"' \
        -O2 -g -UNDEBUG -ffunction-sections -fdata-sections ${TEST_CFLAGS:-} \
        -DUSE_SDL3 tests/input/sdl3_events_test.c -Wl,--gc-sections -lm -o "$test_build/sdl3_events_test"
    "$test_build/sdl3_events_test"
else
    echo 'SDL3 headers unavailable, skipping SDL3 battery and fullscreen tests'
fi
