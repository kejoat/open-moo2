// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Numbers that a long or large game drives out of the original's 8 and 16 bits (#1777): in the Remake they keep their
// value or stop at the end of their field (sim::use_whole_numbers); without it, as in Classic, they are the original's.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "ai_support.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/council.hpp"
#include "openmoo2/sim/events.hpp"
#include "openmoo2/sim/invaders.hpp"
#include "openmoo2/sim/research.hpp"
#include "openmoo2/sim/rule_fixes.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/sim/turn_reports.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
using namespace openmoo2::sim::test;

namespace {

// The classic rules, for a game of the Remake or not, with these switches on.
std::unique_ptr<TurnRules> rules_of(bool remake, const std::vector<std::string>& ids = {}) {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    auto read = TurnRules::from_rule_file(*file);
    REQUIRE(read.has_value());
    auto out = std::make_unique<TurnRules>(std::move(*read));
    apply_rule_fixes(*out, ids);
    if (remake) {
        use_whole_numbers(*out);
    }
    return out;
}

constexpr int kState = 1, kTimer = 2, kLeft = 5, kSecond = 7, kResearch = 0xEB, kPeople = 0xA6;

// Three empires; star 0 has five colonies of empire 0, and there is no other star.
std::unique_ptr<EventWorld> one_system(std::uint32_t seed, int research_of_colony) {
    auto out = std::make_unique<EventWorld>();
    EventWorld& w = *out;
    w.num_players = 3;
    w.num_colonies = 5;
    w.num_stars = 1;
    w.stardate = 35400;
    w.difficulty = 2;
    w.rng.set_seed(seed);
    w.stars.set_mask(0, 0x38, 1);
    for (int k = 0; k < 5; ++k) {
        w.stars.w16(0, 0x4A + 2 * k, k);
        w.planets.w16(k, 0, k);
        w.planets.w8(k, 2, 0);
        w.planets.w8(k, 8, 5);
        w.colonies.w16(k, 2, k);
        w.colonies.w8(k, 0xA, 10);
        w.colonies.w16(k, kResearch, research_of_colony);
    }
    for (int p = 0; p < 3; ++p) {
        w.players.w16(p, kPeople, 10 + 10 * p);
        w.players.w32(p, 0x32, 100000);
    }
    return out;
}

int left_of(const EventWorld& w, bool remake) {
    const int first = w.events.i16(kSupernova, kLeft);
    return remake ? work_left(first, w.events.i16(kSupernova, kSecond)) : first;
}

// Draws events until a star is about to explode in `years` turns.
std::unique_ptr<EventWorld> about_to_explode(const TurnRules& r, int research_of_colony, int years) {
    for (std::uint32_t seed = 1; seed < 200000; ++seed) {
        auto w = one_system(seed * 7919U, research_of_colony);
        Events e(*w, r.events);
        e.reset_slots();
        w->last_event = 34000;
        w->delay = 100;
        e.determine_event();
        if (w->events.u8(kSupernova, kState) == ev_new && w->events.u8(kSupernova, kTimer) == years) {
            return w;
        }
    }
    return nullptr;
}

}  // namespace

TEST_CASE("whole numbers: a star about to explode needs all the research its system makes (#1791)",
          "[sim][events][limits]") {
    constexpr int kYears = 13;
    for (const bool remake : {false, true}) {
        const auto r = rules_of(remake);
        for (const int system : {2520, 2525, 2995, 40000}) {
            INFO("remake " << remake << ", research of the system " << system);
            auto w = about_to_explode(*r, system / 5, kYears);
            REQUIRE(w != nullptr);
            const int needed = system * kYears;
            const bool fits = needed <= 0x7FFF;
            const int seen = remake || fits ? needed : static_cast<std::int16_t>(needed & 0xFFFF);
            CHECK(left_of(*w, remake) == seen);
            if (fits) {  // as the original writes it, in both modes
                CHECK(w->events.u16(kSupernova, kSecond) == needed);
            }
            // The news say the same number.
            w->events.w8(kSupernova, kState, ev_new_news);
            RecordTable told = w->events;
            Rng rng;
            const auto news = collect_news(told, w->planets, rng, false, false, remake);
            const auto story = std::ranges::find(news, kSupernova, &NewsItem::kind);
            REQUIRE(story != news.end());
            CHECK(story->args.n2 == seen);
            // With the same research the star is saved in the last turn; the original's cut number says it is at once.
            w->events.w8(kSupernova, kState, ev_running);
            Events e(*w, r->events);
            int turns = 0;
            while (w->events.u8(kSupernova, kState) != ev_done_news && turns < 40) {
                e.turn_effects();
                ++turns;
            }
            if (seen == needed) {
                CHECK(turns == kYears);
            } else if (system == 2995) {
                CHECK(turns == 1);  // a little above 2520 the next turn leaves the 16 bits once more and comes right
            }
            CHECK(left_of(*w, remake) < 1);
            CHECK(w->planets.u8(0, 8) == 5);
        }
    }
}

TEST_CASE("whole numbers: without research the star explodes, however much it needed (#1791)",
          "[sim][events][limits]") {
    const auto r = rules_of(true);
    auto w = about_to_explode(*r, 599, 13);
    REQUIRE(w != nullptr);
    w->events.w8(kSupernova, kState, ev_running);
    for (int k = 0; k < 5; ++k) {
        w->colonies.w16(k, kResearch, 0);
    }
    Events e(*w, r->events);
    int turns = 0;
    while (w->events.u8(kSupernova, kState) != ev_done_news && turns < 40) {
        e.turn_effects();
        ++turns;
    }
    CHECK(turns == 13);
    CHECK(left_of(*w, true) == 13 * 5 * 599);
    CHECK(w->planets.u8(0, 8) == r->events.dead_planet_type);
}

TEST_CASE("whole numbers: a slot holds them, and nothing else looks like one (#1791)", "[sim][events][limits]") {
    CHECK(work_left(0x7FFF, 0x7FFF) == 0x7FFF);
    CHECK(work_left(-26601, -26601) == -26601);  // the original's own cut
    CHECK(work_left(-26601, -0x8000) == 38935);
    CHECK(work_left(1, 0x8012) == 0x120001);
    CHECK_FALSE(long_work(-1));
    CHECK_FALSE(long_work(0));
}

TEST_CASE("large empires: the weight of a victim is the whole square of its lead (#1793)", "[sim][events][fixes]") {
    // How many of 100 draws hit the largest of three empires, which leads by `lead`; the second one leads by 128.
    const auto share = [](const TurnRules& r, int lead, bool invaders) {
        constexpr int kDraws = 2000;
        const std::array<int, 3> people{10, 138, 10 + lead};
        int hits = 0;
        for (int k = 0; k < kDraws; ++k) {
            const std::uint32_t seed = static_cast<std::uint32_t>(k + 1) * 7919U;
            if (invaders) {
                auto t = std::make_unique<TurnState>();
                t->num_players = 3;
                t->difficulty = 2;
                t->rng.set_seed(seed);
                for (int p = 0; p < 3; ++p) {
                    t->players.w16(p, kPeople, people[static_cast<std::size_t>(p)]);
                }
                hits += invader_victim(*t, r.small.invaders) == 2 ? 1 : 0;
            } else {
                auto w = one_system(seed, 0);
                for (int p = 0; p < 3; ++p) {
                    w->players.w16(p, kPeople, people[static_cast<std::size_t>(p)]);
                }
                hits += Events(*w, r.events).pick_victim(0) == 2 ? 1 : 0;
            }
        }
        return 100 * hits / kDraws;
    };
    const auto off = rules_of(true);  // the switch alone decides
    const auto on = rules_of(false, {"fix.events.large_empires"});
    for (const bool invaders : {false, true}) {
        INFO("invaders " << invaders);
        CHECK(share(*off, 256, invaders) == 0);
        CHECK(share(*off, 512, invaders) == 0);
        CHECK(share(*off, 300, invaders) < 65);
        for (const int lead : {129, 200, 255}) {  // nothing changes
            CHECK(share(*off, lead, invaders) == share(*on, lead, invaders));
        }
        for (const int lead : {256, 257, 300, 512, 5000}) {
            INFO("lead " << lead);
            const int right = 100 * lead / (lead + 128 * 128 / lead);
            CHECK(share(*on, lead, invaders) >= right - 5);
            CHECK(share(*on, lead, invaders) <= right + 5);
        }
    }
    // A person on the hardest level counts three times for the invaders, also beyond 16 bits: 288 are 256 more than 32.
    for (const int own : {96, 12000}) {
        INFO("people " << own);
        TurnState t;
        t.num_players = 3;
        t.difficulty = 4;
        t.players.w8(2, 0x28, 100);
        t.players.w16(0, kPeople, 32);
        t.players.w16(1, kPeople, 48);
        t.players.w16(2, kPeople, own);
        int before = 0, now = 0;
        for (int k = 0; k < 500; ++k) {
            before += invader_victim(t, off->small.invaders) == 2 ? 1 : 0;
            now += invader_victim(t, on->small.invaders) == 2 ? 1 : 0;
        }
        if (own == 96) {
            CHECK(before == 0);
        }
        CHECK(now > 450);
    }
    CHECK(lead_weight(256, false) == 0);
    CHECK(lead_weight(256, true) == 65536);
    CHECK(lead_weight(-256, true) == 0);  // no lead: as the original has it
    CHECK(lead_weight(-30, true) == 900);
    CHECK(std::int64_t{lead_weight(65535, true)} * 13 <= std::numeric_limits<int>::max());
}

TEST_CASE("easy levels: who counts less than the smallest empire is not raided more often (#1797)",
          "[sim][invaders][fixes]") {
    const auto off = rules_of(true);  // the switch alone decides
    const auto on = rules_of(false, {"fix.invaders.counts_less"});
    // How often each empire is the victim in 1000 draws. Empire 0 is a person.
    const auto victims = [](const TurnRules& r, int level, const std::vector<int>& people, int lucky = -1) {
        std::vector<int> hits(people.size(), 0);
        for (int k = 0; k < 1000; ++k) {
            auto t = std::make_unique<TurnState>();
            t->num_players = static_cast<int>(people.size());
            t->difficulty = level;
            t->rng.set_seed(static_cast<std::uint32_t>(k + 1) * 7919U);
            t->players.w8(0, 0x28, 100);
            for (int p = 0; p < t->num_players; ++p) {
                t->players.w16(p, kPeople, people[static_cast<std::size_t>(p)]);
                t->players.w8(p, 0x8B9, p == lucky ? 1 : 0);
            }
            ++hits.at(static_cast<std::size_t>(invader_victim(*t, r.small.invaders)));
        }
        return hits;
    };
    // 100 people count 10 on the easiest level and 20 on the next one: less than the smallest empire's 40.
    for (const int level : {0, 1}) {
        INFO("level " << level);
        CHECK(victims(*off, level, {100, 40, 60})[0] > (level == 0 ? 600 : 400));  // the fault
        CHECK(victims(*on, level, {100, 40, 60}) == std::vector<int>{0, 0, 1000});
        CHECK(victims(*off, level, {100, 40}) == std::vector<int>{1000, 0});
        CHECK(victims(*on, level, {100, 40}) == std::vector<int>{0, 1000});
    }
    // A person who counts more than the smallest is drawn as before, and so is everybody on the other levels.
    CHECK(victims(*on, 0, {900, 40, 60}) == victims(*off, 0, {900, 40, 60}));
    CHECK(victims(*on, 0, {900, 40, 60})[0] > 0);
    for (const int level : {2, 3, 4}) {
        INFO("level " << level);
        for (const std::vector<int>& people : {std::vector<int>{100, 40, 60}, std::vector<int>{30, 40, 60, 90}}) {
            CHECK(victims(*on, level, people) == victims(*off, level, people));
        }
    }
    // The same for a race with luck, which counts a third on every level.
    CHECK(victims(*off, 2, {100, 40, 60, 90}, 2)[2] > 0);
    CHECK(victims(*on, 2, {100, 40, 60, 90}, 2)[2] == 0);
    // Everybody counts less than the smallest, who is a person: the one who counts most. And the only one left.
    CHECK(victims(*on, 0, {40, 45}, 1) == std::vector<int>{0, 1000});
    CHECK(victims(*on, 0, {40}) == std::vector<int>{1000});
}

TEST_CASE("whole numbers: a repeatable field stops at level 255 (#1794)", "[sim][research][limits]") {
    constexpr int kField = 0x4B, kLevels = 0x1D1;
    for (const bool remake : {false, true}) {
        INFO("remake " << remake);
        const auto r = rules_of(remake);
        ResearchState s;
        s.num_players = 1;
        s.players.w8(0, kLevels + kField, 253);
        Research research(s, r->research);
        std::vector<int> levels, costs;
        for (int k = 0; k < 4; ++k) {
            REQUIRE(research.complete_field(0, kField, 1));
            levels.push_back(s.players.u8(0, kLevels + kField));
            costs.push_back(research.field_cost(0, kField));
        }
        CHECK(levels == (remake ? std::vector<int>{254, 255, 255, 255} : std::vector<int>{254, 255, 0, 1}));
        CHECK((costs[2] >= costs[1]) == remake);
    }
}

TEST_CASE("whole numbers: the council meets every 25 turns, however long a game lasts (#1795)",
          "[sim][council][limits]") {
    for (const bool remake : {false, true}) {
        const auto r = rules_of(remake);
        const auto council_at = [&r](int turn, int next) {
            CouncilState s;
            s.num_players = 3;
            s.star_count = s.marked_stars = 20;
            s.session = council_other_elected;  // not the first one
            s.next_turn = static_cast<std::int16_t>(next & 0xFFFF);
            s.stardate = r->council.start_stardate + turn;
            return s;
        };
        // The turns from a meeting to the next one.
        const auto wait_after = [&](int turn) {
            CouncilState s = council_at(turn, turn);
            REQUIRE(Council(s, r->council).trigger());
            for (int wait = 1; wait < 100; ++wait) {
                ++s.stardate;
                if (Council(s, r->council).trigger()) {
                    return wait;
                }
            }
            return 0;
        };
        for (const int turn : {25, 100, 32742, 32743, 32750, 32767, 32790, 65500, 65530, 65536, 100000}) {
            INFO("remake " << remake << ", turn " << turn);
            if (remake || turn <= 32742) {
                CHECK(wait_after(turn) == 25);
            } else if (turn == 32750) {
                CHECK(wait_after(turn) == 1);  // the fault
            }
        }
        // The first one, also when it could not be held for long because too few stars were settled.
        for (const int turn : {24, 25, 26, 5000, 32767, 60000}) {
            CouncilState s = council_at(turn, 25);
            CHECK(Council(s, r->council).trigger() == (turn >= 25));
        }
    }
}

TEST_CASE("whole numbers: a computer empire counts 256 transports and colony ships as many, not as none (#1792)",
          "[ai][limits]") {
    const EconomyRules economy = classic_economy_rules();
    for (const bool remake : {false, true}) {
        const auto r = rules_of(remake);
        for (const int ships : {20, 255, 256, 257, 512}) {
            for (const int kind : {1, 2}) {
                INFO("remake " << remake << ", " << ships << " ships of kind " << kind);
                EconomyState s;
                init_base(s);
                s.ships = RecordTable(kShipRecord, kMostShipSlots);
                s.num_players = 2;
                s.num_ships = ships;
                for (int i = 0; i < ships; ++i) {
                    s.ships.w8(i, 0x63, 1);
                    s.ships.w8(i, 0x64, i % 2 == 0 ? 0 : 6);  // in orbit and in the yards
                    s.ships.w8(i, 0x11, kind);
                }
                Ai ai(s, economy, r->ai);
                ai.data().size_for(kAiStarSlots, kAiPlanetSlots, layout_of(s.players).slots, s.colonies.count());
                ai.strengths().assign(ai.data().rows.at(ships, 0), 0);
                const AiNeeds n = ai.compute_empire_needs(ai.strengths());
                const int seen = n.u8(kind == 2 ? AiNeeds::transports(1) : AiNeeds::colony_ships(1));
                CHECK(seen == (remake ? std::min(ships, 255) : ships % 256));
            }
        }
    }
}

// What the monsters page of the website says about the levels (#2329), asked of the routine itself.
TEST_CASE("rules pages: on the second hardest level a person counts one and a half times for the invaders",
          "[sim][invaders]") {
    const auto rules = rules_of(true);
    // How many of 1000 draws hit the person: 100 people beside computer empires of 40 (spared) and 100.
    const auto person = [&rules](int level) {
        const std::array<int, 3> people{100, 40, 100};
        int hits = 0;
        for (int k = 0; k < 1000; ++k) {
            auto t = std::make_unique<TurnState>();
            t->num_players = 3;
            t->difficulty = level;
            t->rng.set_seed(static_cast<std::uint32_t>(k + 1) * 7919U);
            t->players.w8(0, 0x28, 100);
            for (int p = 0; p < 3; ++p) {
                t->players.w16(p, kPeople, people[static_cast<std::size_t>(p)]);
            }
            hits += invader_victim(*t, rules->small.invaders) == 0 ? 1 : 0;
        }
        return hits;
    };
    CHECK(person(2) > 450);  // equal weights: the squares of 60 and 60
    CHECK(person(2) < 550);
    CHECK(person(3) > 720);  // 150 people count: the squares of 110 and 60, 77 of 100
    CHECK(person(3) < 820);
}
