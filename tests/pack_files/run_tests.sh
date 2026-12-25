#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
test_build=$(mktemp -d)
trap 'rm -rf "$test_build"' EXIT HUP INT TERM
python3 tests/pack_files/make_packs.py "$test_build"
# What the test never reaches stays unresolved.
${CC:-cc} -std=c11 -D_DEFAULT_SOURCE -DYQ2ARCH='"test"' -DYQ2OSTYPE='"test"' \
    -O1 -g -UNDEBUG -fno-strict-aliasing -fwrapv -ffunction-sections -fdata-sections ${TEST_CFLAGS:-} \
    tests/pack_files/pack_files_test.c src/common/shared/shared.c src/common/unzip/unzip.c src/common/unzip/ioapi.c \
    src/common/unzip/miniz/miniz*.c \
    -no-pie -Wl,--gc-sections,-z,lazy,--unresolved-symbols=ignore-all \
    -lm -o "$test_build/pack_files_test"
cd "$test_build"
./pack_files_test
