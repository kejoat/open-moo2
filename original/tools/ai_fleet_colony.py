# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Colony ships of the fleet planner (0xD76B8, 0xD7764, 0xD896F and their callees, #192; docs/re/ai-fleet-planner.md)."""
from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ai_fleets as AF  # noqa: E402,F401


def colonisable_planets(f: "AF.Fleets") -> None:
    raise NotImplementedError


def drop_assigned_planets(f: "AF.Fleets") -> None:
    raise NotImplementedError


def colony_ships(f: "AF.Fleets") -> None:
    raise NotImplementedError
