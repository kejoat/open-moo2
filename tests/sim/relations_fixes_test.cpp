// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What lies between two empires over many turns (#1709): demands and goods nobody has (#1714), requests that are out of
// date (#1715), very many allies (#1716), growth after 350 turns (#1717), counters that run over (#1718), officers in
// the list of the exchange (#1719) and a truce that a campaign keeps (#1721). Every repair of the original with its
// switch off, too: Classic stays as 1.31.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/council.hpp"
#include "openmoo2/sim/diplomacy.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/research.hpp"
#include "openmoo2/sim/rule_fixes.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/sim/turn_windows.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

constexpr const char* kOverflow = "fix.diplomacy.counter_overflow";
constexpr const char* kGrowth = "fix.diplomacy.growth_after_350";
constexpr const char* kOwnGoods = "fix.diplomacy.only_own_goods";
constexpr const char* kOutdated = "fix.diplomacy.outdated_requests";
constexpr const char* kIsYes = "fix.diplomacy.exchange_is_yes";
constexpr const char* kCouncilMemory = "fix.diplomacy.council_memory";
constexpr const char* kRightNames = "fix.diplomacy.right_names";
constexpr const char* kPersonAnywhere = "fix.diplomacy.person_after_computer";
constexpr const char* kSmallLess = "opt.diplomacy.small_technologies_less";

constexpr int kKnown = 3, kHumanControl = 100, kMessage = 0x657, kThird = 0x787;
constexpr int kGoodsTech = 0x767, kGoodsMoney = 0x777;
constexpr int kWanted = 0x7AF, kPrice = 0x78F, kMemory = 0x827;  // an exchange an empire asks for

// The classic rules with these switches on.
std::unique_ptr<TurnRules> with(const std::vector<std::string>& ids) {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    auto rules = TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    auto out = std::make_unique<TurnRules>(*rules);
    apply_rule_fixes(*out, ids);
    return out;
}

// Empires that know each other, at peace, none with a colony; the numbers in `people` are human.
void set_up(RecordTable& p, int empires, const std::vector<int>& people) {
    for (int a = 0; a < empires; ++a) {
        p.w8(a, dip::kCtl, std::ranges::find(people, a) != people.end() ? kHumanControl : 1);
        p.w8(a, dip::kPers, 2);
        p.w16(a, dip::kPop, 100);
        p.w32(a, dip::kUpkeep, 10);
        p.w16(a, dip::kPlan, 0xFFFF);
        p.w8(a, dip::kCouncilVote, 0xFF);
        p.w8(a, 0x5A1, 0xFF);
        for (int b = 0; b < empires; ++b) {
            p.w8_of(a, dip::kContact, b, 1);
            p.w8_of(a, dip::kOwn, b, 1);
            p.w8_of(a, dip::kPending, b, 0xFF);
            p.w8_of(a, dip::kV7E4, b, 0xFF);
            p.w8_of(a, dip::kV7F6, b, 0xFF);
            p.w16_of(a, dip::kMemTarget, b, 0xFFFF);
            p.w32_of(a, dip::kPower, b, 100);
        }
    }
}

// The same for the diplomacy alone; more than eight empires get the wide records.
std::unique_ptr<DiplomacyState> talks(int empires, const std::vector<int>& people) {
    auto s = std::make_unique<DiplomacyState>();
    if (empires > wide::kOld) {
        s->core.players = RecordTable(wide::kPlayer, wide::kSlots);
    }
    s->core.num_players = empires;
    s->core.options.stardate_x10 = 35060;
    set_up(s->core.players, empires, people);
    return s;
}

// A whole state of the turn loop with three empires, empire 0 is the human.
std::unique_ptr<TurnState> game() {
    auto t = std::make_unique<TurnState>();
    t->rng.set_seed(1709);
    t->stardate = 35060;
    t->num_players = 3;
    set_up(t->players, 3, {0});
    for (int c = 0; c < kColonySlotCount; ++c) {
        t->colonies.w8(c, 0, 0xFF);
    }
    for (int l = 0; l < kLeaderSlotCount; ++l) {
        t->leaders.w8(l, 0x3A, 0xFF);
        t->leaders.w8(l, 0x39, 0xFF);
    }
    return t;
}

// The treaty of two empires in both records.
void treaty(RecordTable& p, int a, int b, int kind) {
    p.w8_of(a, dip::kTreaty, b, kind);
    p.w8_of(b, dip::kTreaty, a, kind);
}

CommandResult answer(TurnState& t, const TurnRules& rules, int empire, bool accept, std::uint16_t take = 0) {
    return apply_command(
        t, rules,
        {.player = 0,
         .order = AnswerEmpire{.empire = static_cast<std::uint8_t>(empire), .accept = accept, .take = take}});
}

// `empire` asks the human for technology `wanted` and lets them choose one of `offers`.
void ask_exchange(TurnState& t, int empire, int wanted, const std::vector<int>& offers) {
    t.players.w8(0, dip::kAppState + wanted, kKnown);
    for (const int tech : offers) {
        t.players.w8(empire, dip::kAppState + tech, kKnown);
    }
    t.players.w8_of(empire, kWanted, 0, wanted);
    t.players.w32_of(empire, kPrice, 0, 0x7FFFFFFF);  // so much that every one of them is on the list
    t.players.w8_of(empire, kMessage, 0, 0x65);
}

std::vector<std::uint16_t> exchange_list(TurnState& t, const TurnRules& rules, int empire) {
    return empire_request_techs(t, rules.diplomacy, rules.research, 0, empire);
}

}  // namespace

TEST_CASE("relations: a computer empire asks every person for what that person has (#1714)", "[diplomacy][fixes]") {
    const auto off = with({}), on = with({kOwnGoods});
    // Two people who know different technologies and have no money; empire 2 is the computer.
    const std::array<std::array<int, 4>, 2> known{{{20, 44, 71, 90}, {25, 50, 77, 101}}};
    const auto play = [&](const TurnRules& rules, std::uint32_t seed) {
        auto s = talks(3, {0, 1});
        for (int h = 0; h < 2; ++h) {
            for (const int tech : known[static_cast<std::size_t>(h)]) {
                s->core.players.w8(h, dip::kAppState + tech, kKnown);
            }
            s->core.players.w8_of(2, dip::kV88F, h, 200);
            s->core.players.w8_of(2, dip::kAtt, h, 0xD8);
        }
        s->core.rng.set_seed(seed);
        s->hooks.store_offers = true;
        Diplomacy(*s, rules.diplomacy, rules.research).ai_ask_human();
        return s;
    };
    std::array<int, 2> asked{}, foreign{};  // without and with the repair
    for (std::uint32_t seed = 1; seed <= 600; ++seed) {
        std::array<std::uint32_t, 2> after{};
        for (const bool repaired : {false, true}) {
            const auto s = play(repaired ? *on : *off, seed * 2654435761U);
            const std::size_t k = repaired ? 1 : 0;
            after[k] = s->core.rng.seed();
            for (int h = 0; h < 2; ++h) {
                const int message = s->core.players.u8_of(2, kMessage, h);
                const int tech = s->core.players.u8_of(h, kGoodsTech, 2);
                CHECK(tech == s->core.players.u8_of(2, kGoodsTech, h));
                if ((message == 0x69 || message == 0x6A) && tech != 0) {
                    ++asked[k];
                    foreign[k] += s->core.players.u8(h, dip::kAppState + tech) == kKnown ? 0 : 1;
                }
            }
        }
        CHECK(after[0] == after[1]);  // not one draw more or less
    }
    CHECK(asked[1] > 100);
    CHECK(foreign[1] == 0);
    CHECK(foreign[0] > asked[0] / 4);  // the original: about half of them
}

TEST_CASE("relations: only what the giver has changes hands (#1714)", "[diplomacy][commands][fixes]") {
    const auto off = with({}), on = with({kOwnGoods});
    constexpr int kTech = 44;
    const auto money = [](const TurnState& t, int p) { return static_cast<std::int32_t>(t.players.u32(p, 0x32)); };
    // Empire 1 has asked for 500 BC when there were so many; now there are `left`.
    const auto demand = [&](int left, int message) {
        auto t = game();
        t->players.w32(0, dip::kTreasury, left);
        t->players.w32(1, dip::kTreasury, 1000);
        treaty(t->players, 0, 1, message == 0x54 ? 5 : 0);
        for (const auto& [a, b] : {std::pair{0, 1}, std::pair{1, 0}}) {
            t->players.w16_of(a, kGoodsMoney, b, 500);
        }
        t->players.w8_of(1, kMessage, 0, message);
        return t;
    };
    {
        auto t = demand(80, 0x69);
        REQUIRE(answer(*t, *off, 1, true).ok());
        CHECK(money(*t, 0) == 0);
        CHECK(money(*t, 1) == 1500);  // 420 BC out of nothing
    }
    {
        auto t = demand(80, 0x69);
        settle_requests(*t, *on);
        CHECK(t->players.i16_of(1, kGoodsMoney, 0) == 80);  // the sum the window names
        CHECK(t->players.i16_of(0, kGoodsMoney, 1) == 80);
        const CommandResult r = answer(*t, *on, 1, true);
        CHECK(r.reply == 0x26);
        CHECK(money(*t, 0) == 0);
        CHECK(money(*t, 1) == 1080);
    }
    for (const int left : {0, -30}) {  // nothing is left: nobody asks
        auto t = demand(left, 0x69);
        settle_requests(*t, *on);
        CHECK_FALSE(next_empire_message(*t, 0));
        CHECK(money(*t, 0) == left);
    }
    {  // peace for money that is gone: a plain peace, as the empire wants it to end
        auto t = demand(0, 0x54);
        settle_requests(*t, *on);
        CHECK(t->players.u8_of(1, kMessage, 0) == 0x53);
        REQUIRE(answer(*t, *on, 1, true).ok());
        CHECK(t->players.u8_of(0, dip::kTreaty, 1) == 3);
        CHECK(money(*t, 1) == 1000);
    }
    // A technology the giver never had.
    for (const bool repaired : {false, true}) {
        const TurnRules& rules = repaired ? *on : *off;
        for (const bool has : {false, true}) {
            CAPTURE(repaired, has);
            auto t = game();
            t->players.w8(1, dip::kAppState + kTech, has ? kKnown : 0);
            t->players.w8_of(1, kGoodsTech, 0, kTech);
            t->players.w8_of(1, kMessage, 0, 0x60);  // a present
            settle_requests(*t, rules);
            const int message = t->players.u8_of(1, kMessage, 0);
            CHECK(message == (repaired && !has ? 0x5F : 0x60));
            REQUIRE(apply_command(*t, rules,
                                  {.player = 0, .order = ReadReport{.kind = ReadReport::Kind::message, .number = 1}})
                        .ok());
            CHECK((t->players.u8(0, dip::kAppState + kTech) == kKnown) == (has || !repaired));
        }
    }
}

TEST_CASE("relations: a request that no longer fits is taken back (#1715)", "[diplomacy][commands][fixes]") {
    const auto off = with({}), on = with({kOutdated});
    constexpr int kWar = 5, kTech = 44;
    struct Case {
        int message;
        int treaty;      // with the empire that asks
        int with_third;  // of the person with the third empire
        int its_third;   // of the asking empire with the third
        bool fits;
        const char* what;
    };
    const std::vector<Case> cases{
        {0x1C, 1, 0, 0, true, "an ultimatum in a pact"},
        {0x1C, kWar, 0, 0, false, "an ultimatum in a war"},
        {0x53, kWar, 0, 0, true, "peace in a war"},
        {0x53, 2, 0, 0, false, "peace with an ally"},
        {0x55, 6, 0, 0, true, "peace in the war of the hard levels"},
        {0x55, 0, 0, 0, false, "peace without a war"},
        {0x56, 2, 0, kWar, true, "help for an ally"},
        {0x56, 2, kWar, kWar, false, "help in a war one is in"},
        {0x56, 0, 0, kWar, false, "help for somebody who is no ally any more"},
        {0x56, 2, 0, 3, false, "help in a war that is over"},
        {0x61, 3, 0, 0, true, "a pact in a truce"},
        {0x61, kWar, 0, 0, false, "a pact with an enemy"},
        {0x61, 2, 0, 0, false, "a pact with an ally"},
        {0x62, 1, 0, 0, true, "an alliance after a pact"},
        {0x62, 0, 0, 0, false, "an alliance after nothing"},
        {0x62, kWar, 0, 0, false, "an alliance with an enemy"},
        {0x63, 0, 0, 0, true, "trade"},
        {0x63, kWar, 0, 0, false, "trade with an enemy"},
        {0x64, 6, 0, 0, false, "research with an enemy"},
        {0x65, 0, 0, 0, true, "an exchange"},
        {0x65, kWar, 0, 0, false, "an exchange with an enemy"},
        {0x66, 0, 1, 0, true, "a war against a third empire"},
        {0x66, 0, kWar, 0, false, "a war one is in"},
        {0x68, 0, 1, 0, true, "the end of a pact with a third empire"},
        {0x68, 0, 0, 0, false, "the end of nothing"},
        {0x69, 0, 0, 0, true, "a demand"},
        {0x69, kWar, 0, 0, false, "a demand of an enemy"},
        {0x6A, 4, 0, 0, false, "a demand or war, in a war"},
    };
    const auto make = [&](const Case& c) {
        auto t = game();
        treaty(t->players, 0, 1, c.treaty);
        treaty(t->players, 0, 2, c.with_third);
        treaty(t->players, 1, 2, c.its_third);
        ask_exchange(*t, 1, kTech, {71});
        t->players.w8_of(1, kThird, 0, 2);
        t->players.w8_of(1, kMessage, 0, c.message);
        return t;
    };
    for (const Case& c : cases) {
        INFO(c.what << ", message " << c.message);
        auto t = make(c);
        const auto before = t->players.bytes();
        settle_requests(*t, *off);
        CHECK(t->players.bytes() == before);  // Classic keeps it
        settle_requests(*t, *on);
        CHECK(next_empire_message(*t, 0).has_value() == c.fits);
        if (!c.fits) {
            t->players.w8_of(1, kMessage, 0, c.message);
            CHECK(t->players.bytes() == before);  // nothing else changed: nobody is offended
            // An old game holds it when the answer comes: a yes does nothing then, either.
            const CommandResult r = answer(*t, *on, 1, true);
            CHECK(r.ok());
            CHECK(r.answer != 1);
            CHECK(r.reply == 0);
            CHECK(t->players.u8_of(0, dip::kTreaty, 1) == c.treaty);
            CHECK(t->players.i16_of(1, 0x827, 0) == 0);  // its memory of a yes or no
        }
    }
    // A fallen third empire.
    auto t = make({0x56, 2, 0, kWar, true, ""});
    t->players.w8(2, dip::kElim, 1);
    settle_requests(*t, *on);
    CHECK_FALSE(next_empire_message(*t, 0));
}

TEST_CASE("relations: help an ally in a war, then its enemy's offer of the same turn (#1715)",
          "[diplomacy][commands][fixes]") {
    const auto off = with({}), on = with({kOutdated});
    for (const int offer : {0x61, 0x63, 0x64}) {
        for (const bool repaired : {false, true}) {
            CAPTURE(offer, repaired);
            const TurnRules& rules = repaired ? *on : *off;
            auto t = game();
            treaty(t->players, 0, 1, 2);
            treaty(t->players, 1, 2, 4);
            t->players.w8_of(1, kMessage, 0, 0x56);
            t->players.w8_of(1, kThird, 0, 2);
            t->players.w8_of(2, kMessage, 0, offer);
            CHECK(answer(*t, rules, 1, true).reply == 0x58);
            CHECK(t->players.u8_of(0, dip::kTreaty, 2) == 5);
            const auto next = next_empire_message(*t, 0);
            CHECK(next.has_value() != repaired);
            if (next) {  // 1.31: the war is a pact at once, or there is trade in the middle of it
                REQUIRE(answer(*t, rules, 2, true).ok());
                CHECK((t->players.u8_of(0, dip::kTreaty, 2) < 4 || t->players.u8_of(0, dip::kTrade, 2) == 1 ||
                       t->players.u8_of(0, dip::kResearch, 2) == 1));
            }
            // The other order: the offer first, then the help. Both stand, and the war ends what was signed.
            t = game();
            treaty(t->players, 0, 2, 2);
            treaty(t->players, 1, 2, 4);
            t->players.w8_of(1, kMessage, 0, offer);
            t->players.w8_of(2, kMessage, 0, 0x56);
            t->players.w8_of(2, kThird, 0, 1);
            REQUIRE(answer(*t, rules, 1, true).ok());
            REQUIRE(answer(*t, rules, 2, true).ok());
            CHECK(t->players.u8_of(0, dip::kTreaty, 1) == 5);
            CHECK(t->players.u8_of(0, dip::kTrade, 1) == 0);
            CHECK(t->players.u8_of(1, dip::kResearch, 0) == 0);
        }
    }
}

TEST_CASE("relations: very many allies never turn a hostile empire into a friend (#1716)", "[diplomacy][wide]") {
    const auto rules = with({});
    for (const int allies : {5, 9, 10, 11}) {
        for (int attitude = -100; attitude <= -60; ++attitude) {
            for (const std::uint32_t seed : {1U, 77U, 4711U}) {
                CAPTURE(allies, attitude);
                const int empires = allies + 2;
                const int stranger = empires - 1;
                auto s = talks(empires, {0});
                s->core.options.difficulty = 4;
                s->core.rng.set_seed(seed);
                RecordTable& p = s->core.players;
                for (int a = 1; a <= allies; ++a) {
                    treaty(p, 0, a, 2);
                    p.w8_of(0, dip::kTrade, a, 1);
                    p.w8_of(0, dip::kResearch, a, 1);
                }
                p.w8_of(0, dip::kAtt, stranger, attitude);
                p.w8_of(stranger, dip::kAtt, 0, attitude);
                Diplomacy(*s, rules->diplomacy, rules->research).pressure_on_humans();
                CHECK(p.i8_of(0, dip::kAtt, stranger) == std::max(attitude - 3 * allies, -100));
                CHECK(p.i8_of(stranger, dip::kAtt, 0) == p.i8_of(0, dip::kAtt, stranger));
            }
        }
    }
}

TEST_CASE("relations: a people's growth over the last 40 turns counts in every turn of a game (#1717)",
          "[diplomacy][fixes]") {
    const auto off = with({}), on = with({kGrowth});
    constexpr int kPlaces = 350, kBuildings = 0xCF9, kSpies = 0xE57;
    // How often empire 1 turns to the human in 300 games that differ only in the draws. `grown`: his people did.
    const auto asked = [&](const TurnRules& rules, int turn, bool grown, bool others) {
        int count = 0;
        for (std::uint32_t seed = 1; seed <= 300; ++seed) {
            auto s = talks(2, {0});
            RecordTable& p = s->core.players;
            s->core.options.stardate_x10 = 35001 + turn;
            p.w32(0, dip::kTreasury, 1000);
            p.w8_of(1, dip::kV88F, 0, 12);
            for (int back = 0; back < 40 && grown; ++back) {  // the last 40 places of the ring
                p.w8(0, dip::kHist + (turn - back) % kPlaces, 80);
            }
            for (int k = 0; k < kPlaces && others; ++k) {
                p.w8(0, kBuildings + k, 200);
            }
            for (int k = 0; k < 8 && others; ++k) {
                p.w8(0, kSpies + k, 200);
            }
            s->core.rng.set_seed(seed * 2654435761U);
            Diplomacy d(*s, rules.diplomacy, rules.research);
            count += d.ask_choice(1, 0).has_limit ? 1 : 0;
        }
        return count;
    };
    for (const int turn : {140, 300, 349, 350, 351, 389, 390, 420, 699, 700, 709, 1100}) {
        CAPTURE(turn);
        const int calm = asked(*on, turn, false, false);
        CHECK(asked(*on, turn, false, true) == calm);       // buildings and spies are not looked at
        CHECK(asked(*on, turn, true, false) > calm + 100);  // the growth is
        if (turn < kPlaces) {
            CHECK(asked(*off, turn, true, false) == asked(*on, turn, true, false));
        }
    }
    CHECK(asked(*off, 351, false, true) > asked(*off, 351, false, false) + 100);  // 1.31 takes buildings for people
}

TEST_CASE("relations: a truce ends whatever was signed on top of it (#1718)", "[diplomacy][fixes]") {
    const auto off = with({}), on = with({kOverflow});
    constexpr int kLongProtection = 4;  // the character with the longest protection: 50 turns
    const auto truce = [&](const TurnRules& rules, int saved) {
        auto s = talks(2, {0, 1});
        s->core.players.w8(0, dip::kPers, kLongProtection);
        treaty(s->core.players, 0, 1, 5);
        Diplomacy d(*s, rules.diplomacy, rules.research);
        d.make_peace(0, 1);
        d.set_tribute(0, 1, 1);
        if (saved != 0) {
            s->core.players.w8_of(0, dip::kBond, 1, saved);
        }
        for (int turn = 1; turn <= 400; ++turn) {
            d.turn_begin();
            CHECK(s->core.players.u8_of(0, dip::kTreaty, 1) == s->core.players.u8_of(1, dip::kTreaty, 0));
            if (s->core.players.u8_of(0, dip::kTreaty, 1) != 3) {
                return turn;
            }
        }
        return 0;
    };
    CHECK(truce(*off, 0) == 0);  // 30 + 100 read as -126: it never ends
    CHECK(truce(*on, 0) == 127);
    CHECK(truce(*on, 130) == 127);  // a game in which it had run over already
    // Pact, trade, research and alliance on top of each other keep the protection, and it runs out.
    for (const bool repaired : {false, true}) {
        const TurnRules& rules = repaired ? *on : *off;
        auto s = talks(2, {0});
        s->core.players.w8(1, dip::kPers, kLongProtection);
        Diplomacy d(*s, rules.diplomacy, rules.research);
        d.set_treaty(0, 1, 1);
        d.add_treaty_bond(0, 1);
        CHECK(s->core.players.i8_of(1, dip::kBond, 0) == 125);
        d.add_treaty_bond(0, 1);
        d.set_treaty(0, 1, 2);
        CHECK((s->core.players.i8_of(1, dip::kBond, 0) == 127) == repaired);
    }
}

TEST_CASE("relations: trust never jumps up after many broken treaties (#1718)", "[diplomacy][fixes]") {
    const auto off = with({}), on = with({kOverflow});
    const auto opinions = [&](const TurnRules& rules) {
        auto s = talks(3, {0});
        s->core.players.w8(2, dip::kPers, 4);  // one character minds twice as much
        Diplomacy d(*s, rules.diplomacy, rules.research);
        std::vector<int> out;
        for (int k = 0; k < 16; ++k) {
            d.set_treaty(0, 1, 1);
            d.break_treaty(0, 1);
            out.push_back(s->core.players.i8_of(1, dip::kV7EE, 0));
        }
        CHECK((s->core.players.i8_of(2, dip::kV7EE, 0) == -128) == rules.diplomacy.fix_counter_overflow);
        return out;
    };
    const std::vector<int> old = opinions(*off), repaired = opinions(*on);
    CHECK(old[11] == -120);
    CHECK(old[12] == 126);  // as measured in the original
    CHECK(std::ranges::is_sorted(repaired, std::ranges::greater{}));
    CHECK(repaired[11] == -120);  // the same as long as nothing runs over
    CHECK(repaired[12] == -128);
}

TEST_CASE("relations: an officer counts in the exchange from the opening of the audience on (#1719)",
          "[diplomacy][commands]") {
    const auto rules = with({});
    constexpr int kEmployer = 0x3A, kStatus = 0x39, kExperience = 0x24, kDiplomat = 0x20;
    int longer = 0;
    for (std::uint32_t seed = 1; seed <= 40; ++seed) {
        const auto open = [&](int employer, bool on_duty) {
            auto t = game();
            t->rng.set_seed(seed * 2654435761U);
            for (int tech = 1; tech < 200; ++tech) {
                t->players.w8(tech % 7 == 0 ? 0 : 1, dip::kAppState + tech,
                              tech % 3 == 0 || tech % 7 == 0 ? kKnown : 1);
            }
            for (int tech = 1; tech < 200; ++tech) {  // both may learn what they do not know
                for (int p = 0; p < 2; ++p) {
                    if (t->players.u8(p, dip::kAppState + tech) == 0) {
                        t->players.w8(p, dip::kAppState + tech, 1);
                    }
                }
            }
            t->leaders.w8(0, 0x26, kDiplomat);
            t->leaders.w16(0, kExperience, 1000);
            t->leaders.w8(0, kStatus, on_duty ? 0 : 0xFF);
            t->leaders.w8(0, kEmployer, employer);
            const auto draws = t->rng.seed();
            auto lines = audience_offers(*t, *rules, 0, 1).exchange;
            CHECK(t->rng.seed() == draws);
            return lines;
        };
        const auto none = open(0, false), mine = open(0, true), his = open(2, true);
        CHECK(his == none);  // somebody else's officer has no part in it
        longer += mine != none ? 1 : 0;
    }
    CHECK(longer > 5);
}

TEST_CASE("relations: a truce the campaign keeps lasts as long as the lock (#1721)", "[diplomacy][campaign]") {
    const auto rules = with({});
    auto s = talks(3, {0});
    RecordTable& p = s->core.players;
    for (const int other : {1, 2}) {
        treaty(p, 0, other, 3);
        p.w8_of(0, dip::kBond, other, 1);
        p.w8_of(other, dip::kBond, 0, 1);
    }
    lock_treaty(p, 0, 1, 35060 + 40);
    Diplomacy d(*s, rules->diplomacy, rules->research);
    for (int turn = 0; turn <= 41; ++turn) {
        CAPTURE(turn);
        s->core.options.stardate_x10 = 35060 + turn;
        d.turn_begin();
        const int kept = turn < 40 ? 3 : 0;
        CHECK(p.u8_of(0, dip::kTreaty, 1) == kept);
        CHECK(p.u8_of(1, dip::kTreaty, 0) == kept);
        CHECK(p.u8_of(0, dip::kTreaty, 2) == 0);  // nobody keeps this one
    }
}

TEST_CASE("relations: the total war after a refused ruling waits for a treaty the campaign keeps (#2308)",
          "[diplomacy][campaign]") {
    const auto rules = with({});
    for (const int kept : {0, 2, 4}) {  // nothing, an alliance, a war
        CAPTURE(kept);
        auto s = talks(3, {0});
        RecordTable& p = s->core.players;
        s->mode = 3;  // somebody else was elected and refused
        treaty(p, 0, 1, kept);
        lock_treaty(p, 0, 1, 35060 + 3);
        Diplomacy d(*s, rules->diplomacy, rules->research);
        for (int turn = 0; turn <= 4; ++turn) {
            CAPTURE(turn);
            s->core.options.stardate_x10 = 35060 + turn;
            d.attitude_drift();
            const bool locked = turn < 3;
            CHECK(p.u8_of(0, dip::kTreaty, 1) == (locked ? kept : 6));
            CHECK(p.u8_of(1, dip::kTreaty, 0) == (locked ? kept : 6));
            CHECK(p.u8_of(0, dip::kTreaty, 2) == 6);  // nobody keeps these
            CHECK(p.u8_of(2, dip::kTreaty, 1) == 6);
        }
    }
}

TEST_CASE("relations: the lasting mood stays at its limit through several wars (#1832)", "[diplomacy][fixes]") {
    for (const bool repaired : {false, true}) {
        CAPTURE(repaired);
        const auto rules =
            with(repaired ? std::vector<std::string>{"fix.diplomacy.relation_overflow"} : std::vector<std::string>{});
        auto s = talks(3, {0});
        for (const auto& [a, b] : {std::pair{1, 2}, std::pair{2, 1}}) {
            s->core.players.w8_of(a, dip::kAttTarget, b, 0x9C);  // -100
        }
        Diplomacy dip(*s, rules->diplomacy, rules->research);
        for (int war = 0; war < 3; ++war) {
            dip.declare_war(1, 2);
            dip.make_peace(1, 2);
        }
        const int mood = static_cast<std::int8_t>(s->core.players.u8_of(1, dip::kAttTarget, 2));
        CHECK(mood == (repaired ? -100 : 126));
    }
}

TEST_CASE("relations: the reputation stays at its limit with the counters' repair (#1832)", "[diplomacy][fixes]") {
    for (const bool repaired : {false, true}) {
        CAPTURE(repaired);
        const auto rules = with(repaired ? std::vector<std::string>{kOverflow} : std::vector<std::string>{});
        auto s = talks(3, {0});
        s->core.players.w8_of(1, dip::kTrade, 2, 1);
        s->core.players.w8_of(2, dip::kTrade, 1, 1);
        for (const int a : {1, 2}) {
            s->core.players.w8_of(a, dip::kRep, 0, 0x82);  // -126
        }
        Diplomacy dip(*s, rules->diplomacy, rules->research);
        dip.declare_war(1, 2);
        const int rep = static_cast<std::int8_t>(s->core.players.u8_of(1, dip::kRep, 0));
        CHECK(rep == (repaired ? -128 : 125));
    }
}

TEST_CASE("relations: a promised technology the taker has or cannot have does not change hands (#2040)",
          "[diplomacy][commands][fixes]") {
    const auto off = with({}), on = with({kOwnGoods});
    constexpr int kTech = 44, kGovernmentTech = 0x2A, kGovernment = 0x89F, kGained = 0x323;
    const auto hear = [](TurnState& t, const TurnRules& rules, int empire) {
        const Command read{
            .player = 0,
            .order = ReadReport{.kind = ReadReport::Kind::message, .number = static_cast<std::uint8_t>(empire)}};
        return apply_command(t, rules, read).ok();
    };
    // Two empires promise the same technology in one turn.
    for (const bool repaired : {false, true}) {
        CAPTURE(repaired);
        const TurnRules& rules = repaired ? *on : *off;
        auto t = game();
        for (const int e : {1, 2}) {
            t->players.w8(e, dip::kAppState + kTech, kKnown);
            t->players.w8_of(e, kGoodsTech, 0, kTech);
            t->players.w8_of(e, kMessage, 0, 0x60);
        }
        REQUIRE(hear(*t, rules, 1));
        CHECK(t->players.u8(0, dip::kAppState + kTech) == kKnown);
        CHECK(t->players.u8_of(2, kMessage, 0) == (repaired ? 0x5F : 0x60));  // the same thanks, without a present
        t->players.w8(0, kGained, 0);
        REQUIRE(hear(*t, rules, 2));
        CHECK(t->players.u8(0, kGained) == (repaired ? 0 : 1));
    }
    // A change of government that the taker's government cannot make.
    for (const bool repaired : {false, true}) {
        CAPTURE(repaired);
        const TurnRules& rules = repaired ? *on : *off;
        auto t = game();
        t->players.w8(0, kGovernment, 2);
        t->players.w8(1, dip::kAppState + kGovernmentTech, kKnown);
        t->players.w8_of(1, kGoodsTech, 0, kGovernmentTech);
        t->players.w8_of(1, kMessage, 0, 0x60);
        settle_requests(*t, rules);
        CHECK(t->players.u8_of(1, kMessage, 0) == (repaired ? 0x5F : 0x60));
        REQUIRE(hear(*t, rules, 1));
        CHECK((t->players.u8(0, dip::kAppState + kGovernmentTech) == kKnown) == !repaired);
    }
}

TEST_CASE("relations: every line of an exchange an empire asks for is a yes (#2278)", "[diplomacy][commands][fixes]") {
    const auto off = with({}), on = with({kIsYes});
    constexpr int kWish = 44;
    const std::vector<int> offers{20, 71, 90};
    // The memory after line `line` was taken with `before` in it; both technologies must have changed hands.
    const auto after = [&](const TurnRules& rules, std::size_t line, int character, int before) {
        auto t = game();
        t->players.w8(1, dip::kPers, character);
        t->players.w16_of(0, kMemory, 1, before);
        t->players.w16_of(1, kMemory, 0, before);
        ask_exchange(*t, 1, kWish, offers);
        const auto list = exchange_list(*t, rules, 1);
        REQUIRE(list.size() == offers.size());
        const CommandResult r = answer(*t, rules, 1, true, list[line]);
        REQUIRE(r.ok());
        CHECK(r.answer == 1);
        CHECK(r.reply == 0);
        CHECK(t->players.u8(0, dip::kAppState + list[line]) == kKnown);
        CHECK(t->players.u8(1, dip::kAppState + kWish) == kKnown);
        CHECK(t->players.u8_of(1, kMessage, 0) == 0);
        CHECK(t->players.i16_of(0, kMemory, 1) == t->players.i16_of(1, kMemory, 0));
        return std::pair{static_cast<int>(t->players.i16_of(1, kMemory, 0)), t->rng.seed()};
    };
    for (int character = 0; character < 6; ++character) {
        for (const int before : {-4, 0, 5}) {
            CAPTURE(character, before);
            const auto yes = after(*off, 0, character, before);
            CHECK(yes.first > before);
            for (std::size_t line = 0; line < offers.size(); ++line) {
                CAPTURE(line);
                CHECK(after(*on, line, character, before) == yes);  // not one draw more, either
                if (line > 0 && (before <= 0 || character != 4)) {  // character 4 forgives a refusal at first
                    CHECK(after(*off, line, character, before).first < before);  // 1.31: remembered as a no
                }
            }
        }
    }
    // A refusal stays one.
    auto t = game();
    ask_exchange(*t, 1, kWish, offers);
    REQUIRE(answer(*t, *on, 1, false).ok());
    CHECK(t->players.i16_of(1, kMemory, 0) == -1);
    CHECK(t->players.u8(1, dip::kAppState + kWish) != kKnown);
}

TEST_CASE("relations: nobody asks for an exchange with nothing left to choose (#2280)",
          "[diplomacy][commands][fixes]") {
    const auto off = with({}), on = with({kOutdated});
    constexpr int kFirstWish = 44, kSecondWish = 50, kOffer = 71, kMore = 90;
    for (const bool repaired : {false, true}) {
        for (const bool more : {false, true}) {
            CAPTURE(repaired, more);
            const TurnRules& rules = repaired ? *on : *off;
            auto t = game();
            ask_exchange(*t, 1, kFirstWish, {kOffer});
            ask_exchange(*t, 2, kSecondWish, more ? std::vector<int>{kOffer, kMore} : std::vector<int>{kOffer});
            settle_requests(*t, rules);
            REQUIRE(t->players.u8_of(1, kMessage, 0) == 0x65);  // both can be agreed to
            REQUIRE(t->players.u8_of(2, kMessage, 0) == 0x65);
            REQUIRE(answer(*t, rules, 1, true, kOffer).ok());
            const std::size_t left = more ? 1 : 0;
            CHECK(exchange_list(*t, rules, 2).size() == left);
            const std::uint32_t draws = t->rng.seed();
            settle_requests(*t, rules);
            CHECK(t->rng.seed() == draws);
            CHECK(next_empire_message(*t, 0).has_value() == (more || !repaired));  // 1.31: only a refusal is possible
            CHECK(t->players.i16_of(2, kMemory, 0) == 0);
        }
    }
}

TEST_CASE("relations: every gift moves a vote in the council, down in 1.31 and up with the repair (#2281)",
          "[diplomacy][commands][council][fixes]") {
    const auto off = with({}), on = with({kCouncilMemory});
    constexpr std::array<int, 6> kGifts{20, 25, 44, 50, 71, 90};
    // The score of empire 1 for the person, without its mood, before and after each technology given in one audience.
    const auto scores = [&](const TurnRules& rules, int character) {
        auto t = game();
        t->players.w8(1, dip::kPers, character);
        for (const int tech : kGifts) {
            t->players.w8(0, dip::kAppState + tech, kKnown);
        }
        const auto score = [&] {
            CouncilState s;
            s.num_players = t->num_players;
            s.players = t->players;
            return Council(s, rules.council).leaning_score(0, 1, 2) - t->players.i8_of(1, dip::kAtt, 0);
        };
        std::vector<int> out{score()};
        for (const int tech : kGifts) {
            const Command gift{.player = 0,
                               .order = OfferGift{.other = 1, .kind = 2, .amount = static_cast<std::uint16_t>(tech)}};
            REQUIRE(apply_command(*t, rules, gift).ok());
            out.push_back(score());
        }
        CHECK(t->players.i16_of(1, kMemory, 0) == static_cast<int>(kGifts.size()));  // no gift is one too many
        return out;
    };
    for (int character = 0; character < 6; ++character) {
        CAPTURE(character);
        const std::vector<int> original = scores(*off, character), repaired = scores(*on, character);
        REQUIRE(original.size() == repaired.size());
        for (std::size_t k = 0; k < original.size(); ++k) {
            CAPTURE(k);
            CHECK(original[k] == original[0] - 20 * static_cast<int>(k));
            CHECK(repaired[k] == original[0] + 20 * static_cast<int>(k));
        }
    }
}

TEST_CASE("relations: whoever joins its ally's war against a person names that person (#2398)", "[diplomacy][fixes]") {
    constexpr int kJoins = 0x46, kPerson = 0, kStranger = 3;
    std::array<std::uint32_t, 2> after{};
    for (const bool repaired : {false, true}) {
        CAPTURE(repaired);
        const auto rules = with(repaired ? std::vector<std::string>{kRightNames} : std::vector<std::string>{});
        auto s = talks(4, {kPerson});
        RecordTable& p = s->core.players;
        treaty(p, 1, 2, 2);
        treaty(p, 2, kPerson, 5);
        p.w8_of(1, kThird, kPerson, kStranger);  // whom it named to the person the last time
        s->core.rng.set_seed(2398);
        Diplomacy dip(*s, rules->diplomacy, rules->research);
        dip.ally_attacked(1, 2);
        CHECK(p.u8_of(1, dip::kTreaty, kPerson) >= 4);
        dip.ai_messages();
        CHECK(p.u8_of(1, kMessage, kPerson) == kJoins);
        CHECK(p.u8_of(1, kThird, kPerson) == (repaired ? kPerson : kStranger));
        after[repaired ? 1 : 0] = s->core.rng.seed();
    }
    CHECK(after[0] == after[1]);
}

TEST_CASE("relations: a refusal names the system of the last quarrel, whatever came after it (#2399, #2401)",
          "[diplomacy][commands][fixes]") {
    constexpr int kNearColony = 5, kTradeGoesWell = 12, kStar = 7, kReason = 0x6CF, kShipsNearUs = 0x92;
    for (const bool repaired : {false, true}) {
        CAPTURE(repaired);
        const auto rules = with(repaired ? std::vector<std::string>{kRightNames} : std::vector<std::string>{});
        int named = 0, others = 0;
        for (std::uint32_t seed = 1; seed <= 60; ++seed) {
            auto t = game();
            t->num_stars = 9;
            {
                auto s = talks(3, {0});
                s->core.players = t->players;
                Diplomacy dip(*s, rules->diplomacy, rules->research);
                dip.relation_event(-20, 0, 1, kNearColony, kStar, 0);
                dip.turn_begin();
                dip.relation_event(3, 0, 1, kTradeGoesWell, 0, 0);
                t->players = s->core.players;
            }
            t->players.w8_of(1, kReason, 0, kNearColony);
            t->players.w8_of(1, dip::kAtt, 0, 0xC4);  // -60: it says no
            t->players.w8_of(0, dip::kAtt, 1, 0xC4);
            t->rng.set_seed(seed * 2654435761U);
            const CommandResult r = apply_command(
                *t, *rules, {.player = 0, .order = ProposeTreaty{.other = 1, .kind = 1, .accept_counter = false}});
            REQUIRE(r.ok());
            if (r.reply == kShipsNearUs) {
                ++named;
                CHECK(r.offer_star == (repaired ? kStar : 0));
            } else {
                ++others;
                CHECK(r.offer_star == 0);  // no star, no offer
            }
        }
        CHECK(named > 5);
        CHECK(others > 5);
    }
}

TEST_CASE("relations: agreements improve the mood of a computer empire of any number (#2400)", "[diplomacy][fixes]") {
    // The person has number `person`; both computer empires have a pact with them.
    const auto play = [](int person, bool repaired) {
        const auto rules = with(repaired ? std::vector<std::string>{kPersonAnywhere} : std::vector<std::string>{});
        auto s = talks(3, {person});
        for (int e = 0; e < 3; ++e) {
            if (e != person) {
                treaty(s->core.players, person, e, 1);
            }
        }
        s->core.rng.set_seed(2400);
        Diplomacy dip(*s, rules->diplomacy, rules->research);
        for (int turn = 0; turn < 50; ++turn) {
            dip.attitude_drift();
        }
        return s;
    };
    const auto mood = [](const DiplomacyState& s, int empire, int person) {
        return static_cast<int>(static_cast<std::int8_t>(s.core.players.u8_of(empire, dip::kAtt, person)));
    };
    const auto off = play(1, false), on = play(1, true);
    CHECK(mood(*off, 0, 1) == 0);
    CHECK(mood(*off, 2, 1) > 0);
    CHECK(mood(*on, 0, 1) > 0);
    CHECK(mood(*on, 2, 1) > 0);
    // People first, as in every new game: the switch changes nothing.
    const auto first_off = play(0, false), first_on = play(0, true);
    CHECK(mood(*first_off, 1, 0) == mood(*first_on, 1, 0));
    CHECK(mood(*first_off, 2, 0) == mood(*first_on, 2, 0));
    CHECK(first_off->core.rng.seed() == first_on->core.rng.seed());
}

TEST_CASE("relations: no alliance with a person ends because of two others' war (#2400)", "[diplomacy][fixes]") {
    for (const bool repaired : {false, true}) {
        for (const bool person : {false, true}) {
            CAPTURE(repaired, person);
            const auto rules = with(repaired ? std::vector<std::string>{kPersonAnywhere} : std::vector<std::string>{});
            auto s = talks(3, person ? std::vector<int>{1} : std::vector<int>{});
            RecordTable& p = s->core.players;
            treaty(p, 0, 1, 2);
            treaty(p, 0, 2, 2);
            treaty(p, 1, 2, 5);
            Diplomacy(*s, rules->diplomacy, rules->research).ally_conflict();
            const int left = repaired && person ? 2 : 0;  // among computer empires it stays the original's way
            CHECK(p.u8_of(0, dip::kTreaty, 1) == left);
            CHECK(p.u8_of(0, dip::kTreaty, 2) == left);
        }
    }
}

// opt.diplomacy.small_technologies_less (S181): what an empire hardly needs no longer adds up.
TEST_CASE("relations: small technologies count less in diplomacy, a wanted one counts whole (#2433)",
          "[diplomacy][commands][council][options]") {
    const auto off = with({kCouncilMemory}), on = with({kCouncilMemory, kSmallLess});
    constexpr std::array<int, 6> kGifts{20, 25, 44, 50, 71, 90};
    constexpr int kFieldState = 0xC4, kOpen = 2, kSelectable = 1, kLastField = 0x4B;
    // The technology of the highest tier (`best`) or of the lowest one that an empire can research.
    const auto wanted = [&](bool best) {
        int found = 0, tier = best ? 0 : 99;
        for (int app = 1; app < kResearchApps; ++app) {
            const auto a = static_cast<std::size_t>(app);
            const int field = on->research.app_field[a];
            if (field <= 0 || field >= kLastField || std::ranges::count(kGifts, app) > 0 ||
                on->research.kind_weight[static_cast<std::size_t>(on->research.app_kind[a])] < 20) {
                continue;
            }
            const int here = on->research.field_tier[static_cast<std::size_t>(field)];
            if (here > 0 && (best ? here > tier : here < tier)) {
                found = app;
                tier = here;
            }
        }
        REQUIRE(found != 0);
        return found;
    };
    // Empire 1 can begin to research `next`; the person knows all gifts.
    const auto start = [&](int next, int character, int memory) {
        auto t = game();
        t->players.w8(1, dip::kPers, character);
        t->players.w16_of(1, kMemory, 0, memory);
        t->players.w16_of(0, kMemory, 1, memory);
        t->players.w8(1, dip::kAppState + next, kSelectable);
        t->players.w8(1, kFieldState + on->research.app_field[static_cast<std::size_t>(next)], kOpen);
        for (const int tech : kGifts) {
            t->players.w8(0, dip::kAppState + tech, kKnown);
        }
        return t;
    };
    struct End {
        int memory = 0, mood = 0;
        std::uint32_t draws = 0;
    };
    // All six gifts in one audience.
    const auto give = [&](const TurnRules& rules, int next, int character, int memory) {
        auto t = start(next, character, memory);
        for (const int tech : kGifts) {
            const Command gift{.player = 0,
                               .order = OfferGift{.other = 1, .kind = 2, .amount = static_cast<std::uint16_t>(tech)}};
            REQUIRE(apply_command(*t, rules, gift).ok());
            CHECK(t->players.u8(1, dip::kAppState + tech) == kKnown);
        }
        CHECK(t->players.i16_of(0, kMemory, 1) == t->players.i16_of(1, kMemory, 0));
        return End{t->players.i16_of(1, kMemory, 0), t->players.i8_of(1, dip::kAtt, 0), t->rng.seed()};
    };
    const int far = wanted(true), near = wanted(false);
    for (int character = 0; character < 6; ++character) {
        for (const int memory : {-3, 0, 4}) {
            CAPTURE(character, memory);
            const End plain = give(*off, far, character, memory);
            const End small = give(*on, far, character, memory);
            CHECK(plain.memory > std::max(1, memory));
            CHECK(small.memory == std::max(1, memory));  // six of them make up for refusals and count as one gift
            CHECK(small.mood >= 0);
            CHECK(small.mood < plain.mood);
            CHECK(small.draws == plain.draws);
            // What it wants counts as before.
            const End whole = give(*off, near, character, memory), same = give(*on, near, character, memory);
            CHECK(same.memory == whole.memory);
            CHECK(same.mood == whole.mood);
        }
    }
    // An exchange: the mood of the empire gains less from a small technology.
    const auto exchange = [&](const TurnRules& rules, int next) {
        auto t = start(next, 2, 0);
        constexpr int kTake = 101;
        t->players.w8(1, dip::kAppState + kTake, kKnown);
        const Command trade{
            .player = 0,
            .order = ExchangeTech{.other = 1, .give = static_cast<std::uint16_t>(kGifts.front()), .take = kTake}};
        const CommandResult r = apply_command(*t, rules, trade);
        REQUIRE(r.ok());
        CHECK(r.answer == 1);
        return static_cast<int>(t->players.i8_of(1, dip::kAtt, 0));
    };
    CHECK(exchange(*on, far) > 0);
    CHECK(exchange(*on, far) < exchange(*off, far));
    CHECK(exchange(*on, near) == exchange(*off, near));
    // What an empire asks for itself is a whole yes, however small.
    auto t = start(far, 2, 3);
    constexpr std::uint16_t kOffered = 71;
    t->players.w8(0, dip::kAppState + kOffered, 0);  // the person does not know it here
    ask_exchange(*t, 1, kGifts.front(), {kOffered});
    REQUIRE(answer(*t, *on, 1, true, kOffered).ok());
    CHECK(t->players.i16_of(1, kMemory, 0) == 4);
}

TEST_CASE("relations: a small technology is one below a quarter of the middle one an empire could research (#2433)",
          "[diplomacy][options]") {
    const auto off = with({}), on = with({kSmallLess});
    constexpr int kApp = 71, kFieldState = 0xC4;
    auto s = talks(3, {0});
    s->core.players.w8(1, dip::kAppState + kApp, 1);
    const Diplomacy without(*s, off->diplomacy, off->research), dip(*s, on->diplomacy, on->research);
    CHECK_FALSE(dip.small_technology(1, 0));  // nothing to research is no measure: everything counts whole
    s->core.players.w8(1, kFieldState + on->research.app_field[kApp], 2);
    const Research research(s->core, on->research);
    const auto best = static_cast<std::int64_t>(research.tech_value(1, kApp, research.rival_tiers(1)));
    REQUIRE(best >= 8);
    CHECK(dip.small_technology(1, (best - 1) / 4));
    CHECK_FALSE(dip.small_technology(1, (best + 3) / 4));
    CHECK_FALSE(dip.small_technology(1, best));
    CHECK_FALSE(without.small_technology(1, 0));  // without the option
    // With more to choose from the middle one is the measure, of two in the middle the lower one, however far the best
    // stands above it.
    for (const std::vector<int>& choice :
         {std::vector<int>{kApp, 50}, std::vector<int>{20, kApp, 50}, std::vector<int>{20, kApp, 44, 50}}) {
        CAPTURE(choice.size());
        auto more = talks(3, {0});
        for (const int app : choice) {
            more->core.players.w8(1, dip::kAppState + app, 1);
            more->core.players.w8(1, kFieldState + on->research.app_field[static_cast<std::size_t>(app)], 2);
        }
        const Diplomacy talk(*more, on->diplomacy, on->research);
        const Research its(more->core, on->research);
        REQUIRE(its.selectable_apps(1).size() == choice.size());
        std::vector<std::int64_t> worth;
        for (const int app : choice) {
            worth.push_back(static_cast<std::int64_t>(its.tech_value(1, app, its.rival_tiers(1))));
        }
        std::ranges::sort(worth);
        const std::size_t middle = (choice.size() - 1) / 2;
        REQUIRE(worth.front() > 0);
        REQUIRE(worth[middle] >= 8);
        REQUIRE(worth[middle + 1] >
                4 * worth[middle]);  // so the next one as the measure would call the middle one small
        CHECK(talk.small_technology(1, (worth[middle] - 1) / 4));
        CHECK_FALSE(talk.small_technology(1, (worth[middle] + 3) / 4));
        CHECK_FALSE(talk.small_technology(1, worth[middle]));
    }
    s->core.players.w8(0, dip::kAppState + kApp, 1);
    s->core.players.w8(0, kFieldState + on->research.app_field[kApp], 2);
    CHECK_FALSE(dip.small_technology(0, 0));  // a person judges for themselves
}
