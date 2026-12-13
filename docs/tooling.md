# Tooling for reverse engineering

Same toolchain as the a4 project (`C:\Repository\game-a4networks\docs\tooling.md` has the full write-up, security
review and measured numbers). Everything is installed **inside the repo** in the git-ignored `local/` by
[`scripts/setup-re-tools.ps1`](../scripts/setup-re-tools.ps1) (idempotent, SHA-256 pinned, no admin rights, no
PATH/JAVA_HOME changes, nothing in AppData):

```powershell
powershell -ExecutionPolicy Bypass -File scripts\setup-re-tools.ps1 -Verbose
```

Requires `uv` and Windows 10+ (`tar.exe`). Not installed yet (2026-12-13).

| Tool | Version | Location |
|---|---|---|
| Eclipse Temurin JDK | 21.0.13.1+2 | `local/tools/jdk` |
| Ghidra | 12.1.4 | `local/tools/ghidra` (settings/cache in `local/ghidra/`) |
| GhidraMCP (plugin + MCP server) | 2.0 | `local/tools/ghidra/Ghidra/Extensions/GhidraMCP`, `local/tools/ghidramcp` (venv) |
| Python | 3.13 | `local/tools/python` (headless GhidraMCP needs <= 3.13) |
| DOSBox Staging | system-wide | `%LOCALAPPDATA%\Programs\DOSBox Staging` (REST API for memory access) |

## Open points for this game

- **Executable format** (*hypothesis*): MOO2's main EXE is expected to be 32-bit protected mode (MZ stub + LE,
  Watcom, DOS/4GW). Ghidra's default loaders handle MZ/NE/PE, not LE/LX: check first, then choose an LE/LX loader
  extension. Third-party extensions need the owner's approval and a security check before installation (CLAUDE.md).
  The extension must match the Ghidra version.
- **MCP server:** add a `.mcp.json` (git-ignored) with the `ghidra` server once the EXE path is known; model: a4's
  `.mcp.json` (headless, `--binary original/install/<EXE>.orig`, `--project local/ghidra/projects/moo2`).
- **Parallel agents:** a Ghidra project opens only once; give parallel agents a text export under `local/` (a4:
  `original/tools/ghidra/export.py`), never the live MCP server.
- **Clean room:** decompiler output, exports and Ghidra projects contain game code: `local/` only, never committed.
  Public: addresses, own names (`docs/re/labels.csv`), layouts, formulas in own words.
- **Headless DOSBox in WSL + Xvfb** and **Windows Sandbox** runners: to be written for this game, modelled on a4's
  `original/tools/headless/` and `original/tools/sandbox/` (method: skill `dos-game-re`,
  `references/dosbox-automation.md`). Muted and invisible by default.

## Own tools for the original

| Tool | Purpose | Run |
|---|---|---|
| [`original/tools/lbx.py`](../original/tools/lbx.py) | LBX archive reader/writer (Python 3 stdlib): `list`, `survey` (entry-type guess per file), `roundtrip` (parse, rewrite, byte-compare), `extract` (only into a git-ignored `local/` folder), `--verbose`. Video LBX (Smacker) are identified, not parsed. Format: [`docs/re/formats/lbx.md`](re/formats/lbx.md) | `py -3 -I original/tools/lbx.py roundtrip <dir>` |
| [`original/tools/tests/test_lbx.py`](../original/tools/tests/test_lbx.py) | unit tests with synthetic archives only (no game data); optional real-data round-trip via env `MOO2_LBX_DIR` | `py -3 -I -m unittest discover original/tools/tests` |
