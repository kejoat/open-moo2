# Tactical battle state (text form)

A whole tactical battle as a text file (issue #187): what the C++ port of the battle (`sim/tactical.hpp`,
[`../re/tactical-ai.md`](../re/tactical-ai.md)) plays from, so a captured battle, the parity tests and later the tactical
screen (`--tactical FILE` with AUTO) load the same thing. `openmoo2::sim::parse_tactical_state(text)` reads it (errors
name the line), `format_tactical_state(state, pictures)` writes it, `compare_tactical_states(a, b)` names the first
difference. Pure text in and out: the caller reads or writes the file.

A state holds the player's game data (the ship, player and leader records of a battle, the sizes of the explosion
pictures): keep such files under `local/`, never commit them. The committed unit cases use invented values only.

## Lines

```
openmoo2-tactical 1                 first line (format version 1)
# comment                           ignored, like empty lines
value <name> <integer>              a global of the battle (list below); "value rng <u32>" = the random state
array <name> <v0> <v1> ...          an array with exactly its number of values (decimal)
table <name> <record size> <count>  a record table; its records start as zeros
record <index> <hex>                one record of the table above (2 hex digits per byte); zero records are left out
effect <kind> <width> <frames>      explosion picture of kind 0..4 (the player's graphics: blast radius = width / 2)
option <id>                         only for `--tactical`: this switch of the rules window is on in the battle (none without such lines)
```

Anything not given keeps its default: values 0 (`fleet_aim` and `moving` -1), the grid -1 (empty), ordnance 100,
tables zero. `count` must not exceed the records of `table ships`.

**Values** (the original's words, own names): `count`, `colony` (-1 none), `attacker`, `defender`, `nebula`,
`num_stars`, `ship_damage_mode`, `ground_level`, `round`, `current` (the ship whose turn it is), `turn_ptr`, `fleet_aim`,
`view_x`, `view_y` (top-left cell of the view), `initiative` (ship initiative option), `effects`
(1 = combat effects drawn, the played game), `fast_forward`, `network`, `super_fast`, `grid_ships`, `ai_retreat`,
`n_players`, `auto_attacker`, `auto_defender`, `side_auto`, `computer_off`, `impact_test`, and the working words of the
move, fire and boarding routines (`move_c2`, `step_word`, `saved_cc`, `scan`, `boarding`, `taken`, `fire_word`,
`moving`, `moved_word`, `refresh`, `order_snap`, `fired`, `stardate`, `bio_hit`, `bio_flag`, `bio_count`, `bomb_flag`).

**Arrays:** `grid` (81 x 68 words, index x * 68 + y: -1 free, a ship slot, 2000 a legal move), `turn_list` (210 words:
ship slots, -1, -10 = the end), `side_mode` (15 bytes, per side 0..3 or 255 = retreat), `end_flags` (15),
`ordnance` (16, damage percent per side), `fighter_bomb`, `fighter_beam` (9 each; a battle of a game with 13 empires
writes 20, 20, 32 and 14 values), `layer` (6 screen layer offsets that
the view moves; kept only so states compare exactly).

**Tables** (the original's record layouts, combat.hpp): `ships` (0x139 bytes, slot 0 = the planet slot), `stacks`
(0x1a, 300), `players` (0xea9, 8), `leaders` (0x3b, 67), `campaign_ships` (0x81, 500), `colonies` (0x169, 250),
`planets` (0x11, 360).

## On the tactical screen

`openmoo2 --tactical FILE` opens a state (or a test case below) on the tactical screen. The ships of a human side (player byte
+0x28 = 0x64) wait for orders given by mouse and keys ([`../re/tactical-combat-screen.md`](../re/tactical-combat-screen.md)), the
others are played by the C++ port; AUTO hands the human side to it too (one round every 10 ticks). A test case with
`expect rounds` starts with the AUTO button. `--tactical-dump PATH` writes the state when the battle has ended (this
format plus `expect result` / `expect rounds`); a test case is compared with the original's end state and the outcome is
logged (`tactical AUTO battle: end state equal to the original's`, or a warning naming the first difference). Headless:

```
openmoo2 --headless --mute --data DIR --tactical case.case --input-script auto.txt --frames 1200 --tactical-dump end.txt --log info
```

with `auto.txt` = `at 5 click 300 373` (docs/tools/input-script.md).

## Making states and test cases

`original/tools/tactical_cases.py DUMPDIR OUTDIR [--variants N --seed S] [--mutate]` writes cases from a capture
(`tactical_capture.py`): the start state, `expect result R`, `expect rounds N`, a line `=== end` and the end state of the
same battle played by the original's own code (`oracle/tactical_ref.py`). `tests/sim/tactical_played_test.cpp` plays
every `*.case` of the folder named by `OPENMOO2_TACTICAL_BATTLES` and compares the end (skipped without it).
`OPENMOO2_TACTICAL_DRAWS=FILE` makes it write the random draws of the last battle, to find the first one that differs from the oracle's.

`original/tools/oracle/fighter_draws_ref.py DUMPDIR COUNT OUT.txt [--seed S]` lets the original's routine play made-up fighter attacks and
writes how many random draws each leaves behind; `tests/sim/tactical_fighters_test.cpp` compares the file named by `OPENMOO2_FIGHTER_DRAWS`.

## Battles with a human side

`original/tools/tactical_order_cases.py DUMPDIR OUTDIR [--variants N --seed S] [--mutate] [--human attacker|defender]
[--rounds R] [--stop K] [--initiative] [--setup CASE...]` lets the original's own code play a captured battle with a human side whose input poll gets random orders
(needs the oracle's Python environment). `--initiative` switches the ship initiative option on; `--setup` plays the set-ups of
`tactical_setup_ref.py` cases in the memory of the dump instead of its own battle. A case (`*.ocase`) is the start state, `expect result`, `expect rounds` (-1: the case stops
before the next order), one line per order and, after `=== end`, the end state:

```
order <rng> <ships> <stacks> <grid> <current> <turn_ptr> ok|refused <order>
```

with the random state (hex), FNV-1a 32 sums of the ship records, the 300 stack records and the move grid, the current ship and the
turn pointer as they were before the order. Orders: `done`, `wait`, `move X Y`, `turn X Y`, `fire SHIP`, `fire-stack STACK`,
`select SHIP`, `weapon SLOT`, `retreat`, `auto`, `end-turn`, `scan-mode`, `board-mode`, `raid SHIP MARINES`, `capture SHIP MARINES`,
`release SHIP`, `self-destruct`, `ignore-impact`, `look X Y`, `scroll DX DY` (`sim::parse_tactical_order`). The test
`tests/sim/tactical_order_test.cpp` replays every case of the folder named by `OPENMOO2_TACTICAL_ORDERS`. The cases hold game data: keep
them under `local/`.
