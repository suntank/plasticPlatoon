#!/usr/bin/env python3
"""Build a Linux x86-64 demo from an isolated copy of its source inputs."""

import argparse
from pathlib import Path
import hashlib
import json
import os
import platform
import re
import shutil
import subprocess
import tarfile
import tempfile

from build_overlay import ROOT
from demo_maps import MISSIONS, OVERLAY_MAP, verify_demo, verify_pack


def export_source(destination, extra_files):
    tracked = subprocess.check_output(['git', 'ls-files', '-z', '--cached'], cwd=ROOT)
    files = {os.fsdecode(name) for name in tracked.split(b'\0') if name}
    for extra in extra_files:
        path = Path(extra)
        if path.is_absolute() or '..' in path.parts or not (ROOT / path).is_file():
            raise ValueError(f'Expected a source file relative to the repository: {extra}')
        files.add(path.as_posix())

    levels = {OVERLAY_MAP, *MISSIONS.values()}
    for name in sorted(files):
        if name.startswith(('tests/fixtures/maps/', 'maps/fixtures/', 'tools/assets/review/pp_model_gallery.map')):
            continue
        path = Path(name)
        if (path.suffix.lower() in {'.map', '.bsp'} or (path.suffix.lower() == '.ent' and path.parts[0] == 'baseq2')) and not name.startswith('maps/prefabs/'):
            if path.stem.split('@')[0] not in levels:
                raise ValueError(f'Unexpected demo source level: {name}')
        if name.startswith('baseq2/') and path.suffix.lower() in {'.pk3', '.pak', '.zip'}:
            if name != f'baseq2/{path.name}' or path.name not in MISSIONS:
                raise ValueError(f'Unexpected demo source archive: {name}')
            verify_pack(ROOT / path, MISSIONS[path.name])
        original = ROOT / name
        if not original.exists() and not original.is_symlink():
            continue  # Apply deletions in the working tree.
        if not original.is_file() or original.is_symlink() or not original.resolve().is_relative_to(ROOT):
            raise ValueError(f'Expected a regular source file inside the repository: {name}')
        copy = destination / name
        copy.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(original, copy)

    # Only Garden ships a managed dropship. Keep its immutable member hashes
    # and exclude the two regression-only maps from the exported build recipe.
    recipe = destination / 'tools/assets/dropship-overlays.json'
    config = json.loads(recipe.read_text())
    config['archives'] = [item for item in config['archives']
                          if not item['path'].startswith('tests/fixtures/maps/')]
    recipe.write_text(json.dumps(config, indent=2) + '\n')


def archive_tree(output, path, archive_name):
    def clean_owner(member):
        member.uid = member.gid = 0
        member.uname = member.gname = 'root'
        return member

    with tarfile.open(output, 'w:gz', compresslevel=3) as archive:
        archive.add(path, arcname=archive_name, filter=clean_owner)


def glibc_requirement(release):
    binaries = [release / 'quake2', release / 'q2ded',
                release / 'baseq2/game.so', *sorted(release.glob('ref_*.so'))]
    versions = []
    for binary in binaries:
        info = subprocess.check_output(['readelf', '--version-info', binary], text=True)
        versions.extend(tuple(map(int, version.split('.')))
                        for version in re.findall(r'GLIBC_(\d+(?:\.\d+)+)\b', info))
    return '.'.join(map(str, max(versions)))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--version', default='0.1')
    parser.add_argument('--output-dir', type=Path, default=ROOT / 'build/demo')
    parser.add_argument('--jobs', type=int, default=min(os.cpu_count() or 1, 4))
    parser.add_argument('--include', action='append', default=[], metavar='FILE',
                        help='include a named untracked source file, relative to the repository')
    args = parser.parse_args()
    if platform.system() != 'Linux' or platform.machine() != 'x86_64':
        parser.error('this package recipe targets Linux x86-64')
    if not re.fullmatch(r'\d+\.\d+(?:\.\d+)?', args.version) or args.jobs < 1:
        parser.error('use a numeric version such as 0.1 and a positive job count')

    demo = f'plastic-platoon-demo-{args.version}'
    binary_name = demo + '-linux-x86_64.tar.gz'
    source_name = demo + '-source.tar.gz'
    output = args.output_dir.resolve()
    output.mkdir(parents=True, exist_ok=True)
    if any((output / name).exists() for name in (source_name, binary_name)):
        parser.error('archive already exists in the output directory')

    with tempfile.TemporaryDirectory(prefix='.demo-build-', dir=output) as staging:
        work = Path(staging)
        source = work / 'source'
        export_source(source, args.include)
        subprocess.run(['python3', 'tools/assets/audit_public_source.py', '--filesystem',
                        '--strict', '--output', work / 'source-audit.json'], cwd=source, check=True)
        archive_tree(work / source_name, source, demo + '-source')
        with (work / source_name).open('rb') as archive:
            source_hash = hashlib.file_digest(archive, 'sha256').hexdigest()

        subprocess.run(['make', f'-j{args.jobs}', 'QUIET=1', 'WITH_SDL3=no', 'all'],
                       cwd=source, check=True)
        release = source / 'release'
        verify_demo(release / 'baseq2')
        local_files = {'config.cfg', 'autoexec.cfg', 'yq2.cfg', 'save', 'scrnshot', 'console_history.txt'}
        for path in release.rglob('*'):
            if (path.is_symlink() or path.name.lower() in local_files
                    or path.suffix.lower() in {'.log', '.pak'}):
                raise ValueError(f'Unexpected file in the clean demo runtime: {path.relative_to(release)}')
        (release / 'DEMO-BUILD.txt').write_text(
            f'Plastic Platoon Demo {args.version}\n'
            'Platform: Linux x86-64\n'
            f'Runtime requirements: glibc {glibc_requirement(release)} or newer, SDL2, '
            'and OpenGL drivers (or use the software renderer).\n'
            f'Corresponding source: {source_name}\n'
            f'Source SHA-256: {source_hash}\n', encoding='utf-8')
        archive_tree(work / binary_name, release, demo)
        for name in (source_name, binary_name):
            (work / name).rename(output / name)
            print(output / name)


if __name__ == '__main__':
    main()
