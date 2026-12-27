#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
test_build=$(mktemp -d)
trap 'rm -rf "$test_build"' EXIT HUP INT TERM
mkdir "$test_build/game"
${CC:-cc} -std=c11 -D_DEFAULT_SOURCE -DYQ2ARCH='"test"' -DYQ2OSTYPE='"test"' \
    -O1 -g -UNDEBUG -fno-strict-aliasing -fwrapv -ffunction-sections -fdata-sections ${TEST_CFLAGS:-} \
    tests/savegame/solo_save_test.c src/common/shared/shared.c src/common/shared/rand.c \
    -no-pie -Wl,--gc-sections,-z,lazy,--unresolved-symbols=ignore-all \
    -lm -o "$test_build/solo_save_test"
"$test_build/solo_save_test" "$test_build/game"
