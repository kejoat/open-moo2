#pragma once
// Shared by the combat tests: the classic combat rules from data/rules, the parser of the generated cases
// (tests/sim/combat_cases_*.inc, original/tools/combat_unit_cases.py) and the run of one case against the C++ port.
// A case is one string of `key=value` items separated by `;`: op, args, params, in0..in6 (sparse table bytes),
// ret, rng0, rng, out0..out6 (changed bytes). Table ids: 0 ships, 1 stacks, 2 players, 3 leaders, 4 auto-resolve
// records, 5 campaign ships, 6 colonies.
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "combat_cases_auto.inc"
#include "combat_cases_beam.inc"
#include "combat_cases_bonus.inc"
#include "combat_cases_damage.inc"
#include "combat_cases_fighter.inc"
#include "combat_cases_ground.inc"
#include "combat_cases_missile.inc"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/combat.hpp"
#include "openmoo2/sim/ground.hpp"

namespace openmoo2::sim::test {

inline constexpr int kCaseShips = 6, kCaseStacks = 4, kCasePlayers = 8, kCaseLeaders = 8;

inline CombatRules classic_combat_rules() {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = CombatRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    return *rules;
}

inline std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out;
    std::string cur;
    std::istringstream in(s);
    while (std::getline(in, cur, sep)) {
        out.push_back(cur);
    }
    return out;
}

inline std::vector<std::int64_t> numbers(const std::string& s, char sep = ',') {
    std::vector<std::int64_t> out;
    for (const auto& p : split(s, sep)) {
        if (!p.empty()) {
            out.push_back(std::stoll(p));
        }
    }
    return out;
}

struct ParsedCase {
    std::map<std::string, std::string> kv;
    [[nodiscard]] std::string get(const std::string& k) const {
        const auto it = kv.find(k);
        return it == kv.end() ? std::string() : it->second;
    }
};

inline ParsedCase parse_case(const char* text) {
    ParsedCase c;
    for (const auto& item : split(text, ';')) {
        const auto eq = item.find('=');
        c.kv[item.substr(0, eq)] = eq == std::string::npos ? std::string() : item.substr(eq + 1);
    }
    return c;
}

inline int hex_digit(char ch) {
    return ch <= '9' ? ch - '0' : ch - 'a' + 10;
}

// Writes the runs `offset:hex+offset:hex` into `bytes`.
inline void apply_runs(std::vector<std::uint8_t>& bytes, const std::string& runs) {
    for (const auto& run : split(runs, '+')) {
        const auto colon = run.find(':');
        auto off = static_cast<std::size_t>(std::stoul(run.substr(0, colon), nullptr, 16));
        const std::string hex = run.substr(colon + 1);
        for (std::size_t i = 0; i + 1 < hex.size(); i += 2, ++off) {
            REQUIRE(off < bytes.size());
            bytes[off] = static_cast<std::uint8_t>(hex_digit(hex[i]) * 16 + hex_digit(hex[i + 1]));
        }
    }
}

inline RecordTable& table_of(CombatState& s, int id) {
    switch (id) {
        case 0:
            return s.ships;
        case 1:
            return s.stacks;
        case 2:
            return s.players;
        case 3:
            return s.leaders;
        case 4:
            return s.q;
        case 5:
            return s.ship_tab;
        default:
            return s.colony_tab;
    }
}

// The state and hooks of one case. Stand-ins as in original/tools/combat_unit_cases.py.
struct CaseWorld {
    CombatState state{kCaseShips, kCaseStacks, kCasePlayers, kCaseLeaders};
    std::vector<std::int64_t> log;
    std::map<std::string, std::int64_t> params;
    std::string mode;
};

inline void wire(Combat& c, CaseWorld& w) {
    const int band = static_cast<int>(w.params["band"]);
    const int bearing = static_cast<int>(w.params["bearing"]);
    CombatHooks& h = c.hooks;
    h.officer_level = [](int o) { return (o * 3) % 6; };
    h.best_drive = [](int o) { return o % 6 + 1; };
    h.best_computer = [](int o) { return o % 6; };
    h.best_armour = [](int o) { return o % 6 + 1; };
    h.range_to_ship = [band](int, int) { return band; };
    h.range_to_missile = [band](int, int) { return band; };
    h.bearing = [bearing](int, int) { return bearing; };
    h.bearing_xy = [](int, int, int) { return 0; };
    if (w.mode == "s") {
        h.missile_defence = [](int wid, int o) { return (wid * 7 + o * 13) % 90 - 10; };
        h.planet_damage = [](int dmg, int, int) { return std::pair<int, int>{dmg - dmg / 4, 2}; };
        CombatState* st = &w.state;
        h.missile_damage = [st](int m, int dmg, int, int) {
            st->stacks.w16(m, mf::count, st->stacks.i16(m, mf::count) - dmg);
            return dmg;
        };
    }
    h.best_missile = [](int p) { return 14 + (p * 5) % 7; };
    h.best_beam = [](int p) { return 1 + (p * 3) % 13; };
    h.best_bomb = [](int p) { return 21 + p % 6; };
    h.best_shield = [](int p) { return (p * 2 + 1) % 6; };
    h.best_beam_attack = [](int p) { return (p * 11) % 50; };
    h.hull_special = [](int p, int hull) { return 32 + (p + hull) % 8; };
    auto* log = &w.log;
    h.center_offsets = [](int i) { return std::pair<int, int>{(i * 3) % 7 - 2, (i * 5) % 11 - 3}; };
    h.retarget_missiles_at = [log](int i) { log->insert(log->end(), {8, i}); };
    const int pdef = static_cast<int>(w.params["pdef"]);
    h.planet_defences = [pdef]() { return pdef; };
    h.take_ship = [log](int t, int x, int y, int flag) { log->insert(log->end(), {7, t, x, y, flag}); };
    h.remove_building = [log](int colony, int kind) {
        log->insert(log->end(), {5, colony, kind});
        return (colony * 7 + kind * 3) % 60 + 5;
    };
    h.ship_prepare = [log](int idx) { log->insert(log->end(), {6, idx}); };
    h.destroy_ship = [log](int t, int how) { log->insert(log->end(), {1, t, how}); };
    h.kill_missile = [log](int m) { log->insert(log->end(), {2, m}); };
    h.retarget_missile = [log](int m) { log->insert(log->end(), {3, m}); };
    h.final_fire = [log](int t, int x, int y, int m) { log->insert(log->end(), {4, t, x, y, m}); };
}

using Ret = std::vector<std::int64_t>;

inline Ret run_op(Combat& c, const std::string& op, const std::vector<std::int64_t>& a) {
    const auto I = [&a](std::size_t k) { return static_cast<int>(a.at(k)); };
    Ret r;
    if (op == "distance") {
        const int d = Combat::grid_distance(I(0), I(1), I(2), I(3));
        r = {d, Combat::range_band(d)};
    } else if (op == "facing") {
        r = {Combat::facing_shield(I(0))};
    } else if (op == "range_to_hit") {
        r = {c.range_to_hit(I(0), I(1))};
    } else if (op == "beam_modifiers") {
        const auto [hit, pct] = c.beam_modifiers(I(0), I(1), I(2), I(3));
        r = {hit, pct};
    } else if (op == "shield_strength") {
        r = {s16(c.shield_strength(I(0)))};
    } else if (op == "current_speed") {
        r = {c.current_speed(I(0))};
    } else if (op == "is_dead") {
        r = {c.is_dead(I(0)), c.internal_space(I(0))};
    } else if (op == "ship_damage") {
        const ShipDamageResult d = c.ship_damage(I(0), I(1), I(2), I(3), I(4), I(5), I(6), I(7));
        r = {d.flags, d.damage, d.absorbed};
    } else if (op == "beam_fire" || op == "beam_fire_stack") {
        const BeamResult b = c.beam_fire(I(0), I(1), I(2), I(3), I(4));
        r = {b.flags, b.total, b.shield, b.reflected};
    } else if (op == "attack_bonus") {
        r = {c.attack_bonus(I(0)), c.computer_bonus(I(0))};
    } else if (op == "defence_bonus") {
        r = {c.defence_bonus(I(0), I(1))};
    } else if (op == "set_attack_defence_all") {
        c.set_attack_defence_all();
        r = {0};
    } else if (op == "initiative") {
        r = {c.initiative(I(0))};
    } else if (op == "fleet_bonuses") {
        const auto d = c.fleet_defence_bonus(I(0), I(1));
        const auto s = c.specials_defence_bonus(I(0) % kCaseShips, I(1));
        r = {c.fleet_attack_bonus(I(0)), d.first, d.second, c.fleet_pilot_bonus(I(0)), s.first, s.second};
    } else if (op == "leader_skill") {
        r = {c.leader_skill(I(0), I(1))};
    } else if (op == "recharge") {
        c.recharge_shields();
        r = {0};
    } else if (op == "turn_effects") {
        c.vortex_hit(I(1), I(2));
        c.vortex_turn(I(0));
        c.web_turn(I(0));
        c.release_stasis(I(1));
        r = {0};
    } else if (op == "missile_values") {
        const auto hits = c.missile_hits(I(0), I(2), I(1));
        r = {c.missile_speed(I(0), I(1), I(2)), c.missile_dcv(I(0), I(2)), hits ? *hits : -1, c.fighter_attack(I(2))};
    } else if (op == "missile_hit") {
        r = {c.missile_hit(I(0), I(1))};
    } else if (op == "missile_evasion") {
        r = {c.missile_evasion(I(0), I(1), I(2), I(3)), c.weakest_shield(I(0))};
    } else if (op == "missile_damage") {
        r = {c.missile_damage_per_hit(I(0))};
    } else if (op == "resolve_missile") {
        c.resolve_missile(I(0), I(1), I(2));
        r = {0};
    } else if (op == "missile_killer") {
        r = {c.missile_killer(I(0), I(1), I(2), I(3))};
    } else if (op == "q_basic") {
        r = {c.q_target(I(0)), c.q_target_strongest(I(0))};
    } else if (op == "q_damage") {
        c.q_damage(I(0), I(1));
        r = {0};
    } else if (op == "q_volley") {
        std::optional<int> v;
        switch (I(0)) {
            case 0:
                v = c.q_beams(I(1), I(2));
                break;
            case 1:
                v = c.q_missiles(I(1), I(2));
                break;
            case 2:
                v = c.q_specials(I(1), I(2));
                break;
            default:
                c.q_bombs(I(1));
                break;
        }
        r = {v ? *v : -99};
    } else if (op == "q_special38") {
        c.q_special38(I(0));
        r = {0};
    } else if (op == "q_colony_damage") {
        c.q_colony_damage();
        r = {0};
    } else if (op == "q_rounds") {
        const int res = c.q_rounds(I(0));
        r = {s16(res), c.state().turn, c.state().attacker_count, c.state().defender_count};
    } else if (op == "q_load") {
        std::vector<int> ships;
        for (std::size_t k = 4; k < a.size(); ++k) {
            ships.push_back(I(k));
        }
        c.q_load_side(ships, I(0), I(1), I(2), I(3));
        r = {c.state().count, c.state().colony_flags};
    } else if (op == "colony_hp") {
        r = {c.colony_hit_points() & 0xFFFF};
    } else if (op == "leader_bonuses") {
        std::vector<int> fleet;
        for (std::size_t k = 6; k < a.size(); ++k) {
            fleet.push_back(I(k));
        }
        std::array<int, 5> best{I(1), I(2), I(3), I(4), I(5)};
        c.leader_combat_bonuses(fleet, I(0), best);
        r.assign(best.begin(), best.end());
    } else if (op == "fighter_bomb") {
        const auto p = c.fighter_bomb(I(0), I(1));
        r = {p.first, p.second};
    } else if (op == "fighter_beam") {
        const auto p = c.fighter_beam(I(0), I(1), I(2));
        r = {p.first, p.second};
    } else if (op == "fighter_volley") {
        c.resolve_missile(I(0), I(1), I(2));
        r = {0};
    } else if (op == "special_weapon") {
        c.special_weapon(I(0), I(1), I(2), I(3), I(4), I(5), I(6));
        r = {0};
    } else if (op == "energy_discharge") {
        c.energy_discharge(I(0), I(1));
        r = {0};
    } else if (op == "ground_troops") {
        const ground::Troop b = ground::troop_block(c.rules(), c.state().players, c.state().ground_level, I(0), I(1));
        r.assign(b.begin(), b.end());
    } else if (op == "ground_fight") {
        auto [A, B] = ground::board_setup(c.rules(), c.state().players, c.state().ground_level, I(0), I(1), I(2), I(3),
                                          I(4), I(5), I(6));
        for (int k = 0; k < I(8); ++k) {
            ground::fight_round(c.state().rng, A, B);
        }
        r.assign(A.begin(), A.end());
        r.insert(r.end(), B.begin(), B.end());
    } else if (op == "capture") {
        c.resolve_capture(I(0), I(1), I(2), I(3), I(4));
        r = {0};
    } else if (op == "raid") {
        r = {c.resolve_raid(I(0), I(1), I(2))};
    } else {
        FAIL("unknown combat case op '" << op << "'");
    }
    return r;
}

// Runs one case; returns "" when the port reproduces the model, else a description of the first difference.
inline std::string run_case(const char* text, const CombatRules& rules, std::uint32_t seed_delta = 0) {
    const ParsedCase pc = parse_case(text);
    CaseWorld w;
    for (const auto& kv : split(pc.get("params"), ',')) {
        const auto eq = kv.find('=');
        const std::string key = kv.substr(0, eq);
        const std::string val = kv.substr(eq + 1);
        if (key == "mode") {
            w.mode = val;
        } else if (key == "fbomb" || key == "fbeam") {
            const auto o = numbers(val, '/');
            auto& arr = key == "fbomb" ? w.state.fighter_bomb_type : w.state.fighter_beam_type;
            for (std::size_t i = 0; i < o.size() && i < arr.size(); ++i) {
                arr[i] = static_cast<std::int32_t>(o[i]);
            }
        } else if (key == "ord") {
            const auto o = numbers(val, '/');
            for (std::size_t i = 0; i < o.size() && i < w.state.ordnance.size(); ++i) {
                w.state.ordnance[i] = static_cast<std::int32_t>(o[i]);
            }
        } else {
            w.params[key] = std::stoll(val);
        }
    }
    CombatState& s = w.state;
    s.nebula = static_cast<int>(w.params["neb"]);
    s.attacker_player = static_cast<int>(w.params["att"]);
    s.defender_player = static_cast<int>(w.params["def"]);
    s.colony_slot = static_cast<int>(w.params["cslot"]);
    s.count = static_cast<int>(w.params["count"]);
    s.ground_level = static_cast<int>(w.params["level"]);
    s.extra[0x18AB10] = {2, static_cast<std::int32_t>(w.params["g10"])};
    s.extra[0x18AB12] = {2, static_cast<std::int32_t>(w.params["g12"])};
    s.extra[0x191900] = {2, static_cast<std::int32_t>(w.params["g1900"])};
    s.turn = static_cast<int>(w.params["turn"]);
    s.attacker_count = static_cast<int>(w.params["acount"]);
    s.defender_count = static_cast<int>(w.params["dcount"]);
    s.colony_flags = static_cast<int>(w.params["cflags"]);
    std::vector<std::vector<std::uint8_t>> expect(7);
    for (int k = 0; k < 7; ++k) {
        apply_runs(table_of(s, k).bytes(), pc.get("in" + std::to_string(k)));
        expect[static_cast<std::size_t>(k)] = table_of(s, k).bytes();
        apply_runs(expect[static_cast<std::size_t>(k)], pc.get("out" + std::to_string(k)));
    }
    s.rng.set_seed(static_cast<std::uint32_t>(std::stoull(pc.get("rng0"))) + seed_delta);
    Combat c(s, rules);
    wire(c, w);
    Ret got = run_op(c, pc.get("op"), numbers(pc.get("args")));
    if (!w.log.empty()) {
        got.push_back(-1);
        got.insert(got.end(), w.log.begin(), w.log.end());
    }
    std::ostringstream err;
    if (c.faults() != 0) {
        err << " faults " << c.faults();
    }
    if (got != numbers(pc.get("ret"))) {
        err << " ret got [";
        for (const auto v : got) {
            err << v << ' ';
        }
        err << "] want [" << pc.get("ret") << "]";
    }
    if (s.rng.seed() != std::stoull(pc.get("rng"))) {
        err << " rng got " << s.rng.seed() << " want " << pc.get("rng");
    }
    for (int k = 0; k < 7; ++k) {
        const auto& have = table_of(s, k).bytes();
        const auto& want = expect[static_cast<std::size_t>(k)];
        for (std::size_t i = 0; i < have.size() && i < want.size(); ++i) {
            if (have[i] != want[i]) {
                err << " table " << k << " byte 0x" << std::hex << i << " (record " << std::dec
                    << i / static_cast<std::size_t>(table_of(s, k).record_size()) << " offset 0x" << std::hex
                    << i % static_cast<std::size_t>(table_of(s, k).record_size()) << ") got " << int{have[i]}
                    << " want " << int{want[i]};
                break;
            }
        }
    }
    const std::string e = err.str();
    return e.empty() ? std::string() : pc.get("op") + ":" + e;
}

// Runs every case of a group; the text of every mismatch is appended to `failures`.
template <std::size_t N>
inline int run_group(const char* const (&cases)[N], const CombatRules& rules, std::string* failures = nullptr,
                     std::uint32_t seed_delta = 0) {
    int bad = 0;
    for (const char* text : cases) {
        const std::string m = run_case(text, rules, seed_delta);
        if (!m.empty()) {
            ++bad;
            if (failures != nullptr && failures->size() < 3000) {
                *failures += m + "\n";
            }
        }
    }
    return bad;
}

}  // namespace openmoo2::sim::test
