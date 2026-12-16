# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Defence moves of the fleet planner (0xD9F85 and its callees, #192; docs/re/ai-fleet-planner.md)."""
from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ai_fleets as AF  # noqa: E402,F401


def defence(f: "AF.Fleets") -> None:
    raise NotImplementedError
