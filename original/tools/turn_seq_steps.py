# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""The steps of the original's end-of-turn routine (issue #134, docs/re/turn-sequence.md).

One row per call instruction of the routine (`turn_end_sequence`, 0x136B3): (call site, target routine, our label,
condition, per-player order, model file). Addresses are Ghidra addresses of the English 1.31 EXE. Labels are our own
names (docs/re/labels.csv); *hypothesis* marks a role read from the code only. No game data.
"""
from __future__ import annotations

from typing import NamedTuple


class Step(NamedTuple):
    """One call of the end-of-turn routine: call site, target and our label."""
    site: int
    target: int
    label: str
    cond: str       # condition under which the call runs ('' = always)
    order: str      # per-player / per-record order of the step's own loop ('' = not a per-player step)
    model: str      # model file under original/tools/ ('' = not modelled)
    note: str = ''


STEPS: tuple[Step, ...] = (
    Step(0x136C7, 0x1191CA, 'screen_callback_assign', 'game mode <= 1', '', '', 'installs the progress callback'),
    Step(0x136CC, 0xEEB3A, 'turn_progress_slices', '', 'players ascending', '',
         'hypothesis: share of the progress bar per living empire'),
    Step(0x136E3, 0x63D92, 'fn_invader_turn', 'race 13 option on and their stop byte 0x1911B0 is 0', '', 'invaders.py'),
    Step(0x136E8, 0xDCBB0, 'player_picks_restore', '', 'players descending', '',
         'hypothesis: copies the 31 race pick bytes from +0x8BE to +0x89F once (flag +0x8DE)'),
    Step(0x136ED, 0xD3D34, 'ai_compute_data', '', 'colonies, stars, empires', '',
         'AI data pass; 100 draws rnd(2) through ai_empire_ratings'),
    Step(0x136F2, 0x1FFED, 'diplomacy_pending_actions', '', 'ordered pairs', 'diplomacy.py'),
    Step(0x136F7, 0x1FD80, 'diplomacy_war_memory_update', '', 'AI outer, human inner', '',
         'hypothesis: stores or clears the AI war target/memory (+0x837/+0x847/+0x857) per AI/human pair'),
    Step(0x136FC, 0x5090C, 'diplomacy_turn_begin', '', 'ordered pairs', 'diplomacy.py'),
    Step(0x13701, 0x252A7, 'diplomacy_ai_planner_pass', '', 'AIs and pairs, see diplomacy.md 6', 'diplomacy_ai.py'),
    Step(0x13706, 0x4DD6B, 'diplomacy_attitude_drift', '', 'pairs i < j, then ordered pairs', 'diplomacy.py'),
    Step(0x1370B, 0xD7439, 'ai_leader_turn', '', 'AIs descending (V)', 'leaders.py'),
    Step(0x13710, 0xCFCB6, 'ai_empire_needs', '', 'empires, then ships descending (V)', 'ai_colonies.py'),
    Step(0x13715, 0xD6F67, 'ai_colony_planner_pass', 'personality byte not 100', 'AIs descending (V)',
         'ai_colonies.py'),
    Step(0x1371A, 0xDBB29, 'ai_fleet_pass', '', 'AIs descending (V)', '', 'hypothesis: AI fleet planner and move orders'),
    Step(0x1371F, 0xE67F6, 'ai_colonise_pass', '', 'AIs descending (V)', '',
         'hypothesis: stars held by one empire alone: defence buildings removed, treasury gain'),
    Step(0x13724, 0xDCA69, 'ai_research_pass', '', 'AIs descending (V)', 'research.py',
         'ai_empire_ratings (100 draws rnd(2)), then ai_tech_select per AI'),
    Step(0x13729, 0xEDF92, 'ships_remove_dead', '', 'ships descending', 'turn_small.cpp', 'frees every ship in mode 7 and 8 (mode 5, star word 0xFFFF, the officer back to the pool; verified: same routine as the retreat pass removal)'),
    Step(0x1372E, 0xFD81C, 'reports_clear', '', '', '', 'hypothesis: empties the turn report queue'),
    Step(0x13733, 0x101E77, 'treaty_values_step', '', 'empires descending, partners descending', '',
         'hypothesis: trade / research treaty values grow, then colony counts per empire'),
    Step(0x13738, 0xFFEEA, 'fleet_movement_pass', '', 'ships ascending', ''),
    Step(0x1373D, 0x10192B, 'spy_turn', '', 'empires descending, then shuffled (V)', 'espionage.py'),
    Step(0x13742, 0xE3FDC, 'turn_colony_step', '', 'colonies ascending (V)', 'economy.py'),
    Step(0x13747, 0xE4DC9, 'absorb_pass', '', 'stars, empires', 'council.py'),
    Step(0x1374C, 0xD574D, 'frame_stack_pop', '', '', '', 'hypothesis: pops one saved pointer frame, no game effect'),
    Step(0x13751, 0xE9D62, 'turn_battle_search', '', 'stars descending, opponents by shuffle (V)', 'combat.py', 'ends with the star discoveries 0xE9927 per star descending: one weighted pick per star with a one-shot special and ships of an empire (cash 2/3, markers)'),
    Step(0x13756, 0x2230A, 'random_event_step', '', '', 'events.py'),
    Step(0x1375B, 0x14A27, 'leader_crew_training_step', '', 'ship slots 0..499', 'turn_small.cpp', 'crew experience: +1 (+1 per own colony below with building 38) + the best colony leader skill 22/23 of the empire, capped at 500; level from the thresholds (verified 2026-12-16, tables equal on 3 pairs)'),
    Step(0x13760, 0x206A2, 'event_turn_effects', '', 'event slots', 'events.py'),
    Step(0x13765, 0xED8BF, 'supply_recall_pass', '', 'ships', 'movement.py', 'recall of ships parked beyond supply range (#137, oracle-verified)'),
    Step(0x1376A, 0xE2B31, 'econ_colony_pass', '', 'colonies descending, empires ascending (food), colonies descending, empires ascending (sums) (V)', 'economy.py',
         'first of two passes'),
    Step(0x1376F, 0xE4F49, 'turn_player_economy_step', '', 'empires descending (V)', 'economy.py',
         'includes research_turn_check (research.py)'),
    Step(0x13774, 0xE5097, 'star_blockade_pass', '', 'stars, ships', '',
         'hypothesis: rebuilds the blockade masks, relation events'),
    Step(0x13779, 0xFF212, 'pop_transports_step', '', 'empires descending', '',
         'hypothesis: pop transports in flight: countdown, arrival'),
    Step(0x1377E, 0xE2B31, 'econ_colony_pass', '', 'as above', 'economy.py', 'second pass'),
    Step(0x13783, 0x10011B, 'ship_slots_reserve', '', 'colonies, ships', '',
         'hypothesis: assigns free ship slots to queued ship builds'),
    Step(0x13788, 0x92FDA, 'leader_experience_pass', '', 'leader records', 'leaders.py'),
    Step(0x1378D, 0x934CF, 'leader_timers', '', 'leader records', 'leaders.py'),
    Step(0x13792, 0xED44A, 'colony_ground_pass', '', 'colonies ascending (V)', '',
         'hypothesis: newly integrated colonies: ground fights and messages'),
    Step(0x13797, 0x580F5, 'ships_drive_upgrade', '', 'ships ascending', '',
         'hypothesis: ships take the best known drive of the owner'),
    Step(0x1379C, 0xE64F4, 'star_controller_pass', '', 'stars descending (V)', 'turn_small.cpp', 'controller byte +0x37 of every star (the claim pass 0xE6170), refund of colony bases, then the reservation byte +1 of the free colony slots by free planets, round robin from stardate mod empires (verified 2026-12-16, tables equal on 3 pairs)'),
    Step(0x137A1, 0xEB192, 'contact_recalc', '', 'empires descending, stars descending (V)', 'espionage.py', 'contact rows and range marks rebuilt from the colony pairs (supply range and 1.5 times), new-contact bit +0x58C, then the loss of contacts (verified 2026-12-16, tables equal on 3 pairs)'),
    Step(0x137A6, 0x50B57, 'diplomacy_first_contact', '', 'humans', 'diplomacy.py', 'first meeting of a human with an empire: flag, treaty cleared, bond, relation event or memo; later new contacts: event or memo (no draws; fixes the step 44 draws of two recordings)'),
    Step(0x137AB, 0x10087D, 'star_hold_mask_update', '', 'stars descending, empires descending', ''),
    Step(0x137B0, 0x4EB06, 'diplomacy_ai_messages', '', 'AIs', 'diplomacy_talk.py'),
    Step(0x137B5, 0x4DAB2, 'diplomacy_turn_end', '', 'pairs', 'diplomacy.py'),
    Step(0x137CC, 0x168AF, 'council_trigger', 'game mode 0 and end suppression 0', '', 'council.py'),
    Step(0x137D8, 0x97A66, 'leader_offer_roll', 'loop over all empires', 'empires ascending (V)', 'leaders.py'),
    Step(0x137E9, 0xEF827, 'event_messages', '', 'colonies descending, stars descending (V)', '',
         'hypothesis: messages for the events of the turn (no draws)'),
    Step(0x137F8, 0x92C87, 'leader_stranded_marks', 'data word 0x17C374 == 0', 'stars', '',
         'hypothesis: clears stranded-leader star marks'),
    Step(0x137FD, 0x10208A, 'history_record', '', 'empires', '', 'hypothesis: per-turn graph history block'),
    Step(0x1381B, 0x123E6C, 'mouse_field_table_set', 'data byte 0x194196 == 0', '', '', 'UI only'),
)

BY_SITE = {s.site: s for s in STEPS}
TURN_END_SEQUENCE = 0x136B3
NOISE = {0xFE8BE, 0x129C70}      # run-time helpers called everywhere (stack check, memset): no game step
