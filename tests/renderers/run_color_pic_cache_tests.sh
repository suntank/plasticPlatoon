#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
test_build=$(mktemp -d)
trap 'rm -rf "$test_build"' EXIT HUP INT TERM
${CC:-cc} -std=c11 -O2 -g -UNDEBUG ${TEST_CFLAGS:-} \
    tests/renderers/color_pic_cache_test.c -o "$test_build/color_pic_cache_test"
"$test_build/color_pic_cache_test"
${CC:-cc} -std=c11 -D_DEFAULT_SOURCE -DYQ2ARCH='"test"' -DYQ2OSTYPE='"test"' \
    -O2 -g -UNDEBUG -ffunction-sections -fdata-sections ${TEST_CFLAGS:-} \
    tests/renderers/soft_clip_test.c src/common/shared/shared.c \
    -Wl,--gc-sections -lm -o "$test_build/soft_clip_test"
"$test_build/soft_clip_test"
