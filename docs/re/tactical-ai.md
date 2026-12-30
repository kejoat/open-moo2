# The tactical battle with AUTO: turn loop and computer player (issue #187)

Status 2026-12-17. How the 1.31 original plays a battle on the tactical screen when both sides are run by the computer
(the AUTO button, or a computer empire), in own words with own names ([`labels.csv`](labels.csv), `tactical_*`). The
rules of a single shot, damage, shields, stacks and the auto-resolve are in [`combat.md`](combat.md); the screen in
[`tactical-combat-screen.md`](tactical-combat-screen.md); the recorded draws of played battles in
[`turn-sequence.md`](turn-sequence.md) section 3a.

**Marks.** *Verified* = reproduced by the reference executor below (the original's own routines running on a captured
battle) and equal to a recording of the running game, draw for draw. *Static* = read in the code (Ghidra, decompiler and
disassembly), not yet checked one routine at a time. *Hypothesis* = a guess.

## 1. Method: capture, reference executor, main stream

- **Capture** (`original/tools/tactical_capture.py`): the turn harness loads a save with tactical combat on, writes two
  bytes `EB FE` (a jump to itself) over the first instruction of the round loop (0x48afe) of the combat routine
  `tactical_combat_main` (0x47939), ends the turn and clicks the enemy fleet in the select-combat dialog. The game builds
  the battle (records, deployment, pictures) and then spins at the loop head; the tool dumps the 16 MB of the emulated
  machine. At that point no ship has moved and the random state is the one the first round starts with.
- **Reference executor** (`original/tools/oracle/tactical_ref.py`): maps the dump 1:1 into Unicorn and runs the round loop
  of the combat routine (section 2; a dozen calls, written in Python) with every routine it calls running as original
  code. Replaced by no-ops: drawing, page flips, frame updates, the input poll (nothing pressed), the AUTO toggle (AUTO
  stays on), sounds, the mouse pictures, picture drawing and the beam effect at a ship (at a stack it runs, because it
  takes the units off the stack, section 14). The picture loader (0x127c27) is a
  stand-in that writes only the 16-byte header of the asked picture (width, height, frame count) from the player's own
  installed data (`original/install`, local only) into the buffer: the explosion animation reads its frame count there
  (section 9). Both sides get the AUTO flag at the start
  (words 0x18ab10 attacker, 0x18ab12 defender).
- **Main stream** (`original/tools/turn_seq_mainstream.py`): the effect routines of the screen save the random state at
  their start and write it back at their end (the lightning-bolt line `combat_fx_particles` 0x13bec4, the beam effect
  `tactical_beam_effect` 0xa8197 and the beam line drawn inside it). Their draws (99 % of the 74,305 draws of the
  recorded battle) therefore **do not change the stream the rules use** (*verified*: the recording splits into 76
  main-stream draws of the battle and 351 restored brackets). A port needs none of the effect draws.
- **Result (verified 2026-12-17):** the recorded battle tacA of [`turn-sequence.md`](turn-sequence.md) 3a (two human
  frigates against one AI frigate, AUTO pressed at the first ship) captured from the same save and played by the
  reference executor gives **the same 76 main-stream draws in the same order** (4 move picks `rnd(n)` from 0x2ac28, 38
  beam shots, 32 point-defence rolls, 2 internal-damage picks) and **the same random state at the end** (0x0c74e1d9).
  So AUTO pressed at the first ship equals AUTO from the start, and nothing outside the routines listed here draws.
  The enemy frigate retreats in round 13 after the AI's retreat check; its flight off the map draws the last 16
  point-defence rolls, the attacker wins (result 1).

## 2. The round loop (verified)

Before the loop the combat routine loads the ship records (`tactical_load_ship` 0x4954a per fleet ship), the colony
(`tactical_load_colony` 0x4a9e9), places the ships on the grid (`tactical_deploy_ships` 0x49043) and loads the pictures.
The sides: `first` = the attacker (word 0x1918ac) and `second` = the defender (0x19188e), swapped when the defender is
side 8 (the Antares battle). One round (default branch, the ship initiative option word 0x175853 = 0):

1. For every record (the planet slot only when a colony is in the battle): speed (+0x3b) = `combat_current_speed`, beam
   attack (+0x34) = `combat_attack_bonus`, beam defence (+0x36) and missile defence (+0x38) = `combat_defence_bonus`.
2. Every stack in flight (weapon > 0): flight distance +0x13 = speed byte +0x16 x 20 if it is 0, state +0x19 = 1.
3. Fleet target word 0x193540 = -1; **side turn** (`combat_turn_update` 0x42f7f) of `first`, phase 0.
4. Lasting damage (`combat_lasting_damage_step` 0x4a5ce) of `second`.
5. If the winner check says nobody: fleet target -1, side turn of `second`, phase 0.
6. Lasting damage of `first`.
7. If the winner check says nobody: side turn of `first`, phase 1 (only ships with special 34 act), then `combat_vortex_step` of `first`.
8. If the winner check says nobody: side turn of `second`, phase 1, then the vortex step of `second`.
   (Every "if" asks the check anew, so a side that the lasting damage of step 4 or 6 finishes has lost at once. The checks the original also makes
   right after steps 3 and 5 are not used.)
9. Result = winner check; round counter word 0x191890 + 1; end of round (`tactical_round_end` 0x4a575): shield
   recharge, repairs (`tactical_repair_all` 0x4cfe7), every 10th round the planet slot's slots of weapon kind 4 (fighters) get
   ammunition 1 again.

**Winner check** (`tactical_winner` 0x4545b): counts the records of each side that are not retreated (+0x24 = 5) and not
departed (+0xb0); the planet slot counts for the defender while its colony has defences (`combat_colony_defence_mask`).
Attacker none: -1 (or 666 when the defender has none either); defender none: 1; after round 50 the battle ends: 666 if
the defender has nothing, else -1. 0 = go on.

The ship initiative option (word 0x175853, set from the option byte 0x191be9 of the game settings) runs another branch:
both sides' turns in one pass with the ships sorted by initiative, section 19.

## 3. A side's turn (verified: per-routine check and whole battles, section 7, 2026-12-17)

`combat_turn_update(side, phase)`:

1. **Side mode** of both sides (`tactical_ai_side_mode` 0x2c43a, *verified*: 0 mismatches against the original in three
   battles), stored per side in the bytes at 0x191b4b: 0xff = retreat (section 6). Else, with the strengths
   `tactical_stack_strength` (0x2b1fd, missile and fighter power; a side without them gives 0 and, as a second value, the
   beam strength of the other side), `tactical_long_beam_strength` (0x2be25: units of beam slots that are long-range
   (weapon flag 4, special 15 or mount bit 0x20) together with special 25, of heavy mounts (bit 2) and of weapon 19) and
   `tactical_beam_strength` (0x2ba5e: units of all beam slots and weapon 19): when the enemy's long-range plus missile
   strength is below the side's own and the side's previous mode was neither 0 nor 1: mode 3 when the second value of the
   enemy's missile strength is at most 3/4 of the enemy's beam strength, else 0 for the attacker when that value is above
   50, else 2 (the first comparison was the wrong way round here and in both ports until 2026-12-18: the checked battles
   never reached it; found with a battle that a human side lost by a self destruct, #187). Otherwise mode 1 when the side's beam strength is at most 1.5 x the enemy's, else 0. The recorded battle
   gives 0 for the human side and 1 for the AI side every turn.
2. The per-side end flags (0x191206, 15 bytes) are cleared; **turn start** (`combat_ship_turn_start` 0x42b70,
   [`combat.md`](combat.md) 6) of every ship of the side that is present, not departed and not in stasis (phase 1: only
   ships with special 34).
3. **Turn order list** (words at 0x18a96c): the side's ships in slot order (with the initiative option the ships of both
   sides, sorted by initiative, section 19), a
   departed ship as -1, the end marker -10. Without a ship that can act the turn ends here.
4. `tactical_next_ship` (0x455a4) picks the next entry after the current pointer (word 0x1918d8) that is a ship, whose
   side has not ended its turn and that is functional (present, not departed, not in stasis); at the end marker it wraps
   to the start. It sets the current ship (word 0x1918f8), the grid (`tactical_fill_grid`) and the AUTO flag of the ship's
   side (word 0x191900). The view snaps to a ship not completely on screen only while the word 0x193578 is 1, that is for the
   first ship of the side's turn, and with ship initiative to every ship (#1096; Remake: `battle_follow`).
5. Bases (every record without a drive, +0x31 = 0; ships too, [`original-bugs.md`](original-bugs.md) Q21) turn two facing steps (`tactical_rotate_ship`, a picture turn; stacks aimed at them
   move on while they turn, section 5).
6. **Per ship**, while the list has entries: a ship of a computer side (side above 7, an AI empire, or AUTO on) plays
   `tactical_ai_ship_turn` (section 4); its list entry becomes -1 and the next ship follows. (A human ship without AUTO
   waits for the player's orders: issue #184.)
7. After the list: stored energy (+0x45) of the side's ships = 0; in phase 0 the stacks of the side fly
   (`tactical_move_stacks` 0x44ea4); per ship of the side: fired state 2 -> 1 in every weapon slot, cloak state 3 -> 1,
   state 4 counts +0x41 down and becomes 1 at 0, state 7 -> 4 (stacks aimed at it pick new targets), and the
   point-defence range byte +0xb1 = `combat_defence_range`.

## 4. The computer player's ship turn (verified: per-routine check and whole battles, section 7, 2026-12-17)

`tactical_ai_ship_turn` (0x29837), for the current ship, nothing when it is in stasis:

1. The view is centred on the ship when it is not fully on screen (screen only).
2. **Retreat order:** the ship has a drive and either is out of ammunition (`tactical_ai_out_of_ammo` 0x294df: no beam,
   torpedo or special slot with units, no missile / bomb / fighter ammunition left) or its side's mode is 0xff; no enemy
   ship with special 37 blocks retreat ([`combat.md`](combat.md) 8), the side is a player (0..7) and the AI retreat
   option byte 0x1918c8 is 1: retreat flag +0x4b = 1, +0x47 = 0xff (the ship leaves at the start of its next turn).
3. `tactical_ai_stasis_count`: enemy ships in stasis are counted; only when no enemy is left free the smallest held ship is
   released (`tactical_ai_release_stasis`).
4. The grid of legal moves is filled (`tactical_fill_grid` 0x46cc8, section 5).
5. Loop, while the ship has move points left (+0x3d > 0) and the last pass moved or fired:
   1. **Move target** (`tactical_ai_choose_target` 0x2a4e8): the stack flag +0x3f = 0; the enemy ship with the highest
      **target value** (`tactical_ai_ship_target_value` 0x2a239, without range) among the present enemy ships that are
      not cloaked (+0x40 = 4) and not in stasis; the planet slot when no ship is left and the ship belongs to the
      attacker.
   2. **Role** (`tactical_ai_ship_role` 0x2a545, stored in +0xb1, *verified*): the expected damage of each slot at the
      target is added to one of three sums. Beams: the damage at range 12 when it is more than half the damage at
      range 5 (far), else the damage at range 5 when that is more than half the damage at range 1 (middle), else the
      damage at range 1 (close). Missiles: middle at range 5 in round 1, else far at range 12; torpedoes 20 and 40 close
      (range 1), 19 middle (range 5), others far; bombs close (only at the planet slot); fighters close; specials 13, 32,
      36, 39, 44 close, 34, 35, 37, 45 middle, 38 far. The close sum counts double when the current ship's side is in
      mode 0 or 1. Role 0 (want range 3) when far and middle are both below 1.5 x close; role 2 (want range 50) when far
      is at least 1.5 x close and at least 1.5 x middle; else role 1 (want range 15).
   3. **Move** (`tactical_ai_move` 0x2a9a5): a ship of a side in mode 2 or 3 aiming at a ship does not move (except in
      round 1 when its first slot is a missile launcher); a side in mode 0xff gets role 2. Otherwise the range (`combat_grid_range`, the grid
      distance of [`combat.md`](combat.md) 2 between the cells) from the ship to the target minus the wanted range of
      the role (3, 15 or 50) must be above 0; then every cell of the 81 x 68 grid that the move grid marks legal (value
      2000) is rated by its range to the target minus the wanted range: cells with a negative result are skipped, the
      smallest result wins (starting from the ship's own value, so cells only as good as staying are candidates too),
      up to 20 cells with the same smallest result are kept (`tactical_ai_move_candidate`
      0x2a77d), and **`rnd(count)` picks one** (the `rnd(n)` draws from 0x2ac28 in the recordings: n = 1, 2, 7, 6 in the
      recorded battle, *verified*). The ship moves there (`tactical_move_ship`, section 5) and pays the move cost. Then
      it turns to face the target (`tactical_turn_to_face` 0x3fa61): a turn costs 2 move points per facing step (1 with
      special 18, 0 with special 17; read in the disassembly) and stops early when the points run out.
   4. **Fire**: every weapon slot state +0x5a is set to 0xff, then per slot 0..7: a slot of weapon 13 is skipped while
      stacks are coming at the ship (`tactical_ai_stacks_incoming`), weapons 13 and 36 when their sphere would cost
      the own side more than the enemy (`combat_sphere_weapon_safe`, section 16), weapon 32 (stasis) unless at least two enemy ships are free. Else the
      slot is armed (state 1) and the **fire target** is chosen (`tactical_ai_fire_target` 0x2b09e): the best enemy
      ship by the target value **with range** (only ships that a working, loaded slot of the ship can reach in its arc
      and range; the previous target x 10 and the fleet target x 5, both at most 60000, so above that the previous
      target loses: [`original-bugs.md`](original-bugs.md) Q40; the fleet target is never set) and the best enemy stack
      (`tactical_ai_stack_target_value`: expected kills x (damage - shield), only stacks that would harm the ship). Side
      mode 1 or 3 takes the ship unless it is worth less than half the stack; modes 0 and 2 take the stack unless it is worth
      less than half the ship, and there the previous target has no factor. A boarding pass (`tactical_ai_board_kind`, `tactical_ai_board`) may come
      first when the ship has marines, the target is in range 1 (4 with the transporter special 35) and its shield
      facing is down. Then `combat_fire_ship` ([`combat.md`](combat.md) 7b) fires the armed slots at the target cell
      (a stack: at its position); a side-11 ship then runs a control step for its target (`tactical_ai_monster_control` 0x29790,
      monsters). The slot loop ends after slot 7 or when the ship is destroyed.
6. After the loop: when the ship is still functional, every ship gets the boarding check again; finally the self-destruct
   check (`tactical_ai_self_destruct` 0x28168) may blow the ship up (drive points 0, the ship removed through
   `combat_destroy_ship`).

**Widths** (#2034): S and T below are read as signed words, and so are the sums of the overkill, the retreat, the role, the worth of a stack and the strength of a side's
missiles with its mode (*verified*, oracle 2026-12-29, each above 32767). The damage of a single slot is one too (*static*: no design brings a slot there). From 32768 to 65535 a volley
counts as below zero, above that it begins again at 0 ([`original-bugs.md`](original-bugs.md) Q39). The product S x T x 3 is unsigned, so a negative one becomes a very large value. That
also happens without a strong volley: weapon 38 at a planet slot with shield building 23 has an expected damage of -2496 a unit (Q15), its worth is in the millions, and the ship
fires at the colony (*verified*, oracle 2026-12-29).

**Target value** (`tactical_ai_ship_target_value(ship, target, with_range)`): -20000 for a target in stasis; with range:
range band r = range to the target (at least 1); per slot k the expected damage D_k of the ship's slot at the target
(`combat_expected_slot_damage`, fighters x 2 against ships) and the expected damage E_k of the target's slot at the ship
(only when the target is not departed). With S = sum D_k (0 gives -10000), T = sum E_k, H = the target's hit points
(`tactical_total_hits`: structure + armour + internal space - structure damage + the shield points of its shield type; the
planet slot: 4 defence kinds x (100 + armour bonus)): value = S x T x 3 / H. With range and a target ship whose shield
system works: value 1 when S is below a quarter of the shield points of the facing hit, half (at least 2) when below the
full points. Then + T x 3 (planet slot, when S > H) or + T x 5 (a ship, when S > H / 3); half in a black hole; -1000
when the stacks already flying at it will destroy it (`tactical_ai_overkill`), -2000 when it cannot hurt back (T = 0),
-5000 while it is being captured (bit 4 of +0x48). *Verified* (0 mismatches against the original routine, with the
expected damage routines `combat_expected_slot_damage`, `tactical_expected_beam_damage` and the 100-roll average 0xec0de
below it: the same to-hit rule as a beam shot, the shield of the facing, the planet slot's shield and the defender's
best shield type).

## 5. Movement (verified: per-routine check and whole battles, section 7, 2026-12-17)

- **Legal moves** (`tactical_legal_moves` 0x4752f, from `tactical_fill_grid`): the grid (word array 0x1849a8, 81 columns
  of 68 words; x 0..80, y 0..67) holds -1 for free cells, the slot number of the ship on a cell (big ships cover 2 x 2
  or 3 x 3 cells, the planet 3..8 cells square by planet size) and 2000 for a cell the current ship may move to: within
  the move points in x and y, free for the ship's size, and the move cost (`combat_chase_time` 0x3f95f) within the
  points left. The teleporter specials (33, 22) allow far cells within range 20 once a turn (section 15).
- **Move cost** (`combat_chase_time`, own name kept; it is the move cost): 0 for the own cell, else the smallest k
  (1..80) with k x k + 1 > dx^2 + dy^2 (the rounded-up straight distance), plus the turn to the new facing: facing steps
  between the ship's facing and the direction of the move (`combat_facing16`, at most 8) x 2, x 1 with special 18, x 0
  with special 17 (*verified* oracle 2026-12-24: 3 cells ahead with the ship facing away cost 19, 11 and 3 points). With both, special 18 is asked first and a step costs 1:
  the better one is lost.
- **Moving** (`tactical_move_ship` 0x3ee0f): the ship flies along the line in pixel steps; the move cost is paid; every
  enemy with point-defence range fires at it as it passes (`combat_overwatch_fire`, [`combat.md`](combat.md) 7 — the 13
  and 3 point-defence rolls of the recorded battle come from the two moves of the AI frigate, *verified* by their
  position in the draw order); slowing beams (weapon 0x27) it holds or that hold it let go when the range grows above 4
  (the held ships do not move); stacks aimed at it fly on while it moves and turns. Details: section 10.
- **Retreat flight:** a ship that leaves (start of its turn, [`combat.md`](combat.md) 8) flies off the map in the
  routine that draws it (0x32d94), with point-defence fire from the enemies on the way (*verified*: the last 16 draws
  of the recorded battle; replacing that routine by a no-op loses them).

## 6. Retreat decision (verified: 0x2bba1 in the per-routine check, section 7, 2026-12-17)

`tactical_ai_retreat_check` (0x2bba1), part of the side mode: only for a player side (0..7) that is not human, with the AI
retreat option on and no enemy special 37. Hit points per record (`tactical_total_hits`, the planet slot x 3); every
ship's best expected damage against one enemy (capped by that enemy's remaining points, which are then lowered) is summed
per side: `ours` = the share (percent) of the enemy's hit points the side destroys in one turn, `theirs` = the share of
its own the enemy destroys. Retreat when `ours x 5 < theirs` (no enemy hit points: ours is a huge number).
A person's side on AUTO never decides to; the Remake has a rule option for it (`opt.combat.auto_may_retreat`,
[`../design/rule-options.md`](../design/rule-options.md)).

## 7. Model, per-routine check and port status

**Model** (`original/tools/tactical_model.py`): the routines in own words on the original's memory layout (a 16 MB image
of a capture; Ghidra data addresses), so that **`original/tools/oracle/tactical_check.py`** can repeat every call of a
routine made during battles of the reference executor (the captured battle and variants with the ships moved to random
cells and facings) and compare the result and every written byte (data object, ship, stack, player, colony, campaign
ship and leader tables, the stack of the call). Routines the model does not have yet run as original code on the
model's memory ("hybrid": a second emulator; whole battles copy the full memory). `--battle` plays whole battles with
the model and compares the end. A planted error is caught (negative control). Results 2026-12-17 (three battles of the
captured save, `--variants 2`, up to 300 calls per routine):

| Part | Routines | Status |
|---|---|---|
| Geometry and ranges: angle (with the original's atan table: `atan(i / 128)` scaled by 57, rounded), centre offsets, bearings, arcs, facing, grid distance, ranges to a ship or a point, move cost | 0x1384b9, 0x49ed1, 0x32a20, 0x329a4, 0x32ad1, 0x3f5f1, 0x134637, 0x2885a, 0x286e8, 0x28836, 0x3f95f | model, **0 mismatches** |
| Ship state: specials, stasis, functional, internal space, shields, colony defences, hit points, winner, best armour / shield type | 0x4b0d3, 0x3e563, 0x42a27, 0x36b64, 0x494a8, 0x3a142, 0x2bb06, 0x4545b, 0x5685f, 0x5679e | model, **0 mismatches** |
| Weapon rules: slot on, range, legality, to-hit, beam modifiers, shield facing | 0x4584c, 0x39f1d, 0x389e8, 0x39406, 0x39434, 0x39de0 | model (from the oracle-verified combat model), **0 mismatches** |
| AI estimates and decisions: 100-roll damage average, beam / slot damage, overkill, target value, move target, side strengths, retreat check, side mode, role, fire targets | 0xec0de, 0x290da, 0x289c4, 0x293d8, 0x2a239, 0x2a46a, 0x2a4e8, 0x42a61, 0x2ba5e, 0x2be25, 0x2b1fd (no-missile branch), 0x2bba1, 0x2c43a, 0x2a545, 0x2acf9, 0x2afa9, 0x2b09e | model, **0 mismatches** |
| Grid, legal moves, AI move choice | 0x46cc8, 0x4752f, 0x2a9a5 (+ 0x2a77d) | model, **0 mismatches** (flight and turn run as original code) |
| AI ship turn, next ship, side turn, round loop | 0x29837, 0x455a4, 0x42f7f (computer ships), 0x48afe..0x48d1d | model, **0 mismatches**; whole battles: the captured battle ends with the recorded state 0c74e1d9 and equal memory, 2 of 3 variants too |
| Ship actions with the effects on (`tactical_play.py`, section 10): fire loop, destruction and explosion (with the animation draws), the view and its snap, flight with point defence, turning, out of ammunition, stasis count and release, energy store before firing, stacks aimed at a destroyed ship | 0x38b5e, 0x39e15, 0xaec7b, 0xade18, 0x38656, 0x3d259, 0x339a7, 0x49d09, 0x3ee0f, 0x1344b0, 0x3fa61, 0x3f628, 0x294df, 0x2864a, 0x285c6, 0x3b332, 0x3891e | model, **0 mismatches** where met (fire 78, flight 23, turn 141, rotate 137 calls ...); 0xade18 / 0xaec7b checked through whole battles |
| The oracle-checked combat model (`combat.py`) bound to the image: speed, beam attack and defence, beam shot, damage, internal damage, turn start, point defence and its range, shield recharge, lasting damage, vortex | 0x4528f, 0x366dd, 0x35d0d, 0x394f7, 0x39985, 0x3897a, 0x42b70, 0x36ed1, 0x37173, 0x4a790, 0x4a5ce, 0x4a4e4 | model, **0 mismatches** (lasting damage and vortex: not met in the battles, checked by the combat oracle only) |
| Whole battles | the round loop with all of the above | the captured battle and 6 variants (one with a self-destructing ship and its explosion): same random state and memory at the end as the original |
| Boarding, self-destruct, repairs, retreat, stack turn counters (section 11) | 0x2c129 (with the ground set-up 0xec767), 0x2bf73, 0x38312, 0x28168, 0x4cfe7, 0x35821, 0x35e0c, 0x45964 with 0x32d94 and 0x33b19, 0x44ea4 (without stacks in flight) | model, **0 mismatches** (2026-12-17: the captured battle and 6 variants: board_kind 2596, self-destruct 260, repairs 89 rounds, retreat 7, stack counters 171 calls; 12 mutated variants with specials, marines, damage and traits (`tactical_check.py --mutate --seed 7`): board_kind 1013, self-destruct 170, repairs 68 ship calls, boarding 16, take ship 3, destruction 18, explosion 9 calls); whole battles: the captured battle and 6 variants end with the original's random state and memory with **no original routine left** except the screen-only click fields 0x465d0 |
| Still original code in the model | none of the rules; screen-only routines (click fields 0x465d0, cloak pictures 0xacb4a) and the safety test of a sphere weapon (0x27f9f, asked only for weapon 13) stay original code in the checks of the Python model (the C++ port has it, section 16) | monster control (0x29790) raises (not met) |
| Stacks: launch, launch animation, flight, the volley with the effects on, point defence at a stack, fighter boarding, the missile impact test of a move, stacks as AI targets and in the side's missile strength, the planet slot's hits and bombs (section 14) | 0x3c892, 0xaf37e, 0x44ea4, 0x3ceb7, 0x3d2df, 0x3d299, 0x3bc80, 0x3ddd8, 0x36c9c, 0x37da8, 0x3eaa5, 0x3e7a9, 0x3ea09, 0x2aed2, 0x29f1b, 0x2afa9, 0x2b1fd, 0x2b7cc, 0x3dfe0, 0x3b332 stack part, 0x29480, 0xad98a with the effects on | model, **0 mismatches** (2026-12-17, the seven captures of section 14: launch 5, launch animation 5, stack moves 268, volleys 2..5, impact test 2..4, cell test 400, strength 24..36, stack values 105, kills 34, stack defence 50 calls per battle ...); whole battles: all seven end with the original's random state and memory |
| Teleporters, monsters, the initiative option, network | 0x3b004 (teleporter cells), 0x29790 | not in the Python model (they raise an error); in C++ teleporters (section 17), monsters (section 18) and the initiative option (section 19) are ported and checked in whole battles; network play is not ported |
| The colony's lost defences and the hits on the colony during a battle | 0x3a19e, 0xdd2f2 | not in the Python model (it raises an error); ported in C++ and checked in whole battles (combat.md 7h, 2026-12-18) |
| C++ (`sim`) | all of the above (`sim/tactical.hpp`: `TacticalState`, `TacticalBattle::play`; paths the model lacks stop the battle with `unsupported()`) | **0 differences** in whole battles (2026-12-17): the captured battle, its 6 variants (seeds 1000..1005) and 13 mutated variants (seeds 2000..2007, 3000..3007 without the 3 the original itself does not finish) end with the original's result, rounds, random state, records, grid and globals (`tests/sim/tactical_played_test.cpp`, data-gated); unit cases of the model with invented values (`tests/sim/tactical_test.cpp`). Stacks and colonies (section 14): the seven new captures and 22 variants (seeds 5000/5001, mutated 6000/6001) equal as well, also with both fixes on and off and played on the tactical screen with AUTO |

## 8. Open points

- Done 2026-12-17: the tactical screen plays a battle state with AUTO (`--tactical FILE`, section 12).
- The human side's orders: section 15 (2026-12-18).
- Network play is not ported. The sphere weapons: section 16; teleporters and weapon 0x22 with the effects on: section
  17; monsters: section 18; the ship initiative option: section 19.
- Solved 2026-12-17: the variant battle with a self-destructing ship (seed 1000) diverged because the reference executor
  replaced the picture loader by a no-op, so the explosion animation read its frame count from linear address 6 (112
  frames instead of 12) and ran past its radius table into stack data. See section 9.
- Two recorded battles at the extra star (2026-12-23): turns equal, pictures but for the light of one shield. Colony, missile and fighter
  battles: section 14 (the seed jump of the colony recording of [`turn-sequence.md`](turn-sequence.md) 3a is the stack
  drawing routine's timer seed inside a saved and restored bracket).
- Done 2026-12-17: the set-up of a battle from the campaign tables (with the deployment) and its end (section 13).
- Battles inside the turn (2026-12-17, #187 part 4): which battles step 25 starts, the targets and the auto-resolve
  battles are ported and verified ([`turn-sequence.md`](turn-sequence.md) section 9); battles between computer empires
  are always auto-resolved, so the tactical battle runs only for a human side with Tactical Combat on (hook
  `TurnHooks::tactical_battle`).

## 9. Explosions draw from the game's stream (verified by the reference executor, 2026-12-17)

A ship that is destroyed with **how 3** (its drive destroyed, the self-destruct of section 4 step 6) or **how 4** (the
destroying special 24) explodes: `combat_destroy_ship` (0x39e15) calls, when the screen effects are on (word 0x1918f6 =
1), the destruction animation 0xaec7b, which hands `how` as the kind to the spherical effect 0xade18
([`combat.md`](combat.md) 7d: kind 3 = engine explosion, 4 = death blast; the number of shots comes from 0x38656). How 1
(structure gone) plays a small explosion without draws.

With the effects on, the spherical effect first runs its **animation loop**, which is not bracketed by a save / restore of
the random state (unlike the beam effect, section 1):

- Kind 3 draws `rnd(10)` (the sound variant) before the picture is loaded, with effects on or off.
- The animation picture (kinds 0, 1: effects archive A entry 0x34; kind 2: A entry 6; kind 3: archive B entry 0; kind 4:
  B entry 1) gives the radius (half its width) and the **frame count** f (word +6 of the picture header). The frame loop
  runs for frames 0..f (step 1; 2 in network play or with word 0x19187e = 1).
- Per frame, for every ship inside the radius (in the order of the hit list: slots 1..count-1, not removed, not in stasis,
  not the exploding ship), the ship is drawn **shaken**: `rnd(5)` for x and `rnd(5)` for y (offset roll - 3) when the
  ship's ring distance (larger axis distance from the blast centre / 20) matches the frame band (distance 1 in frames
  0..4, 2 in 1..6, 3 in 5..12, 4 from frame 9) for kinds 0..2 (kind 2 also by the front rule); for kinds 3 and 4 the blast front r of the frame comes
  from a radius table (0xab756: 25 words per kind, copied to the stack at entry) and the ship is shaken when its squared
  distance d2 is at most r^2 + 25 x hull class and either r is at most 0x54 or d2 is at most r^2 - 625; otherwise it is
  unshaken (no draw).
- Then the rules part of [`combat.md`](combat.md) 7d (stacks, damage rolls, destruction of dead ships) follows; its draws
  are the same with effects on or off.

- The exploding ship itself (kinds 3 and 4) is drawn fading out by 0xadd40 with a percentage of 100 - 10 x frame (kind 3)
  or 100 - 8 x (frame - 4) (kind 4, at most 99); at 1 % or less it is **removed (5) during its own animation**. An explosion
  that it sets off later in the same chain (a ship destroyed by its blast exploding in turn) therefore no longer hits it;
  with too few frames (kind 4 needs 17) the chain could hit it again (*verified* with mutated battles, 2026-12-17).
- A ship destroyed with how 1 (structure) plays the small explosion: 0xaec0b picks its sound with **`rnd(3)` from the game
  stream**; the ship is removed from half the frames on, then the grid is filled again for the current ship (0xaec7b at
  0xaf2a1; the screen rebuild 0x2c601 after it fills the same grid once more).

So **with effects on the main stream gets 2 draws per shaken ship per frame**, and the number of draws depends on the
frame count of the player's explosion pictures and on the positions. The recorded battles have no explosion; the
reference executor (original code, picture headers from the player's data) reproduces the variant battle with the
self-destruct when the headers are real, and diverges when the frame count is wrong. This is an original quirk (the beam
effects protect the stream, the explosion does not): Classic reproduces it (the port needs the frame counts and the
radius table), Remake can draw the shaking from a separate stream (`docs/re/original-bugs.md` Q8,
`fix.combat.explosion_draws`).

## 10. Rules that depend on the screen (verified by the per-routine check, 2026-12-17)

The played game runs with the combat effects on (word 0x1918f6 = 1, fast-forward word 0x1918e0 = 0). Then:

- **Weapon arcs apply only with the effects on.** The fire loop (`combat_fire_ship` 0x38b5e) masks the slots with the arc
  of the bearing to the target (`tactical_arc_of_bearing` of the bearing to a ship, or to a stack's position); with the
  effects off the mask is 0xf (every arc), which is what the combat oracle checked ([`combat.md`](combat.md) 7b).
- **The view is game state.** Before a beam slot fires at a ship that is not fully on screen (0x339a7: its corner cell
  and its far corner by hull class inside the 32 x 18 view; stacks: their cell), the view snaps to the target
  (0x49d09: top-left = cell - (16, 9), clamped to 0..49 / 0..50), and the snap **fills the grid again for the current
  ship** (0x46cc8). So after a kill the cells of the destroyed ship become legal moves at once, which the computer
  player's next move in the same turn reads; without the snap they stay blocked until the next move or turn. The ship
  turn and the turn order snap to a ship not fully on screen as well (sections 3, 4), and so do the destruction and the
  explosion (section 9).
- **Flight** (`tactical_move_ship` 0x3ee0f): the target cell must be marked legal (2000), else nothing happens. The move
  cost is the move cost of section 5; the ship first turns into the flight direction (0x3f628: one facing step at a time
  the shorter way, at 8 apart counter-clockwise; at every step the enemies' point defence may fire with start = end =
  its position), then flies from its cell corner to the target corner in steps of 2 pixels (6 in network play, 12 with
  word 0x19187e = 1) along the line (0x1344b0: the longer axis moves by the step, the other is on the line, truncated).
  At steps 0, 3, 6, ... the enemies' point defence may fire (0x36ed1 from the new position to the end; not while the
  ship is cloaked, state 4). Stacks aimed at the ship follow it at every step. The new cell is written at the end; the
  ship becomes the current ship; slowing beams it holds or that hold it let go when the range grows above 4.
- **Turning to the target** (`tactical_turn_to_face` 0x3fa61): with move points left the ship turns toward the target cell
  at the turn cost of section 5 per step; with too few points it turns `ceil(points / cost)` steps and its points become 0.
  Then the grid is filled again. The turn keeps the ship's place as pixels of the view before the turn and adds the view of now
  at every step: when a shot at the ship moves the view, the next steps ask for defensive fire at a wrong place
  ([`original-bugs.md`](original-bugs.md) Q9).
- **Energy store** (0x3b332): before a ship fires at a ship within range band 7, a charged energy store (special 10,
  energy +0x45 above 0, its special slot working: byte +0xb8 + slot index = 1) discharges at the target
  ([`combat.md`](combat.md) 7b).
- **Super-fast mode** (key Z, word 0x1918e0 = 1, taken only while a ship waits for its orders; switches AUTO on with it, AUTO off ends it): not only without pictures but with other
  rules: every weapon arc counts, an exploding ship does no harm, weapon 0x22 does not turn its target, weapon 0x28 does nothing. The three area weapons work (their routine asks only for word
  0x1918f6; found 2026-12-24 by replaying 75 battles the original played in this mode). In our Classic the key Z sets the same word (`TacticalRun::super_fast_rules`, move `super-fast 1` in a
  battle save, #743); in the Remake it only leaves out the pictures.
- Screen-only words that these routines also write (layer offsets, the frame tick 0x19187a, animation, sound and timer
  state, the moving-ship word 0x1918fc) are kept where the model needs them to compare memory and are otherwise ignored by
  the check (`SCREEN_ONLY` in `oracle/tactical_check.py`).

## 11. Boarding, self-destruct, repairs, retreat, stack counters (verified by the per-routine check, 2026-12-17)

The last rule routines of the AUTO battle, checked call by call against the original (`tactical_check.py`, also with
`--mutate`: variants with random specials 3, 7, 24, 29, 35, marines, crew levels, immobile ships, damage and the two
player trait bytes, so that the rare paths run).

- **Boarding strength** (`tactical_ai_board_kind` 0x2c129, after the conditions of section 4): only when both sides are at
  most 8 and the ship has not boarded this turn (flag bit 1); side 8 always boards (kind 1). Otherwise the ground set-up of
  one fighter each (0xec767, [`combat.md`](combat.md) 7c) gives the troop class 1 strength of both sides: ours = it +
  the side's best commando bonus + the ship's crew boarding column; theirs = it + the enemy's commando and security bonus +
  20 with special 29 on the target + the target's crew column. Ours at most theirs - 20: no boarding (0). A player with
  the trait byte +0x8b8 captures (2); else a raid (1) when the ship has fewer marines than the target or ours is at most
  theirs - 10, a capture (2) otherwise.
- **Boarding** (`tactical_ai_board` 0x2bf73): half the ship's marines (at least 1) leave it; with the transporter special
  35 and a target not immobile at range 1, special 7 on the target lets a third through (0: nothing happens, the marines
  are lost). Raid: `combat.md` 7c, the survivors come back. Capture: the ship is marked as having boarded, the target as
  being captured, then the ground fight; a won fight takes the ship (0x38312): its officer leaves the game, a ship with
  special 24 blows up on `rnd(10)` below 6 (destruction how 4), otherwise it changes sides, stacks aimed at it look for new
  targets, what it held is let go, it leaves the battle (departed) unless the new owner has the trait byte +0x8b8, and the
  turn order list moves one entry down.
- **Self-destruct** (`tactical_ai_self_destruct` 0x28168), for a player ship with a drive at the end of its turn: a
  score from enemy ships at range 1 / 2 (+40 / +20 each), own ships there (-20 / -10), enemy missiles (+1 per unit) and
  fighters (+5) within range band 2 and own ones (-1, -5); enemy marines that can reach it (half of each ship's: at range
  1..2 when the ship is immobile or the enemy has the transporter, at 3..6 with the transporter) count when they
  outnumber its own marines, the side with the better boarding strength (difference of 10, 20, 30, 40, 50) multiplying its
  marines by 2, 3, 4, 7 or 10, then x 5 (x 10 for an enemy with the trait byte +0x8b8). One `rnd(100)` below the score
  blows the ship up when its speed is 0.
- **Repairs** (`tactical_repair_all` 0x4cfe7, end of round): per side the best engineering bonus of its officers
  (0x35e0c), +10 for a player with the trait byte +0x8b0, +20 for a ship with special 3. `combat_repair_ship` (0x35821)
  takes that percentage off the structure damage (of the full structure: the campaign ship's hull and armour, or the
  hull table, bases by base kind; a rest goes to the armour damage, capped by the structure value) and repairs half the
  percentage of the full internal space in drive, computer, weapons, shield and specials (a special slot that gets any
  repair is set to full; the planet slot only lowers its structure damage, or with none its structure word).
  Only the points come back: the damaged bit of a special, the units of a weapon slot and the full shield strength stay as they
  were ([`original-bugs.md`](original-bugs.md) 2.6, D34 to D36).
- **Retreat** (`combat_retreat_ship` 0x45964): with the effects on the view snaps to the ship when no corner of it is on
  screen (0x33b19) and it flies off the map (0x32d94): the view snaps to it again and it turns towards its side's edge
  (facing 8 for the attacker, 0 for the defender) one step at a time with the enemies' point defence firing at every step
  (0x3f628, the last 16 draws of the recorded battle); the departure animation ([`tactical-animations.md`](tactical-animations.md), "Retreat") has no rules. Then the state part
  ([`combat.md`](combat.md) 8). A ship whose drive that fire shoots below half still leaves (removed 5, order byte +0x4B = 2), but the
  start of the next round (section 2, step 1) works out the speed of every record again, those that have left too, and without speed the byte
  becomes 0: the end of the battle (section 13, step 1) then takes the ship for a destroyed one. The byte: verified (oracle, played
  rounds: 3 of 3 under fire, without fire it stays 2) 2026-12-24. The loss: verified (oracle, whole battles with their end, 2026-12-24, #987),
  also when the battle ends in the same round ([`original-bugs.md`](original-bugs.md) M77).
- **Stack flight** (`tactical_move_stacks` 0x44ea4): without a stack in flight only the turn counters +0x17 change (a live
  non-fighter stack aimed at a ship counts up when its target belongs to the side, or, in the defender's turn, when it was
  fired by its own target ship of another side; a counter of 0xff of any other stack becomes 0). Stacks in flight:
  section 14.
- **The screen rebuild** (0x2c601) fills the move grid for the current ship again and, unless fast forward is on, writes
  0x29A into the weapon list's redraw word 0x1918f4. Until 2026-12-18 the reference executors replaced it by a no-op,
  because most calls follow the same fill; that hid a difference: after a blast, a raid, a capture, a holding beam, a
  turn, a monster's break-up or control step and a snapped view the ships on the grid have changed, so the legal cells
  and distances of the rest of the turn do too. The whole-routine oracle now runs it as original code and the C++ port
  calls `TacticalBattle::screen_rebuild` at the same places (0x2982d, 0x37d98, 0x38304, 0x3fbf4, 0x45732, 0x49eb4,
  0xaebe8, 0xaf2ad, 0xad566).

## 12. AUTO on the tactical screen (2026-12-17)

`openmoo2 --tactical FILE` accepts a whole battle state ([`../tools/tactical-state.md`](../tools/tactical-state.md); also a
test case of `original/tools/tactical_cases.py`): the screen shows it (sides, view and layer offsets, planet, ships with
the empire colour of player byte +0x26 and the design picture of record word +0xc4) and the AUTO button (the remake
takes x 273..329, y 364..385 as its area, the original's field is x 273..328, y 364..383, key A, *verified* 2026-12-24; the recorder's click point is (300, 373)) hands both sides to the computer player of the C++ port, which plays one
round every 10 screen ticks; the ships jump to their new cells (no flight, fire or explosion animation yet), the current
ship has the ring. The button of a human side's battle switches AUTO on and off (section 15); a test case waits for it. At the end the state can be written (`--tactical-dump PATH`) and a test case is compared with the
original's end (logged). Result (headless, `--input-script` clicking AUTO): the captured battle and its 6 variants played
on the screen end with the original's result, rounds, random state, records, grid and globals.

**Battles of the turn (2026-12-17, #187 part 5).** When step 25 sets up a tactical battle with a human side (Tactical
Combat on), the program's turn pauses (`TurnHooks::tactical_play`, `src/app/src/turn_run.cpp`; the turn runs on a worker
thread that waits for the screen) and the tactical screen opens with the set-up state (section 13). The human's
ships wait for their orders (section 15), AUTO hands them to the computer; the rounds are played with the C++ port (at most 1000 rounds, as the turn's own AUTO battle),
the battle cannot be left before its end, and the screen closes two seconds after it (or at a click) and hands the end
state back; the turn writes it into the campaign tables (end of combat) and goes on. A battle the port stops
(`unsupported()`) is fought by the auto-resolve instead (logged). The view is the state's view (the set-up leaves it at (0, 0), so the first
picture may show no ship until the first round snaps the view). Of the game settings that are not in a save, ship initiative comes
in Classic from the player's settings file, in the Remake from the game's rules (#940, [`../design/settings.md`](../design/settings.md)). The original's impact test also
works for ships the computer steers; with `fix.combat.screen_independent_rules` those always test, and the switch counts for a human's ships only.

## 13. The set-up of a battle and its end (verified, 2026-12-17, #187 part 5)

What `tactical_combat_main` (0x47939; arguments: attacker fleet and count, defender fleet and count; stack: star, colony,
AI retreat flag) does before and after the round loop of section 2. Ported to C++ (`sim/tactical_campaign.hpp`:
`tactical_setup`, `tactical_end_of_combat`, `campaign_tactical_battle`; the turn's `run_tactical_battle`) and checked
against the original's whole routine in the routine oracle (method at the end of the section).

**Set-up** (in this order):

- **Globals:** round 0, the fire word -2, the view at (0, 0), the moving ship -1, the "moved" word 1, "the grid holds the
  ships" 1, fast forward 0, the real-attack byte 0, computer off 0, effects 1, the six layer offsets 0, the AI retreat
  flag from the argument, the option bytes of the game settings (speed into the flight step word, missile warning into
  the impact test, the ship initiative option word 0x175853; shields, legal boxes and grid are screen words), network 0,
  the colony, record count 1. The record block is a fresh zeroed block of 0x100C2 bytes (209 records), the stack table
  too. Words the set-up does not write (current ship, turn pointer, fleet target, side modes, end flags, the grid, the
  turn order list, the boarding and bio words) keep what the previous battle left; the round loop sets them before it
  reads them.
- **Sides:** attacker = owner of the first attacker ship; defender = 8 at the extra star, else the colony's owner (its
  population byte +0xA is kept for the end) or the owner of the first defender ship. Nebula flag = the star's position in
  a nebula picture.
- **Attacker ships:** the fleet array is sorted by hull class, largest first (Watcom qsort, in place: the caller sees it
  sorted), then every ship of kind 0 is loaded (at most 99) by `tactical_load_ship` (0x4954A): name, owner (+0x63) and
  first owner (+0x5D), campaign ship number, shield type, computer, drive (monster sides: the best drive of the side; 4,
  2 or 6 by side when none), base speed, hull class, the 5 special and damaged-special bytes, the 8 weapon slots (count,
  arc 0x10 becomes 0xF, modifiers; ammunition: torpedoes 0, missiles the ship's byte, others the weapon table's reload
  byte, weapon 0x21 times the count; state 1, shots = count), every special slot working, crew level, the officer unless
  unavailable, marines for warships of sides below 9 (the hull table's byte, doubled with special 36 working), structure
  (the design's structure; monsters 400 / 750, 500 / 2500, 500 / 2500, 300 / 1000, 500 / 1500 guard / roaming), armour
  (the ship's armour hit points minus its armour damage), structure damage (at most structure - 1), the design picture
  (0x2B for hull class 5 of an empire), the internal systems (`combat_init_internal_space` 0x36470: computer, drive and
  shield points by hull class from the rule table `combat.hull_internal`, the drive x3 with a working special 27; per weapon slot
  one point per 10 space units of one weapon before miniaturization; per special the special's space / 10, specials 27,
  11, 4, 14, 24 none), the current shield and drive points from the damage percents, the computer from its damage, the
  shield maximum (combat.md, 0x494A8) on all four facings, the special devices (0x4C9F6: cloak from specials 6 / 23,
  holders reset, specials 16 / 12 mark the beam / missile slots). A ship without special 23 sets the real-attack byte.
- **The defender's net** (0x3868F, flag 0): when the defender (an empire) has the net at the star, every attacker record
  is hit with the chance of its hull class (`combat.net_chance`): its shields drop to 0 and it takes 20-point hits until
  `rnd(401) + 149` points are spent or it is dead (destroyed records get removed 5; survivors get their shields back);
  the result becomes -1, and when every ship was destroyed the battle is over without the screen (*verified (oracle)*: the
  hits 2026-12-24, #808; the end 2026-12-25, #1105: 60 battles at a colony with the net, one to three small attackers: in the 12 where it took them all a message box, text 0x52, and neither
  music nor screen nor a round, result -1; where some were left text 0x53 and the screen, or none when the colony had no defence, below).
- **No battle:** when no defender ship is a warship (kind 0), the net did not end it, it is not the extra star and the
  colony (if any) has no defence building (40, 47, 8, 41, 26, 27, 42), the attacker wins (result 1) without the screen.
- **Fighter weapons:** for each side below 9 the best point-defence beam (a known kind-0 weapon with modifier bit 4, by
  top damage; 3 none, 4 for non-players) and the best bomb.
- **Defender ships:** sorted the same way (in place) and loaded like the attacker's; then the planet slot
  (`tactical_load_planet_slot` 0x4AA36, record 0): owner, the planetary shield of building 28 / 23 / 24 (points from
  `combat.planet_shield`, the shield type byte = the building id) plus the shield level of the defender's best ship
  shield on facing 0 only, best computer and armour of the owner, hull class 5, no specials; weapons by building: 27 =
  the best beam (modifiers by the defender's miniaturization level of the weapon, cut to its allowed mask; count 225 /
  its space) and the favourite point-defence beam (75 / space), 42 = one weapon 0x26, 47 = two fighter slots (by the
  owner's technologies), 26 = the best missile (300 / space, two slots of half from 11 on, ammunition 125, mods 0x400
  added); special 5 when it has weapons and the defender knows that technology; then its internal systems. Without a
  colony the slot belongs to side 8 and is removed. An orbital base of the colony's station building 40 / 8 / 41 follows
  as one more record (`tactical_load_orbital_base` 0x4BBD5): computer, armour and shield of the defender, structure and
  armour from the hull table rows 6..8 (armour x3 and up to 8 specials from the defender's technologies, structure +
  armour bonus percent, x3 with special 27), weapons from the hull space (x 5/4 with one technology): heavy beams from a
  quarter, beams and point defence from an eighth each (99 per slot), missiles from the second half (30 per slot); hull
  class 2..4 (its internal systems read the rows of those classes), marines of its row.
- **Ordnance** (0x35F0A): 100 + the best ordnance bonus of the officers of each side (their second skill pair).
- **Special devices** of every record again (0x4C9F6, the planet slot too).
- **Deployment** (`tactical_deploy_ships` 0x49043): the planet slot at x 0x41 (the attacker is the viewer, the current
  player) or 10, y 0x22. The records are sorted by hull class (the planet slot as 100, records without a drive as 99, so
  they come first; afterwards every record without a drive gets the hull class of the last such record, a quirk).
  Records without a drive stand next to the planet (x + 11 or - 4, y + 1). The attacker's ships fill columns at x 0x19
  (viewer) or 0x37, the defender's at the other: alternately downwards from row 0x22 and upwards, by their size in cells
  (1, 2, 3 for hull classes 0, 1..2, 3..5) + 1, a new column 3 cells further out (towards the own edge) when a column is
  full; a defender cell is taken only where it does not overlap the planet's square (3, 4, 6, 7, 8 cells by planet size)
  or the base (0x48F49). For a ship above the middle the test asks with the row of the next ship below (*verified (oracle)*
  2026-12-27, 56 invented fleets of 20 to 98 ships; our program asked with the ship's own row until then, #1633). Facing 0 for the viewer's side, 8 for the other. So the deployment depends on the viewer.
- AUTO words 0, scan 0, the winner check (a defender without ships or defences loses at once).

**End** (after the loop): the population lost (start - now), then `tactical_end_of_combat` (0x4B184) with the star, that
loss and the result (winner = the defender for a negative result, nobody for 666, else the attacker):

1. Per record (from 1): special devices reset. A record without a drive (a base) that was destroyed or is no longer the
   defender's: the colony loses its station building (0x145EA, building 40, 8 or 41). Else a record destroyed (removed 5
   and not retreating 2), departed but not the winner's, or a monster side's ship taken over: removed 5, its hull class
   plus 1 and `2 << hull class` count for its side's losses; its officer, unless unavailable, goes to the hire pool, else
   stays with the empire when it knows the technology of player byte +0x1CA (kept for re-housing, the ship's officer
   word cleared) or leaves the game. Else (a surviving ship) it is fully repaired (but the units of its weapon slots, original-bugs.md D35) when it has special 3, an officer with
   an engineering bonus, or its empire has the repair technology (+0x11B) or trait (+0x8B0); then it is written back
   (`tactical_unload_ship` 0x4B9E1: drive points raised until the speed is positive - for ever when no drive gives the ship a speed, original-bugs.md L10; each question for the speed also clears the mark of a ship that got away, M77 -, owner, weapon counts, damaged
   specials, structure and armour damage, computer damage 0, shield and drive damage percents).
2. When the attacker is an empire: the biological weapon penalty (`ColonyLoss::biological_penalty`), and between two empires each
   side's loss counter of the other (+0x6EF + 2 x side) grows by its losses; with the real-attack byte the relations
   event 10 (-10000, star, population lost) when population was lost and event 11 (-15 x defender hull classes lost).
3. The winner's officers on surviving ships gain experience: half the sum of (hull class + 1) of the ships the other side
   lost, at least 1 (oracle-verified 2026-12-18; until then the attacker's officers wrongly got the full sum); kept officers are re-housed on a ship of their empire without an officer
   (else the pool when their empire still has a ship there, else they leave the game).
4. Destroyed ships leave the campaign (their officer to the pool); the winner's surviving ships gain the
   same experience as the officers.
5. A colony left without population, not an outpost and without any building is destroyed.
6. After it: the monster updates (a beaten roaming monster side), the screen restored; result 666 becomes 0.

The C++ AUTO battle of the turn (`run_tactical_battle`) runs set-up, `TacticalBattle::play` and this end; on a path the
battle does not model it changes nothing and the turn falls back to the auto-resolve (turn-sequence.md section 9). The
fleet arrays come back sorted as the original leaves them.

**Method and result (verified 2026-12-17).** `original/tools/oracle/tactical_setup_ref.py`
([`../tools/tactical-setup-ref.md`](../tools/tactical-setup-ref.md)) runs the original's whole combat routine on saves
with ships moved to a star, colony defences and treaties changed, both viewers and random settings: the set-up as
original code up to the loop head (state written), the round loop as original code with AUTO for both sides, the end of
combat, and the save after it. Only the screen is replaced (no-ops patched over the routines, the LBX loader hands out
the player's own entries, the picture loader the header) plus a few logged stand-ins. `tests/sim/
tactical_setup_played_test.cpp` (`OPENMOO2_TACTICAL_SETUP_CASES`) runs `run_tactical_battle` on the same saves and
compares the set-up state (records, globals, random state), the state at the loop end and every byte of the campaign
tables after the end. Result (2026-12-17, 97 battles from
7 saves, seeds 11 and 12): **all 97 set-ups equal** (records, globals, random state; the words the
set-up leaves to the round loop, the screen's picture pointer and the base names are taken from the original's
state); 54 battles ended within the budget: **24 of them played by the C++ AUTO battle with the same result, the same
state at the loop end and the same campaign tables and random state after the end**; the other 30 reach a path the
round loop does not model (missiles or fighters in flight, sphere weapons) and fall back to the auto-resolve. With the
stack battles of section 14 merged (2026-12-17): **43 of the 54 played by the C++ with the same result, loop-end state,
campaign tables and random state**; with the sphere weapons (section 16, 2026-12-18) **all 54**, none falls back. Battles at colonies with strong bombers (2026-12-18, `--bombs
--colony-real`, seeds 31 and 41): 56 of 56 set-ups and **65 of 65 ends equal**, none fell back. The DOSBox capture of the recorded battle (cap-tac3, section 1) gives
the same records, deployment and globals as the C++ set-up from its save, except the screen's picture pointer (+0xC6)
and the tables the turn's earlier steps change.

Not ported (the turn falls back to the auto-resolve): network play and every path the round loop does not model
(section 8). The battle at the extra star: section 17. Battles the original does
not end within the oracle's instruction budget (most battles with colony defences or many ships: the computer player's
estimates are costly to emulate) are compared up to the set-up.

## 14. Battles with missiles, fighters and a colony (2026-12-17, #187 part 5)

**Captures** (`tactical_capture.py`, English 1.31, headless; saves edited locally):

| Battle | Set-up | Reference executor |
|---|---|---|
| colony | the colony save of [`turn-sequence.md`](turn-sequence.md) 3a (two human frigates attack an AI home colony with all four defences and one base; the planet is clicked in the select-combat dialog) | defender wins (-1) after 2 rounds, **480 main-stream draws equal to the recording, same end state** |
| missiles | the AUTO battle save, the human frigates with missile slot `weapon #14` x2 and torpedo `weapon #18`, the AI frigate with `weapon #15` (each with a beam) | attacker wins after 2 rounds |
| fighters | the same with fighter slots `weapon #29`, `#30` (human) and `#31` (AI) | attacker wins after 2 rounds |
| mixed | `weapon #16`, the anti-missile `weapon #33` and torpedo `#19` (human), boarding and interceptor fighters `#28`, `#29` (AI) | attacker wins in round 1 |
| the last three with hull class 3 | the same ships as hull class 3 (more structure) | attacker wins after 2, 2 and 3 rounds |

The reference executor needed more screen routines replaced: the palette set-up and its refresh (it waits for the display
retrace), the bitmap drawing of an animation, the drawing of one combat record (the bases turn with a picture of their own)
and of a ship into a bitmap (the fading of an exploding ship),
the "all damage numbers drawn?" test (answers yes; with the drawing replaced the queue never empties) and the time-of-day
read (answers 0; only the stack drawing routine reads it, see below).

**The stack drawing routine reseeds** (0x3dbd1): every third frame tick it saves the random state, seeds the generator with
the time of day + the stack number + the frame tick, draws two `rnd(3)` offsets for the picture, and restores the saved
state. Its draws never reach the main stream; this was the "seed set to a new value" of the colony recording.

**Results (verified 2026-12-17).** The colony battle reproduces its recording draw for draw (above). The model
(`tactical_model.py`, `tactical_play.py`) plays all seven captures (the four above and the missile, fighter and mixed
battles again with hull class 3 ships, 1 to 3 rounds each) to the original's end: same result, rounds, random state and
memory; the per-routine check (`tactical_check.py`) finds 0 mismatches in every routine called, also on variants with
moved ships and on mutated ones (`--variants`, `--mutate`). The C++ port reproduces the seven battles and their variants
(`tactical_cases.py --variants 2 --seed 5`, `--mutate --seed 6`), also played on the tactical screen with AUTO
(`--tactical CASE`, headless). Without game data, the generated unit cases (`tactical_unit_cases.py`) add four invented
battles with missiles, torpedoes and fighters played to the end by the model and the port (ship records, stack records and
the random state compared).

**Launch** (`combat_launch_missile` 0x3c892, [`combat.md`](combat.md) 7e): the fire loop launches a slot of kind 1, 2 or
4 at its target (a torpedo's ammunition becomes the weapon's reload value, the others lose one; the shots are cleared).
With the effects on (word 0x1918f6 = 1; with the fast-forward word set not for weapons 19 and 40) the launch animation
runs instead of an immediate volley.

**Launch animation** (`tactical_launch_fx` 0xaf37e): the stack moves toward the aim point in steps of 12 pixels (36 in
network play or with word 0x19187e = 1) **for 3 steps** only (the loop counts 0, 3, 6 against 8); weapons 19 and 40 move
until they arrive and their flight points become 10000 (the "f" of the torpedo damage loss of combat.md 7). After each
step a target that is gone (a target stack without units, a removed ship) makes the stack look for a new one; an
arrival resolves it at the aim point. Most missiles therefore start flying and arrive in the stack flight of a later turn.

**Stack flight** (`tactical_move_stacks` 0x44ea4, phase 0 at the end of a side's turn): passes over the 300 records are
repeated until a pass leaves every flying stack at its aim point. A stack aimed at a ship with weapon and flight points
flies when its target belongs to the side whose turn ends (fighters returning to a launcher of the other side fly in the
defender's turn; with the initiative option every stack whose counter is not 0xff); it moves by its speed byte toward the
target's centre (`combat_move_missile`, followers move with it). Arrivals (fighters only in flight state 1) are noted
with their target and resolved after the pass when the target did not change; a removed target or a ship of the stack's
own side (except the launcher: fighters coming home reload it) removes the stack instead. **Quirk:** the aim point of
that volley is the target ship's centre unless the stack record **with the note's index** (not the stack's) is aimed at a
stack; then it is the position of the stack with the target's number. Then the turn counters (section 11).

**The volley with the effects on** (`combat_resolve_missile` 0x3d2df): the rules of [`combat.md`](combat.md) 7 and 7b,
plus: the step word 0x1918da is cleared first; after a missile or torpedo volley that did damage to a ship (damage done
plus shield damage above 0) the view snaps to the aim point when the target is not fully on screen (which fills the grid
again, section 10); a destroyed target explodes at its cell. Fighters use their shots as in 7b; a boarding stack
(weapon 28) captures through the ground fight of 7c (0x37da8). After the beams and bombs of other fighters the attack
animation (`tactical_fighter_attack_fx` 0x3e1a4) first snaps the view to the target when it is not on screen (a ship not
fully on screen; for a target stack its cell), which fills the grid again; otherwise the animations change no rule
state (their screen words, the damage-number queue at 0x1955d0 among them, are listed in `SCREEN_ONLY` of the check).

**The weapon 0x26 hit with the effects on** (`combat_special_all_facings` 0xad98a): the view first snaps to a target not
fully on screen (grid filled again), then the hit of 7b.

**Missile impact warning of a move** (`tactical_move_test` 0x3eaa5, with the option word 0x1918c4 = 1, word 0x1918c2 =
0 and the step word not 2): the move is tried first: a turn to the flight direction step by step
(`tactical_rotate_until_blocked` 0x3e7a9: the stacks aimed at the ship, not its own, follow with a step of 5 x their
speed / the ship's speed, at least 2), then the line in steps of 2 pixels (12) with the stacks following (step 2 x speed /
ship speed). When a stack that can harm the ship (0x2aed2) and is in flight arrives, the move ends at the last point whose
cell was legal for the current ship (`tactical_cell_free` 0x3ea09; rounded to its cell toward the end point; the start
when it never left it), or the turn stops one facing before. The stacks' positions and flight points are put back (their
facings, and anything a follower's volley did, stay). A stopped turn costs the turn points to the facing reached and the
ship does not fly; a shortened move flies to the new end. The step word becomes 1 when the move was changed.

**The computer player and stacks:**
- `combat_can_damage_stack` (0x2aed2): a stack can harm ship i when its rated damage (the weapon's maximum; fighters 28:
  100, 29 and 30 the bomb weapon, 31 the fighter beam of the **launcher's** side) is above the shield level of i's
  shield type (0 while i's shield system is down).
- `tactical_ai_stack_target_value` (0x29f1b): units killed = the slots' expected damage at the stack (with range) / hit
  points of a unit (at most the count; a quarter with special 7), x (the rated damage - the ship's own shield level; the
  planet slot: its barrier), the fighters rated with the bomb or beam weapon of the **firing ship's** side; halved for
  missiles; -10000 when not above 0 or when the stack cannot harm its target. `tactical_ai_fire_stack_target` (0x2afa9)
  takes the best stack with units of another side that can harm the ship and is a missile or fighter stack.
- `tactical_stack_strength` (0x2b1fd) for the side mode (section 3): the side's units by type in the order 14, 15, 16, 17,
  29, 30, 31 (x 4), 18, 20 (slots with ammunition, torpedo slots, fighter stacks under way). With missiles or fighters
  the enemy's beam slots that can fire at stacks shoot them down in that order (`tactical_ai_stack_kills` 0x2b7cc at
  range 2: to-hit 40 - range penalty + the stack's defence - the beam attack, at most 95; damage (minimum + maximum) x 5
  less the range loss unless long-range; shots per kill = ceil(hit points x 10 / (damage x (100 - to-hit) / 100))), the
  second value being the beam units left x the beam's maximum; without them the enemy's beam strength. The strength is
  the sum over the types of units x (maximum - the enemy's best shield level; a quarter of the maximum against shield
  type 7). Torpedoes count in the strength but are never shot down and alone do not make a "missile side".
- **Quirk:** the expected damage of a slot at a stack is quartered by special 7 of the **ship with the stack's number**
  (the record block is cleared at the set-up, so numbers past the last ship read 0;
  [`original-bugs.md`](original-bugs.md) Q10).
- `tactical_ai_fighters_out` (0x29480): fighters under way count as ammunition in the out-of-ammunition check.

**Point defence at a stack** (`combat_point_defence_fire` 0x36c9c, combat.md 7) runs as checked by the combat oracle;
it asks the sphere weapon's safety test (0x27f9f) for every slot but uses the answer only for weapon 13 (section 16).

**Beams at a stack** (*verified* 2026-12-19 in the running original, then in the oracle): the fire loop 0x38b5e never
changes the stack's count. Every beam slot ends as soon as its own hits reach the count, and its hits go into a list.
The beam animation (`tactical_beam_effect` 0xa8197) plays the list and takes the hits of each entry off the count; a
stack without units is removed (0x3bc80, which gives the stacks aimed at it a new target). It runs after the last slot,
or before the first shot of a slot that is no beam; several beam slots of one ship therefore all aim at the full stack.
With the effects off or while fast forwarding there is no animation and the count stays
([`original-bugs.md`](original-bugs.md) Q17). Reference cases made before 2026-12-19 replaced the animation by a no-op
and are wrong wherever a beam met a stack.

**The planet slot** (colony battles): its hits and the bombs (`combat_planet_damage`, `combat_planet_salvo`, combat.md
7a) as checked by the combat oracle. The loss of a defence kind (0x3a19e) and the hits on the colony with the effects on (0xdd2f2, through
`TacticalBattle::on_colony_hits`) are ported since 2026-12-18 (combat.md 7h); the Python model still stops there.

## 15. The human side's orders (2026-12-18, #187)

A ship is played by the computer when its owner is no empire (> 7), its player is not human (control byte not 0x64) or
AUTO is on for its side; otherwise the ship turn (0x42f7f, the other branch of section 3) waits in a loop for the player's
input. C++: `TacticalBattle::step()` returns `waiting`, the program gives a `TacticalOrder` to `order()` (a pure command;
`order_check()` tells without changing anything whether it is allowed). Names and arguments in the text form:
[`../tools/tactical-state.md`](../tools/tactical-state.md).

**A pass of the loop:** a ship in stasis loses its entry of the turn order, a dead ship is done by
itself; else the input is read and carried out. A ship that no longer belongs to the side of the running turn (boarding stacks took it while it turned
on the spot) gets no input and keeps its entry: without the initiative option the loop **never ends** when the new owner is a person who plays by hand
(*verified* 2026-12-24, oracle: 0x433ef to 0x4340e, #926); a computer player plays the ship at once in the running turn. When the move points of the (new) current ship changed or a redraw was
asked for, the move grid is filled again.

| Order | Rule |
|---|---|
| move | to a legal cell of the move grid (section 5), with the movement routine of the computer's ships; the ship is done by itself when neither move points nor a loaded slot are left, or when it changed sides on the way |
| turn | towards a cell (the right mouse button); costs what the turn table says |
| fire | at a ship or a stack of the other side: every slot that is on, bears and is in range fires; the ship stays current. A target in stasis: the game asks whether to release it. A cloaked target is refused |
| weapon slot | on (1) -> held for one volley (0; on again after the next shot) -> off (-1) -> on. Switching off a weapon that holds its target (id 0x27) lets its target go. Point defence (0x36c9c) fires at a stack in all three states, only the area weapon 13 stays silent when it is off (oracle, 2026-12-25); Remake: `fix.combat.point_defence_off` |
| wait | the next ship of the turn order first; this one comes again |
| done | flag bit 2 of +0x48, the entry of the turn order becomes -1 |
| select | an own ship acts now. One that was done takes the first free (-1) entry of the turn order and acts again. The planet only while a defence of its colony stands (0x45507); with ship initiative the click does nothing |
| retreat | +0x4b = 1 and done; refused with a dissipator on the other side, without a drive and with speed < 1 |
| board mode, scan mode | two words that exclude each other; both change how the move grid is filled (own cells) |
| raid, capture | in board mode, see below |
| self destruct | the drive is destroyed and the ship explodes (section 9, 11); the planet slot refuses |
| end of turn | all remaining ships of the side are done |
| AUTO | the AUTO word of the side on; the computer plays on from the current ship. A click while it plays takes it back (0x29616, *verified (oracle)* 2026-12-25, all eight combinations): with several people at one computer that of the side whose ship is moving, else that of the player at the screen, whoever moves |
| ignore the impact warning | while a move stops because a missile would hit (the warning stands where the radar is): the next move goes all the way |
| look, scroll | a click on the radar centres the view; the pointer at the screen edge (x < 5, x > 635, y < 5, y > 475) moves it 1 cell a pass, 2 from the 3rd and 3 from the 5th. The view is a word of the battle (sections 10, 12) |

**Boarding** (0x459e7): reach 1 cell; with special 0x23 (transporter) 4 cells, but no shield facing up and no hard shield
on a target that is not adjacent or still moves. Checks in this order: monster, planet, own ship, captured ship, range,
target still moves (without the transporter), no marines, shield, hard shield. The player picks 0 .. half (rounded up) of
the marines and RAID (destroys systems) or CAPTURE (section 11). Special 7 on the target leaves a third of the marines of a
transport; when nobody arrives they are lost, but the ship may board again this turn. One boarding a turn (+0x48 bit 1).

**Teleport** (specials 0x21, 0x16; once a turn, +0x48 bit 0): cells up to 20 away; costs no move points. The special's slot
must work (+0xb8 + slot). Only special 0x21 makes the far cells legal for the pointer. The reach is the larger of 20 and the ship's
movement points on each axis, and holding beams stay on after a jump (*verified* 2026-12-24, oracle; M56, M57 in [`original-bugs.md`](original-bugs.md)).

**Differences kept out of the port:** selecting a ship that is not in the turn order while no entry is free makes the original
read the word before the list; the port refuses. An entry behind the end mark is taken as in the original, but the search for the next ship goes on
at the front from there instead of leaving the memory, and a ship that is still frozen is refused (L15 in [`original-bugs.md`](original-bugs.md)).

**Fighters that wait beside their ship** can keep the flight of the stacks (0x44ea4) from ever ending (*verified (oracle)* 2026-12-27, L17 in
[`original-bugs.md`](original-bugs.md)); the port goes on.

**What the checks of an order leave out** (*verified (oracle)* 2026-12-27, scripted clicks; M78 to M81): a ship taken in this battle can be selected and
fires; raid and capture do not ask whether the ship has boarded already, only the button does; a click on a stack fires in scan and boarding
mode too; with ship initiative the end of the turn leaves the last ship of the round where it is. Each has a switch in the Remake.

**Verified** against the original's own code (reference executor with a scripted input poll,
`original/tools/tactical_order_cases.py`): 91 battles on seven captures with ships of either side moved, changed and equipped at
random, the human as attacker or defender, AUTO switched on in between; 1621 orders of all kinds, refused ones included.
With the initiative option and against monsters: sections 18 and 19.
Random state, every byte of the ship and stack records, the move grid, the current ship and the turn pointer are equal before
every order, result, rounds and the whole state at the end. Only two scratch words are left out at the end (the move grid after
the computer's last ship and the weapon list's redraw word 0x1918f4, which nothing but the drawing reads).

**Verified in the running original** (2026-12-18, headless DOSBox, real mouse clicks, two saves, three battles; the same
orders replayed by the port, tables and random state read from memory before every order):

| Battle | Orders | Before every order | End state |
|---|---|---|---|
| 1 | 15: weapon 2, turn 1, done 4, scan 2, wait 1, move 3, boarding mode 2 | equal | not compared (read after the battle had closed) |
| 2 | 22: weapon 2, done 2, move 1, ignore the impact 1, look 1, fire 15 (the weapon was switched off: no effect) | equal | equal |
| 3 | 30: done 2, move 1, ignore the impact 1, look 1, fire 25 (one missile salvo; the others had no shot left) | equal | equal |

**Verified in the running original again** (2026-12-23, #252; own battles of four cruisers against four at home, every order a real click
or key; replayed by the port, compared before every order and at the end; cases `live-*.ocase`):

| Battle | Orders | Before every order | End state |
|---|---|---|---|
| h1 | 43: done 13, fire 8, at a stack 2, look 4, move 5, scan 2, select 1, turn 3, wait 2, weapon 3 | equal | equal |
| h2 | 39: boarding mode 2, done 7, end the turn 1, fire 11, look 7, move 3, retreat 3, select 1, turn 1, wait 2, weapon 1 | equal | equal |
| h3 | 39: raids, captures, self-destruct, refused boardings, retreat, beam fire | equal after a repair | equal |
| h4 | 2: boarding mode, raid | equal after a repair | equal |
| h5 | 23: select, fire, end the turn, self-destruct, look, raid, scan and boarding mode | equal | equal |
| h9 | 13: fire, at a stack 3, end the turn, done, look | equal | equal |

Together 159 orders; every kind at least three times except ignoring the impact, which did not come up. The repair: the move grid is filled
once more after a message window (`tactical-boarding.md`). The field of a stack holds places of the pointer's **corner**: over an own ship
the pointer is an arrow, so a click a few pixels off a stack can choose the ship below it, in the original as in the remake. Teleport was not clicked live; it is
only compared through the reference executor.

Found on the way: the comparison of the side mode in section 3.

## 16. Sphere weapons (2026-12-18, #187)

Weapons 13 (shots that fly apart in a sphere, also used as point defence), 36 and 44 hit everything around the firing
ship (combat.md 7d). *Verified* against the original's whole combat routine (below).

- **Safety test** (`combat_sphere_weapon_safe` 0x27f9f), asked by the computer before it arms a slot of weapon 13 or 36
  and by the point defence of every ship (also a human's) for weapon 13: each other ship that is not held in stasis
  counts 2 within range 1 and 1 at range 2; the sum is 15 x the enemy's count - 10 x the own count. Missile and fighter
  stacks within range 2 (not torpedoes) add their units for the enemy's (fighters x 5) and take them off for the own
  (fighters x 8). The weapon is fired when the sum is not negative, so also with nobody near.
- **Incoming stacks** (`tactical_ai_stacks_incoming` 0x27f26): the computer does not fire weapon 13 in its own turn while
  an enemy stack that can harm the ship is aimed at it; the weapon is kept for the point defence.
- **Point defence** (0x36c9c): weapon 13 fires at a stack only when its slot was not switched off, the safety test passes
  and the ship is at its own cell (a stack met on the ship's way does not trigger it).
- **Effects on:** the fire loop draws the sphere (0xade18, kinds 0, 1, 2 for weapons 44, 36, 13), which also applies the
  hits, before it asks the special weapon routine.
- **Leftover side modes:** the mode bytes of section 3 step 1 are never cleared between battles
  ([`original-bugs.md`](original-bugs.md) Q14); the C++ keeps them in `TurnState::tactical_side_modes`
  for the battles of one turn.
- **Planet slot:** special weapons are rated with the shield level of the target record, which for the planet slot (and
  for the first stack of a battle, whose number is 0) is a word past the shield table ([`original-bugs.md`](original-bugs.md) Q15).

**Check:** `tactical_setup_ref.py --spheres --colony-real` gives the ships of both sides a sphere weapon in slot 1 and
missiles, torpedoes or fighters in slot 2. Result (2026-12-18, seeds 51 and 61, battles from 9 saves):
**58 of 58 set-ups and 62 of 62 ends equal** (result, loop-end state, campaign tables, random state; battles decided
before the first round count only as ends), none fell back. In the 24 battles of seed 51 the original fired 31 sphere
weapons and the safety test gave both answers. The 97 older cases stay equal, now with 54 of 54 ends.

## 17. The battle at the extra star (2026-12-18, #187)

The star past the last one of the galaxy (number = star count) belongs to side 8. *Verified* in the routine oracle
(whole combat routine and whole turn step 25, below) and in two recorded battles (2026-12-23, `tactical-animations.md`).

- **Who fights:** every fleet in orbit there attacks side 8 in step 25. A human is **not asked** (0xe7cdb answers side 8
  at once, without the star's visit bit), the computer and the monsters pick side 8 as well.
- **Defenders** (0x4D141): the ships at home by hull class 0..4 from the counters (save 0x32856, u16 x 9), **at least
  one of class 4** (the loader writes the missing one into the counter), then a fortress (0x4D18E) that has no drive and
  officer 66. Their equipment is fixed: rule tables `combat.home_ship`, `combat.home_special` and
  `combat.home_weapon` (no fighters among them: *verified* 2026-12-26, memory read at the first round of a battle
  there, two ships of each class and the fortress, no weapon 28 to 31); `combat.home_jammer` gives a ship one more special that gets better with the hull class and the
  difficulty (the fortress is the same at every level). All have computer 5, armour type 6, crew level 3; the ships
  have drive 5. The planet slot (0x4A8D3) is unarmed, without a colony or defences.
- **Set-up:** no nebula, no net, and no "attacker wins without a screen" shortcut: the fortress always fights.
- **Lost ships:** at the end a dead record of side 8 with a drive takes one off the home counter (0x646F9); if a ship of
  that class had been built for an attack (save 0x32868) it moves home instead. Away from the extra star a lost ship
  of side 8 lowers the counters of the built and the sent ships (0x6474B, save 0x3287A).
- **Auto-resolve** (0x3FEF2, Tactical Combat off): the same counters, one record per ship (beam defence of the hull class
  + 95, beam attack + 45, beam bonus 105, shield value 7, the fixed weapons of side 8) and a fortress with the hit
  points of hull class 8 (beam defence + 45, no bombs or specials). Its first two shortcuts are those of every battle.
- **Strengths:** the data pass (turn step 5) leaves out ships at the extra star and on the way there: their strength is 0
  in the ship table and in the empire's power block (+0x5EC), and their automatic equipment is not updated in that step.

**Rules found with these battles** (ships with many weapons and specials; they hold everywhere):

- A reflected beam strikes the firer's shield facing **as seen from the firer** (the bearing to its target).
- **Weapon 0x22** with the effects on turns its target: 8 facing steps (4 at the faster ship flight) plus 19 rolls of
  1..13, and further rolls while the sum modulo 16 is 15, 0 or 1. With the effects off it does not turn it
  ([`original-bugs.md`](original-bugs.md) Q9).
- **Teleporting** (specials 33 and 22) draws 18 numbers from the game's stream for its animation, 8 at the faster flight,
  none while fast forwarding (Q8).
- The **view snaps** to the target also for the energy discharge and the weapons 0x20 (even with the effects off), 0x22,
  0x23, 0x25 and 0x2D, which fills the move grid again (Q9).

**Check:** `tactical_setup_ref.py --home` gives fleets of 2 to 24 large ships at the extra star, random counters and a
random difficulty: **136 of 136 set-ups and 136 of 136 ends equal** (seeds 71, 74, 75 and 76; result, loop-end state, tables, random
state, the three counters). `battle_search_ref.py --home` runs the whole turn step 25: **240 of 240 cases** with 529
battles equal (tables, draws, counters; 200 with the auto-resolve, 40 with a drawn tactical result). **In the program**
(headless): a human fleet at the extra star gets no question, the tactical screen opens with the defenders, and AUTO
plays it to the end; after a victory the turn ends the game.

## 18. Monsters (2026-12-18, #228)

Sides 10 to 14 are the monsters, side 9 is the guardian of star 0; they never have a colony or an AUTO button and are
always played by the computer (sections 3 and 4). What differs from a ship of an empire (*static*, and *verified* in the routine oracle where the check
below met it):

- **Break-up** (0xaec7b): a record whose **first owner** is a monster (10 or above) loses its web damage and is removed
  (removed 5) after an animation; the screen is rebuilt. **No blast** hits the ships around it, whatever destroyed it,
  and no number is drawn from the game's stream. With the effects off every ship just vanishes (section 9). The
  guardian (side 9) explodes like an empire's ship.
- **Taking over ships** (0x29790): after every shot of a ship of **side 11** at a ship in its own computer turn (not at a
  stack, not in point defence), a target that is still there, is no planet, belongs to a side below 9 and has **no
  marines left** changes sides (the take-over of section 11) and stays in the battle: its "departed" byte is cleared, so
  it fights for the monster in the same round. Ships without marines by design (no transport, no troops) are lost to the
  first shot.
- **Fighter values:** the target value of a stack (section 14) rates enemy fighters with the weapon table of the firing
  ship's side. The tables have 9 entries; a monster's side number reads past them: the bombers' weapon of side 10 + k is
  the **interceptors' weapon of player k + 1** as the last battles left it (the tables are never cleared), the
  interceptors' weapon is 0. The C++ keeps the tables in `TurnState::tactical_fighter_*` for the battles of one turn
  ([`original-bugs.md`](original-bugs.md) Q16).
- **A taken ship's fighters that are still flying** count as the monster's: their hit points come from the monster's armour (0), which stops the
  original with a division by zero or in an endless loop ([`original-bugs.md`](original-bugs.md) L7; *verified* in the oracle, 2026-12-24).
- Set-up (structure by kind and guard or roaming, drive), crew and retreat: section 13 and section 4; monsters never
  retreat (the retreat order needs a side 0..7).

**Check** (cases made again on 2026-12-19, after the beam rule of section 14 was found):

- *Routine oracle*, set-up, end state, random state, draws, grid and globals of whole battles, monsters of every kind (the
  guardian and sides 10 to 14, guarding and roaming, against fleets and colonies): without initiative 69 of 69 set-ups and
  70 of 70 ends equal, with initiative 40 of 40 and 39 of 39. Battles with scripted human orders, every order compared:
  39 of 39 without and 20 of 20 with initiative. The turn's battle step end to end with monsters on the map: 11 of 11
  cases (59 battles) without and 12 of 12 (65 battles) with initiative.
  Cases that did not finish in the oracle are left out. Nearly all went over the instruction limit, as in the endless loop
  at the end of a battle ([`original-bugs.md`](original-bugs.md) L10; the two looked at hang there). Two battles (one with
  monsters, one of section 19) stopped at an unmapped address since the beam animation runs as original code; the cause
  was not examined.
- *Running original* (headless DOSBox, real clicks; state and random state before every order): two battles against the
  guardian, one of one order to its end and one of 41 orders. All equal. The second one showed the beam rule.

**Weapons, systems and officers** (*verified (oracle)* 2026-12-27, #1827): 160 whole battles with every beam (1 to 12), the five arcs, every modifier a weapon may have, missiles and torpedoes with theirs, all 38 ship systems of the design screen and
officers of every level, 30 of them against monsters: every set-up and every end equal (`tactical_setup_ref.py --mods --specials --officers`, with `--colony-real`: without it the removal of a colony's building is a stand-in that
leaves a queued ship in the queue which the game takes out).

## 19. The ship initiative option (2026-12-18, #228)

A game setting of version 1.3 and later (option byte 0x191be9 = settings block +0x0D, copied into the word 0x175853 at
the set-up; a load keeps the player's setting and ignores the byte of the save). *Static* from the code, *verified* in the routine oracle (below).

**Round** (0x48beb .. 0x48c35 instead of steps 3 to 8 of section 2):

1. Fleet target -1; **one side turn** (0x42f7f) with phase 0, run as if it were the turn of **player 0**, for the ships
   of both sides. There is no winner check in between.
2. Lasting damage (the web step 0x4a5ce) of the first side, then of the second.
3. One side turn with phase 1 (the ships with special 34). 1.31 does **not** run the vortex step.
4. Winner check and end of the round as in section 2.

**The side turn with the option** (differences to section 3):

- The turn start runs for the ships of both sides. The turn order holds every ship of the battle (the planet slot too),
  sorted by **falling initiative** (speed + beam attack / 10, [`combat.md`](combat.md) 3) with the Watcom library sort;
  ships with the same initiative come in the order that sort leaves them. The tenth is truncated towards 0: attacks 50 and 59 give the
  same value, -9 gives 0 (0x42e66, oracle, 2026-12-25); Remake: `fix.combat.initiative_fraction`.
- Both side modes are set before the first ship acts. The end of a turn of one side (the "end of turn" button) ends only
  that side's ships: the list goes on with the other side.
- After the last ship all stacks fly (section 14: every stack whose counter is not 0xff, both sides' at once), and the
  update after the list (weapon fired state, cloaks, point-defence range) runs for ships of **player 0 only**: the
  cloak counters, the "fired" state and the point-defence range of every other player's ships stay (the stored energy is
  cleared for all ships) ([`original-bugs.md`](original-bugs.md) B7). Who is player 0 decides, not who attacks.
- A vortex victim is held but never destroyed, because its two-turn counter never moves (B8).

**The human's turn** changes with it: his ships come up one by one between the enemy's, a click on another own ship does
**not** select it (the input loop asks the option word first; the port answers `TacticalRefusal::fixed_order`), "wait" sends the
ship to the end of the list, and missiles of both sides fly only at the end of the round.

**The two 1.40b23 changes** are Remake options: `opt.tech.cloak_expires_for_all_players` (the update for every ship, off by
default) and `opt.combat.special_destroys_with_initiative` (the vortex step of each side before its web step, on in
"Recommended"); Classic never has them ([`fixes-140b23.md`](fixes-140b23.md) items 1 and 14).

**Check:** as in section 18. Battles between empires with the option and with cloaks, sphere and hold weapons, extra turns and
teleporters on the ships: 40 of 40 set-ups and 39 of 39 ends equal; the same kind of battle without the option: 29 of 29
and 30 of 30; 70 of 70 battles with scripted human orders and the option. *Running original* with the option on: two battles
between empires, 10 orders to the end of the battle and 59 orders, all equal. The fights with monsters are counted in
section 18.
