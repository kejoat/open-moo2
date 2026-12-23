# openmoo2-tool font

Shows the fonts of a font archive (`FONTS.LBX` or a language set, entry 0) of your own copy and renders text or glyph
sheets as PNG files. Implementation: `src/formats/font.*` and `src/cli/src/gfx_commands.cpp`; format:
[`../re/formats/lbx-fonts.md`](../re/formats/lbx-fonts.md). Conventions: [`README.md`](README.md).

**Copyright:** the rendered files are game data: never commit, publish or share them. The tool writes only into `--out`
(never the folder of the source file) and never modifies its input.

```
usage: openmoo2-tool [--json] font info FONTFILE
usage: openmoo2-tool [--json] font render FONTFILE --font N (--text TEXT | --sheet) --out DIR [--palette FONTFILE:N]
                     [--colours C1[,C2...]] [--style 0-5] [--outline C] [--force] [--dry-run]
```

- **info**: the six fonts with glyph height, horizontal and vertical spacing, number of glyphs (width > 0) and largest
  width, plus the 16 blend colours (percent, red, green, blue as 6-bit values) and the palette count.
- **render**: `--text` draws a string at the origin into `DIR/<NAME>_font<N>_text.png`; `--sheet` writes all 256 character
  codes in a 16 x 16 grid to `DIR/<NAME>_font<N>.png`. Transparent background. Every byte of `TEXT` is one character code
  (the control codes of the game are not interpreted). A glyph pixel holds a colour slot 0-7; `--colours` gives the eight
  slots as palette indices (a short list repeats its last value; default a ramp from 255 downwards), `--palette` the
  palette (default grey). `--style 1-5` adds the outline passes of the game ([`lbx-fonts.md`](../re/formats/lbx-fonts.md))
  drawn in palette index `--outline` (default 0) under the text. Existing files are an error unless `--force`.

Examples:

```
openmoo2-tool font info FONTS.LBX
openmoo2-tool font render FONTS.LBX --font 2 --text "Hello" --out out/font --style 1 --palette FONTS.LBX:9 --colours 120,124
openmoo2-tool font render FONTS.LBX --font 1 --sheet --out out/font
```

Exit codes: 0 ok; 1 missing file, not a font archive (`no-fonts`, `bad-font`), palette of `--palette` out of range (`bad-index`), output exists or in the source folder; 2 invalid command
line (missing `--font`, both or neither of `--text`/`--sheet`, `--font` > 5, `--style` > 5, bad `--colours`).
JSON of `info`: `{"file", "palettes", "fonts": [{"index", "height", "horizontal_spacing", "vertical_spacing",
"glyphs", "max_width"}], "blend_colours": [{"percent", "r", "g", "b"}]}`; of `render` as in [`palette.md`](palette.md).

Library: `parse_font_file()`, `decode_glyph()`, `render_text()`, `render_styled()`, `style_passes()` in
`openmoo2/formats/font.hpp`.
