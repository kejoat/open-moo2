#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Field-level and raw byte-range diff of two Master of Orion II 1.31 save files (SAVEn.GAM).

The layout is the one of docs/re/formats/save.md (header, colony / planet / star / player tables, the rest as raw
ranges). Known fields are named; every other byte that differs is reported as an unknown byte range inside its
element, so nothing is lost. Python 3 stdlib only; no game data is stored here, only offsets and own names.

  py -3 -I original/tools/turncmp/savecmp.py BEFORE.GAM AFTER.GAM [--json] [--ignore 0x43] [--limit 40]

Exit codes: 0 = no difference (after --ignore), 1 = differences found, 2 = usage / file error.
"""
from __future__ import annotations

import argparse
import json
import struct
import sys
from dataclasses import dataclass, field
from pathlib import Path

EXPECTED_SIZE = 208000          # all 1.31 saves seen so far (verified 2026-12-13); other sizes only warn


@dataclass(frozen=True)
class Field:
    """One named field of a record."""
    name: str
    off: int
    size: int
    kind: str = 'u'             # u = unsigned LE integer, i = signed LE integer, s = NUL-terminated text (latin-1), h = hex string


@dataclass(frozen=True)
class Region:
    """A table of the save: start, record size, count and its known fields."""
    name: str
    start: int
    elem_size: int
    count: int
    fields: tuple[Field, ...] = ()
    note: str = ''

    @property
    def end(self) -> int:
        return self.start + self.elem_size * self.count


# Names of fields follow save.md; fields marked (hypothesis) there are still named after the claim.
HEADER = Region('header', 0, 0x25D, 1, (
    Field('header_u32_0', 0x00, 4),
    Field('description', 0x04, 37, 's'),
    Field('stardate_x10', 0x29, 2), Field('stardate_hi', 0x2B, 2),
    Field('game_mode', 0x2D, 1),
    # Settings block (0x2E, 553 bytes, the same block the game keeps in its settings file). A load takes only the new-game
    # parameters below from the save (static, loader's copy routine); the other bytes are the player's own options.
    Field('options_restored', 0x30, 1),
    Field('save_counter', 0x43, 1),
    Field('invaders_enabled', 0x101, 1), Field('difficulty', 0x102, 1), Field('player_count', 0x103, 1),
    Field('galaxy_size', 0x104, 1), Field('galaxy_option', 0x105, 1), Field('tactical_combat_off', 0x106, 1),
    Field('civilization_level', 0x107, 1), Field('galaxy_seed', 0x108, 4),
    Field('rng_seed', 0x257, 4),
    Field('colony_slot_high_water', 0x25B, 2),
))
# Colony fields marked "verified" in save.md were checked with one-action experiments (2026-12-13); the arrays are
# indexed by empire (race) number, so an AI colony shows its entries at other offsets than the human's.
COLONY = Region('colony', 0x25D, 0x169, 250, (
    Field('owner', 0, 1), Field('reserved_for_empire', 1, 1), Field('planet', 2, 2), Field('slot_marker', 4, 2),
    Field('disabled', 6, 1), Field('morale', 7, 1, 'i'), Field('pollution', 8, 2), Field('population', 0x0A, 1),
    Field('specialty', 0x0B, 1),
    # 42 pop entries of 4 bytes (0x0C .. 0xB3); the corpus never fills more than 16 (#100).
    *(Field(f'pop_job{k}', 0x0C + 4 * k, 4) for k in range(42)),
    # Growth accumulators / growth per turn: races 0..7 are the empires, entry 8 and 9 the two special pop kinds.
    *(Field(f'growth_acc_race{k}', 0xB4 + 2 * k, 2) for k in range(10)),
    *(Field(f'growth_race{k}', 0xC8 + 2 * k, 2, 'i') for k in range(10)),
    Field('age_turns', 0xDC, 1),
    Field('food_per_farmer_x2', 0xDD, 1), Field('industry_per_worker', 0xDE, 1), Field('research_per_scientist', 0xDF, 1),
    Field('grows_food', 0xE0, 1), Field('effective_planet_type', 0xE2, 1),
    Field('food', 0xE7, 2), Field('industry', 0xE9, 2), Field('research', 0xEB, 2), Field('bc_gross', 0xED, 2),
    Field('food_upkeep', 0xEF, 1), Field('industry_upkeep', 0xF0, 1), Field('building_upkeep', 0xF2, 1),
    Field('food_received', 0xF3, 2, 'i'), Field('industry_consumed', 0xF5, 2, 'i'),
    Field('bc_net_negated', 0xF9, 2, 'i'), Field('ai_bonus', 0xFB, 1),
    # Pop upkeep groups in half units: food (own race, other races, flagged others, kind 9), industry (own race, kind 8,
    # other races, flagged others), then per race (0..7) food and industry.
    *(Field(f'food_group{k}', 0xFC + k, 1) for k in range(4)), *(Field(f'industry_group{k}', 0x100 + k, 1) for k in range(4)),
    *(Field(f'food_upkeep_race{k}', 0x104 + k, 1) for k in range(8)),
    *(Field(f'industry_upkeep_race{k}', 0x10C + k, 1) for k in range(8)),
    Field('replicated_food', 0x114, 1),
    # Production queue: 7 slots (0x115 .. 0x122), then the last completed item, progress, tax, auto-build flag, carry.
    *(Field(f'queue{k}', 0x115 + 2 * k, 2, 'i') for k in range(7)),
    Field('last_completed', 0x123, 2, 'i'), Field('production_progress', 0x125, 2), Field('tax_bc', 0x127, 2),
    Field('auto_build', 0x129, 1), Field('bought_production', 0x12C, 2),
    Field('integration_progress', 0x12E, 1), Field('integration_state', 0x12F, 1),
    Field('ground_infantry', 0x130, 2, 'i'), Field('ground_tanks', 0x132, 2, 'i'),
    Field('tank_counter', 0x134, 1), Field('infantry_counter', 0x135, 1),
    *(Field(f'building{k}', 0x136 + k, 1) for k in range(49)),
    Field('last_scrap_stardate_x10', 0x167, 2)))
PLANET_COUNT = Region('planet_count', 0x162E7, 2, 1, (Field('planet_count', 0, 2),))
PLANET = Region('planet', 0x162E9, 0x11, 360, (
    Field('colony', 0, 2), Field('star', 2, 1), Field('orbit', 3, 1), Field('kind', 4, 1), Field('size', 5, 1),
    Field('gravity', 6, 1), Field('zone', 7, 1), Field('type', 8, 1), Field('scenery', 9, 1),
    Field('richness', 10, 1), Field('base_food', 11, 1), Field('terraform', 12, 1), Field('size_value', 13, 1),
    Field('constructed', 14, 1), Field('special', 15, 1), Field('unk16', 16, 1)))
STAR_COUNT = Region('star_count', 0x17AD1, 2, 1, (Field('star_count', 0, 2),))
# Star record (#100): masks hold one bit per empire (bit n = empire n). Names from the galaxy generator, the lane /
# colony-summary routines and the corpus (colonized_mask verified on 4914 of 4914 star records).
STAR = Region('star', 0x17AD3, 0x71, 72, (
    Field('name', 0, 15, 's'), Field('x', 15, 2), Field('y', 17, 2), Field('size', 19, 1), Field('owner_mark', 20, 1),
    Field('picture', 21, 1), Field('color', 22, 1), Field('lane_blocked_bits', 0x1F, 9, 'h'),
    Field('special', 0x28, 1), Field('wormhole_partner', 0x29, 1), Field('blockade_mask', 0x2A, 1),
    Field('visited_mask', 0x33, 1), Field('arrival_mask', 0x34, 1), Field('guard_present_mask', 0x35, 1),
    Field('hold_mask', 0x36, 1), Field('controller', 0x37, 1), Field('colonized_mask', 0x38, 1),
    Field('mask_building45', 0x39, 1), Field('mask_group_tech_b4', 0x3B, 1), Field('mask_group_tech_b0', 0x3C, 1),
    Field('mask_tech_aa', 0x3D, 1), Field('mask_tech_63', 0x3E, 1), Field('mask_building3', 0x3F, 1),
    Field('mask_building14', 0x40, 1), Field('ai_target_mask', 0x41, 1),
    *(Field(f'leader{k}', 0x42 + k, 1) for k in range(8))) +
    tuple(Field(f'orbit{k}', 0x4A + 2 * k, 2) for k in range(5)) +
    tuple(Field(f'extra_word{k}', 0x54 + 2 * k, 2) for k in range(8)) +
    (Field('saved_special', 0x64, 1), Field('nebula_flag', 0x6F, 1), Field('artifact_flag', 0x70, 1)))
# Leader table (#44): 67 records of 59 bytes fill the former "unknown after the stars" block exactly (3953 bytes).
LEADER = Region('leader', 0x19A9B, 59, 67, (
    Field('name', 0, 15, 's'), Field('title', 15, 20, 's'), Field('kind', 35, 1), Field('experience', 36, 2),
    Field('skills_common', 38, 4), Field('skills_special', 42, 4), Field('trait_id0', 46, 1), Field('trait_id1', 47, 1),
    Field('trait_id2', 48, 1), Field('picture', 49, 1), Field('rating', 50, 2), Field('assigned', 53, 2),
    Field('timer', 55, 1), Field('level_changed', 56, 1), Field('status', 57, 1), Field('employer', 58, 1)))
# Every table is preceded by a u16 count (verified 2026-12-13 against the in-memory tables, #26/#44): player records
# start at 0x1AA0E (count at 0x1AA0C), ship records at 0x21F58 (count at 0x21F56 = end of the player table).
PLAYER_COUNT = Region('player_count', 0x1AA0C, 2, 1, (Field('player_count', 0, 2),))
DESIGN_BASE, DESIGN_SIZE, DESIGN_SLOTS = 0x326, 99, 6   # ship designs inside the player record (#44)


def _design_fields() -> tuple[Field, ...]:
    """Fields of the design slots inside a player record."""
    out: list[Field] = []
    for k in range(DESIGN_SLOTS):
        b, n = DESIGN_BASE + DESIGN_SIZE * k, f'design{k}_'
        out += [Field(n + 'name', b, 16, 's'), Field(n + 'hull', b + 0x10, 1), Field(n + 'ship_kind', b + 0x11, 1), Field(n + 'range_level', b + 0x12, 1),
                Field(n + 'drive', b + 0x13, 1), Field(n + 'shield', b + 0x14, 1),
                Field(n + 'computer', b + 0x15, 1), Field(n + 'armor', b + 0x16, 1),
                Field(n + 'specials', b + 0x17, 5), Field(n + 'rating', b + 0x5C, 2), Field(n + 'cost', b + 0x5E, 2),
                Field(n + 'combat_speed', b + 0x60, 1), Field(n + 'built_x10', b + 0x61, 2)]
        for j in range(8):          # 8 weapon slots of 8 bytes from +0x1C
            w = b + 0x1C + 8 * j
            out += [Field(f'{n}w{j}_id', w, 2), Field(f'{n}w{j}_count', w + 2, 1), Field(f'{n}w{j}_count2', w + 3, 1),
                    Field(f'{n}w{j}_arc', w + 4, 1),
                    Field(f'{n}w{j}_mods', w + 5, 1), Field(f'{n}w{j}_b6', w + 6, 1),
                    Field(f'{n}w{j}_ammo', w + 7, 1)]
    return tuple(out)


DIPLO_OTHERS = 8                # other-empire index range of the per-pair arrays (#67)
DIPLO_U8_BASE = 0x60F           # u8 arrays of 8 entries, 8 bytes apart: entry [k][other] at 0x60F + 8k + other
DIPLO_K_NAMES = {0: 'war_declared_by_me', 1: 'attitude', 3: 'treaty_state', 4: 'trade_flag', 5: 'research_flag',
                 25: 'reputation_hit', 36: 'trade_volume'}


def _diplomacy_fields() -> tuple[Field, ...]:
    """Fields of a player's relations to the others."""
    out: list[Field] = []
    for o in range(DIPLO_OTHERS):
        out += [Field(f'contact_{o}', 0x584 + o, 1), Field(f'trade_bc_{o}', 0x5A4 + 2 * o, 2, 'i'),
                Field(f'research_rp_{o}', 0x5B4 + 2 * o, 2), Field(f'spy_mode_{o}', 0xE57 + o, 1)]
        for k, n in DIPLO_K_NAMES.items():
            out.append(Field(f'{n}_{o}', DIPLO_U8_BASE + 8 * k + o, 1, 'i' if n == 'attitude' else 'u'))
        out += [Field(f'relation_mod{j}_{o}', 0x68F + 0x10 * j + 2 * o, 2, 'i') for j in range(4)]
    for o in range(5):
        out.append(Field(f'war_pending_{o}', 0x897 + o, 1))
    return tuple(out) + (Field('ignore_mask', 0xE60, 1),)


PLAYER = Region('player', 0x1AA0E, 0xEA9, 8, (
    Field('leader', 1, 20, 's'), Field('tax_percent', 0x31, 1), Field('research_pending', 0x30, 1), Field('race', 0x15, 15, 's'),
    Field('eliminated', 0x24, 1), Field('race_index', 0x25, 1), Field('color_index', 0x26, 1),
    Field('ai_personality', 0x27, 1), Field('control', 0x28, 1), Field('home_planet', 0x29, 2),
    Field('treasury_bc', 0x32, 4),
    Field('population_total', 0xA6, 2), Field('food_produced', 0xA8, 2), Field('industry_total', 0xAA, 2),
    Field('research_total', 0xAC, 2), Field('bc_gross', 0xAE, 2), Field('food_net', 0xB0, 2, 'i'),
    Field('bc_net', 0xB2, 2), Field('bc_upkeep', 0xB4, 4), Field('research_accumulated', 0x1EB, 4),
    Field('research_target', 0x321, 1), Field('research_target_aux', 0x322, 1),
    Field('food_deficit_turns', 0x7EC, 1), Field('government', 0x89F, 1),
    Field('last_hire_stardate', 0xE6A, 2), Field('event_luck_turns', 0xE73, 2), Field('leader_hired_flag', 0xE75, 1),
    # Score parts (hypothesis, static: the four score routines read them) and the history graph data (350 turns each).
    Field('orion_flag', 0x1EF, 1), Field('antares_flag', 0x1F0, 1), Field('council_wins', 0x1F1, 1),
    Field('eliminations', 0x1F2, 1), Field('captured_colonists', 0x202, 2),
    # Economy / empire sums (#68, #100): freighters, command points, pop transports, upkeep parts.
    Field('freighter_capacity', 0x36, 2, 'i'), Field('freighter_spare', 0x38, 2, 'i'), Field('command_points', 0x3A, 2, 'i'),
    Field('command_used', 0x3C, 2, 'i'), Field('food_shipped', 0x3E, 2, 'i'), Field('transport_count', 0x40, 2, 'i'),
    *(Field(f'transport{k}', 0x42 + 4 * k, 4) for k in range(25)),
    Field('upkeep_buildings', 0xB8, 2, 'i'), Field('upkeep_freighters', 0xBA, 2, 'i'), Field('upkeep_ships', 0xBC, 2, 'i'),
    Field('upkeep_spies', 0xBE, 2, 'i'), Field('upkeep_tribute', 0xC0, 2, 'i'), Field('upkeep_officers', 0xC2, 2, 'i'),
    # Research (research.md): repeatable-field completion counters (fields 0x4B..0x52), the cost statistic, flags.
    *(Field(f'repeat_count{k}', 0x21C + k, 1) for k in range(8)), Field('known_tech_cost', 0x224, 4, 'i'),
    Field('research_selector_a', 0x205, 1), Field('research_selector_b', 0x206, 1), Field('tech_gained_flag', 0x323, 1),
    Field('ai_target_star', 0x59E, 1), Field('research_fallback_flag', 0x59D, 1),
    Field('fields_researched', 0x5E8, 2), Field('hull_size_sum', 0x5EA, 2), Field('big_colonies', 0x60C, 2),
    # Race picks (30 bytes): signed percent / flag bytes read by the economy, research, combat and growth routines.
    *(Field(n, 0x8A0 + k, 1, 'i') for k, n in enumerate((
        'pick_growth', 'pick_food', 'pick_industry', 'pick_research', 'pick_tax', 'pick_defense', 'pick_attack',
        'pick_ground', 'pick_8a8', 'pick_light_gravity', 'pick_heavy_gravity', 'pick_water_dweller', 'pick_underground',
        'pick_8ad', 'pick_8ae', 'pick_8af', 'pick_half_upkeep', 'pick_no_food_upkeep', 'pick_integration_slow',
        'pick_integration_fast', 'pick_random_research', 'pick_free_research', 'pick_pollution_proof', 'pick_trade', 'pick_8b8',
        'pick_event_luck', 'pick_8ba', 'pick_8bb', 'pick_fast_ships', 'pick_veteran'))),
    Field('tribute_received', 0xE78, 4), Field('ai_strength', 0x324, 2),
    *(Field(f'stamp_x10_{k}', 0x229 + 4 * k, 4) for k in range(8)),
    *(Field(f'relation_tally_{k}', 0x5EC + 4 * k, 4) for k in range(8)),
    *(Field(f'history{k}', 0x8DF + 0x15E * k, 350, 'h') for k in range(4))) +
    tuple(Field(f'area_state{k}', 0xC4 + k, 1) for k in range(83)) +
    tuple(Field(f'tech_state{k}', 0x117 + k, 1) for k in range(212)) + _design_fields() + _diplomacy_fields())
SHIP_COUNT = Region('ship_count', 0x21F56, 2, 1, (Field('ship_count', 0, 2),))
# Ship table: 500 slots of 0x81 bytes (verified 2026-12-13: free slots all read mode 5 up to the last one).
def _ship_design_fields() -> tuple[Field, ...]:
    """The first 0x63 bytes of a ship record are a copy of a design record (#100: equal to one of the owner's six design
    slots in 1703 of 2518 ship records of the corpus, the others differ by refits); same field offsets as _design_fields."""
    out = [Field('hull', 0x10, 1), Field('ship_kind', 0x11, 1), Field('range_level', 0x12, 1), Field('drive', 0x13, 1),
           Field('shield', 0x14, 1), Field('computer', 0x15, 1), Field('armor', 0x16, 1), Field('specials', 0x17, 5, 'h')]
    for j in range(8):
        w = 0x1C + 8 * j
        out += [Field(f'w{j}_id', w, 2), Field(f'w{j}_count', w + 2, 1), Field(f'w{j}_count2', w + 3, 1),
                Field(f'w{j}_arc', w + 4, 1), Field(f'w{j}_mods', w + 5, 1), Field(f'w{j}_b6', w + 6, 1), Field(f'w{j}_ammo', w + 7, 1)]
    return tuple(out)


# Ship table: 500 slots of 0x81 bytes (verified 2026-12-13: free slots all read mode 5 up to the last one). #100: the record
# starts with a design copy (name 16 bytes, hull ... weapon slots, as the design record), then the ship's own state.
SHIP = Region('ship', 0x21F58, 0x81, 500, (Field('name', 0, 16, 's'),) + _ship_design_fields() + (
    Field('picture', 0x5C, 1), Field('owner_copy', 0x5D, 1), Field('cost', 0x5E, 2), Field('combat_speed', 0x60, 1),
    Field('built_x10', 0x61, 2), Field('owner', 0x63, 1), Field('mode', 0x64, 1), Field('star_or_trip', 0x65, 2),
    Field('x', 0x67, 2), Field('y', 0x69, 2), Field('trip_flag', 0x6B, 1), Field('trip_turns', 0x6C, 1),
    Field('trip_turns_left', 0x6D, 1), Field('damage_shield_pct', 0x6E, 1), Field('damage_drive_pct', 0x6F, 1),
    Field('damage_computer', 0x70, 1), Field('crew_level', 0x71, 1), Field('crew_experience', 0x72, 2),
    Field('leader', 0x74, 2, 'i'), Field('damaged_specials', 0x76, 5, 'h'), Field('armor_damage', 0x7B, 2),
    Field('structure_damage', 0x7D, 2), Field('ai_task', 0x7F, 1), Field('new_this_turn', 0x80, 1)))
# Tables after the ship table (#77, 2026-12-15). The order and sizes are the loader's own read sequence (static, and the
# sum reaches the reserved block at 0x32898 exactly); the fields come from the routines that use each table.
POPUP_BOX = Region('popup_box', 0x31B4C, 0x1C, 5)
POPUP_ORDER = Region('popup_order', 0x31BD8, 10, 1, tuple(Field(f'order{k}', 2 * k, 2) for k in range(5)))
GALAXY = Region('galaxy', 0x31BE2, 0x22, 1, (
    Field('current_player', 0, 2), Field('whole_galaxy_scale', 2, 2), Field('zoom_cap', 4, 2, 'i'),
    Field('map_background', 6, 1), Field('galaxy_width', 7, 2), Field('galaxy_height', 9, 2), Field('fleet_icon_count', 11, 2),
    *(f for k in range(4) for f in (Field(f'nebula{k}_x', 13 + 5 * k, 2), Field(f'nebula{k}_y', 15 + 5 * k, 2),
                                    Field(f'nebula{k}_kind', 17 + 5 * k, 1))),
    Field('nebula_count', 0x21, 1)))
HISTORY_HEAD = Region('history_head', 0x31C04, 2, 1, (Field('history_step', 0, 2),))
TURN_COUNTER = Region('turn_counter', 0x31C06, 2, 1, (Field('turn_number', 0, 2),))   # verified 1..32 (#44, #77)
HISTORY_MAX = Region('history_max', 0x31C08, 8, 1, tuple(Field(f'history_max{k}', 2 * k, 2) for k in range(4)))
REPORT_COUNT = Region('report_count', 0x31C10, 2, 1, (Field('report_count', 0, 2),))
REPORT = Region('report', 0x31C12, 19, 50)
REPORT_FLAGS = Region('report_flags', 0x31FC8, 18, 1, (
    Field('reports_done', 0, 1), *(Field(f'interesting{k}', 1 + k, 1) for k in range(8)),
    *(Field(f'done_colonize{k}', 9 + k, 1) for k in range(9))))
EVENT = Region('event', 0x31FDA, 9, 36, (
    Field('subject', 0, 1), Field('state', 1, 1), Field('timer', 2, 1), Field('target', 3, 2),
    Field('amount_a', 5, 2, 'i'), Field('amount_b', 7, 2, 'i')))
MSG = Region('msg', 0x3211E, 18, 100, (Field('kind', 0, 1), Field('priority', 1, 1)))
MSG_STATE = Region('msg_state', 0x32826, 24, 1, (
    *(Field(f'msg_first{k}', k, 1) for k in range(8)), *(Field(f'msg_capacity{k}', 8 + k, 1) for k in range(8)),
    *(Field(f'msg_count{k}', 16 + k, 1) for k in range(8))))
MSG_FLAGS = Region('msg_flags', 0x3283E, 2, 1, (Field('msgs_shown_mask', 0, 1), Field('displayed_news', 1, 1)))
COUNCIL = Region('council', 0x32840, 16, 1, (
    Field('council_session', 0, 2), Field('next_council_turn', 2, 2), Field('invader_strength_level', 4, 2),
    Field('invader_invasion_chance', 6, 2), Field('save_block_code', 8, 2), Field('last_event_stardate', 10, 4),
    Field('event_delay', 14, 2)))
INVADERS = Region('invaders', 0x32850, 0x42, 1, (
    Field('invasion_pressure', 0, 2), Field('offense_points', 2, 2), Field('defense_points', 4, 2),
    *(Field(f'defense_ships{k}', 6 + 2 * k, 2) for k in range(9)),
    *(Field(f'offense_ships{k}', 0x18 + 2 * k, 2) for k in range(9)),
    *(Field(f'offense_deployed{k}', 0x2A + 2 * k, 2) for k in range(9)),
    Field('invasion_stopped', 0x3C, 1), Field('last_attack_stardate', 0x3D, 4), Field('player_mask', 0x41, 1)))
MAP_VIEW = Region('map_view', 0x32892, 6, 1, (Field('view_scale', 0, 2), Field('view_x', 2, 2), Field('view_y', 4, 2)))
TAIL_START = PLAYER.end         # 0x21F56 (u16 ship count, then the ship table to 0x31B4C)
REGIONS = (HEADER, COLONY, PLANET_COUNT, PLANET, STAR_COUNT, STAR, LEADER, PLAYER_COUNT, PLAYER, SHIP_COUNT, SHIP,
           POPUP_BOX, POPUP_ORDER, GALAXY, HISTORY_HEAD, TURN_COUNTER, HISTORY_MAX, REPORT_COUNT, REPORT, REPORT_FLAGS,
           EVENT, MSG, MSG_STATE, MSG_FLAGS, COUNCIL, INVADERS, MAP_VIEW)


def _value(buf: bytes, base: int, f: Field):
    """Reads one field of a record as number, text or hex."""
    raw = buf[base + f.off: base + f.off + f.size]
    if f.kind == 's':
        return raw.split(b'\0', 1)[0].decode('latin-1')
    if f.kind == 'h':
        return raw.hex()
    return int.from_bytes(raw, 'little', signed=f.kind == 'i')


def _ranges(offsets: list[int], gap: int = 4) -> list[tuple[int, int]]:
    """Sorted byte offsets -> inclusive ranges, merging neighbours at most `gap` apart."""
    out: list[list[int]] = []
    for o in offsets:
        if out and o - out[-1][1] <= gap:
            out[-1][1] = o
        else:
            out.append([o, o])
    return [(a, b) for a, b in out]


def parse_ignore(specs: list[str]) -> set[int]:
    """'0x43' or '0x10-0x1f' (inclusive) -> set of absolute offsets to ignore."""
    out: set[int] = set()
    for s in specs:
        lo, _, hi = s.partition('-')
        try:
            a = int(lo, 0)
            b = int(hi, 0) if hi else a
        except ValueError as e:
            raise ValueError(f'bad --ignore value {s!r} (use 0x43 or 0x10-0x1f)') from e
        if b < a:
            raise ValueError(f'bad --ignore range {s!r}: end before start')
        out.update(range(a, b + 1))
    return out


def diff_saves(a: bytes, b: bytes, ignore: set[int] | frozenset[int] = frozenset()) -> dict:
    """Compare two saves. Returns a JSON-ready dict (schema in README.md)."""
    n = min(len(a), len(b))
    changed = [i for i in range(n) if a[i] != b[i] and i not in ignore]
    changed_set = set(changed)
    result: dict = {'size_a': len(a), 'size_b': len(b), 'size_equal': len(a) == len(b),
                    'changed_bytes': len(changed), 'ignored_offsets': len(ignore), 'regions': [], 'raw_ranges': []}
    claimed: set[int] = set()
    for reg in REGIONS:
        elements = []
        reg_changed = 0
        for idx in range(reg.count):
            base = reg.start + idx * reg.elem_size
            offs = [o for o in range(base, min(base + reg.elem_size, n)) if o in changed_set]
            if not offs:
                continue
            reg_changed += len(offs)
            known: set[int] = set()
            fields = []
            for f in reg.fields:
                span = range(base + f.off, base + f.off + f.size)
                if any(o in changed_set for o in span):
                    known.update(span)
                    fields.append({'field': f.name, 'offset': f.off, 'before': _value(a, base, f),
                                   'after': _value(b, base, f)})
            unknown = [o for o in offs if o not in known]
            elements.append({
                'index': idx, 'offset': base, 'fields': fields,
                'unknown': [{'offset': lo - base, 'length': hi - lo + 1, 'before': a[lo:hi + 1].hex(),
                             'after': b[lo:hi + 1].hex()} for lo, hi in _ranges(unknown)]})
        claimed.update(range(reg.start, reg.end))
        if elements:
            result['regions'].append({'name': reg.name, 'start': reg.start, 'end': reg.end,
                                      'changed_bytes': reg_changed, 'elements': elements})
    rest = [o for o in changed if o not in claimed]
    for lo, hi in _ranges(rest, gap=8):
        result['raw_ranges'].append({'start': lo, 'end': hi, 'length': hi - lo + 1,
                                     'before': a[lo:hi + 1].hex(), 'after': b[lo:hi + 1].hex(),
                                     'region': 'tail' if lo >= TAIL_START else 'other'})
    if len(a) != len(b):
        result['size_note'] = f'sizes differ: {len(a)} vs {len(b)}; only the first {n} bytes were compared'
    result['identical'] = not changed and len(a) == len(b)
    return result


def _short(v, n: int = 40) -> str:
    """repr() of a field value for the text summary; long hex arrays keep only their start (--json has everything)."""
    t = repr(v)
    return t if len(t) <= n else t[:n - 3] + "...'"


def summary(res: dict, limit: int = 40) -> str:
    """Short text summary of a diff_saves() result."""
    lines = []
    if res['identical']:
        lines.append(f"identical ({res['size_a']} bytes" +
                     (f", {res['ignored_offsets']} offsets ignored" if res['ignored_offsets'] else '') + ')')
        return '\n'.join(lines)
    lines.append(f"{res['changed_bytes']} bytes differ (sizes {res['size_a']} / {res['size_b']})")
    if 'size_note' in res:
        lines.append(res['size_note'])
    for reg in res['regions']:
        lines.append(f"- {reg['name']}: {reg['changed_bytes']} bytes in {len(reg['elements'])} element(s)")
        for el in reg['elements'][:limit]:
            parts = [f"{f['field']} {_short(f['before'])}->{_short(f['after'])}" for f in el['fields']]
            parts += [f"+0x{u['offset']:x}[{u['length']}] {u['before']}->{u['after']}" for u in el['unknown'][:6]]
            more = len(el['unknown']) - 6
            lines.append(f"    #{el['index']} @0x{el['offset']:x}: " + '; '.join(parts) +
                         (f'; ... {more} more range(s)' if more > 0 else ''))
        if len(reg['elements']) > limit:
            lines.append(f"    ... {len(reg['elements']) - limit} more element(s)")
    raw = res['raw_ranges']
    if raw:
        total = sum(r['length'] for r in raw)
        lines.append(f'- raw ranges outside the described tables: {len(raw)} range(s), {total} bytes')
        for r in raw[:limit]:
            lines.append(f"    0x{r['start']:x}-0x{r['end']:x} ({r['length']}, {r['region']}): "
                         f"{r['before'][:24]} -> {r['after'][:24]}" + ('...' if r['length'] > 12 else ''))
        if len(raw) > limit:
            lines.append(f'    ... {len(raw) - limit} more range(s)')
    return '\n'.join(lines)


def load_save(path: str) -> bytes:
    """Reads a save and checks its size."""
    p = Path(path)
    try:
        data = p.read_bytes()
    except OSError as e:
        raise SystemExit(f'savecmp: cannot read {p}: {e}') from e
    if len(data) != EXPECTED_SIZE:
        print(f'savecmp: warning: {p} has {len(data)} bytes, expected {EXPECTED_SIZE} (1.31 save)', file=sys.stderr)
    return data


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('before')
    ap.add_argument('after')
    ap.add_argument('--json', action='store_true', help='print the full diff as JSON instead of the text summary')
    ap.add_argument('--ignore', action='append', default=[], metavar='OFF[-OFF]',
                    help='ignore these absolute offsets, e.g. 0x43 (repeatable)')
    ap.add_argument('--limit', type=int, default=40, help='elements / ranges shown per section in the text summary')
    a = ap.parse_args(argv)
    try:
        ignore = parse_ignore(a.ignore)
    except ValueError as e:
        print(f'savecmp: {e}', file=sys.stderr)
        return 2
    res = diff_saves(load_save(a.before), load_save(a.after), ignore)
    print(json.dumps(res, indent=1) if a.json else summary(res, a.limit))
    return 0 if res['identical'] else 1


if __name__ == '__main__':
    sys.exit(main())
