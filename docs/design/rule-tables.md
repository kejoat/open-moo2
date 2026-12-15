# Rule tables: file format, location and how the modes pick values (issue #85)

Status 2026-12-15, design note for ADR [0006](../decisions/0006-rule-set-and-options.md). Modder reference for the
format: [`../tools/rule-tables.md`](../tools/rule-tables.md).

## Decisions

- **Plain text, one file per area**, own format (`openmoo2-rules 1`), readable and diffable, no library, no code
  execution. Numbers only (ADR 0006: no texts, graphics or code). Why not JSON/TOML: tables are matrices of integers;
  a line per row stays readable, and the parser stays 150 lines with exact error positions (file, line, name).
- **Where:** `data/rules/<ruleset>/<area>.rules` in the repository, shipped next to the program. First area:
  `galaxy` (generator). One folder per rule set: `classic-1.31` is the base (the official 1.31 values, the only set
  Classic mode loads); Modern options are **overlay folders** (`data/rules/opt-<name>/`, later issues) that hold only
  the entries they change.
- **Names:** `<area>.<name>` in lower case with underscores, our own names (never original routine or table names),
  documented in the file. A table has a fixed shape (rows x columns); values are 32-bit signed integers.
- **Versions:** the base set is always the 1.31 value. Differences of other versions (1.1/1.30/1.40b/1.50) are
  written as comments next to the table and in `docs/re/rule-tables.md`; a version that differs becomes an overlay
  set, never an edit of the base. Format version `1` in the header; a loader refuses newer versions with a clear
  error and ignores nothing silently (unknown or missing names, wrong shapes, out-of-range values are errors that name
  file, line and value).
- **Classic vs Modern:** `RuleSet::load(base)` = Classic (exactly the base files, hash-checked in the vanilla
  guarantee test later). Modern = base + the enabled overlays in a fixed order (later wins); an overlay may only
  replace existing names with the same shape. The simulation receives one resolved, immutable `GalaxyRules` (typed
  struct, no string lookups in the hot path) built from the merged file, so options cannot be reached from rule code
  except through a value.
- **Layers:** parser and merge in `core` (`core/rule_file.hpp`, pure text in, no I/O); typed rule structs in `sim`
  (`sim/galaxy_rules.hpp`, built from a parsed file, validated); finding and reading the files in `content`
  (`content/rule_set.hpp`). The simulation never reads files.
- **Not in the tables:** algorithm structure (draw order, loops, quirks) stays code; a number goes into a table when a
  mod or a fan-patch option could plausibly change it. The galaxy tables hold all weights, shapes, sizes and the limits
  the generator uses.

## Open for later issues

Overlay sets for the fan-patch options (`fix.*`/`opt.*`), the rule-set hash for the vanilla guarantee test, the install rule that ships `data/rules`
next to the packaged program (the program already looks there, see `docs/tools/rule-tables.md`), and the other areas
(ships, planets, research). The `economy` area (#96) holds the per-index numbers; which building gives which bonus stays code.
