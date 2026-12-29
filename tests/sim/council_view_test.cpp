// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The council screens' data (issue #207, docs/re/council-screens.md): the view after the AI votes, the outcome for each
// choice of the human, and the turn's preview run and planned run on a save (data-gated, local save file).
#include "openmoo2/sim/council_view.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>

#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/turn_state.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

// The classic rules from data/rules.
CouncilRules classic_rules() {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto r = CouncilRules::from_rule_file(*file);
    REQUIRE(r.has_value());
    return *r;
}

// Four empires: the human 0 (pop 40 -> 4 votes), 1 (pop 120 -> 12), 2 (pop 90 -> 9), 3 (pop 30 -> 3); nobody is
// eliminated; leader names "L0".."L3".
CouncilState world() {
    CouncilState s;
    s.num_players = 4;
    s.current = 0;
    s.stardate = 35030;
    s.rng.set_seed(0x1234567);
    const int pops[4] = {40, 120, 90, 30};
    for (int p = 0; p < 4; ++p) {
        s.players.w16(p, 0xA6, pops[p]);
        s.players.w8(p, 0x25, p);  // race number
        s.players.w8(p, 0x01, 'L');
        s.players.w8(p, 0x02, '0' + p);
        s.players.w8(p, 0x28, p == 0 ? 100 : 0);
        s.players.w8(p, 0xE71, 0xFF);
    }
    return s;
}

}  // namespace

TEST_CASE("council view: candidates are the two largest, the human votes as a voter, the tallies add up",
          "[sim][council][view]") {
    const CouncilRules rules = classic_rules();
    CouncilState s = world();
    Council c(s, rules);
    c.setup();
    s.session = council_in_session;
    s.tally = {0, 0};
    c.ai_votes();
    const CouncilView v = council_view(s, rules);
    CHECK(v.candidate[0] == 1);  // 12 votes
    CHECK(v.candidate[1] == 2);  // 9 votes
    CHECK(v.candidate_votes == std::array<int, 2>{12, 9});
    CHECK(v.candidate_leader[0] == "L1");
    CHECK_FALSE(v.human_is_candidate);
    CHECK(v.human_votes == 4);
    REQUIRE(v.voters.size() == 2);  // the human (4 votes) and empire 3 (3 votes), most votes first
    CHECK(v.voters[0].empire == 0);
    CHECK(v.voters[0].vote == -1);  // the human has not voted yet
    CHECK(v.voters[1].empire == 3);
    CHECK(v.voters[1].vote >= 0);
    CHECK(v.total == 12 + 9 + 4 + 3);
    CHECK(v.needed == (v.total * 2 + 2) / 3);
    // The candidates vote for themselves.
    CHECK(v.tally[0] >= 12);
    CHECK(v.tally[1] >= 9);
}

TEST_CASE("council outcome: the human's choice decides when it tips the count; the snapshot is not changed",
          "[sim][council][view]") {
    const CouncilRules rules = classic_rules();
    CouncilState s = world();
    Council c(s, rules);
    c.setup();
    s.session = council_in_session;
    s.tally = {0, 0};
    c.ai_votes();
    const CouncilState before = s;
    const std::array<int, 2> tally_before = s.tally;
    for (int choice = 0; choice < 3; ++choice) {
        const CouncilOutcome o = council_outcome(s, rules, choice);
        CHECK(o.winner >= -1);
        CHECK_FALSE(o.human_wins);  // the human is no candidate here
        if (choice == 0) {
            CHECK(o.tally[0] == tally_before[0] + 4);
        } else if (choice == 1) {
            CHECK(o.tally[1] == tally_before[1] + 4);
        } else {
            CHECK(o.tally == tally_before);
        }
    }
    CHECK(s.tally == before.tally);
    CHECK(s.session == before.session);
}

// What the rules page says about an ally (#2309).
TEST_CASE("council: an ally votes for their ally or for nobody, and surely when at war with the other candidate",
          "[sim][council]") {
    constexpr int kVoter = 3, kAlly = 1, kOther = 2, kAttitude = 0x617, kTreaty = 0x627, kLastVote = 0xE71;
    const CouncilRules rules = classic_rules();
    for (const bool war : {false, true}) {
        CAPTURE(war);
        int for_ally = 0, nobody = 0;
        for (std::uint32_t seed = 1; seed <= 200; ++seed) {
            CouncilState s = world();
            s.rng.set_seed(seed * 7919U);
            s.players.w8(kVoter, kTreaty + kAlly, 2);
            s.players.w8(kVoter, kAttitude + kOther, 60);  // also well disposed to the other one
            s.players.w8(kVoter, kTreaty + kOther, war ? 4 : 0);
            Council c(s, rules);
            c.setup();
            s.session = council_in_session;
            s.tally = {0, 0};
            c.ai_votes();
            const int vote = s.players.u8(kVoter, kLastVote);
            CHECK((vote == kAlly || vote == 0xFF));
            for_ally += vote == kAlly ? 1 : 0;
            nobody += vote == 0xFF ? 1 : 0;
        }
        CHECK(for_ally > 0);
        CHECK((nobody > 0) == !war);
    }
}

TEST_CASE("council ceremony: a different congratulation for every figure, drawn again while one is taken",
          "[sim][council][view]") {
    Rng rng(0x1234U);
    const std::vector<int> messages = council_ceremony(rng, 6);
    REQUIRE(messages.size() == 7);  // the other candidate and six voters
    Rng again(0x1234U);
    std::vector<int> expected;
    while (expected.size() < messages.size()) {
        const int k = static_cast<int>(again.rnd0(kCouncilCongratulations));
        if (std::ranges::find(expected, k) == expected.end()) {
            expected.push_back(k);
        }
    }
    CHECK(messages == expected);
    CHECK(rng.seed() == again.seed());
    CHECK(council_ceremony(rng, 40).size() == kCouncilCongratulations);  // never more than there are
}

TEST_CASE("council: the turn of a save counts what the human saw (needs OPENMOO2_COUNCIL_SAVE)",
          "[sim][council][data]") {
    const std::string path = content::environment_variable("OPENMOO2_COUNCIL_SAVE");
    if (path.empty()) {
        SKIP("OPENMOO2_COUNCIL_SAVE is not set");
    }
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    auto save = save::read_save_file(content::from_utf8(path));
    REQUIRE(save);
    auto state = save::to_turn_state(*save, path);
    REQUIRE(state);
    // Colonies of the empires cover every star: the "half the stars are marked" condition of the trigger holds.
    // The turn refreshes the marks itself (steps 20 and 25), so they are set right before the trigger.
    TurnHooks marked;
    marked.before_step = [](TurnState& ts, int step) {
        if (step == kStepCouncilTrigger) {
            for (int s = 0; s < ts.num_stars; ++s) {
                ts.stars.w8(s, 0x14, 0);
            }
        }
    };
    for (int choice = 0; choice < 3; ++choice) {
        for (int answer = 0; answer < 2; ++answer) {
            TurnState real = *state;
            CouncilOutcome predicted;
            int asked = 0;
            marked.council_vote = [&](const CouncilState& meeting, const CouncilRules& council) {
                ++asked;
                CHECK(council_view(meeting, council).voters.size() <= 6);
                predicted = council_outcome(meeting, council, choice);
                return CouncilPlan{choice, answer};
            };
            REQUIRE(run_turn(real, *rules, marked).ok);
            INFO("choice " << choice << " answer " << answer);
            REQUIRE(asked == 1);
            CHECK(real.council.tally == predicted.tally);
            if (predicted.winner >= 0) {
                CHECK(real.council.session == (predicted.human_wins ? council_human_elected : council_other_elected));
                CHECK((real.council.winner == predicted.winner) == (answer == 0));
            } else {
                CHECK(real.council.session == council_in_session);
            }
        }
    }
}

TEST_CASE("council: absorbing an empire and a star hand-over move colonies and ships (issue #207)",
          "[sim][council][bodies]") {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    TurnState ts;
    ts.num_players = 2;
    ts.num_colonies = 1;
    ts.num_ships = 2;
    ts.num_stars = 1;
    ts.stardate = 35100;
    for (int k = 0; k < 67; ++k) {
        ts.leaders.w8(k, 0x3A, 0xFF);  // no officer belongs to anybody
    }
    ts.stars.w16(0, 0x4A, 0);       // orbit slot 0: planet 0
    ts.planets.w16(0, 0, 0);        // planet 0 carries colony 0
    ts.planets.w8(0, 2, 0);         // at star 0
    ts.colonies.w8(0, 0, 0);        // owned by empire 0
    ts.colonies.w16(0, 2, 0);       // on planet 0
    ts.colonies.w8(0, 0x0A, 1);     // one colonist ...
    ts.colonies.w8(0, 0x0C, 0x05);  // ... of empire 0 (bits 4 to 6), job bits 5
    ts.ships.w8(0, 0x63, 0);        // ship 0 belongs to empire 0
    ts.ships.w16(0, 0x74, 0xFFFF);  // no officer on board
    ts.ships.w8(1, 0x63, 1);
    ts.ships.w16(1, 0x74, 0xFFFF);

    SECTION("a star hand-over gives the colony and the presence to the taker") {
        apply_council_bodies(ts, *rules, {{CouncilEffectKind::star_handover, {0, 0, 1}}});
        CHECK(ts.colonies.i8(0, 0) == 1);
        // The colonist's owner bits follow (the recalculations after the hand-over may touch the other bits).
        CHECK(((ts.colonies.u8(0, 0x0C) >> 4) & 7) == 1);
        CHECK((ts.stars.u8(0, 0x33) & 2) != 0);
        CHECK(ts.ships.i8(0, 0x63) == 0);  // ships are not part of a hand-over
    }
    SECTION("an absorbed empire gives colonies and ships to its master and is eliminated") {
        apply_council_bodies(ts, *rules, {{CouncilEffectKind::absorb, {0, 1}}});
        CHECK(ts.colonies.i8(0, 0) == 1);
        CHECK(ts.ships.i8(0, 0x63) == 1);
        CHECK(ts.ships.i8(1, 0x63) == 1);
        CHECK(ts.players.u8(0, 0x24) == 1);      // eliminated
        CHECK(ts.players.u8(0, 0xE72) == 0xFF);  // no master any more
    }
    SECTION("an outpost passes over like a colony (#172: 30 absorbed empires with one in the routine oracle)") {
        ts.colonies.w8(0, 6, 1);
        apply_council_bodies(ts, *rules, {{CouncilEffectKind::absorb, {0, 1}}});
        CHECK(ts.colonies.i8(0, 0) == 1);
        CHECK(ts.planets.u16(0, 0) == 0);
    }
}

TEST_CASE("council view: with more voters than seats the human comes last, everybody else stays in order",
          "[sim][council][view][empires]") {
    const CouncilRules rules = classic_rules();
    for (const int empires : {8, 9, 13}) {
        CouncilState s;
        s.players = empires > 8 ? RecordTable(wide::kPlayer, kMostEmpires) : RecordTable(wide::kOldPlayer, 8);
        s.num_players = empires;
        s.current = 4;
        s.stardate = 35030;
        s.rng.set_seed(1);
        for (int p = 0; p < empires; ++p) {
            s.players.w16(p, 0xA6, 200 - 10 * p);  // empire 0 is the largest
            s.players.w8(p, 0x28, p == 4 ? 100 : 0);
        }
        Council c(s, rules);
        c.setup();
        std::vector<int> order;
        for (const CouncilVoterView& v : council_view(s, rules).voters) {
            order.push_back(v.empire);
            CHECK(v.place == v.empire - 2);  // the original's place stays known, the human's too (#904)
        }
        std::vector<int> wanted;
        for (int p = 2; p < empires; ++p) {
            if (p != 4 || empires == 8) {
                wanted.push_back(p);
            }
        }
        if (empires > 8) {
            wanted.push_back(4);
        }
        CHECK(order == wanted);
    }
}

TEST_CASE("council: very large empires are elected by the votes they really have (#2176)",
          "[sim][council][view][limits]") {
    CouncilRules rules = classic_rules();
    rules.vote_divisor = 1;  // a mod: a vote for every inhabitant
    constexpr int kAlliance = 2, kWar = 5;
    // The human 0 and empire 1 stand. Empire 2 is at war with empire 1 and stands to the human as given.
    const auto meeting = [&rules](const std::array<int, 3>& people, int to_human) {
        CouncilState s = world();
        s.num_players = 3;
        for (int p = 0; p < 3; ++p) {
            s.players.w16(p, 0xA6, people[static_cast<std::size_t>(p)]);
        }
        s.players.w8_of(2, 0x627, 0, to_human);
        s.players.w8_of(2, 0x627, 1, kWar);
        Council(s, rules).open();
        return s;
    };
    constexpr int kAbstains = 2;
    SECTION("nobody wins without votes") {
        CouncilState s = meeting({12000, 12000, 12000}, kWar);
        CHECK(council_outcome(s, rules, kAbstains).winner == 0);  // the original: 36,000 votes are below 0
        rules.whole_numbers = true;
        s = meeting({12000, 12000, 12000}, kWar);
        const CouncilView v = council_view(s, rules);
        CHECK(v.total == 36000);
        CHECK(v.needed == 24000);
        const CouncilOutcome shown = council_outcome(s, rules, kAbstains);
        CHECK(shown.winner == -1);
        CHECK(shown.tally == std::array<int, 2>{0, 12000});
        Council(s, rules).finish(kAbstains, 0);  // what the turn does
        CHECK(s.tally == shown.tally);
        CHECK(s.winner == -1);
    }
    SECTION("a tally above 32,767 wins") {
        rules.whole_numbers = true;
        CouncilState s = meeting({30000, 12000, 10000}, kAlliance);
        const CouncilView v = council_view(s, rules);
        CHECK(v.tally == std::array<int, 2>{10000, 12000});
        CHECK(v.human_votes == 30000);
        CHECK(v.needed == 34667);  // two thirds of 52,000, rounded up
        const CouncilOutcome shown = council_outcome(s, rules, 0);
        CHECK(shown.tally == std::array<int, 2>{40000, 12000});
        CHECK(shown.human_wins);
        Council(s, rules).finish(0, 0);
        CHECK(s.tally == shown.tally);
        CHECK(s.winner == 0);
    }
}

TEST_CASE("council: what a voter thinks keeps its sign with large numbers of a mod (#2176)", "[sim][council][limits]") {
    CouncilRules rules = classic_rules();
    CouncilState s = world();
    s.players.w8_of(3, 0x7EE, 1, 100);  // a very good opinion of empire 1
    const int usual = Council(s, rules).leaning_score(1, 3, 2);
    CHECK(usual > 0);
    rules.whole_numbers = true;
    CHECK(Council(s, rules).leaning_score(1, 3, 2) == usual);
    rules.opinion_weight = 400;
    CHECK(Council(s, rules).leaning_score(1, 3, 2) >= 40000);
    rules.whole_numbers = false;
    CHECK(Council(s, rules).leaning_score(1, 3, 2) < 0);
}

TEST_CASE("council: the memory of answers and gifts counts against a candidate, with the repair for it (#2281)",
          "[sim][council][fixes]") {
    constexpr int kVoter = 3, kPerson = 0, kRival = 1, kMood = 0x617, kTreaty = 0x627, kMemory = 0x827;
    constexpr int kNoTreaty = 0, kAlly = 2, kWar = 4;
    const CouncilRules off = classic_rules();
    REQUIRE_FALSE(off.fix_memory_counts_for);  // 1.31
    CouncilRules on = off;
    on.fix_memory_counts_for = true;
    const auto score = [](const CouncilRules& rules, int memory, int treaty, int level) {
        CouncilState s = world();
        s.difficulty = level;
        s.players.w8_of(kVoter, kMood, kPerson, 30);
        s.players.w8_of(kVoter, kTreaty, kPerson, treaty);
        s.players.w16_of(kVoter, kMemory, kPerson, memory);
        return Council(s, rules).leaning_score(kPerson, kVoter, kRival);
    };
    for (const int memory : {-6, -1, 0, 1, 2, 10}) {
        CAPTURE(memory);
        CHECK(score(off, memory, kNoTreaty, 0) == 30 - 20 * memory);
        CHECK(score(on, memory, kNoTreaty, 0) == 30 + 20 * memory);
        CHECK(score(on, memory, kNoTreaty, 3) == (30 + 20 * memory) * 6 / 9);  // the hard levels cut a person's score
        for (const CouncilRules& rules : {off, on}) {                          // an enemy or an ally asks no memory
            CHECK(score(rules, memory, kWar, 0) == off.war_score);
            CHECK(score(rules, memory, kAlly, 0) == off.ally_score);
        }
    }
    // Whole meetings: empire 3 remembers ten steps for candidate 1 and does not lean to candidate 2 at all.
    const auto votes_for = [](const CouncilRules& rules) {
        int votes = 0;
        for (std::uint32_t seed = 1; seed <= 50; ++seed) {
            CouncilState s = world();
            s.rng.set_seed(seed * 7919U);
            s.players.w16_of(kVoter, kMemory, kRival, 10);
            Council c(s, rules);
            c.setup();
            s.session = council_in_session;
            s.tally = {0, 0};
            c.ai_votes();
            votes += s.players.u8(kVoter, 0xE71) == kRival ? 1 : 0;
        }
        return votes;
    };
    CHECK(votes_for(off) == 0);
    CHECK(votes_for(on) == 50);
}
