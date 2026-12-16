# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Invasion plan, transports, idle fleets, gathering and monster moves of the fleet pass (#192; docs/re/ai-fleet-planner.md)."""
from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ai_fleets as AF  # noqa: E402,F401


def mark_enemy_stars(f: "AF.Fleets") -> None:
    raise NotImplementedError


def invasion_plan(f: "AF.Fleets") -> None:
    raise NotImplementedError


def transports(f: "AF.Fleets") -> None:
    raise NotImplementedError


def idle_fleets(f: "AF.Fleets") -> None:
    raise NotImplementedError


def gather_fleets(f: "AF.Fleets") -> None:
    raise NotImplementedError


def monster_moves(f: "AF.Fleets") -> None:
    raise NotImplementedError
