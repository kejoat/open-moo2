# openmoo2-tool palette

Writes the palettes and mouse cursors of a font archive (`FONTS.LBX` or a language set) of your own copy as PNG files.
Implementation: `src/formats/palette_entry.*` and `src/cli/src/gfx_commands.cpp`; format:
[`../re/formats/lbx-palettes.md`](../re/formats/lbx-palettes.md). Conventions: [`README.md`](README.md).

**Copyright:** the exported files are game data: never commit, publish or share them. The tool writes only into
`--out` (never the folder of the source file) and never modifies its input.

```
usage: openmoo2-tool [--json] palette export FONTFILE --out DIR [--palette N] [--force] [--dry-run]
```

- **export**: palette `n` is archive entry `n + 1` (entry 0 holds the fonts). For every palette (or only `--palette N`)
  two files: `DIR/<NAME>_palette<NN>.png`, 16 x 16 colours as cells of 8 x 8 pixels (colour index = row * 16 + column),
  and `DIR/<NAME>_cursors<NN>.png`, the 20 mouse cursors of 24 x 24 pixels side by side on a transparent background.
  Existing files are an error (`output-exists`) unless `--force`; `--dry-run` writes nothing.

Examples:

```
openmoo2-tool palette export FONTS.LBX --out out/palettes
openmoo2-tool --json palette export FONTS.LBX --palette 5 --out out/palettes
```

Exit codes: 0 ok; 1 the file is missing, not an LBX or no palette archive (`no-palettes`, `bad-palette-entry`), `--palette` out of range
(`bad-index`), output exists, output folder is the source folder; 2 invalid command line. JSON: `{"file", "what",
"out", "dry_run", "files": [{"path", "size"}], "bytes", "game_data": true}`.

To colour a picture with one of these palettes use `image export --palette FONTFILE:N` ([`image.md`](image.md)).
Library: `parse_palette_entry()`, `compose_palette()`, `to_palette()` in `openmoo2/formats/palette_entry.hpp`.
