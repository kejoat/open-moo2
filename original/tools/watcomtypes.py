#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Convert the type and routine records of watcomdbg.py (--json) into a plain text file for Ghidra (own code, stdlib).

Usage (`py -3 -I original/tools/watcomtypes.py EXE_OR_JSON OUT`):
    EXE_OR_JSON  an EXE with Watcom debug info (parsed with watcomdbg.py) or a saved `watcomdbg.py --json` file
    OUT          the export read by original/tools/ghidra/ApplyWatcomPrototypes.java; the names come from the game, so
                 OUT must lie under the git-ignored local/ folder (or outside a checkout)

Export format, one record per line, fields separated by TAB:
    S name size [offset type fieldname]...    struct (type = descriptor, see below)
    F address retloc rettype [reg type]...    routine with register parameters (retloc empty = returns nothing)
Type descriptors: i1 u1 i2 u2 i4 u4 f4 v (void), p(T) pointer, s:NAME struct, aN(T) array of N, ? unknown.
Only routines whose parameters all sit in single registers are exported. Exit codes: 0 ok, 2 usage/IO error.
"""
from __future__ import annotations

import json
import subprocess
import sys
from pathlib import Path

SCALARS = {0: "i1", 1: "i2", 3: "i4", 16: "u1", 17: "u2", 19: "u4", 35: "f4", 48: "v"}
REGS = {"EAX", "EDX", "EBX", "ECX", "AX", "DX", "BX", "CX", "AL", "DL", "BL", "CL"}


class Types:
    """Resolve per-module type indices to descriptors; struct tags give the struct names."""

    def __init__(self, records: list[dict]):
        """Type records of one program, looked up by module and index."""
        self.by = {(r["module"], r["index"]): r for r in records}
        self.struct_names: dict[tuple[int, int], str] = {}
        for r in records:  # scope 1 = struct tag, 2 = union tag; scope 0 = plain typedef (used only if untagged)
            if r["kind"] == "name" and r["values"]["scope"] in (1, 2) and r["name"]:
                self.struct_names[(r["module"], r["values"]["type"])] = r["name"]
        for r in records:
            if r["kind"] == "name" and r["values"]["scope"] == 0:
                k = (r["module"], r["values"]["type"])
                t = self.by.get(k)
                if t and t["kind"] == "struct" and k not in self.struct_names:
                    self.struct_names[k] = r["name"]

    def desc(self, module: int, idx: int, depth: int = 0) -> str:
        """Short text form of a type for the Ghidra script."""
        r = self.by.get((module, idx))
        if r is None or depth > 12:
            return "?"
        k = r["kind"]
        if k == "scalar":
            return SCALARS.get(r["values"]["scalar"], "?")
        if k == "name":
            return self.desc(module, r["values"]["type"], depth + 1)
        if k == "struct":
            n = self.struct_names.get((module, idx))
            return f"s:{n}" if n else "?"
        if k.startswith("ptr_near"):
            return f"p({self.desc(module, r['values']['base'], depth + 1)})"
        if k.startswith("array_"):
            return f"a{r['values']['high'] + 1}({self.desc(module, r['values']['base'], depth + 1)})"
        if k == "enum":
            return SCALARS.get(r["values"].get("scalar", 3), "i4")
        return "?"

    def structs(self) -> list[list[str]]:
        """One row block per struct with its fields."""
        out, seen = [], {}
        for (m, i), name in sorted(self.struct_names.items()):
            r = self.by.get((m, i))
            if not r or r["kind"] != "struct":
                continue
            fields = []
            for f in sorted(r["members"], key=lambda f: f["offset"]):
                fields += [str(f["offset"]), self.desc(m, f["type"]), f["name"]]
            row = ["S", name, str(r["values"]["size"])] + fields
            if name in seen and seen[name] != row[2:]:
                row[1] = f"{name}_m{m}"  # same tag, different layout in another module
            elif name in seen:
                continue
            seen.setdefault(name, row[2:])
            out.append(row)
        return out


def routines(info: dict, types: Types) -> list[list[str]]:
    """One row per routine with return type and register parameters."""
    out = []
    for r in info["routines"]:
        proc = types.by.get((r["module"], r["type_index"]))
        regs = r["params"]
        if not proc or not proc["kind"].startswith("proc") or not all(p in REGS for p in regs):
            continue
        pt = proc["values"]["params"]
        if len(pt) != len(regs):
            continue
        row = ["F", str(r["address"]), r["return_loc"] if r["return_loc"] in REGS else "",
               types.desc(r["module"], proc["values"]["return"])]
        for reg, t in zip(regs, pt):
            row += [reg, types.desc(r["module"], t)]
        out.append(row)
    return out


def export(data: dict) -> list[list[str]]:
    """Structs, then routines."""
    sec = data["sections"][0]
    types = Types(sec["types"])
    return types.structs() + routines(sec, types)


def main(argv: list[str]) -> int:
    if len(argv) != 2:
        print(__doc__, file=sys.stderr)
        return 2
    src, dst = Path(argv[0]), Path(argv[1]).resolve()
    parts = dst.parts
    if ".claude" in parts and "worktrees" in parts and "local" not in parts[parts.index("worktrees") + 2:]:
        print(f"error: {dst} would be inside a git checkout outside local/ (the names come from the game)", file=sys.stderr)
        return 2
    try:
        if src.suffix.lower() == ".json":
            data = json.loads(src.read_text(encoding="utf-8"))
        else:
            tool = Path(__file__).with_name("watcomdbg.py")
            data = json.loads(subprocess.run([sys.executable, "-I", str(tool), str(src), "--json"], check=True,
                                             capture_output=True, text=True).stdout)
        rows = export(data)
        dst.parent.mkdir(parents=True, exist_ok=True)
        dst.write_text("\n".join("\t".join(r) for r in rows) + "\n", encoding="utf-8")
    except (OSError, subprocess.CalledProcessError, KeyError, ValueError) as e:
        print(f"error: {src}: {e}", file=sys.stderr)
        return 2
    n_s = sum(1 for r in rows if r[0] == "S")
    print(f"{n_s} structs, {len(rows) - n_s} routines -> {dst}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
