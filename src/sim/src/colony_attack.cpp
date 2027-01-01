// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The winner of a battle against a colony (0xE87D2, docs/re/combat.md 7h, issue #187): outposts are destroyed, monster
// sides bomb, a human attacker chooses (hook), a computer attacker takes the colony by mind control, accepts a
// surrender, bombs it down to an invasion that will succeed, destroys it with the planet-destroying weapon, and invades
// with the transports in orbit. Ported in the original's order (addresses in the comments).
#include "openmoo2/sim/colony_attack.hpp"

#include <cstdint>
#include <string>

#include "log_support.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim {

namespace {

// Offsets in the colony, planet, star, player, leader and ship records.
constexpr int kCoOwner = 0, kCoPlanet = 2, kCoOutpost = 6, kCoPopulation = 0xA, kCoPops = 0xC;
constexpr int kPlStar = 2, kPlKind = 4, kPlType = 8, kPlFood = 0xB, kPlSpecial = 0xF;
constexpr int kStSpecial = 0x28, kStMasks = 0x38, kStSurrender = 0x67;
constexpr int kPyControl = 0x28, kPyRange = 0x324, kPyMindPick = 0x8B8, kPyHome = 0x29;
constexpr int kLdKind = 0x23, kLdSkills = 0x26, kLdLocation = 0x35, kLdState37 = 0x37, kLdState = 0x39, kLdOwner = 0x3A;
constexpr int kShHull = 0x10, kShKind = 0x11, kShWeapons = 0x1C, kShOwner = 0x63, kShMode = 0x64, kShStar = 0x65;
constexpr int kHuman = 0x64;
constexpr int kConverterWeapon = 0x26;  // the planet-destroying weapon
constexpr int kRelationsBattle = -10000, kRelationsKind = 10;

// 16-bit reads and writes of the bombing record and the ground side blocks.
int s16(int v) {
    return static_cast<std::int16_t>(static_cast<std::uint16_t>(v));
}
int rec16(const BombRecord& r, int off) {
    return static_cast<std::int16_t>(r[static_cast<std::size_t>(off)] | (r[static_cast<std::size_t>(off) + 1] << 8));
}
void set16(BombRecord& r, int off, int v) {
    r[static_cast<std::size_t>(off)] = static_cast<std::uint8_t>(v & 0xFF);
    r[static_cast<std::size_t>(off) + 1] = static_cast<std::uint8_t>((v >> 8) & 0xFF);
}
int block16(const ground::Block& b, int off) {
    return s16(ground::word(b, off));
}
void block_set16(ground::Block& b, int off, int v) {
    b[static_cast<std::size_t>(off)] = static_cast<std::uint8_t>(v & 0xFF);
    b[static_cast<std::size_t>(off) + 1] = static_cast<std::uint8_t>((v >> 8) & 0xFF);
}

// the per-star presence bytes: +7 = colonies of the empire at the star
void colony_count_add(std::uint8_t* row, int empire, int d) {
    if (empire >= 0 && empire < kMostEmpires) {  // the row has a place for the most empires; no special owner is below
        auto& b = row[static_cast<std::size_t>(empire * kBattlePresenceBytes + 7)];
        b = static_cast<std::uint8_t>(b + d);
    }
}

}  // namespace

ColonyAttack::ColonyAttack(EconomyState& state, const ColonyAttackRules& rules, const ColonyAttackEnv& env,
                           const CampaignCombatEnv& combat_env, int num_stars, int tactical_off)
    : ColonyLoss(state, rules, env), cenv_(combat_env), num_stars_(num_stars), tactical_off_(tactical_off) {}

// ---- 0x4267B
// ---------------------------------------------------------------------------------------------------------
void ColonyAttack::bombardment(BombRecord& rec) {
    // The attacker's warships in orbit at the colony's star.
    const int star = s_.planets.u8(col_planet(bombed_colony(rec)), kPlStar);
    std::vector<int> list;
    for (int i = 0; i < s_.ships.count(); ++i) {  // every slot of the table, as the original
        if (s_.ships.u16(i, kShStar) == star && s_.ships.u8(i, kShKind) == 0 && s_.ships.u8(i, kShMode) == 0 &&
            s_.ships.u8(i, kShOwner) == rec[0]) {
            list.push_back(i);
        }
    }
    if (tactical_off_ == 1) {
        const int hits = campaign_bombardment(s_, list, static_cast<int>(list.size()), bombed_colony(rec), num_stars_,
                                              tactical_off_, *r_.combat, *r_.design, cenv_);
        rec[2] = 1;
        rec[5] = 0;
        set16(rec, 6, 0);
        set16(rec, 3, hits);
    } else {
        env_.tactical_bombardment(list, static_cast<int>(list.size()), rec);
    }
    OPENMOO2_LOG_DEBUG("sim", "colony {}: bombardment by {} ships of empire {}: {} bomb and {} biological hits",
                       bombed_colony(rec), list.size(), rec[0], rec16(rec, 3), rec16(rec, 6));
}

// ---- small tests of the attack
// ----------------------------------------------------------------------------------------
// A ship of the fleet in orbit carries the planet-destroying weapon.
bool ColonyAttack::converter_in_orbit(const std::vector<int>& fleet, int n) const {
    for (int k = n - 1; k >= 0; --k) {
        const int ship = fleet.at(static_cast<std::size_t>(k));
        if (s_.ships.u8(ship, kShMode) != 0) {
            continue;
        }
        for (int w = 0; w < 8; ++w) {  // 0x58270
            if (s_.ships.u16(ship, kShWeapons + 8 * w) == kConverterWeapon) {
                return true;
            }
        }
    }
    return false;
}

// Stars with a colony of the defender inside the attacker's supply range.
int ColonyAttack::enemy_stars_in_range(int attacker, int defender) {
    int n = 0;
    for (int st = num_stars_ - 1; st >= 0; --st) {
        if (s_.stars.mask_has(st, kStMasks, defender) &&
            env_.range_ok(st, attacker, s_.players.i16(attacker, kPyRange))) {
            ++n;
        }
    }
    return n;
}

// Stars where the empire has a colony, its transports (kind 2) that exist, an active officer of its with a skill at a
// star.
int ColonyAttack::stars_of(int player) const {
    int n = 0;
    for (int st = num_stars_ - 1; st >= 0; --st) {
        n += (s_.stars.mask(st, kStMasks) >> (player & 31)) & 1;
    }
    return n;
}

bool ColonyAttack::owns_transports(int player) const {
    for (int i = s_.num_ships - 1; i >= 0; --i) {
        if (s_.ships.i8(i, kShOwner) == player && s_.ships.u8(i, kShKind) == 2 && s_.ships.i8(i, kShMode) < 5) {
            return true;
        }
    }
    return false;
}

constexpr int kMindReader = 48;  // number of the plain skill (mask 0x10000); the better one follows it

bool ColonyAttack::leader_with_skill_at(int player, int skill, int star) const {
    const auto mask = static_cast<std::uint32_t>(r_.leaders->skills[static_cast<std::size_t>(skill)][1]);
    const auto& ld = s_.leaders;
    for (int l = 0; l < 0x43; ++l) {
        if (ld.i8(l, kLdOwner) != s16(player) || ld.u8(l, kLdState) != 1 || ld.u8(l, kLdState37) != 0) {
            continue;
        }
        const bool here = (ld.u8(l, kLdKind) == 0 && s_.ships.u16(ld.i16(l, kLdLocation), kShStar) == star) ||
                          (ld.u8(l, kLdKind) == 1 && ld.u16(l, kLdLocation) == star);
        if (here && (ld.u32(l, kLdSkills) & mask) != 0) {  // 0x9467D
            return true;
        }
    }
    return false;
}

// 0xC622A: an empire with the race pick +0x8B8 and a ship of hull class 2 or more in orbit takes a colony of an empire
// without it, unless one of the owner's officers at the star has skill 0 (the original asks twice for the same skill).
MindControlRefusal ColonyAttack::mind_control_refusal(int attacker, int colony) const {
    if (s_.players.u8(attacker, kPyMindPick) == 0) {
        return MindControlRefusal::no_mind_pick;
    }
    const int star = s_.planets.u8(col_planet(colony), kPlStar);
    bool ship = false;
    for (int i = 0; i < s_.ships.count() && !ship; ++i) {  // 0xC60E9
        ship = s_.ships.u16(i, kShStar) == star && s_.ships.u8(i, kShMode) == 0 &&
               s_.ships.i8(i, kShOwner) == s16(attacker) && s_.ships.u8(i, kShHull) >= 2;
    }
    if (!ship) {
        return MindControlRefusal::no_cruiser;
    }
    const int owner = s_.colonies.i8(colony, kCoOwner);
    // fix.leaders.mind_reader_guard: the two forms of the skill the refusal speaks of.
    const bool readers = r_.leaders->fix_mind_reader_guard;
    if (leader_with_skill_at(owner, readers ? kMindReader : 0, star) ||
        leader_with_skill_at(owner, readers ? kMindReader + 1 : 0, star)) {
        return MindControlRefusal::officer;
    }
    return s_.players.u8(owner, kPyMindPick) == 0 ? MindControlRefusal::none : MindControlRefusal::owner_immune;
}

// 0xE4A09: the defender may give up the star (not its home star, no surrender mark yet, the star in the attacker's
// supply range, and the defender has colonies at another star).
bool ColonyAttack::may_surrender(int star, int defender, int attacker) {
    // The defender gives up the star in exchange for peace.
    if (treaty_locked(s_.players, defender, attacker, env_.stardate)) {
        return false;
    }
    const int home = s_.players.i16(defender, kPyHome);
    if (home != -1 && s_.planets.u8(home, kPlStar) == star) {
        return false;
    }
    if (s_.stars.i8_of(star, kStSurrender, attacker) == defender ||
        s_.stars.i8_of(star, kStSurrender, defender) != -1) {
        return false;
    }
    if (!env_.range_ok(star, attacker, s_.players.i16(attacker, kPyRange))) {
        return false;
    }
    for (int st = num_stars_ - 1; st >= 0; --st) {
        if (s_.stars.mask_has(st, kStMasks, defender) && st != star) {
            return true;
        }
    }
    return false;
}

// 0x4B11E: the other computer empires dislike the use of biological weapons.
void ColonyLoss::biological_penalty(int attacker, int star, int amount) {
    if (layout_of(s_.players).special(attacker)) {
        return;
    }
    for (int p = 0; p < s_.num_players; ++p) {
        if (s_.players.u8(p, kPyControl) != kHuman && p != attacker) {
            const int v = -rnd(10);
            env_.relations(v, attacker, p, 6, star, amount);
        }
    }
}

// 0xCF26E: ten trial ground fights (with the transports arriving next turn); the invasion will succeed when seven of
// them can still be won.
bool ColonyAttack::invasion_will_succeed(int attacker, const std::vector<int>& fleet, int n, int colony,
                                         const std::uint8_t* row) {
    ground::Block a{}, b{};
    invasion_info(fleet, n, colony, a, b);
    // Presence bytes 8 and 9: transports of the attacker that arrive next turn, four troops each.
    const int arriving = s16(row[static_cast<std::size_t>(attacker * kBattlePresenceBytes + 8)] |
                             (row[static_cast<std::size_t>(attacker * kBattlePresenceBytes + 9)] << 8));
    if (arriving > 0) {
        block_set16(a, 0xC, block16(a, 0xC) + arriving * 4);
        a[0x16] = 1;
        block_set16(a, 0xC, block16(a, 0xC) - 2);
    }
    if (block16(a, 0xC) <= 0) {
        return false;
    }
    const ground::Block keep_a = a, keep_b = b;
    int left = 10, wins = 0;
    while (left > 0 && wins < 7 && left + wins >= 7) {
        --left;
        while (a[0x16] < 4 && b[0x16] < 4) {  // 0xEC601
            ground::fight_round(s_.rng, a, b);
        }
        if (a[0x16] < 4) {
            ++wins;
        }
        a = keep_a;
        b = keep_b;
    }
    OPENMOO2_LOG_DEBUG("sim", "colony {}: empire {} wins {} of {} trial invasions", colony, attacker, wins, 10 - left);
    return wins >= 7;
}

// ---- 0xED48B with 0xECE05 ------------------------------------------------------------------------------------------
// The winners stay as the colony's infantry up to its limit. Each four of them, without the first, keep one transport
// with its load, from the last of the fleet on; the other transports are used up.
void ColonyAttack::landing(const ground::Block& a, const std::vector<int>& fleet) {
    auto& col = s_.colonies;
    int troops = s16(block16(a, 0xC) - 1);
    const int c = block16(a, 0x1A);
    const int limit = infantry_limit(c);
    col.w16(c, 0x130, 1);
    for (int k = block16(a, 0x20) - 1; k >= 0; --k) {
        const int ship = fleet.at(static_cast<std::size_t>(k));
        if (s_.ships.u8(ship, kShKind) != 2) {
            continue;
        }
        if (troops < 4) {
            env_.remove_ship(ship);
        } else {
            troops = s16(troops - 4);
        }
    }
    col.w16(c, 0x130, col.i16(c, 0x130) + troops);
    if (col.i16(c, 0x130) >= limit) {
        col.w16(c, 0x130, limit);
    }
    OPENMOO2_LOG_DEBUG("sim", "colony {}: {} infantry after the landing (limit {})", c, col.i16(c, 0x130), limit);
    star_masks(s_.planets.u8(col_planet(c), kPlStar));
}

void ColonyAttack::invade(const std::vector<int>& fleet, int n, int colony, InvasionResult& out) {
    ground::Block a{}, b{};
    invasion_info(fleet, n, colony, a, b);
    out.attacker = a;
    out.defender = b;
    out.seed = s_.rng.seed();  // the ground combat screen replays the fight from here
    out.tech_count = 0;
    while (a[0x16] < 4 && b[0x16] < 4) {
        ground::fight_round(s_.rng, a, b);
    }
    // Byte 0x16 of a side reaches 4 when it has lost.
    OPENMOO2_LOG_DEBUG("sim", "colony {}: invasion by empire {} {}", colony, block16(a, 0),
                       a[0x16] < 4 ? "succeeds" : "fails");
    if (a[0x16] < 4) {
        change_owner(colony, block16(a, 0), &out);
        landing(a, fleet);
    } else {
        s_.colonies.w16(colony, 0x132, block16(b, 0xA));
        s_.colonies.w16(colony, 0x130, block16(b, 0xC));
        for (int k = n - 1; k >= 0; --k) {
            if (s_.ships.u8(fleet.at(static_cast<std::size_t>(k)), kShKind) == 2) {
                env_.remove_ship(fleet.at(static_cast<std::size_t>(k)));
            }
        }
    }
    out.screen_seed = s_.rng.seed();
}

// ---- 0xE87D2
// ---------------------------------------------------------------------------------------------------------
// Outpost, monster or Antaran, human or computer attacker: each takes its own path.
void ColonyAttack::run(const std::vector<int>& fleet, int n, int colony, BattlePresence& presence, int star) {
    const EmpireLayout& lay = layout_of(s_.players);
    if (fleet.empty() || n <= 0) {
        OPENMOO2_LOG_WARN("sim", "colony {}: attack without ships in orbit is ignored", colony);
        s_.notes.emplace_back("colony attack without ships in orbit");
        return;
    }
    rec_.fill(0);  // the original's buffer is cleared for every battle
    inv_ = InvasionResult{};
    std::uint8_t* row = presence.player.at(static_cast<std::size_t>(star)).data();
    const int attacker = s_.ships.i8(fleet.front(), kShOwner);
    const int colony_star = s_.planets.u8(col_planet(colony), kPlStar);
    const int defender = s_.colonies.i8(colony, kCoOwner);
    OPENMOO2_LOG_DEBUG("sim", "colony {} of empire {} at star {}: attacked by empire {} with {} ships", colony,
                       defender, colony_star, attacker, n);
    if (s_.colonies.u8(colony, kCoOutpost) != 0) {  // an outpost is simply gone
        destroy_colony(colony, 1);
        colony_count_add(row, defender, -1);
    } else if (lay.special(attacker)) {
        // monster sides and side 8 bomb
        if (lay.monster(attacker) && some_not_raiding(s_.ships, fleet)) {
            env_.monster_update(attacker, col_planet(colony), -1);
        }
        rec_[0] = static_cast<std::uint8_t>(attacker);
        set_bombed_colony(rec_, colony);
        if (lay.is(SpecialOwner::monster_1, attacker)) {
            set16(rec_, 3, 0x14);  // overwritten by the bombardment (the original's leftover)
            set16(rec_, 6, 0);
        }
        bombardment(rec_);
        apply_bomb_hits(rec_);
        const auto turn_barren = [&] {
            if (rec_[0x42] == 0) {  // the colony lives on
                const int planet = col_planet(colony);
                s_.planets.w8(planet, kPlType, 0);
                s_.planets.w8(planet, kPlFood, 0);
                econ_.environment(colony);
                population_limits(colony);
                env_.colony_calculation(colony);
            }
        };
        if (!human(defender) && rec_[0x41] != 0 && lay.is(SpecialOwner::monster_1, attacker) &&
            r_.combat->fix_waste_for_all) {
            turn_barren();
        }
        if (human(defender) && rec_[0x41] != 0) {
            if (lay.is(SpecialOwner::monster_1, attacker)) {
                env_.screen("monster_clip", colony, attacker);
                turn_barren();
            }
            if (env_.bomb_replay) {
                env_.bomb_replay(rec_);
            }
            env_.screen("bombing", colony, attacker);
        }
        if (rec_[0x42] != 0) {
            destroy_colony(colony, 1);
            if (r_.combat->fix_lost_colony_retreat) {  // 1.31 goes on counting it
                colony_count_add(row, defender, -1);
            }
        }
    } else if (human(attacker)) {
        human_attacker(fleet, n, colony, row);
    } else {
        computer_attacker(fleet, n, colony, row);
    }
    if (lay.is(SpecialOwner::invaders, attacker)) {  // the Antaran raiders leave
        for (int k = n - 1; k >= 0; --k) {
            const int ship = fleet.at(static_cast<std::size_t>(k));
            if (ship_raids(s_.ships, ship)) {  // a raid of the story is counted nowhere, and a held one stays
                if (!ship_held(s_.ships, ship)) {
                    env_.remove_ship(ship);
                }
                continue;
            }
            env_.antaran_restock(s_.ships.u8(ship, kShHull));
            env_.remove_ship(ship);
        }
        auto& np = presence.nonplayer.at(static_cast<std::size_t>(colony_star));
        np = static_cast<std::uint8_t>(np & 0xFE);
    }
}

// A destroyed planet: an asteroid field is left; a find on it is gone, with its mark at the star.
void ColonyAttack::break_up(int planet) {
    s_.planets.w8(planet, kPlKind, 1);
    if (s_.planets.u8(planet, kPlSpecial) != 0) {
        s_.planets.w8(planet, kPlSpecial, 0);
        s_.stars.w8(s_.planets.u8(planet, kPlStar), kStSpecial, 0);
    }
}

// The player decides in the popup until the colony is left, gone or taken.
void ColonyAttack::human_attacker(const std::vector<int>& fleet, int n, int colony, std::uint8_t* row) {
    const int attacker = s_.ships.i8(fleet.front(), kShOwner);
    const int defender = s_.colonies.i8(colony, kCoOwner);
    const int colony_star = s_.planets.u8(col_planet(colony), kPlStar);
    // what the popup shows: the bombs of a trial bombardment (draws), the planet-destroying weapon, the troops
    BombRecord trial{};
    trial[0] = static_cast<std::uint8_t>(attacker);
    set_bombed_colony(trial, colony);
    bombardment(trial);
    const int bombs = rec16(trial, 3) + rec16(trial, 6);
    const bool converter = converter_in_orbit(fleet, n);
    invasion_info(fleet, n, colony, inv_.attacker, inv_.defender);
    ColonyChoice q;
    q.colony = colony;
    q.attacker = attacker;
    q.bombs = bombs;
    q.converter = converter;
    const auto count_troops = [this, &q, attacker, colony] {
        q.troops = block16(inv_.attacker, 0xC);
        for (std::size_t k = 0; k < q.attackers.size(); ++k) {
            q.attackers.at(k) = block16(inv_.attacker, static_cast<int>(0xA + 2 * k));
            q.defenders.at(k) = block16(inv_.defender, static_cast<int>(0xA + 2 * k));
        }
        q.mind_control = mind_control_refusal(attacker, colony);
    };
    count_troops();
    int choice = env_.human_choice(q);
    // The choice plus one: 0 leave, 2 destroy, 3 bomb, 4 invade, 5 mind control.
    for (bool done = false; !done;) {
        OPENMOO2_LOG_DEBUG("sim", "colony {}: empire {} chooses {} (stage {}, {} bombs, {} troops)", colony, attacker,
                           choice, q.stage, q.bombs, q.troops);
        switch ((choice + 1) & 0xFFFF) {
            case 0:  // leave it
                done = true;
                break;
            case 2: {  // destroy the planet
                const int planet = col_planet(colony);
                const int pop = s_.colonies.u8(colony, kCoPopulation);
                destroy_colony(colony, 2);
                env_.screen("planet_destroyed_clip", colony, attacker);
                colony_count_add(row, defender, -1);
                break_up(planet);
                env_.relations(kRelationsBattle, attacker, defender, kRelationsKind, colony_star, pop);
                done = true;
                break;
            }
            case 3: {  // bomb; the popup that follows applies the hits one by one and asks again
                rec_.fill(0);
                rec_[0] = static_cast<std::uint8_t>(attacker);
                set_bombed_colony(rec_, colony);
                const std::uint32_t seed = s_.rng.seed();
                bombardment(rec_);
                invasion_info(fleet, n, colony, inv_.attacker, inv_.defender);
                q.stage = 2;
                count_troops();
                if (env_.human_bombing) {
                    const int bomb_hits = rec16(rec_, 3);
                    const int bio_hits = rec16(rec_, 6);
                    s_.rng.set_seed(seed);  // 0xCBAD0: the hits are drawn from the state before the bombardment
                    choice =
                        env_.human_bombing(q, {[this] { return popup_bomb_hit(rec_); }, &rec_, bomb_hits + bio_hits});
                    set16(rec_, 3, bomb_hits);  // the original counts the hits down outside the record
                    set16(rec_, 6, bio_hits);
                } else {
                    apply_bomb_hits(rec_);
                    q.bombs = 0;
                    choice = env_.human_choice(q);
                }
                env_.relations(kRelationsBattle, attacker, defender, kRelationsKind, colony_star, rec16(rec_, 0xC));
                if (rec_[0x42] != 0) {
                    destroy_colony(colony, 1);
                    done = true;
                    colony_count_add(row, defender, -1);
                } else if (block16(inv_.attacker, 0xC) == 0 && !converter && !mind_control_possible(attacker, colony)) {
                    done = true;
                }
                break;
            }
            case 4: {  // invade
                invade(fleet, n, colony, inv_);
                if (env_.ground_replay) {
                    env_.ground_replay(inv_);
                }
                env_.screen("ground", colony, attacker);  // replays the fight from inv_.seed and restores the state
                if (inv_.tech_count != 0) {
                    if (env_.techs_replay) {
                        env_.techs_replay(colony, attacker, inv_);
                    }
                    env_.screen("captured_tech", inv_.tech_count, inv_.planet);
                }
                env_.relations(kRelationsBattle, attacker, defender, kRelationsKind, colony_star, 0);
                if (s_.colonies.i8(colony, kCoOwner) == attacker) {
                    colony_count_add(row, attacker, 1);
                    colony_count_add(row, defender, -1);
                }
                done = true;
                break;
            }
            case 5: {  // mind control
                change_owner(colony, attacker, &inv_);
                env_.mind_taken(colony, defender, attacker);
                if (inv_.tech_count != 0) {
                    if (env_.techs_replay) {
                        env_.techs_replay(colony, attacker, inv_);
                    }
                    env_.screen("captured_tech", inv_.tech_count, s_.colonies.i16(colony, kCoPlanet));
                }
                env_.relations(kRelationsBattle, attacker, defender, kRelationsKind, colony_star,
                               s_.colonies.u8(colony, kCoPopulation));
                colony_count_add(row, attacker, 1);
                colony_count_add(row, defender, -1);
                done = true;
                break;
            }
            default:  // the original's popup never answers these (it would ask forever)
                OPENMOO2_LOG_WARN("sim", "colony {}: choice {} is not valid, the colony is left alone", colony, choice);
                s_.notes.emplace_back("colony attack: answer " + std::to_string(choice) +
                                      " of the choice is not valid");
                done = true;
                break;
        }
    }
    if (rec16(rec_, 0x3F) != 0) {
        biological_penalty(attacker, colony_star, rec16(rec_, 0x3F));
    }
}

// Mind control if possible; else surrender, bombs (as far as needed for an invasion) or destruction, then invasion.
void ColonyAttack::computer_attacker(const std::vector<int>& fleet, int n, int colony, std::uint8_t* row) {
    auto& col = s_.colonies;
    const int attacker = s_.ships.i8(fleet.front(), kShOwner);
    const int defender = col.i8(colony, kCoOwner);
    const int colony_star = s_.planets.u8(col_planet(colony), kPlStar);
    if (mind_control_possible(attacker, colony)) {
        change_owner(colony, attacker, &inv_);
        env_.mind_taken(colony, defender, attacker);
        colony_count_add(row, attacker, 1);
        colony_count_add(row, defender, -1);
        return;
    }
    const bool converter = converter_in_orbit(fleet, n);
    bool destroyed = false, surrendered = false, own_pops = false;
    for (int k = col.u8(colony, kCoPopulation) - 1; k >= 0; --k) {
        own_pops = own_pops || static_cast<int>(col.u32(colony, kCoPops + 4 * k) & 0xF) == attacker;
    }
    rec_.fill(0);
    rec_[0] = static_cast<std::uint8_t>(attacker);
    set_bombed_colony(rec_, colony);
    bombardment(rec_);
    int bombs = rec16(rec_, 3);
    int bio = rec16(rec_, 6);
    if (bombs != 0 || bio != 0 || converter) {
        if (!human(defender) && s_.difficulty >= 3 && may_surrender(colony_star, defender, attacker) &&
            col.u8(colony, kCoPopulation) * 2 <= bombs) {
            surrendered = true;
        }
        if (surrendered) {
            OPENMOO2_LOG_DEBUG("sim", "colony {}: empire {} surrenders star {} to empire {}", colony, defender,
                               colony_star, attacker);
            s_.stars.w8_of(colony_star, kStSurrender, defender, layout_of(s_.players).handed_over(attacker));
            env_.make_peace(defender, attacker);
        } else {
            const auto hit = [&] {
                if (bio == 0) {
                    const int used = bomb_hit(colony, rec_, bombs);
                    bombs = used == 0 ? 0 : bombs - used;
                } else {
                    --bio;
                    biological_hit(colony, rec_);
                }
            };
            if (own_pops) {
                // bombs fall until an invasion will succeed; a last pop of the attacker's own race is spared when
                // the attacker has transports (or can take the colony by mind control)
                bool success = false, stop = false;
                do {
                    if (invasion_will_succeed(attacker, fleet, n, colony, row)) {
                        success = true;
                    } else {
                        bool spare = false;
                        if (col.u8(colony, kCoPopulation) == 1 &&
                            static_cast<int>(col.u32(colony, kCoPops) & 0xF) == attacker &&
                            s_.players.u8(attacker, 0x27) != 1) {
                            spare = owns_transports(attacker) || (s_.players.u8(attacker, kPyMindPick) != 0 &&
                                                                  s_.players.u8(defender, kPyMindPick) == 0);
                        }
                        if (spare) {
                            stop = true;
                        } else {
                            hit();
                        }
                    }
                } while (!success && !stop && bombs + bio != 0);
            } else if (enemy_stars_in_range(attacker, defender) >= 2 || stars_of(defender) == 1) {
                if (converter) {
                    OPENMOO2_LOG_DEBUG("sim", "colony {}: empire {} destroys the planet", colony, attacker);
                    destroyed = true;
                    const int planet = col_planet(colony);
                    destroy_colony(colony, 2);
                    // The original leaves the planet and shows a human victim nothing (0xE9084); with the rule the
                    // weapon does what it does for a human (#1499).
                    if (r_.combat->computer_destroys_planets) {
                        break_up(planet);
                        if (human(defender)) {
                            env_.screen("planet_destroyed_clip", colony, defender);
                        }
                        env_.planet_destroyed(planet, defender, attacker);
                    }
                } else {
                    apply_bomb_hits(rec_);
                }
            } else {
                bool success = false, stop = false;
                do {
                    if (invasion_will_succeed(attacker, fleet, n, colony, row)) {
                        success = true;
                    } else if (col.u8(colony, kCoPopulation) == 1) {
                        stop = true;
                    } else {
                        hit();
                    }
                } while (!success && !stop && bombs + bio != 0);
            }
            if (rec16(rec_, 0x3F) != 0) {
                biological_penalty(attacker, colony_star, rec16(rec_, 0x3F));
            }
            if (human(defender) && rec_[0x41] != 0) {
                if (env_.bomb_replay) {
                    env_.bomb_replay(rec_);
                }
                env_.screen("bombing", colony, attacker);
            }
            env_.relations(kRelationsBattle, attacker, defender, kRelationsKind, colony_star, rec16(rec_, 0xC));
            if (rec_[0x42] != 0) {
                destroyed = true;
                destroy_colony(colony, 1);
            }
        }
    }
    if (destroyed || surrendered) {
        // 1.31 counts a destroyed colony on when a computer player destroyed it (fix.combat.lost_colony_retreat).
        if (destroyed && r_.combat->fix_lost_colony_retreat) {
            colony_count_add(row, defender, -1);
        }
        return;
    }
    ground::Block a{}, b{};
    invasion_info(fleet, n, colony, a, b);  // 0xCF34C: troops in orbit
    OPENMOO2_LOG_DEBUG("sim", "colony {}: empire {} has {} troops in orbit", colony, attacker, block16(a, 0xC));
    if (block16(a, 0xC) == 0) {
        return;
    }
    invade(fleet, n, colony, inv_);
    if (human(defender)) {
        if (env_.ground_replay) {
            env_.ground_replay(inv_);
        }
        env_.screen("ground", colony, attacker);  // replays the fight and restores the generator
    }
    env_.relations(kRelationsBattle, attacker, defender, kRelationsKind, colony_star, 0);
    if (col.i8(colony, kCoOwner) == attacker) {
        colony_count_add(row, attacker, 1);
        colony_count_add(row, defender, -1);
    }
}

}  // namespace openmoo2::sim
