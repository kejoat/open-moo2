# tactical_setup_ref.py: the original's combat routine in the routine oracle

`original/tools/oracle/tactical_setup_ref.py` runs the original's whole tactical combat routine (0x47939: set-up, round
loop with AUTO for both sides, end of combat) on a save in the Unicorn routine oracle and writes test cases for the C++
port of the set-up and the end ([`../re/tactical-ai.md`](../re/tactical-ai.md) section 13, issue #187).

```
local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\tactical_setup_ref.py OUTDIR SAVE.GAM [...]
    [--fights N] [--seed S] [--viewer attacker|defender|other|random] [--max-insn N] [--bombs] [--spheres]
    [--home] [--monsters] [--initiative] [--devices] [--colony-real]
```

Per save it makes `--fights` battles: ships of a random empire moved into orbit at a random colony of another empire
(or at a star with ships of another side), war between the two, the colony's defence buildings toggled at random, the
viewer (current player) and the option bytes of the game settings chosen at random. `--bombs` gives the attackers bombs
and biological weapons, `--spheres` gives the ships of both sides a sphere weapon and missiles, torpedoes or fighters,
`--home` sends an empire's large
ships to the extra star (number = star count, side 8) with random counters of its defenders and a random difficulty,
`--monsters` puts one to three monsters of sides 10 to 14 (guards or roaming, the original's own designs) at a star
with ships of an empire, `--initiative` switches the ship initiative option on, `--devices` gives ships cloaks, extra
turns and special weapons,
`--colony-real` runs the removal of a colony's building as original code instead of a logged stand-in. Set `MOO2_REPO_ROOT` in a worktree so
the installed game (`original/install`) is found: the LBX loader hands out the player's own entries (some rules read
picture headers).

Per case `OUTDIR/NAME.GAM` (the save the battle starts from), `OUTDIR/NAME.after.GAM` (the tables after the routine) and
`OUTDIR/NAME.case`: `fight ATTACKER DEFENDER STAR COLONY AI_RETREAT`, `fa`/`fd` (count and campaign ships), `viewer`,
`settings` (speed, legal boxes, missile warning, shields, grid, initiative), `seed`, `end_rng`, `result` (`none` when the
battle did not end within `--max-insn` instructions: then only the set-up counts and there is no after-save), `rounds`,
`shortcut` (decided without the screen), `round_rng N STATE` per round, `call ...` for the logged stand-ins, then
`=== setup` and the battle state at the loop head and `=== end` and the state at the loop end, both in the text form of
[`tactical-state.md`](tactical-state.md).

The routine runs as original code; only the screen (pictures, palettes, music, fades, the mouse, films, message boxes,
frame updates and timers) is replaced by `mov eax, value; ret` patched over the routines in the emulator's memory (a
code hook per routine would slow every instruction down), plus logged stand-ins for the routines the C++ port leaves to
hooks (colony destruction, a lost defence building, the monster update); the screen rebuild (0x2c601) runs as original code, because it
fills the move grid again; the routines that count
side 8's lost ships run and are logged. The ship picture
pointer (record +0xC6) stays 0 and the planet slot's name empty.

`tests/sim/tactical_setup_played_test.cpp` compares the C++ turn entry `run_tactical_battle` with the cases
(`OPENMOO2_TACTICAL_SETUP_CASES=DIR`; `OPENMOO2_TACTICAL_SETUP_DUMP=DIR` writes both states of a differing set-up as
text, `OPENMOO2_TACTICAL_SETUP_ONLY=PART` runs only the matching case names, `OPENMOO2_TACTICAL_SETUP_PLAY_ALL=1` also
plays the battles the original did not end). The cases hold the player's game data: keep them under `local/`.
