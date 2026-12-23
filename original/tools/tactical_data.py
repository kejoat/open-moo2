#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Values of the player's own game data that the tactical rules read (issue #187, docs/re/tactical-ai.md 9): the width
and frame count of the effect pictures (the explosion radius and the number of animation frames, which decide how many
random numbers an explosion draws). Read from the installed game under original/install (local only; set
MOO2_REPO_ROOT in a worktree); nothing is stored here.
"""
from __future__ import annotations

import os
import sys
from functools import lru_cache
from pathlib import Path

HERE = Path(__file__).resolve().parent


def install_dir() -> Path | None:
    """The installed game folder, or None."""
    root = Path(os.environ.get('MOO2_REPO_ROOT') or HERE.parents[1])
    for name in ('1.31-en', '1.31-de', '1.31-fr', '1.31-es'):
        d = root / 'original' / 'install' / name
        if d.is_dir():
            return d
    return None


@lru_cache(maxsize=None)
def picture_header(archive: str, entry: int) -> bytes:
    """The first 16 bytes (width, height, frame, frame count, ...) of a picture of the installed game."""
    import lbx
    d = install_dir()
    if d is None:
        print('warning: no installed game under original/install (set MOO2_REPO_ROOT)', file=sys.stderr)
        return bytes(16)
    arc = lbx.parse_lbx((d / archive).read_bytes(), archive)
    return bytes(arc.entries[entry][:16])


def effect_picture(archive: str, entry: int) -> tuple[int, int]:
    """(width, frame count) of an effect picture."""
    h = picture_header(archive, entry)
    return int.from_bytes(h[0:2], 'little', signed=True), int.from_bytes(h[6:8], 'little', signed=True)
