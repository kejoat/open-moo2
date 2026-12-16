# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""The data pass tables the fleet planner reads (rest of the AI data pass 0xD3D34, #192; docs/re/ai-fleet-planner.md)."""
from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ai_fleets as AF  # noqa: E402,F401


def data_tables(f: "AF.Fleets") -> None:
    """Fill f.fd from the game tables (after the ported parts of the data pass: ai_data.compute)."""
    raise NotImplementedError
