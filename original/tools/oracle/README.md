# Routine oracle (M1, #46)

Runs single routines of the original 1.31 `ORION2.EXE` (32-bit LE, Watcom register convention) in the Unicorn CPU
emulator with chosen inputs, so that our ports can be compared with the original's results. The EXE is only read; it
is never copied or written, and no game bytes leave the process (results are numbers). Local RE tool, never shipped.

Setup (once; third-party: Unicorn 2.1.4 from PyPI, verified wheel hash; everything inside the repo folder):

    $env:UV_CACHE_DIR = "$PWD\local\cache\uv"
    uv venv local\tools\oracle-venv
    uv pip install --python local\tools\oracle-venv\Scripts\python.exe --require-hashes -r original\tools\oracle\requirements.txt

Run the first check (`rnd` against `moo2rng.py` and the C++ vectors; exit 0 = all match):

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_rnd.py [--exe PATH] [-n 20000] [--seed 1]

The EXE defaults to `original/install/1.31-en/ORION2.EXE` of this checkout or a parent checkout (worktrees).

## Parts

- `le.py`: own LE reader (pure Python). Objects at their linear addresses from the EXE's own object table
  (code 0x10000, data 0x170000), page stream cut per object, bss zero filled, all 51,363 fixups applied (source types
  32-bit offset, 16-bit offset, self-relative; selector fixups need nothing in a flat model).
- `emu.py`: `Oracle`. Flat 32-bit Unicorn, objects mapped, a 64 KB stack, a sentinel return address.

      o = Oracle.from_exe(exe)           # or Oracle() + o.map(base, bytes) for hand-assembled code
      o.w32(0x1B1E34, state)             # poke data (linear addresses = Ghidra addresses)
      r = o.call(0x1247A0, eax=100)      # eax, edx, ebx, ecx = Watcom register args; stack=(w1, w2, ...) for the rest
      r.eax, r.edx, ..., o.r32(addr), o.read(addr, n)

      buf = o.alloc(12 * 0x139)          # zeroed heap block (guard page after it) for tables behind pointers
      o.replace(0x2885A, lambda o, regs: 5, ret_pop=0)   # a callee answers from Python instead of running
      ebp = o.run(0x40410, 0x40648)                       # run the middle of a routine; locals at ebp + k

  Memory persists between calls (set up what the routine reads, read back what it writes); registers are reset on
  every call. A divide error, any interrupt, an access outside the mapped objects or no return within `max_insn`
  instructions raises `OracleError` with the address. The code is fully mapped, so routines may call others; calls
  to hardware, DOS or the video are not emulated: pick pure computation routines.
- `check_rnd.py`: the template for a routine check (below).
- `save_state.py`: `SaveState(o, save)` puts a 1.31 save into the emulated memory the way the original's load
  routine does (tables on a heap with gap pages, pointer and count globals, the globals after the ship table incl. the
  event table, the settings bytes the load copies, the economy-relevant load fix-ups); `load(save)` reloads. The offsets are in
  `../save_layout.py`: `save_offset(address)` gives the place of a global in a save (or fails when no save holds it). The recorders and case writers take them from there (#1026).
- `check_economy.py`: the colony economy (#68) against `../economy.py`. Per save and per random variation it runs the
  original (`--stage colony`: per-colony step; `growth`: + food shipping, growth, specialty; `all`: the whole colony
  pass; `officer`: hire cost, upkeep and famous-hero bonus of every (player, leader) pair; `apply`: the turn
  application of every colony (pop growth, integration, ground forces, empty colonies) with a random generator state;
  `production`: the same including production, with the effect routines stubbed) and the model on the same input and
  compares every byte of the colony and player tables (and the generator state); `--control` changes model constants to
  prove the check can fail. Example:
      local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_economy.py SAVE.GAM --cases 2000 --stage all
- `check_combat.py` (#71, #82): 27 checks of the combat model `original/tools/combat.py` against about 60 combat
  routines (`--only NAME[,NAME]`, `-n COUNT`); results in `docs/re/combat.md`. `Oracle.run(start, until)` runs the middle
  of a routine on a fresh frame (used for the auto-resolve round loop), and `replace` stand-ins may return a dict of
  registers (`{"ecx": v}`) for callees that answer in more than EAX.
- `check_ground.py` (#105): 6 checks of the ground fight and boarding model `original/tools/ground.py` and the boarding / raid methods
  of `combat.py` (`troops`, `setup`, `round`, `board`, `capture`, `raid`; `--only NAME[,NAME]`, `-n COUNT`, `--control` plants a model error
  and must exit 1); texts, sounds and the ship hand-over / destruction calls are stand-ins; results in `docs/re/combat.md` section 7c.
- `check_stacks.py` (#105 part 4b): 5 checks of the stack routines of `combat.py` (`launch`, `move`, `retarget`, `kill`, `coords`; the
  300-record stack table is mapped in full; `--only`, `-n`, `--control`); results in `docs/re/combat.md` section 7e.
- `check_strategic.py` (#105 part 4b): the whole auto-resolve routine 0x40148 against `Battle.strategic_combat` (the round loop and the volley routines
  and the defender's minefield 0x3868f run for real, #808; every other call outside them is a logged stand-in); results in `docs/re/combat.md` section 7f.
- `check_sphere.py` (#105 part 4b): the spherical weapon effect 0xade18 with effects off and a stand-in picture header (`Oracle.uc.mem_map` below the stack
  gives the routine its frame); results in `docs/re/combat.md` section 7d.
- `check_diplomacy.py` (#90): 31 checks of the diplomacy model `original/tools/diplomacy.py` (relation events, treaty changes,
  per-turn steps, answer score, value helpers; `--only NAME[,NAME]`, `-n COUNT`, `--control`); callees into the galaxy, officer and
  notice code are replaced by `Oracle.replace` stand-ins that the model shares; results in `docs/re/diplomacy.md`.
- `check_espionage.py` (#102): 18 checks of the espionage model `original/tools/espionage.py` (spy strength, accessors, skills, framed pick, steal,
  sabotage, contest, leader hunt, AI plan, lost contacts, whole turn step; `--only NAME[,NAME]`, `-n COUNT`, `--control`); tech gain, building
  destruction, messages and news are recorded by stand-ins and compared as effect lists; results in `docs/re/espionage.md`.
- `check_newgame.py` (#145): 3 checks of the new-game model `original/tools/newgame_sim.py` (`skills` = the leader skill roll 0x93eb2,
  `custom` = the race customisation of the hard levels 0x150fb, `ship` = a new ship's record 0xaf7b4 with ship naming off; `--only NAME[,NAME]`,
  `-n COUNT`, `--control` plants a model error and must fail); the recorded new games are compared by the data-gated test and
  `docs/re/new-game-sim.md`.
- `check_leaders.py` (#112): 26 checks of the leader model `original/tools/leaders.py` (offer chance / pick / roll, experience, release, timers, hire, gift
  technologies, cost, assignment, rescue, AI offers 0xD7442..0xD762E, new-game offers; `--only NAME[,NAME]`, `-n COUNT`, `--control`); colony
  recalculation and technology gain are recorded by stand-ins and compared as effect lists; results in `docs/re/leaders.md`.

- `colony_handover_ref.py` (#207): runs the council's colony hand-over (0xE481F) and colony destruction (0xDCDAC) for real on saves with a few varied colony bytes and writes `.GAM` / `.after.GAM` / `.case` files; the data-gated test `tests/sim/colony_handover_played_test.cpp` (`OPENMOO2_HANDOVER_CASES`) compares the C++ bodies (`apply_colony_hand_over`, `apply_colony_destruction`) table by table, draws and random state (168 of 168 cases equal, 2026-12-18).

## Adding a routine check

1. Find the routine in `docs/re/labels.csv` (address, registers in/out, globals it touches) and write down which
   globals it reads and writes; a routine that calls the stack check is fine (the check passes with the fresh stack).
2. Copy `check_rnd.py`: poke the inputs (globals and arguments), `call` it, compare result and written globals with
   the port's (Python reference or a C++ vector file generated from it). Feed edge values and random values with a
   fixed seed; print counts of compared and mismatching cases; exit 1 on any mismatch.
3. Anything surprising the oracle shows (faults, extra state touched) is a finding: document it in `docs/re/` and the
   moo2 skill the same session (see `docs/re/rng.md`: `rnd(0)` faults).
4. Unit tests with synthetic code only: `original/tools/tests/test_oracle.py` (skip without the venv or the EXE).
- `check_ship_design.py` (#131): 27 checks of the ship design model `original/tools/ship_design.py` (miniaturization, weapon cost / space, the template routines, cost of a record, initial template and store, strategic designs, equipment refresh, structure points, the AI class choice; `--only NAME[,NAME]`, `-n COUNT`, `--seed`, `--control` plants model errors and must exit 1); results in `docs/re/ship-design.md`.
- `check_ship_design_ai.py` (#131): 18 checks of the AI's design routines `original/tools/ship_design_ai.py` (wish lists, fighters, bombs, missiles, beams, the whole design routine, modifier masks, the design screen's two preview routines, the late-game refit of waiting ships, refit price, the per-technology refresh of an AI empire; `--only`, `-n`, `--seed`, `--control`). The two routines that fetch names from the text archives are replaced by stubs. The technology type bytes (assigned by the game at start, zero in the file) are poked by `check_ship_design.py`'s setup. Live counterpart: `original/tools/turncmp/design_live.py`.
- `check_ai_planner.py` (#127): four stages `--only planner,refit,surrender,worth` (`-n`, `--seed`, `--control table|cost|record`): the whole AI empire building planner 0xD10EE against `ai_planner.py` (random variations of saves plus random data pass, needs and strength tables; stand-ins only for the screen update, the best colonisable planet, the hull class 5 design and the two recalculations; colony, ship and player tables, needs table, ship count, recorded calls, every weight array drawn and the generator state compared), the design refresh and ship upgrade cheat (`ai_planner.upgrade_cheat` is a thin wrapper over the one model `ship_design_ai.ai_ship_upgrade_cheat`) with random refit lists, the surrender test and hand-over on random star tables, and the neighbourhood planet worth. Live counterpart: `original/tools/turncmp/planner_live.py` (stops the running original inside the call; `run ID SAVE OUT [--poke SEED]`, `compare OUT`).
- `check_turn_roles.py` (#172): 6 checks of small turn routines against a model in the script (message space per empire, step 18's clearing, the
  memory pool mark, the messages of running events, the stranded-leader pass, the council speech pick; `-n`, `--seed`, `--control`).
- `check_event_owner.py` (#2125): whose event a comet, a plague or a boom is after its colony has changed hands: the change of owner and the event step run on the game of a save (`-n`, `--seed`).
- `audience_ref.py` (#1038): what a person does in an audience, the answers to an empire that asks and the audience of two people (`--people`), run with the original's routines on
  changed saves; writes case files for `tests/sim/commands_diplomacy_parity_test.cpp`. `--no-war --only break` makes the cases of #1067.
- `turn_steps_ref.py` (#192, #210, #172): not a check but the recorder of whole turns for `tests/sim/turn_steps_test.cpp`; `--vary N --change WHAT`
  changes every save at random so that rare steps have something to do (`roles`, `talks`, `spies`, `falls`, `bases`, `small`, `invaders`). Steps 3 and 46 run
  under the conditions of the turn routine (`step_runs`), and the question whom to attack is `battle_search_ref.battle_question`, the one stand-in for all tools: the human asked is
  from then on the one at the computer (#1025; `tests/test_turn_steps_ref.py` checks both against the original's code).
- `repeat_queue_ref.py` (#2282): what a repeat marker does behind a building (11, 44, 48, ...): whole turns on prepared saves with the real "add building" and the real "can build", the answer
  and the building's byte printed; its files feed `tests/sim/turn_steps_test.cpp`, `--control` is the counter-check.
- `tactical_frames.py` (#252): not a check but the recorder of animation frames: runs a flight, a turn or a shot of a played battle from a memory dump with the drawing code on, and keeps every picture
  as PNG with its waits and sounds (help in the script). The printed `anim` line is a case of `tests/ui/tactical_anim_test.cpp`, see [`docs/re/tactical-animations.md`](../../../docs/re/tactical-animations.md).
