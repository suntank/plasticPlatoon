"""Authoritative playable map inventory for desktop and mobile builds."""
from pathlib import Path
from zipfile import ZipFile

OVERLAY_MAP = 'pp_sandbox2'
MISSIONS = {
    'operation-sandstorm-briefing.pk3': 'pp_sandstorm_briefing',
    'operation-garden-infiltration.pk3': 'pp_garden_infiltration',
    'operation-sandbox-assault.pk3': 'pp_sandbox_assault',
    'operation-swing-extraction.pk3': 'pp_swing_extraction',
    'operation-tile-tide.pk3': 'pp_tile_tide',
    'operation-toy-room.pk3': 'pp_playroom',
}


def verify_pack(path, level):
    with ZipFile(path) as archive:
        maps = [name for name in archive.namelist() if name.lower().endswith('.bsp')]
        if maps != [f'maps/{level}.bsp']:
            raise ValueError(f'{path}: expected only {level}, found {maps}')


def verify_demo(base, overlay='plastic-platoon.pk3'):
    """Reject contaminated build outputs without deleting a player's files."""
    base = Path(base)
    expected = {overlay: OVERLAY_MAP, **MISSIONS}
    for path in base.iterdir():
        if path.suffix.lower() in ('.pak', '.pk3', '.zip', '.bsp') and path.name not in expected:
            raise ValueError(f'Unexpected game data {path}. Build in a fresh directory.')
    for path in (base / 'maps').rglob('*'):
        if path.suffix.lower() in ('.bsp', '.ent'):
            raise ValueError(f'Loose map override {path}. Build in a fresh directory.')
    for name, level in expected.items():
        verify_pack(base / name, level)
