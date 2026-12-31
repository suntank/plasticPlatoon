#!/bin/sh
# Exercise the TV menus and split HUD without changing the current display.
set -eu
cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT HUP INT TERM
build_and_run() {
    name="$1"
    shift
    ${CC:-cc} -std=c11 -D_DEFAULT_SOURCE -DYQ2ARCH='"test"' -DYQ2OSTYPE='"test"' \
        -O1 -UNDEBUG -ffunction-sections -fdata-sections ${TEST_CFLAGS:-} \
        "tests/screen_image/${name}_test.c" "$@" src/common/shared/shared.c \
        -Wl,--gc-sections ${TEST_LDFLAGS:-} -lm -o "$out/$name"
    "$out/$name"
}
build_and_run tv_shop src/common/pp_rules.c
build_and_run tv_bags src/common/pp_rules.c
build_and_run tv_pause src/client/menu/menu.c src/client/cl_screen.c
build_and_run tv_loadout src/common/pp_rules.c
build_and_run client src/client/cl_parse.c src/client/cl_screen.c src/client/cl_splitscreen.c src/common/movemsg.c
