#!/usr/bin/env python3
"""Compile the edited Toy Room MAP and package it for the portable game."""

from build_bathroom import build_arena
from playroom_sounds import FILES as PLAYROOM_SOUNDS
from toy_room_crossing import BELL


if __name__ == '__main__':
    build_arena('toy_room', 'pp_window_yard*.png', __doc__, map_id='pp_playroom',
                rad_subdiv=128,
                large_bounds=False, rad_maxlight=192, rad_min=0.0002,
                extra_files=('sound/' + BELL, *PLAYROOM_SOUNDS))
