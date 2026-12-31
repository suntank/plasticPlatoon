#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
test_build=$(mktemp -d)
trap 'rm -rf "$test_build"' EXIT HUP INT TERM
${CC:-cc} -std=c11 -D_DEFAULT_SOURCE -DYQ2ARCH='"test"' -DYQ2OSTYPE='"test"' \
    ${CFLAGS:--O2} -fno-strict-aliasing -UNDEBUG -ffunction-sections -fdata-sections \
    $(sdl2-config --cflags) tests/renderers/gl1_hierarchical_cull_regression.c \
    src/common/shared/shared.c -Wl,--gc-sections -lm -o "$test_build/cull-test"
python3 - "$test_build" <<'PY'
from pathlib import Path
import sys,zipfile
out=Path(sys.argv[1])
for archive in sorted(Path('release/baseq2').glob('*.pk3')):
    with zipfile.ZipFile(archive) as z:
        for name in z.namelist():
            if name.endswith('.bsp'):
                (out/Path(name).name).write_bytes(z.read(name))
if len(list(out.glob('*.bsp'))) != 7:
    raise SystemExit('Expected seven demo levels')
PY
"$test_build/cull-test" "$test_build"/*.bsp
