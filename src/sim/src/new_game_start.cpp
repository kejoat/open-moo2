// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The set-up draws of a new game and the start fleets (docs/re/new-game-sim.md). The draw order is the original's;
// every number comes from the rule file.
#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <span>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/new_game.hpp"

namespace openmoo2::sim {
namespace {

// Skill table entries come in pairs.
constexpr std::size_t kSkillPairs = kSkillEntries / 2;

PickBlock picks_of(const std::vector<PickBlock>& race_picks, std::uint8_t race) {
    return race < race_picks.size() ? race_picks[race] : PickBlock{};
}

// One weighted pick of the AI initialisation: halve all weights while their sum is above 1000, draw rnd(sum) and walk
// the list (the first entry is taken when the draw does not exceed it). Out-of-list reads of the original (a draw that
// outlives the last weight) cannot happen: the draw never exceeds the sum.
template <std::size_t N>
std::uint8_t weighted_ai_pick(Rng& rng, std::array<std::int32_t, N>& w) {
    std::int32_t sum = 0;
    for (const std::int32_t v : w) {
        sum += v;
    }
    while (sum > 1000) {
        sum = 0;
        for (std::int32_t& v : w) {
            v /= 2;
            sum += v;
        }
    }
    std::int32_t r = static_cast<std::int32_t>(rng.rnd(static_cast<std::uint32_t>(sum))) - w[0];
    std::uint8_t k = 0;
    for (std::size_t i = 0; r > 0 && i < N - 1; ++i) {
        ++k;
        r -= w[i + 1];
    }
    return k;
}

// fix.ai.character_picks: the value a pick really has where the original tests `v`. It asks for +1 and +2 food instead
// of the half units (2, 4) the pick counts in, and for a ship defence of 20 and 40 (really 25, 50) and an attack of 25
// (really 20): the two were exchanged.
int real_pick_value(std::size_t k, int v) {
    constexpr std::size_t kFood = 2, kDefence = 6, kAttack = 7;
    if (k == kFood) {
        return 2 * v;
    }
    if (k == kDefence) {
        return v == 20 ? 25 : 50;
    }
    return k == kAttack && v == 25 ? 20 : v;
}

}  // namespace

// Draws each empire's personality (by race and difficulty), objective, ship class mix and theme from its picks.
void ai_init(Rng& rng, const NewGameRules& rules, std::uint8_t difficulty, std::vector<PlayerSetup>& players) {
    for (std::size_t index = 0; index < players.size(); ++index) {
        PlayerSetup& pl = players[index];
        const PickBlock& p = pl.picks;
        std::int32_t roll = static_cast<std::int32_t>(rng.rnd(10)) + 1 - static_cast<std::int32_t>(difficulty);
        roll = roll < 0 ? 0 : (roll > 9 ? 9 : roll);
        const std::size_t row = std::min<std::size_t>(pl.race, kAiRaceRows - 1);
        pl.personality = static_cast<std::uint8_t>(rules.ai_race_roll[row][static_cast<std::size_t>(roll)]);
        std::array<std::int32_t, 6> objective{1, 2, 1, 2, 2, 1};
        std::array<std::int32_t, 4> mix{2, 1, 2, 1};
        std::array<std::int32_t, 7> theme{2, 2, 1, 2, 1, 2, 3};
        // Every pick an empire has shifts the weights of the objectives, class mixes and themes.
        // The original asks three picks for values they do not have (real_pick_value).
        const auto is = [&p, &rules](std::size_t k, int v) {
            return static_cast<int>(p[k]) == (rules.fix_character_picks ? real_pick_value(k, v) : v);
        };
        const auto add = [](std::int32_t& w, std::int32_t v) { w += v; };
        if (is(1, 50)) {
            objective[5] = 11;
            objective[2] = 11;
        }
        if (is(1, 100)) {
            add(objective[5], 100);
            add(objective[2], 100);
        }
        if (is(2, 1)) {
            add(objective[5], 3);
            objective[4] = 5;
            objective[3] = 5;
        }
        if (is(2, 2)) {
            add(objective[5], 100);
            add(objective[4], 100);
            add(objective[3], 100);
        }
        if (is(3, 1)) {
            add(objective[5], 3);
            add(objective[4], 3);
            add(objective[3], 3);
        }
        if (is(3, 2)) {
            add(objective[5], 10);
            add(objective[4], 10);
            add(objective[3], 10);
        }
        if (is(4, 1)) {
            add(objective[4], 3);
            add(objective[3], 10);
        }
        if (is(4, 2)) {
            add(objective[4], 10);
            add(objective[3], 100);
        }
        if (is(6, 20)) {
            objective[1] = 12;
            theme[3] = 0x66;
            mix[1] = 11;
        }
        if (is(6, 40)) {
            add(objective[1], 100);
            add(theme[3], 1000);
            add(mix[1], 100);
        }
        if (is(7, 25)) {
            add(objective[1], 10);
            theme[4] = 4;
            mix[0] = 0x66;
        }
        if (is(7, 50)) {
            add(objective[1], 100);
            add(theme[4], 10);
            add(mix[0], 1000);
        }
        if (is(8, 10)) {
            add(objective[2], 10);
            theme[1] = 0x66;
        }
        if (is(8, 20)) {
            add(objective[2], 100);
            add(theme[1], 1000);
        }
        if (is(9, 10)) {
            objective[0] = 4;
        }
        if (is(9, 20)) {
            add(objective[0], 10);
        }
        if (is(10, 1)) {
            add(objective[4], 10);
            add(objective[5], 3);
            add(objective[3], 3);
        }
        if (is(11, 1)) {
            add(objective[2], 10);
            add(theme[1], 1000);
        }
        if (is(12, 1)) {
            add(objective[4], 3);
            add(objective[5], 3);
            add(objective[3], 3);
        }
        if (is(13, 1)) {
            add(objective[4], 10);
            add(objective[5], 3);
            add(objective[3], 3);
        }
        if (is(14, 1)) {
            add(objective[4], 3);
            add(objective[5], 10);
        }
        if (is(15, 1)) {
            add(objective[4], 10);
        }
        if (is(17, 1)) {
            add(objective[4], 3);
            theme[5] = 0x3EA;
            add(mix[0], 10);
        }
        if (is(18, 1)) {
            add(objective[4], 3);
            add(objective[2], 10);
            add(objective[3], 3);
        }
        if (is(20, 1)) {
            add(objective[0], 100);
        }
        if (is(22, 1)) {
            add(objective[3], 1000);
        }
        if (is(23, 1)) {
            add(objective[4], 100);
        }
        if (is(24, 1)) {
            add(objective[0], 100);
        }
        if (is(28, 1)) {
            add(objective[1], 100);
        }
        if (is(30, 1)) {
            add(objective[2], 10);
        }
        if (is(29, 1)) {
            add(objective[2], 10);
            add(objective[1], 13);
            add(theme[3], 100);
        }
        if (difficulty == 3) {
            add(objective[4], 3);
            add(objective[2], 3);
            add(objective[3], 3);
        }
        if (difficulty == 4) {
            add(objective[4], 10);
            add(objective[2], 10);
            add(objective[3], 10);
        }
        if (pl.personality == 0) {
            theme[2] = 4;
        }
        const std::uint8_t picked = weighted_ai_pick(rng, objective);
        pl.objective = index == 0 || pl.human ? std::uint8_t{100} : picked;  // a human keeps the code 100
        pl.class_mix = weighted_ai_pick(rng, mix);
        pl.theme = weighted_ai_pick(rng, theme);
        OPENMOO2_LOG_DEBUG("sim", "new game: empire {}: race {}, personality {}, objective {}, class mix {}, theme {}",
                           index, pl.race, pl.personality, pl.objective, pl.class_mix, pl.theme);
    }
}

// Draws `count` skills for a leader: the masks of the specific and the common group.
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
    OPENMOO2_LOG_TRACE("sim", "new game: {} leader skills of kind {} drawn: {} and {}", count, kind, specific, common);
    return {specific, common};
}

// The draws for the leader pool: special skills and two technologies.
LeaderStartDraws leader_init_draws(Rng& rng, const NewGameRules& rules) {
    LeaderStartDraws d;
    d.colony_special = random_skills(rng, rules, 2, 5, true);
    d.officer_special = random_skills(rng, rules, 1, 5, true);
    d.tech_a = static_cast<std::uint8_t>(rng.rnd(static_cast<std::uint32_t>(rules.leader_tech_range)) - 1U);
    d.tech_b = static_cast<std::uint8_t>(rng.rnd(static_cast<std::uint32_t>(rules.leader_tech_range)) + 0x65U);
    OPENMOO2_LOG_TRACE("sim", "new game: leader draws: technologies {} and {}", d.tech_a, d.tech_b);
    return d;
}

// On high difficulty a computer race gets one of its stronger pick variants.
void customise_race(Rng& rng, const NewGameRules& rules, std::uint8_t race, std::uint8_t difficulty, PickBlock& picks,
                    PickBlock& picks_copy) {
    if (difficulty < rules.custom_first_difficulty || race >= kRaceRows) {
        return;
    }
    // The tables have two levels; a rule table that begins earlier uses the second one for all above it.
    const auto level =
        std::min(static_cast<std::size_t>(difficulty - rules.custom_first_difficulty), kCustomLevels - 1);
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
    OPENMOO2_LOG_TRACE("sim", "new game: race {} takes the stronger pick variant {} for difficulty {}", race, v,
                       difficulty);
}

// Turns pick levels 1..9 into the values the game works with.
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

std::string player_count_error(const NewGameRules& rules, std::uint8_t players) {
    if (players < 1 || players > kMostPlayers) {
        return std::format("{} players, a game has 1 to {}", players, kMostPlayers);
    }
    if (rules.races < players) {
        return std::format("{} players, but the rule table newgame.races has {} races", players, rules.races);
    }
    if (players <= kMaxPlayersChoice && rules.banners < players) {
        return std::format("{} players, but the rule table newgame.banners has {} banners", players, rules.banners);
    }
    return {};
}

// The players of a new game: humans as chosen, computers draw race, banner and leader name.
std::vector<PlayerSetup> draw_players(Rng& rng, const NewGameRules& rules, std::uint8_t players,
                                      std::span<const HumanSetup> humans, std::uint8_t difficulty,
                                      const std::vector<PickBlock>& race_picks, std::span<const GivenEmpire> given) {
    std::vector<PlayerSetup> out;
    // What a campaign fixed for the computer players (nothing in every other game).
    const auto is_given = [given](auto field, int value) {
        return std::ranges::any_of(given, [&](const GivenEmpire& g) { return g.*field == value; });
    };
    const auto race_count = static_cast<std::uint32_t>(rules.races);
    for (std::uint8_t p = 0; p < players; ++p) {
        PlayerSetup s;
        if (p < humans.size()) {
            s.human = true;
            s.race = humans[p].race;
            s.banner = humans[p].banner;
            s.picks = humans[p].picks.value_or(picks_of(race_picks, s.race));
            remap_picks(rules, s.picks);  // the human's picks are re-mapped too (seen in the player record)
            s.picks_copy = s.picks;
            out.push_back(s);
            continue;
        }
        // The race: drawn again while an earlier player has it. This ends with 13 of 13 races too: before the last
        // player at most twelve are taken.
        const std::size_t computer = p - humans.size();
        const GivenEmpire mine = computer < given.size() ? given[computer] : GivenEmpire{};
        if (mine.race >= 0) {
            s.race = static_cast<std::uint8_t>(mine.race);
        }
        while (mine.race < 0) {
            s.race = static_cast<std::uint8_t>(rng.rnd(race_count) - 1U);
            if (std::none_of(out.begin(), out.end(), [&](const PlayerSetup& o) { return o.race == s.race; }) &&
                !is_given(&GivenEmpire::race, s.race)) {
                break;
            }
        }
        s.picks = picks_of(race_picks, s.race);
        s.picks_copy = s.picks;
        customise_race(rng, rules, s.race, difficulty, s.picks, s.picks_copy);
        remap_picks(rules, s.picks);
        remap_picks(rules, s.picks_copy);
        // More than 8 empires have a banner number each; the rule table names the original's eight.
        const auto banners =
            players > kMaxPlayersChoice ? std::uint32_t{kMostPlayers} : static_cast<std::uint32_t>(rules.banners);
        auto banner = static_cast<std::uint32_t>(rng.rnd(banners) - 1U);
        while (mine.banner < 0 &&
               (std::any_of(
                    out.begin(), out.end(), [&](const PlayerSetup& o) { return o.banner == banner; }) ||
                is_given(&GivenEmpire::banner, static_cast<int>(banner)))) {
            banner = (banner + 1U) % banners;
        }
        if (mine.banner >= 0) {
            banner = static_cast<std::uint32_t>(mine.banner);
        }
        s.banner = static_cast<std::uint8_t>(banner);
        s.name_index = static_cast<std::int8_t>(rng.rnd(static_cast<std::uint32_t>(rules.names_per_race)) - 1U);
        out.push_back(s);
    }
    OPENMOO2_LOG_TRACE("sim", "new game: {} players drawn", out.size());
    return out;
}

// All set-up draws from one seed, in the original's order.
NewGameStart new_game_start(const NewGameRules& rules, const NewGameSettings& settings,
                            std::span<const HumanSetup> humans, std::uint32_t seed,
                            const std::vector<PickBlock>& race_picks, DrawSource* draws) {
    Rng rng(seed);
    rng.set_draws(draws);
    NewGameStart start;
    start.leaders = leader_init_draws(rng, rules);
    start.players =
        draw_players(rng, rules, settings.players, humans, settings.drawn_difficulty(), race_picks, settings.given);
    ai_init(rng, rules, settings.difficulty, start.players);
    for (std::size_t p = humans.size(); p < start.players.size() && p - humans.size() < settings.given.size(); ++p) {
        if (const int personality = settings.given[p - humans.size()].personality; personality >= 0) {
            start.players[p].personality = static_cast<std::uint8_t>(personality);
        }
    }
    start.rng_after = rng.seed();
    for (const PlayerSetup& p : start.players) {
        start.traits.push_back(race_traits_from_picks(p.picks));
    }
    OPENMOO2_LOG_DEBUG("sim", "new game start: seed {}, {} players, difficulty {}", seed, start.players.size(),
                       settings.difficulty);
    return start;
}

NewGameStart new_game_start(const NewGameRules& rules, const NewGameSettings& settings, std::uint8_t human_race,
                            std::uint8_t human_banner, std::uint32_t seed, const std::vector<PickBlock>& race_picks) {
    const std::array<HumanSetup, 1> human{HumanSetup{.race = human_race, .banner = human_banner}};
    return new_game_start(rules, settings, human, seed, race_picks);
}

// The home stars of the players, sorted by star.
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

// The ship design slots of an advanced start: a budget split into ships of at most slot k.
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

// The ships each empire starts with: the fixed average fleet, or one bought from the smallest command point budget.
std::vector<StartShip> start_ships(const NewGameRules& rules, const FleetInputs& in) {
    std::vector<StartShip> out;
    PerEmpire<std::array<std::uint16_t, 16>> counters{};  // ships made per empire and hull class (the name numbers)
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
        std::uint16_t& counter = empire_entry(counters, h.player)[hull & 15U];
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
    OPENMOO2_LOG_DEBUG("sim", "new game: {} start ships at technology level {}", out.size(), in.tech_level);
    return out;
}

// The ship record of a start ship: the design, its owner and its star.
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

// The starting treasury of an advanced start by the money pick.
std::int32_t advanced_treasury(const NewGameRules& rules, std::int8_t pick_money) noexcept {
    return (pick_money + rules.advanced_treasury_add) * rules.advanced_treasury_unit;
}

}  // namespace openmoo2::sim
