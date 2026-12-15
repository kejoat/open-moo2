// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The set-up draws of a new game and the start fleets (docs/re/new-game-sim.md). The draw order is the original's;
// every number comes from the rule file.
#include <algorithm>
#include <cstddef>

#include "openmoo2/sim/new_game.hpp"

namespace openmoo2::sim {
namespace {

constexpr std::size_t kSkillPairs = kSkillEntries / 2;

PickBlock picks_of(const std::vector<PickBlock>& race_picks, std::uint8_t race) {
    return race < race_picks.size() ? race_picks[race] : PickBlock{};
}

}  // namespace

std::array<std::uint32_t, 2> random_skills(Rng& rng, const NewGameRules& rules, std::uint8_t kind, std::uint8_t count,
                                           bool flag) {
    std::uint32_t specific = 0;
    std::uint32_t common = 0;
    for (std::uint8_t i = 0; i < count; ++i) {
        std::size_t chosen = 0;
        bool common_roll = kind == 0;  // kind 0 is the common roll, and a draw below 3 of 7 turns any roll into one
        if (flag && rng.rnd(7) < 3) {
            common_roll = true;
        }
        std::uint32_t tries = 0;
        for (std::size_t pair = 0; pair < kSkillPairs; ++pair) {
            const std::size_t j = 2 * pair;
            const bool kind_ok = common_roll ? rules.skill_kind[j] == 0 : rules.skill_kind[j] == kind;
            if (!kind_ok) {
                continue;
            }
            const auto have = common_roll ? common : specific;
            if ((static_cast<std::uint32_t>(rules.skill_mask[j]) & have) != 0 ||
                (static_cast<std::uint32_t>(rules.skill_mask[j + 1]) & have) != 0) {
                continue;
            }
            ++tries;
            if (rng.rnd(tries) == 1) {
                chosen = rng.rnd(2) == 1 ? j : j + 1;
            }
        }
        // wrapping add of the chosen mask (the original adds into a 32-bit word)
        const auto add = static_cast<std::uint32_t>(rules.skill_mask[chosen]);
        if (common_roll) {
            common = wrap_add(common, add);
        } else {
            specific = wrap_add(specific, add);
        }
    }
    return {specific, common};
}

LeaderStartDraws leader_init_draws(Rng& rng, const NewGameRules& rules) {
    LeaderStartDraws d;
    d.colony_special = random_skills(rng, rules, 2, 5, true);
    d.officer_special = random_skills(rng, rules, 1, 5, true);
    d.tech_a = static_cast<std::uint8_t>(rng.rnd(static_cast<std::uint32_t>(rules.leader_tech_range)) - 1U);
    d.tech_b = static_cast<std::uint8_t>(rng.rnd(static_cast<std::uint32_t>(rules.leader_tech_range)) + 0x65U);
    return d;
}

void customise_race(Rng& rng, const NewGameRules& rules, std::uint8_t race, std::uint8_t difficulty, PickBlock& picks,
                    PickBlock& picks_copy) {
    if (difficulty < rules.custom_first_difficulty || race >= kRaceRows) {
        return;
    }
    const auto level = static_cast<std::size_t>(difficulty - rules.custom_first_difficulty);
    const auto v = static_cast<std::size_t>(rng.rnd(static_cast<std::uint32_t>(rules.custom_variants)) - 1U);
    const std::size_t base = v * 17 + level * 85;
    const auto& custom = rules.race_custom[race];
    for (std::int32_t i = 0; i < custom[base]; ++i) {
        const auto idx = static_cast<std::size_t>(custom[base + 1 + 2 * static_cast<std::size_t>(i)]);
        const auto val = static_cast<std::int8_t>(custom[base + 2 + 2 * static_cast<std::size_t>(i)]);
        picks[idx] = val;
        picks_copy[idx] = val;
    }
    const std::size_t ebase = v * 5 + level * 25;
    const auto& evo = rules.race_extra[race];
    for (std::int32_t i = 0; i < evo[ebase]; ++i) {
        const auto idx = static_cast<std::size_t>(evo[ebase + 1 + 2 * static_cast<std::size_t>(i)]);
        picks_copy[idx] = static_cast<std::int8_t>(evo[ebase + 2 + 2 * static_cast<std::size_t>(i)]);
    }
}

void remap_picks(const NewGameRules& rules, PickBlock& picks) {
    for (std::size_t k = 1; k < 10; ++k) {
        if (picks[k] == 0) {
            continue;
        }
        const std::ptrdiff_t index = static_cast<std::ptrdiff_t>(3 * k) + picks[k];
        if (index >= 0 && static_cast<std::size_t>(index) < rules.pick_remap.size()) {
            picks[k] = static_cast<std::int8_t>(rules.pick_remap[static_cast<std::size_t>(index)]);
        }
    }
}

std::vector<PlayerSetup> draw_players(Rng& rng, const NewGameRules& rules, std::uint8_t players, std::uint8_t human,
                                      std::uint8_t human_race, std::uint8_t human_banner, std::uint8_t difficulty,
                                      const std::vector<PickBlock>& race_picks) {
    std::vector<PlayerSetup> out;
    const auto race_count = static_cast<std::uint32_t>(rules.races);
    for (std::uint8_t p = 0; p < players; ++p) {
        PlayerSetup s;
        if (p == human) {
            s.race = human_race;
            s.banner = human_banner;
            s.picks = picks_of(race_picks, human_race);
            remap_picks(rules, s.picks);  // the human's picks are re-mapped too (seen in the player record)
            s.picks_copy = s.picks;
            out.push_back(s);
            continue;
        }
        // The race: drawn again while an earlier player has it (a full set of races never happens: 13 > 8).
        for (;;) {
            s.race = static_cast<std::uint8_t>(rng.rnd(race_count) - 1U);
            if (std::none_of(out.begin(), out.end(), [&](const PlayerSetup& o) { return o.race == s.race; })) {
                break;
            }
        }
        s.picks = picks_of(race_picks, s.race);
        s.picks_copy = s.picks;
        customise_race(rng, rules, s.race, difficulty, s.picks, s.picks_copy);
        remap_picks(rules, s.picks);
        remap_picks(rules, s.picks_copy);
        const auto banners = static_cast<std::uint32_t>(rules.banners);
        auto banner = static_cast<std::uint32_t>(rng.rnd(banners) - 1U);
        while (std::any_of(out.begin(), out.end(), [&](const PlayerSetup& o) { return o.banner == banner; })) {
            banner = (banner + 1U) % banners;
        }
        s.banner = static_cast<std::uint8_t>(banner);
        s.name_index = static_cast<std::int8_t>(rng.rnd(static_cast<std::uint32_t>(rules.names_per_race)) - 1U);
        out.push_back(s);
    }
    return out;
}

NewGameStart new_game_start(const NewGameRules& rules, const NewGameSettings& settings, std::uint8_t human_race,
                            std::uint8_t human_banner, std::uint32_t seed, const std::vector<PickBlock>& race_picks) {
    Rng rng(seed);
    NewGameStart start;
    start.leaders = leader_init_draws(rng, rules);
    start.players =
        draw_players(rng, rules, settings.players, 0, human_race, human_banner, settings.difficulty, race_picks);
    for (const PlayerSetup& p : start.players) {
        start.traits.push_back(race_traits_from_picks(p.picks));
    }
    return start;
}

std::vector<HomeStar> home_stars(const GeneratedGalaxy& galaxy) {
    std::vector<HomeStar> out;
    for (std::size_t p = 0; p < galaxy.home_planets.size(); ++p) {
        const std::int32_t planet = galaxy.home_planets[p];
        if (planet < 0 || static_cast<std::size_t>(planet) >= galaxy.planets.size()) {
            continue;
        }
        const std::size_t star = galaxy.planets[static_cast<std::size_t>(planet)].star;
        if (star >= galaxy.stars.size()) {
            continue;
        }
        out.push_back({.player = static_cast<std::uint8_t>(p),
                       .star = static_cast<std::uint16_t>(star),
                       .x = static_cast<std::uint16_t>(galaxy.stars[star].x),
                       .y = static_cast<std::uint16_t>(galaxy.stars[star].y)});
    }
    std::sort(out.begin(), out.end(), [](const HomeStar& a, const HomeStar& b) { return a.star < b.star; });
    return out;
}

std::vector<std::uint8_t> advanced_start_slots(const NewGameRules& rules, std::int32_t budget, bool cap_tech_known) {
    std::vector<std::uint8_t> out;
    std::int32_t k = (budget - 2) / 2;  // truncates towards zero, like the original's shift
    const std::int32_t cap = cap_tech_known ? rules.advanced_cap_tech : rules.advanced_cap;
    k = k < 0 ? 0 : (k >= 4 ? cap : k);
    // A budget of zero or less (never met) makes no ships.
    for (std::int32_t left = budget; left > 0;) {
        const std::int32_t s = std::min(left - 1, k);
        out.push_back(static_cast<std::uint8_t>(s));
        left -= s + 1;
    }
    return out;
}

std::vector<StartShip> start_ships(const NewGameRules& rules, const FleetInputs& in) {
    std::vector<StartShip> out;
    std::vector<std::uint16_t> counters(8 * 16, 0);  // ships made per empire and hull class (the name numbers)
    const auto add = [&](std::uint16_t slot, const HomeStar& h, std::uint8_t design_slot) {
        StartShip s;
        s.slot = slot;
        s.owner = h.player;
        s.design_slot = design_slot;
        s.star = h.star;
        s.x = h.x;
        s.y = h.y;
        s.built_x10 = static_cast<std::uint16_t>(rules.start_stardate_x10);
        const std::uint8_t hull = h.player < in.design_hulls.size() && design_slot < 6
                                      ? in.design_hulls[h.player][design_slot]
                                      : static_cast<std::uint8_t>(0);
        std::uint16_t& counter = counters[(static_cast<std::size_t>(h.player) & 7U) * 16 + (hull & 15U)];
        s.name_number = counter++;
        out.push_back(s);
    };
    if (in.tech_level == 1) {
        for (const HomeStar& h : in.homes) {
            for (const std::int32_t slot : rules.fleet_average) {
                add(static_cast<std::uint16_t>(out.size()), h, static_cast<std::uint8_t>(slot));
            }
        }
    } else if (in.tech_level == 2 && !in.homes.empty()) {
        std::int32_t budget = INT32_MAX;
        for (const HomeStar& h : in.homes) {
            budget = std::min(budget, h.player < in.command_points.size() ? in.command_points[h.player] : 0);
        }
        auto n = static_cast<std::uint16_t>(in.monsters);
        std::vector<HomeStar> by_player = in.homes;
        std::sort(by_player.begin(), by_player.end(),
                  [](const HomeStar& a, const HomeStar& b) { return a.player > b.player; });  // the last empire first
        for (const HomeStar& h : by_player) {
            const bool tech = h.player < in.cap_tech_known.size() && in.cap_tech_known[h.player];
            for (const std::uint8_t slot : advanced_start_slots(rules, budget, tech)) {
                add(n++, h, slot);
            }
        }
    }
    return out;
}

std::array<std::uint8_t, kShipRecordBytes> ship_record(const std::array<std::uint8_t, kDesignBytes>& design,
                                                       const StartShip& ship) {
    std::array<std::uint8_t, kShipRecordBytes> rec{};
    std::copy(design.begin(), design.end(), rec.begin());
    const auto put16 = [&rec](std::size_t at, std::uint16_t v) {
        rec[at] = static_cast<std::uint8_t>(v & 0xFFU);
        rec[at + 1] = static_cast<std::uint8_t>(v >> 8U);
    };
    rec[0x5D] = ship.owner;
    rec[0x63] = ship.owner;
    rec[0x64] = 0;  // mode 0: in a system
    put16(0x65, ship.star);
    put16(0x67, ship.x);
    put16(0x69, ship.y);
    put16(0x74, 0xFFFFU);  // no destination
    return rec;
}

std::int32_t advanced_treasury(const NewGameRules& rules, std::int8_t pick_money) noexcept {
    return (pick_money + rules.advanced_treasury_add) * rules.advanced_treasury_unit;
}

}  // namespace openmoo2::sim
