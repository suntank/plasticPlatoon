#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
test_build=$(mktemp -d)
trap 'rm -rf "$test_build"' EXIT HUP INT TERM
# The whole menu is compiled in. What the tests never reach stays unresolved.
${CC:-cc} -std=c11 -D_DEFAULT_SOURCE -DYQ2ARCH='"test"' -DYQ2OSTYPE='"test"' \
    -O1 -g -UNDEBUG -fno-strict-aliasing -fwrapv -ffunction-sections -fdata-sections ${TEST_CFLAGS:-} \
    tests/first_screen/first_screen_test.c src/client/menu/qmenu.c src/common/shared/shared.c src/common/shared/rand.c \
    src/common/pp_rules.c src/common/pp_json.c \
    -no-pie -Wl,--gc-sections,-z,lazy,--unresolved-symbols=ignore-all \
    -lm -o "$test_build/first_screen_test"
"$test_build/first_screen_test" "$test_build"
