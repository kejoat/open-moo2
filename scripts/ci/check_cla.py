# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""CI check of the contributor agreement (#168): the PR description of everyone but the owner must carry the line

    I agree to the OpenMOO2 CLA 1.0 (CLA.md)

or, for entities, `I agree to the OpenMOO2 CLA-entity 1.0 (CLA-entity.md), entity: <name>`.
Reads the pull_request event payload (GITHUB_EVENT_PATH); never checks out or runs PR code. Exit 1 on a missing line.
"""

from __future__ import annotations

import json
import os
import re
import sys

OWNER = "kejoat"
INDIVIDUAL = re.compile(r"^\s*>?\s*I agree to the OpenMOO2 CLA 1\.0 \(CLA\.md\)\s*\.?\s*$", re.MULTILINE)
ENTITY = re.compile(
    r"^\s*>?\s*I agree to the OpenMOO2 CLA-entity 1\.0 \(CLA-entity\.md\), entity: \S.*$", re.MULTILINE
)


def problem(author: str, body: str | None) -> str | None:
    """The error text for a PR description without the agreement line, or None."""
    if author.lower() == OWNER:
        return None
    text = (body or "").replace("\r\n", "\n")
    if INDIVIDUAL.search(text) or ENTITY.search(text):
        return None
    return (
        f"pull request by '{author}' has no agreement line in its description. Add the line "
        "'I agree to the OpenMOO2 CLA 1.0 (CLA.md)' (entities: 'I agree to the OpenMOO2 CLA-entity 1.0 "
        "(CLA-entity.md), entity: <name>'); see CONTRIBUTING.md"
    )


def main() -> int:
    path = os.environ.get("GITHUB_EVENT_PATH")
    if not path:
        print("ERROR: GITHUB_EVENT_PATH is not set (run this only on pull_request events)", file=sys.stderr)
        return 2
    with open(path, encoding="utf-8") as fh:
        event = json.load(fh)
    pr = event.get("pull_request")
    if not pr:
        print("not a pull_request event: nothing to check")
        return 0
    msg = problem(pr["user"]["login"], pr.get("body"))
    if msg:
        print(f"ERROR: {msg}", file=sys.stderr)
        return 1
    print("CLA line OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
