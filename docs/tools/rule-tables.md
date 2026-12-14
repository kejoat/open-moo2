# Rule tables: the format for modders (issue #85)

The numeric rules of the game (weights, shapes, limits) are plain text files in `data/rules/`, shipped with the game.
They hold **numbers only**, with our own names; no texts, pictures or code. Design and reasons:
[`../design/rule-tables.md`](../design/rule-tables.md), ADR [0006](../decisions/0006-rule-set-and-options.md).

## Where the files are

```
data/rules/classic-1.31/galaxy.rules     base set: the official 1.31 values (Classic mode uses only this)
data/rules/<overlay>/galaxy.rules        an overlay set: only the entries it changes (Modern options, mods)
```

A rule set is a folder; every `*.rules` file in it is read (sorted by name). Classic mode loads `classic-1.31` and
nothing else. Modern mode loads it and then the chosen overlay folders in order; a later overlay wins.

## File format

Text, one statement per line; `#` starts a comment; blank lines are ignored; numbers are 32-bit integers.

```
openmoo2-rules 1                  # first line: format version (1)
ruleset classic-1.31              # id of this set (base files)
extends classic-1.31              # overlay files: the set they change (checked)
value galaxy.planet_limit 250     # a single number
table galaxy.farms 1 5            # a table: name, rows, columns ...
  2 4 5 7 10                      # ... then exactly one line per row with exactly `columns` numbers
```

- Names: lower case letters, digits, `_`, `.`, `-`; our own names in the form `<area>.<name>` (never names of the
  original program). The comment above every table says what rows and columns mean.
- A name may be defined once per set. An **overlay** may only replace names that the base defines, with the same number
  of rows and columns (it replaces the whole table).
- Version differences between releases of the original (1.1, 1.30, 1.31, 1.40b, 1.50) are written as comments at the
  table and in `docs/re/rule-tables.md`; a differing version is an overlay set, the base file is never edited.

## Errors

The loader never guesses. Every problem is an error naming file, line and value, for example
`galaxy.rules:74: table 'galaxy.food' row 1 has 9 values, expected 10`, `galaxy.size_limits: the last limit must be 10`,
`rule table 'galaxy.zone' is missing`, `overlay changes 'x' which the base set does not define`. Values are also
range-checked (for example a climate weight column that sums to 0 would make a weighted pick find nothing).

## Galaxy tables (area `galaxy`)

All values of the galaxy generator ([`../re/galaxy-generator.md`](../re/galaxy-generator.md)): sizes and placement,
star class and orbit weights by galaxy age, body counts, body kinds, minerals, gravity, zones, climate weights,
special weights, monster chance by difficulty, and the geometric limits (lane radius, home distances, planet limit).
The draw order and the quirks stay in the code; changing a table changes the galaxy a seed produces, so a modified
rule set is "modified rules" (ADR 0006).

## For programmers

- `core/rule_file.hpp`: `RuleFile::parse`, `add_base`, `apply_overlay` (text in, no I/O).
- `sim/galaxy_rules.hpp`: `GalaxyRules::from_rule_file` (typed, validated); the simulation only ever sees this struct.
- `content/rule_set.hpp`: `load_rule_set`, `load_galaxy_rules(root, base, overlays)` read the folders.
- `sim/galaxy_generator.hpp`: `generate_galaxy(rules, inputs, settings)`; `inputs` (star names, label font, nebula
  pictures) come from the player's own data files via `content/galaxy_inputs.hpp`, never from the repo.

## Galaxy parity cases (local test data)

`original/tools/galaxygen_cases.py --install DIR --runs RECORDED_RUNS --out cases.txt` writes the results of the Python
model (equal to the original for the recorded new games) as a text file: `case <tag> seed .. size .. age .. players ..
difficulty ..`, `race ..` per player, optional `leaders ..`, `draws N`, then `nebula`, `star`, `planet` and `homes`
lines and `end`. The case file contains values derived from the player's data: keep it under `local/`, never commit it.
The test `tests/sim/galaxy_parity_test.cpp` runs with `OPENMOO2_GALAXY_CASES=<file>` and `MOO2_LBX_DIR=<data folder>`
(skipped otherwise) and compares draw count and every star and planet field, and runs on the owner's PC only.
