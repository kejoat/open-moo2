// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Diplomacy commands (docs/re/diplomacy-actions.md, issue #190) on a small hand-made state: treaty proposals, ending
// treaties, declaring war, surrender, the ignore and spy-mode buttons, their refusals and the text form. The parity
// with the original is the data-gated commands_diplomacy_parity_test.cpp.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/council.hpp"
#include "openmoo2/sim/diplomacy.hpp"
#include "openmoo2/sim/rule_fixes.hpp"
#include "openmoo2/sim/turn_windows.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

// The classic rules from data/rules.
TurnRules classic_rules() {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    auto rules = TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    return *rules;
}

constexpr int kHuman = 0;
constexpr int kAi = 1;
constexpr int kThird = 2;

// A human empire (0), two AI empires (1, 2), no colonies; the human has met both and has a friendly standing with
// empire 1 (reputation, attitude and opinion all high), so its proposals are accepted whatever the dice say.
TurnState diplomacy_state() {
    TurnState s;
    for (int l = 0; l < kLeaderSlotCount; ++l) {
        s.leaders.w8(l, 0x3A, 0xFF);
    }
    for (int c = 0; c < kColonySlotCount; ++c) {
        s.colonies.w8(c, 0, 0xFF);
    }
    s.num_players = 3;
    s.players.w8(kHuman, dip::kCtl, 100);
    s.players.w8(kAi, dip::kCtl, 1);
    s.players.w8(kThird, dip::kCtl, 1);
    s.players.w8(kAi, dip::kPers, 2);
    s.players.w8(kThird, dip::kPers, 2);
    for (const int ai : {kAi, kThird}) {
        s.players.w8(kHuman, dip::kContact + ai, 1);
        s.players.w8(ai, dip::kContact + kHuman, 1);
    }
    s.players.w32(kHuman, dip::kTreasury, 500);
    s.players.w32(kAi, dip::kTreasury, 500);
    for (int p = 0; p < 3; ++p) {
        s.players.w16(p, 0x5A2, 6);  // the counters the treaty values scale with
        s.players.w16(p, 0x5C4, 8);
        for (int o = 0; o < 3; ++o) {
            s.players.w8(p, dip::kPending + o, 0xFF);
        }
        s.players.w8(p, 0xE72, 0xFF);  // council vote: nobody
    }
    s.players.w8(kAi, dip::kRep + kHuman, 100);
    s.players.w8(kAi, dip::kAtt + kHuman, 100);
    s.players.w8(kAi, dip::kAttTarget + kHuman, 100);
    s.rng = Rng(0x38C07AB4U);
    return s;
}

// Lowers the computer player's opinion of the human.
void make_hostile(TurnState& s) {
    s.players.w8(kAi, dip::kRep + kHuman, 0x9C);
    s.players.w8(kAi, dip::kAtt + kHuman, 0x9C);
    s.players.w8(kAi, dip::kAttTarget + kHuman, 0x9C);
}

// A command of a player.
Command cmd(auto order, int player = kHuman) {
    return Command{.player = static_cast<PlayerId>(player), .order = std::move(order)};
}

}  // namespace

TEST_CASE("diplomacy commands: text form round trip", "[commands][diplomacy]") {
    const std::vector<Command> all{
        cmd(ProposeTreaty{.other = 1, .kind = 7, .accept_counter = true}),
        cmd(ProposeTreaty{.other = 3, .kind = 1}),
        cmd(BreakTreaty{.other = 2, .which = 9}),
        cmd(DeclareWar{.other = 1, .at_once = true}),
        cmd(DeclareWar{.other = 4, .at_once = false}),
        cmd(Surrender{.other = 5}),
        cmd(ToggleIgnore{.other = 6}),
        cmd(SetSpyMode{.other = 1, .mode = 2}),
        cmd(SendSpies{.from = 0, .to = 12, .count = 63}),
        cmd(Demand{.other = 2, .kind = 6, .target = 45}),
        cmd(OfferGift{.other = 3, .kind = 4, .amount = 800}),
        cmd(ExchangeTech{.other = 1, .give = 12, .take = 130}),
    };
    for (const Command& c : all) {
        const std::string text = to_text(c);
        const auto back = parse_command(text);
        REQUIRE(back.has_value());
        CHECK(*back == c);
        CHECK(to_text(*back) == text);
    }
    CHECK(to_text(all[0]) == "propose 0 1 7 1");
    CHECK(to_text(all[4]) == "war 0 4 0");
    CHECK(!parse_command("propose 0 1 7").has_value());
    CHECK(!parse_command("break 0 13 7").has_value());
    CHECK(!parse_command("propose 0 1 7 2").has_value());
    CHECK(!parse_command("spy-mode 0 1").has_value());
    CHECK(to_text(cmd(SendSpies{.from = 0, .to = 2, .count = 20})) == "spies 0 0 2 20");
    for (const std::string bad :
         {"spies 0 0 2", "spies 0 0 2 0", "spies 0 0 2 64", "spies 0 0 13 1", "spies 0 0 2 1 1"}) {
        INFO(bad);
        CHECK(!parse_command(bad).has_value());
    }
}

TEST_CASE("diplomacy commands: spies go from place to place and keep their task (#935)", "[commands][diplomacy]") {
    const TurnRules rules = classic_rules();
    constexpr int kSpyBytes = 0xE57;
    TurnState s = diplomacy_state();
    s.players.w8(kHuman, kSpyBytes + kHuman, 21);
    s.players.w8(kHuman, kSpyBytes + kAi, 5 | 1 << 6);
    s.players.w8(kHuman, kSpyBytes + kThird, 50 | 2 << 6);
    const auto at = [&s](int place) { return static_cast<int>(s.players.u8(kHuman, kSpyBytes + place)); };
    const auto send = [&](int from, int to, int count, int player = kHuman) {
        const auto place = [](int k) { return static_cast<std::uint8_t>(k); };
        return apply_command(s, rules,
                             cmd(SendSpies{.from = place(from), .to = place(to), .count = place(count)}, player));
    };
    const auto rng = s.rng.seed();
    // From home, from one empire to another, home again: only the two numbers change.
    REQUIRE(send(kHuman, kAi, 20).ok());
    CHECK(at(kHuman) == 1);
    CHECK(at(kAi) == (25 | 1 << 6));
    REQUIRE(send(kAi, kThird, 13).ok());
    CHECK(at(kAi) == (12 | 1 << 6));
    CHECK(at(kThird) == (63 | 2 << 6));
    REQUIRE(send(kThird, kHuman, 62).ok());
    CHECK(at(kThird) == (1 | 2 << 6));
    CHECK(at(kHuman) == 63);
    CHECK(s.rng.seed() == rng);  // nothing is drawn
    // Never more than there are, never more than fit, never nothing, never to where they are.
    const std::vector<std::uint8_t> before = s.players.bytes();
    CHECK(send(kAi, kThird, 13).refusal == CommandRefusal::bad_spies);
    CHECK(send(kAi, kHuman, 1).refusal == CommandRefusal::bad_spies);
    CHECK(send(kAi, kThird, 0).refusal == CommandRefusal::bad_spies);
    CHECK(send(kAi, kAi, 1).refusal == CommandRefusal::bad_spies);
    CHECK(send(kAi, 200, 1).refusal == CommandRefusal::unknown_player);
    CHECK(send(kHuman, kAi, 1, 9).refusal == CommandRefusal::unknown_player);
    // Not to an empire he does not know, and not to one that is gone.
    s.players.w8(kHuman, dip::kContact + kThird, 0);
    CHECK(send(kAi, kThird, 1).refusal == CommandRefusal::no_contact);
    s.players.w8(kHuman, dip::kContact + kThird, 1);
    s.players.w8(kThird, 0x24, 1);
    CHECK(send(kAi, kThird, 1).refusal == CommandRefusal::unknown_player);
    s.players.w8(kThird, 0x24, 0);
    CHECK(s.players.bytes() == before);
}

TEST_CASE("diplomacy commands: a trade treaty is accepted and signed", "[commands][diplomacy]") {
    const TurnRules rules = classic_rules();
    TurnState s = diplomacy_state();
    const auto before = s.rng;
    const CommandResult r = apply_command(s, rules, cmd(ProposeTreaty{.other = kAi, .kind = 7}));
    REQUIRE(r.ok());
    CHECK(r.answer == 1);
    CHECK(r.reply == 0x85);
    CHECK(r.offer_kind == 0);
    CHECK(s.rng.seed() != before.seed());  // the answer drew numbers
    for (const auto& [p, q] : {std::pair{kHuman, kAi}, std::pair{kAi, kHuman}}) {
        CHECK(s.players.u8(p, dip::kTrade + q) == 1);
        CHECK(s.players.i16(p, 0x5A4 + 2 * q) == -3);  // min(6, 6) / 2, negated
        CHECK(s.players.i16(p, 0x5B4 + 2 * q) == 3);   // government 0: factor 100
        CHECK(s.players.u8(p, dip::kBond + q) > 0);
    }
    // the human's view of the empire: every component -10, the trade-side one -20 more
    CHECK(s.players.i16(kHuman, dip::kRel0 + 0x00 + 2 * kAi) == -10);
    CHECK(s.players.i16(kHuman, dip::kRel0 + 0x10 + 2 * kAi) == -30);
    CHECK(s.players.i16(kHuman, dip::kRel0 + 0x20 + 2 * kAi) == -10);
    CHECK(s.players.i16(kHuman, dip::kRel0 + 0x30 + 2 * kAi) == -10);
    // the empire's own view fell by the answer's evaluation
    CHECK(s.players.i16(kAi, dip::kRel0 + 0x20 + 2 * kHuman) == -10);
    // the third empire was not touched
    CHECK(s.players.u8(kThird, dip::kTrade + kHuman) == 0);
    // asking again for the same treaty is not possible
    const CommandResult again = apply_command(s, rules, cmd(ProposeTreaty{.other = kAi, .kind = 7}));
    CHECK(again.refusal == CommandRefusal::not_possible);
}

TEST_CASE("diplomacy commands: a trade treaty signed while pirates disturb a partner starts at half (#944)",
          "[commands][diplomacy]") {
    const TurnRules rules = classic_rules();
    for (const int home : {kHuman, kAi, kThird}) {  // whose colony stands at the pirates' star
        TurnState s = diplomacy_state();
        s.num_stars = 1;
        s.stars.set_mask(0, 0x38, 1 << home);
        s.events.w8(14, 1, 2);
        s.events.w16(14, 3, 0);
        for (int p = 0; p < 3; ++p) {
            s.players.w16(p, 0x5A2, 24);
            s.players.w16(p, 0x5C4, 24);
        }
        TurnState research = s;
        REQUIRE(apply_command(s, rules, cmd(ProposeTreaty{.other = kAi, .kind = 7})).answer == 1);
        const int base = home == kThird ? 12 : 6;
        for (const auto& [p, q] : {std::pair{kHuman, kAi}, std::pair{kAi, kHuman}}) {
            CHECK(s.players.i16(p, 0x5A4 + 2 * q) == -base);
            CHECK(s.players.i16(p, 0x5B4 + 2 * q) == base);
        }
        // A research treaty does not mind them.
        REQUIRE(apply_command(research, rules, cmd(ProposeTreaty{.other = kAi, .kind = 8})).answer == 1);
        CHECK(research.players.i16(kHuman, 0x5C6 + 2 * kAi) == -12);
    }
}

TEST_CASE("diplomacy commands: research treaty, peace, pact and alliance change the records", "[commands][diplomacy]") {
    const TurnRules rules = classic_rules();
    {
        TurnState s = diplomacy_state();
        REQUIRE(apply_command(s, rules, cmd(ProposeTreaty{.other = kAi, .kind = 8})).answer == 1);
        CHECK(s.players.u8(kHuman, dip::kResearch + kAi) == 1);
        CHECK(s.players.u8(kAi, dip::kResearch + kHuman) == 1);
        CHECK(s.players.i16(kHuman, 0x5C6 + 2 * kAi) == -4);
        CHECK(s.players.i16(kHuman, 0x5D6 + 2 * kAi) == 2);  // government 0 gets half of the value 4
    }
    {
        TurnState s = diplomacy_state();
        const CommandResult r = apply_command(s, rules, cmd(ProposeTreaty{.other = kAi, .kind = 1}));
        REQUIRE(r.ok());
        CHECK(r.answer == 1);
        CHECK(s.players.u8(kHuman, dip::kTreaty + kAi) == 1);
        CHECK(s.players.u8(kAi, dip::kTreaty + kHuman) == 1);
        CHECK(s.players.i16(kHuman, dip::kRel0 + 2 * kAi) == -30);  // component 0 for a pact
        // the alliance needs the pact first and an attitude of 50; a modest reputation keeps the answer easy
        s.players.w8(kAi, dip::kRep + kHuman, 0);
        s.players.w16(kAi, dip::kRel0 + 2 * kHuman, 120);  // the empire's trust in the pair (component 0)
        const CommandResult ally = apply_command(s, rules, cmd(ProposeTreaty{.other = kAi, .kind = 2}));
        REQUIRE(ally.ok());
        CHECK(ally.answer == 1);
        CHECK(s.players.u8(kHuman, dip::kTreaty + kAi) == 2);
    }
    {
        TurnState s = diplomacy_state();
        CHECK(apply_command(s, rules, cmd(ProposeTreaty{.other = kAi, .kind = 2})).refusal ==
              CommandRefusal::not_possible);
        // peace only makes sense during a war
        CHECK(apply_command(s, rules, cmd(ProposeTreaty{.other = kAi, .kind = 3})).refusal ==
              CommandRefusal::not_possible);
        s.players.w8(kHuman, dip::kTreaty + kAi, 4);
        s.players.w8(kAi, dip::kTreaty + kHuman, 4);
        s.players.w8(kAi, 0x717 + kHuman, 40);  // the war has lasted
        const CommandResult r = apply_command(s, rules, cmd(ProposeTreaty{.other = kAi, .kind = 3}));
        REQUIRE(r.ok());
        REQUIRE(r.answer == 1);  // the random numbers are fixed: a no would leave the peace untested (#1195)
        CHECK(s.players.u8(kHuman, dip::kTreaty + kAi) == 3);
        CHECK(s.players.u8(kAi, dip::kTreaty + kHuman) == 3);
    }
}

TEST_CASE("diplomacy commands: a hostile empire refuses and the penalties still apply", "[commands][diplomacy]") {
    const TurnRules rules = classic_rules();
    TurnState s = diplomacy_state();
    make_hostile(s);
    const CommandResult r = apply_command(s, rules, cmd(ProposeTreaty{.other = kAi, .kind = 7}));
    REQUIRE(r.ok());
    CHECK(r.answer == 0);
    CHECK(r.offer_kind == 0);
    CHECK(s.players.u8(kHuman, dip::kTrade + kAi) == 0);
    CHECK(s.players.i16(kHuman, dip::kRel0 + 0x10 + 2 * kAi) == -30);
}

TEST_CASE("diplomacy commands: a refused peace costs less in the small menu of the race pick (#1973)",
          "[commands][diplomacy]") {
    // A recorded game: 10 on every part of the human's view; only the full menu takes 20 more from the fourth.
    const TurnRules rules = classic_rules();
    for (const int with_pick : {-1, kHuman, kAi}) {
        INFO("empire with the pick " << with_pick);
        TurnState s = diplomacy_state();
        make_hostile(s);
        s.players.w8(kHuman, dip::kTreaty + kAi, 4);
        s.players.w8(kAi, dip::kTreaty + kHuman, 4);
        if (with_pick >= 0) {
            s.players.w8(with_pick, dip::kPickB2, 1);
        }
        const CommandResult r = apply_command(s, rules, cmd(ProposeTreaty{.other = kAi, .kind = 3}));
        REQUIRE(r.ok());
        REQUIRE(r.answer == 0);
        for (int part = 0; part < 4; ++part) {
            CHECK(s.players.i16(kHuman, dip::kRel0 + dip::kRelStep * part + 2 * kAi) ==
                  (part == 3 && with_pick < 0 ? -30 : -10));
        }
    }
}

TEST_CASE("diplomacy commands: refusals leave the state untouched", "[commands][diplomacy]") {
    const TurnRules rules = classic_rules();
    TurnState s = diplomacy_state();
    s.players.w8(kHuman, dip::kContact + kThird, 0);
    const RecordTable players = s.players;
    const auto seed = s.rng.seed();
    const auto check = [&](const Command& c, CommandRefusal want) {
        const CommandResult r = apply_command(s, rules, c);
        CHECK(r.refusal == want);
        CHECK(s.players.bytes() == players.bytes());
        CHECK(s.rng.seed() == seed);
    };
    check(cmd(ProposeTreaty{.other = kThird, .kind = 7}), CommandRefusal::no_contact);
    check(cmd(ProposeTreaty{.other = 5, .kind = 7}), CommandRefusal::unknown_player);
    check(cmd(ProposeTreaty{.other = kHuman, .kind = 7}), CommandRefusal::unknown_player);
    check(cmd(ProposeTreaty{.other = kAi, .kind = 4}), CommandRefusal::bad_proposal);
    check(cmd(BreakTreaty{.other = kAi, .which = 7}), CommandRefusal::not_possible);
    check(cmd(BreakTreaty{.other = kAi, .which = 3}), CommandRefusal::bad_proposal);
    check(cmd(Surrender{.other = kThird}), CommandRefusal::no_contact);
    check(cmd(SetSpyMode{.other = kAi, .mode = 3}), CommandRefusal::bad_proposal);
    check(cmd(ProposeTreaty{.other = kAi, .kind = 7}, 5), CommandRefusal::unknown_player);
    // a human on the other side (network game)
    s.players.w8(kAi, dip::kCtl, 100);
    const RecordTable humans = s.players;
    CHECK(apply_command(s, rules, cmd(ProposeTreaty{.other = kAi, .kind = 7})).refusal == CommandRefusal::unsupported);
    CHECK(s.players.bytes() == humans.bytes());
}

TEST_CASE("diplomacy commands: an empire at the bottom of relations will not talk", "[commands][diplomacy]") {
    const TurnRules rules = classic_rules();
    TurnState s = diplomacy_state();
    s.players.w16(kHuman, dip::kRel0 + 0x20 + 2 * kAi, -150);
    CHECK(apply_command(s, rules, cmd(ProposeTreaty{.other = kAi, .kind = 7})).refusal ==
          CommandRefusal::will_not_talk);
    TurnState total_war = diplomacy_state();
    total_war.diplomacy.mode = 3;
    CHECK(apply_command(total_war, rules, cmd(Surrender{.other = kAi})).refusal == CommandRefusal::will_not_talk);
}

TEST_CASE("diplomacy commands: ending treaties", "[commands][diplomacy]") {
    const TurnRules rules = classic_rules();
    {
        TurnState s = diplomacy_state();
        REQUIRE(apply_command(s, rules, cmd(ProposeTreaty{.other = kAi, .kind = 7})).answer == 1);
        const CommandResult r = apply_command(s, rules, cmd(BreakTreaty{.other = kAi, .which = 7}));
        REQUIRE(r.ok());
        CHECK(s.players.u8(kHuman, dip::kTrade + kAi) == 0);
        CHECK(s.players.u8(kAi, dip::kTrade + kHuman) == 0);
        CHECK(r.reply == 0x9C);
    }
    {
        TurnState s = diplomacy_state();
        REQUIRE(apply_command(s, rules, cmd(ProposeTreaty{.other = kAi, .kind = 1})).answer == 1);
        const CommandResult r = apply_command(s, rules, cmd(BreakTreaty{.other = kAi, .which = 1}));
        REQUIRE(r.ok());
        CHECK(s.players.u8(kHuman, dip::kTreaty + kAi) != 1);
        CHECK((r.reply == 0x99 || r.reply == 0x9A));
        // both sides remember that the human broke the agreement
        CHECK(s.players.u8(kHuman, 0x727 + kAi) == 1);
        CHECK(s.players.u8(kAi, 0x727 + kHuman) == 1);
    }
    {
        TurnState s = diplomacy_state();
        s.players.w16(kHuman, dip::kTribute + 2 * kAi, 1);
        s.players.w16(kAi, dip::kTribute + 2 * kHuman, 0);
        const CommandResult r = apply_command(s, rules, cmd(BreakTreaty{.other = kAi, .which = 9}));
        REQUIRE(r.ok());
        CHECK(s.players.i16(kHuman, dip::kTribute + 2 * kAi) == 0);
        CHECK((r.reply == 0xAB || r.reply == 0xAC));
    }
}

TEST_CASE("diplomacy commands: a weaker empire answers the end of a treaty as its character says (#1067)",
          "[commands][diplomacy]") {
    const TurnRules rules = classic_rules();
    constexpr int kPower = 0x5EC;  // the strength of an empire's fleet against another one
    constexpr int kTries = 400;
    // How often in 100 tries the end of `which` starts a war or ends the pact the two have.
    const auto answers = [&](int personality, int which, std::uint32_t fleet) {
        int war = 0;
        int pact_ended = 0;
        for (int k = 0; k < kTries; ++k) {
            TurnState s = diplomacy_state();
            s.rng = Rng(0x38C07AB4U + 7919U * static_cast<std::uint32_t>(k));
            s.players.w8(kAi, dip::kPers, personality);
            s.players.w32(kAi, kPower + 4 * kHuman, fleet);
            s.players.w32(kHuman, kPower + 4 * kAi, 1000);
            for (const auto& [p, q] : {std::pair{kHuman, kAi}, std::pair{kAi, kHuman}}) {
                s.players.w8(p, dip::kTreaty + q, 1);
                s.players.w8(p, dip::kTrade + q, 1);
            }
            REQUIRE(apply_command(s, rules, cmd(BreakTreaty{.other = kAi, .which = static_cast<std::uint8_t>(which)}))
                        .ok());
            const int treaty = s.players.u8(kHuman, dip::kTreaty + kAi);
            war += treaty >= 4 ? 1 : 0;
            pact_ended += treaty == 0 ? 1 : 0;
        }
        return std::pair{war * 100 / kTries, pact_ended * 100 / kTries};
    };
    // Half as strong as the player: the second condition holds in half of the tries.
    const std::array<int, 6> percent{100, 50, 50, 100, 50, 20};
    for (int personality = 0; personality < 6; ++personality) {
        const int want = percent[static_cast<std::size_t>(personality)] / 2;
        const int war = answers(personality, 1, 500).first;
        const int ended = answers(personality, 7, 500).second;
        INFO("personality " << personality << ": war " << war << ", pact ended " << ended << " in 100, expected "
                            << want);
        CHECK(std::abs(war - want) <= 8);
        CHECK(std::abs(ended - want) <= 8);
    }
    // As strong as the player or stronger: it takes the end of a pact calmly.
    CHECK(answers(0, 1, 1000).first == 0);
    CHECK(answers(0, 7, 3000).second == 0);
}

TEST_CASE("diplomacy commands: a second person answers the end of a treaty and a war in the right words (#1078)",
          "[commands][diplomacy]") {
    const TurnRules rules = classic_rules();
    // Two people at one computer who have every kind of treaty; the second one's record still has a character byte.
    const auto two_people = [](int treaty) {
        TurnState s = diplomacy_state();
        s.game_mode = kHotseatMode;
        s.players.w8(kAi, dip::kCtl, 100);
        s.players.w8(kAi, dip::kPers, 4);
        for (const auto& [p, q] : {std::pair{kHuman, kAi}, std::pair{kAi, kHuman}}) {
            s.players.w8(p, dip::kTreaty + q, treaty);
            s.players.w8(p, dip::kTrade + q, 1);
            s.players.w8(p, dip::kResearch + q, 1);
        }
        s.players.w16(kHuman, dip::kTribute + 2 * kAi, 1);
        return s;
    };
    const auto agreed = [](auto order) {
        Command c = cmd(order);
        c.consent = true;
        return c;
    };
    const std::vector<std::array<int, 3>> ended{{1, 1, 0x99}, {2, 2, 0x99}, {7, 1, 0x9C}, {8, 1, 0x9E}, {9, 1, 0xAB}};
    for (const auto& [which, treaty, words] : ended) {
        INFO("treaty " << which);
        TurnState s = two_people(treaty);
        const CommandResult r =
            apply_command(s, rules, agreed(BreakTreaty{.other = kAi, .which = static_cast<std::uint8_t>(which)}));
        REQUIRE(r.ok());
        CHECK(r.reply == words);
        CHECK(s.players.u8(kHuman, dip::kTreaty + kAi) < 4);  // a person starts no war by himself
    }
    TurnState s = two_people(1);
    const CommandResult war = apply_command(s, rules, agreed(DeclareWar{.other = kAi, .at_once = true}));
    REQUIRE(war.ok());
    CHECK(war.reply == 0xA0);
    // A computer empire of that character still has its own words.
    TurnState computer = two_people(1);
    computer.game_mode = 0;
    computer.players.w8(kAi, dip::kCtl, 1);
    CHECK(apply_command(computer, rules, cmd(DeclareWar{.other = kAi, .at_once = true})).reply == 0x42);
}

TEST_CASE("diplomacy commands: determinism", "[commands][diplomacy]") {
    const TurnRules rules = classic_rules();
    TurnState a = diplomacy_state();
    TurnState b = diplomacy_state();
    const Command c = cmd(ProposeTreaty{.other = kAi, .kind = 1});
    const CommandResult ra = apply_command(a, rules, c);
    const CommandResult rb = apply_command(b, rules, c);
    CHECK(ra.reply == rb.reply);
    CHECK(a.players.bytes() == b.players.bytes());
    CHECK(a.rng.seed() == b.rng.seed());
}

TEST_CASE("diplomacy commands: war, surrender and the screen's buttons", "[commands][diplomacy]") {
    const TurnRules rules = classic_rules();
    {
        TurnState s = diplomacy_state();
        const CommandResult r = apply_command(s, rules, cmd(DeclareWar{.other = kAi, .at_once = true}));
        REQUIRE(r.ok());
        CHECK(s.players.u8(kHuman, dip::kTreaty + kAi) >= 4);
        CHECK(s.players.u8(kAi, dip::kTreaty + kHuman) >= 4);
        CHECK(r.reply == 0xA0);
        // the war put the relations at the bottom: the empire does not talk any more
        CHECK(apply_command(s, rules, cmd(DeclareWar{.other = kAi, .at_once = true})).refusal ==
              CommandRefusal::will_not_talk);
        // the screen's button needs no audience, but a war that runs cannot be declared again
        CHECK(apply_command(s, rules, cmd(DeclareWar{.other = kAi, .at_once = false})).refusal ==
              CommandRefusal::not_possible);
    }
    {
        TurnState s = diplomacy_state();
        REQUIRE(apply_command(s, rules, cmd(DeclareWar{.other = kAi, .at_once = false})).ok());
        CHECK(s.players.u8(kHuman, dip::kPending + kAi) == 0);
        CHECK(s.players.u8(kHuman, dip::kTreaty + kAi) == 0);
    }
    {
        TurnState s = diplomacy_state();
        REQUIRE(apply_command(s, rules, cmd(Surrender{.other = kAi})).ok());
        CHECK(static_cast<std::int8_t>(s.players.u8(kHuman, 0xE72)) == kAi);
        // serving somebody already: no second surrender
        CHECK(apply_command(s, rules, cmd(Surrender{.other = kThird})).refusal == CommandRefusal::not_possible);
    }
    {
        TurnState s = diplomacy_state();
        REQUIRE(apply_command(s, rules, cmd(ToggleIgnore{.other = kThird})).ok());
        CHECK(s.players.u8(kHuman, 0xE60) == (1 << kThird));
        REQUIRE(apply_command(s, rules, cmd(ToggleIgnore{.other = kThird})).ok());
        CHECK(s.players.u8(kHuman, 0xE60) == 0);
    }
    {
        TurnState s = diplomacy_state();
        s.players.w8(kHuman, 0xE57 + kAi, 5);
        REQUIRE(apply_command(s, rules, cmd(SetSpyMode{.other = kAi, .mode = 2})).ok());
        CHECK(s.players.u8(kHuman, 0xE57 + kAi) == (5 | (2 << 6)));
        REQUIRE(apply_command(s, rules, cmd(SetSpyMode{.other = kAi, .mode = 0})).ok());
        CHECK(s.players.u8(kHuman, 0xE57 + kAi) == 5);
    }
}

TEST_CASE("diplomacy commands: the audience of a computer player draws at its opening as the original",
          "[commands][diplomacy]") {
    const TurnRules rules = classic_rules();
    // How far the generator goes when the scene opens.
    const auto steps = [&](TurnState s) {
        Rng expected(s.rng.seed());
        REQUIRE(apply_command(s, rules, cmd(TalkScene{kAi, true})).ok());
        int n = 0;
        for (; expected.seed() != s.rng.seed() && n < 10; ++n) {
            (void)expected.next_raw();
        }
        return n;
    };
    const TurnState full = diplomacy_state();
    CHECK(audience_builds_lists(full, kHuman, kAi));
    CHECK(steps(full) == 4);  // music, greeting, the exchange's lists, greeting
    for (const int holder : {static_cast<int>(kHuman), static_cast<int>(kAi)}) {
        TurnState s = diplomacy_state();
        s.players.w8(holder, 0x8B2, 1);  // the restricted menu has no exchange
        CHECK(steps(s) == 3);
    }
    TurnState angry = diplomacy_state();
    angry.players.w16(kHuman, dip::kRel0 + 2 * kAi, static_cast<std::uint16_t>(-150));  // the empire does not talk
    CHECK(steps(angry) == 3);
    TurnState s = diplomacy_state();
    CHECK(apply_command(s, rules, cmd(TalkScene{kAi, false})).refusal == CommandRefusal::unsupported);
    CHECK(s.rng.seed() == diplomacy_state().rng.seed());
}

TEST_CASE("diplomacy commands: the scene of two humans draws three numbers at its start and one per change of sides",
          "[commands][diplomacy][hotseat]") {
    const TurnRules rules = classic_rules();
    TurnState s = diplomacy_state();
    const std::uint32_t before = s.rng.seed();
    s.players.w8(kAi, dip::kCtl, 100);  // a human, but at another computer
    CHECK(apply_command(s, rules, cmd(TalkScene{kAi, true})).refusal == CommandRefusal::unsupported);
    CHECK(s.rng.seed() == before);
    s.game_mode = 1;
    const RecordTable players = s.players;
    Rng expected(before);
    REQUIRE(apply_command(s, rules, cmd(TalkScene{kAi, true})).ok());
    for (int k = 0; k < 3; ++k) {
        (void)expected.next_raw();
    }
    CHECK(s.rng.seed() == expected.seed());
    REQUIRE(apply_command(s, rules, cmd(TalkScene{kAi, false})).ok());
    CHECK(s.rng.seed() == expected.next_raw());
    CHECK(s.players.bytes() == players.bytes());  // nothing else changes
    for (const bool opens : {true, false}) {
        const Command c = cmd(TalkScene{kThird, opens});
        const auto back = parse_command(to_text(c));
        REQUIRE(back.has_value());
        CHECK(*back == c);
    }
    CHECK(to_text(cmd(TalkScene{kThird, true})) == "talk 0 2 1");
    CHECK_FALSE(parse_command("talk 0 2").has_value());
    CHECK_FALSE(parse_command("talk 0 2 2").has_value());
}

TEST_CASE("diplomacy commands: a promise not to spy holds for the empire that asked, with the repair (#832)",
          "[commands][diplomacy][fixes]") {
    constexpr int kTruce = 0x806, kSecondHuman = 2;
    // Empires 0 and 2 are humans and ask the computer empire in turn; whom its truce counter names afterwards.
    const auto truce_with = [](const TurnRules& rules, int asker) {
        std::array<int, 3> counted{};
        for (std::uint32_t seed = 1; seed <= 60; ++seed) {
            TurnState s = diplomacy_state();
            s.rng = Rng(seed * 7919U);
            s.players.w8(asker, dip::kCtl, 100);
            for (const auto& [a, b] : {std::pair{kAi, asker}, std::pair{asker, kAi}}) {
                s.players.w8(a, dip::kContact + b, 1);
                for (const int field : {dip::kRep, dip::kAtt, dip::kAttTarget}) {
                    s.players.w8(a, field + b, 100);
                }
            }
            const CommandResult r = apply_command(s, rules, cmd(Demand{.other = kAi, .kind = 5}, asker));
            REQUIRE(r.ok());
            for (int o = 0; o < 3; ++o) {
                counted.at(static_cast<std::size_t>(o)) += r.answer == 1 && s.players.u8(kAi, kTruce + o) != 0 ? 1 : 0;
            }
        }
        return counted;
    };
    const TurnRules off = classic_rules();
    TurnRules on = off;
    on.diplomacy.fix_spy_truce_pair = true;
    const auto one = truce_with(off, kHuman);
    CHECK(one.at(kHuman) > 0);
    CHECK(truce_with(on, kHuman) == one);
    const auto wrong = truce_with(off, kSecondHuman);
    CHECK(wrong.at(0) > 0);
    CHECK(wrong.at(kSecondHuman) == 0);
    const auto right = truce_with(on, kSecondHuman);
    CHECK(right.at(kSecondHuman) == wrong.at(0));
    CHECK(right.at(0) == 0);
}

TEST_CASE("diplomacy commands: a demand announces no war and no end of a treaty the campaign keeps (#1225)",
          "[commands][diplomacy][campaign]") {
    const TurnRules rules = classic_rules();
    for (const int treaty : {0, 1}) {  // none, a pact
        for (const bool kept : {false, true}) {
            CAPTURE(treaty, kept);
            int worst = 0;
            for (std::uint32_t seed = 1; seed <= 80; ++seed) {
                TurnState s = diplomacy_state();
                s.rng = Rng(seed * 7919U);
                const int grudge = static_cast<int>(seed) - 100;  // from a deep one to a middling one
                for (const auto& [a, b] : {std::pair{kHuman, kAi}, std::pair{kAi, kHuman}}) {
                    s.players.w8(a, dip::kTreaty + b, treaty);
                    s.players.w8(a, dip::kTrade + b, 1);
                    for (int k = 0; k < 4; ++k) {
                        s.players.w16(a, dip::kRel0 + dip::kRelStep * k + 2 * b, grudge);
                    }
                    s.players.w8(a, 0xC4 + 1, 3);  // both know the same field: nobody is ahead
                }
                if (seed % 2 == 0) {  // every other time an empire that was provoked: it always answers with war
                    s.players.w8(kAi, dip::kPers, 4);
                    s.players.w8(kAi, dip::kV727 + kHuman, 1);
                    s.players.w8(kHuman, dip::kV727 + kAi, 1);
                }
                if (kept) {
                    lock_treaty(s.players, kHuman, kAi, 0x7FFFFFFFU);
                }
                const CommandResult r = apply_command(s, rules, cmd(Demand{.other = kAi, .kind = 4}));
                REQUIRE(r.ok());
                worst += r.reply == 0xA5 || r.reply == 0xA6 ? 1 : 0;
                if (kept) {
                    CHECK(s.players.u8(kHuman, dip::kTreaty + kAi) == treaty);
                    CHECK(s.players.u8(kHuman, dip::kTrade + kAi) == 1);
                }
            }
            CHECK((worst > 0) == !kept);
        }
    }
}

namespace {

// Two empires that hate each other; the computer player knows every technology, the human one cheap field.
TurnState poor_and_rich(int feeling) {
    TurnState s = diplomacy_state();
    for (const auto& [a, b] : {std::pair{kHuman, kAi}, std::pair{kAi, kHuman}}) {
        for (int k = 0; k < 4; ++k) {
            s.players.w16(a, dip::kRel0 + dip::kRelStep * k + 2 * b, feeling);
        }
    }
    s.players.w8(kHuman, 0xC4 + 1, 3);
    for (int app = 1; app < kResearchApps; ++app) {
        s.players.w8(kAi, dip::kAppState + app, 3);
    }
    return s;
}

}  // namespace

TEST_CASE("diplomacy commands: nobody can be asked for a war or a peace that the campaign does not let happen (#1225)",
          "[commands][diplomacy][campaign]") {
    const TurnRules rules = classic_rules();
    for (const auto& [kind, treaty] : {std::pair{0, 0}, std::pair{1, 5}, std::pair{2, 2}}) {
        for (const bool kept : {false, true}) {
            CAPTURE(kind, kept);
            TurnState s = diplomacy_state();
            for (const auto& [a, b] : {std::pair{kAi, kThird}, std::pair{kThird, kAi}}) {
                s.players.w8(a, dip::kContact + b, 1);
                s.players.w8(a, dip::kTreaty + b, treaty);
            }
            if (kept) {
                lock_treaty(s.players, kAi, kThird, 0x7FFFFFFFU);
            }
            const auto offers = audience_offers(s, rules, kHuman, kAi);
            CHECK(offers.demand_empires[static_cast<std::size_t>(kind)].empty() == kept);
            const CommandResult r = apply_command(
                s, rules, cmd(Demand{.other = kAi, .kind = static_cast<std::uint8_t>(kind), .target = kThird}));
            CHECK(r.ok() == !kept);
        }
    }
}

TEST_CASE("diplomacy commands: peace with a person scores zero without a pact (#2659)", "[commands][diplomacy]") {
    const TurnRules rules = classic_rules();
    TurnState s = diplomacy_state();
    s.players.w8(kThird, dip::kCtl, 100);
    for (const auto& [a, b] : {std::pair{kAi, kThird}, std::pair{kThird, kAi}}) {
        s.players.w8_of(a, dip::kContact, b, 1);
        s.players.w8_of(a, dip::kTreaty, b, 5);  // at war
    }
    const auto r = apply_command(s, rules, cmd(Demand{.other = kAi, .kind = 1, .target = kThird}));
    REQUIRE(r.ok());
    CHECK(r.answer == 0);
    CHECK(r.reply == 0);
    CHECK(s.players.u8_of(kAi, dip::kPending, kThird) == 0xFF);
    CHECK(s.players.i16_of(kHuman, dip::kRel0, kAi) == -60);
}

TEST_CASE("diplomacy commands: a promised war also ends the alliance (#2663)", "[commands][diplomacy][fixes]") {
    for (const bool fixed : {false, true}) {
        CAPTURE(fixed);
        TurnRules rules = classic_rules();
        if (fixed) {
            apply_rule_fixes(rules, std::vector<std::string>{"fix.diplomacy.promised_war"});
        }
        TurnState s = diplomacy_state();
        for (const auto& [a, b] : {std::pair{kAi, kThird}, std::pair{kThird, kAi}}) {
            s.players.w8_of(a, dip::kContact, b, 1);
            s.players.w8_of(a, dip::kTreaty, b, 2);  // allied
        }
        // Make both demands succeed even on the lowest draw.
        s.players.w8(kAi, dip::kPers, 5);
        s.players.w32_of(kHuman, dip::kPower, kAi, 10);
        for (int j = 0; j < 4; ++j) {
            s.players.w16_of(kHuman, dip::kRel0 + j * dip::kRelStep, kAi, 100);
        }
        for (const int kind : {0, 2}) {
            const auto r = apply_command(
                s, rules, cmd(Demand{.other = kAi, .kind = static_cast<std::uint8_t>(kind), .target = kThird}));
            REQUIRE(r.ok());
            REQUIRE(r.answer == 1);
        }
        auto& core = s.diplomacy.core;
        core.num_players = s.num_players;
        core.players = std::move(s.players);
        Diplomacy diplo(s.diplomacy, rules.diplomacy, rules.research);
        diplo.pending_actions();
        CHECK(core.players.u8_of(kAi, dip::kTreaty, kThird) == (fixed ? 4 : 0));
        CHECK(core.players.u8_of(kThird, dip::kTreaty, kAi) == (fixed ? 4 : 0));
        CHECK(core.players.u8_of(kAi, dip::kPending, kThird) == 0xFF);
    }
}

TEST_CASE("diplomacy commands: a dear technology is not given to whom the empire hates, with the repair (#1226)",
          "[commands][diplomacy][fixes]") {
    // The value grows with the difficulty: from 1 on the price of some technologies does not even fit 32 bits.
    for (int difficulty = 0; difficulty <= 4; ++difficulty) {
        for (const bool fix : {false, true}) {
            CAPTURE(difficulty, fix);
            TurnRules rules = classic_rules();
            rules.diplomacy.fix_demand_dear_tech = fix;
            int war = 0;
            std::vector<int> given;
            for (int app = 1; app < kResearchApps; ++app) {
                TurnState s = poor_and_rich(-60);
                s.difficulty = difficulty;
                const CommandResult r = apply_command(
                    s, rules, cmd(Demand{.other = kAi, .kind = 6, .target = static_cast<std::uint16_t>(app)}));
                if (!r.ok()) {
                    continue;  // not on the list
                }
                war += r.reply == 0xA5 ? 1 : 0;
                if (r.answer == 1) {
                    given.push_back(app);
                }
            }
            CAPTURE(given);
            CHECK(war > 0);
            CHECK(given.empty() == fix);  // 1.31: a price that does not fit turns the no into a yes
        }
    }
}

TEST_CASE("diplomacy commands: demands and gifts", "[commands][diplomacy]") {
    const TurnRules rules = classic_rules();
    TurnState s = diplomacy_state();
    // a tribute demand costs relations even when it is accepted, and an accepted one starts the tribute
    const CommandResult r = apply_command(s, rules, cmd(Demand{.other = kAi, .kind = 3}));
    REQUIRE(r.ok());
    CHECK(r.reply >= 0xA5);
    CHECK(r.reply <= 0xA9);
    REQUIRE(r.answer == 1);  // the random numbers are fixed: a no would leave the tribute untested (#1195)
    CHECK(s.players.i16(kAi, dip::kTribute + 2 * kHuman) == 1);
    // a second tribute demand is not possible while one runs, a bad kind does not exist
    CHECK(apply_command(s, rules, cmd(Demand{.other = kAi, .kind = 4})).refusal == CommandRefusal::not_possible);
    CHECK(apply_command(s, rules, cmd(Demand{.other = kAi, .kind = 9})).refusal == CommandRefusal::bad_proposal);
    CHECK(apply_command(s, rules, cmd(Demand{.other = kAi, .kind = 7})).refusal == CommandRefusal::not_possible);
    // a target that is not on the list is refused without a change
    TurnState t = diplomacy_state();
    const auto before = t.players.bytes();
    CHECK(apply_command(t, rules, cmd(Demand{.other = kAi, .kind = 0, .target = 9})).refusal ==
          CommandRefusal::not_possible);
    CHECK(t.players.bytes() == before);
    // a gift of a tribute: the human pays, the empire thanks
    TurnState g = diplomacy_state();
    const CommandResult gift = apply_command(g, rules, cmd(OfferGift{.other = kAi, .kind = 0}));
    REQUIRE(gift.ok());
    CHECK(gift.reply == 0xA2);
    CHECK(g.players.i16(kHuman, dip::kTribute + 2 * kAi) == 1);
    CHECK(apply_command(g, rules, cmd(OfferGift{.other = kAi, .kind = 1})).refusal == CommandRefusal::not_possible);
    // money: only the amounts the menu offers, and only out of a treasury above 100 BC
    TurnState m = diplomacy_state();
    m.players.w32(kHuman, 0x32, 1000);
    CHECK(apply_command(m, rules, cmd(OfferGift{.other = kAi, .kind = 4, .amount = 123})).refusal ==
          CommandRefusal::not_possible);
    const CommandResult paid = apply_command(m, rules, cmd(OfferGift{.other = kAi, .kind = 4, .amount = 400}));
    REQUIRE(paid.ok());
    CHECK(paid.reply == 0xA3);
    CHECK(m.players.u32(kHuman, 0x32) == 600);
    CHECK(apply_command(m, rules, cmd(OfferGift{.other = kAi, .kind = 3})).refusal == CommandRefusal::not_possible);
}

namespace {

// Four stars on a line 100 units (3.3 parsecs) apart: star 0 holds a colony of empire 1 (the AI), stars 1 and 2
// colonies of the human; empire 1 has a ship range of 5 parsecs (so star 1 is inside its supply).
void add_stars(TurnState& s) {
    s.num_stars = 4;
    for (int st = 0; st < 4; ++st) {
        for (int k = 0; k < 0x10; ++k) {
            s.stars.w8(st, 0x4A + k, 0xFF);
        }
        for (int k = 0; k < 8; ++k) {
            s.stars.w8(st, 0x67 + k, 0xFF);
        }
        s.stars.w16(st, 0x0F, 100 * st);
        s.stars.w16(st, 0x11, 0);
    }
    s.stars.w8(0, 0x38, 1 << kAi);
    s.stars.w8(1, 0x38, 1 << kHuman);
    s.stars.w8(2, 0x38, 1 << kHuman);
    for (int p = 0; p < 3; ++p) {
        s.players.w16(p, 0x29, 0xFFFF);  // no capital planet
    }
    s.players.w16(kAi, 0x324, 5);
}

}  // namespace

TEST_CASE("diplomacy commands: a system gift marks the star for the hand-over", "[commands][diplomacy]") {
    const TurnRules rules = classic_rules();
    TurnState s = diplomacy_state();
    add_stars(s);
    // a star the human has no colony at, or the human's last one, is not on the list
    CHECK(apply_command(s, rules, cmd(OfferGift{.other = kAi, .kind = 3, .amount = 3})).refusal ==
          CommandRefusal::not_possible);
    CHECK(apply_command(s, rules, cmd(OfferGift{.other = kAi, .kind = 3, .amount = 2})).refusal ==
          CommandRefusal::not_possible);  // too far from the empire's colonies (6.7 parsecs, range 5)
    const CommandResult gift = apply_command(s, rules, cmd(OfferGift{.other = kAi, .kind = 3, .amount = 1}));
    REQUIRE(gift.ok());
    CHECK(gift.reply == 0xA4);
    CHECK(s.stars.i8(1, 0x67 + kHuman) == kAi);
    // the star is marked now: it cannot be handed over a second time
    CHECK(apply_command(s, rules, cmd(OfferGift{.other = kAi, .kind = 3, .amount = 1})).refusal ==
          CommandRefusal::not_possible);
}

TEST_CASE("diplomacy commands: an empire asks for no tribute that runs already (#2661)",
          "[commands][diplomacy][fixes]") {
    constexpr int kOffer = 0x75F, kDemand = 0x69, kThreat = 0x6A, kUltimatum = 0x1C;
    constexpr int kPeace = 0x53, kPeaceForTribute = 0x54, kPeaceWithTribute = 0x55;
    for (const bool fixed : {false, true}) {
        TurnRules rules = classic_rules();
        if (fixed) {
            apply_rule_fixes(rules, std::vector<std::string>{"fix.diplomacy.only_own_goods"});
        }
        struct Running {
            int payer;    // -1: no tribute runs
            int percent;  // as the level: 1 = 5, 2 = 10
            int asked;
        };
        for (const auto& [payer, percent, asked] : {Running{-1, 0, 1}, Running{kHuman, 2, 1}, Running{kHuman, 1, 1},
                                                    Running{kHuman, 1, 2}, Running{kAi, 2, 1}, Running{kAi, 1, 2}}) {
            for (const int message : {kDemand, kThreat, kUltimatum, kPeaceForTribute, kPeaceWithTribute}) {
                CAPTURE(fixed, payer, percent, asked, message);
                TurnState s = diplomacy_state();
                const bool peace = message == kPeaceForTribute || message == kPeaceWithTribute;
                for (const auto& [a, b] : {std::pair{kAi, kHuman}, std::pair{kHuman, kAi}}) {
                    s.players.w8_of(a, kOffer, b, asked);
                    s.players.w16_of(a, dip::kTribute, b, payer == a ? percent : 0);
                    s.players.w8_of(a, dip::kTreaty, b, peace ? 5 : 0);
                }
                s.players.w8_of(kAi, dip::kEvPool, kHuman, message);
                settle_requests(s, rules);
                const int without_tribute = peace ? kPeace : 0;
                // A demand for more than the one who shall pay does already stays, as in the original.
                const bool more = payer == (message == kPeaceWithTribute ? kAi : kHuman) && asked > percent;
                const bool dropped = fixed && payer >= 0 && !more;
                CHECK(s.players.u8_of(kAi, dip::kEvPool, kHuman) == (dropped ? without_tribute : message));
                CHECK(s.players.i16_of(kHuman, dip::kTribute, kAi) == (payer == kHuman ? percent : 0));
                CHECK(s.players.i16_of(kAi, dip::kTribute, kHuman) == (payer == kAi ? percent : 0));
            }
        }
    }
}

TEST_CASE("diplomacy commands: a promised system the giver has lost is not handed over (#2040)",
          "[commands][diplomacy][fixes]") {
    constexpr int kMessageAt = 0x657, kGoodsStar = 0x7B7, kPeaceWithGoods = 0x55, kPlainPeace = 0x53, kWar = 5;
    for (const bool repaired : {false, true}) {
        for (const bool lost : {false, true}) {
            CAPTURE(repaired, lost);
            TurnRules rules = classic_rules();
            if (repaired) {
                apply_rule_fixes(rules, std::vector<std::string>{"fix.diplomacy.only_own_goods"});
            }
            TurnState s = diplomacy_state();
            add_stars(s);
            s.stars.w8(3, 0x38, 1 << kAi);  // the empire keeps another system
            s.players.w16(kHuman, 0x324, 5);
            s.players.w8_of(kAi, dip::kTreaty, kHuman, kWar);
            s.players.w8_of(kHuman, dip::kTreaty, kAi, kWar);
            s.players.w16_of(kAi, kGoodsStar, kHuman, 0);
            s.players.w8_of(kAi, kMessageAt, kHuman, kPeaceWithGoods);
            if (lost) {
                s.stars.w8(0, 0x38, 0);
            }
            settle_requests(s, rules);
            CHECK(s.players.u8_of(kAi, kMessageAt, kHuman) == (repaired && lost ? kPlainPeace : kPeaceWithGoods));
            REQUIRE(apply_command(s, rules, cmd(AnswerEmpire{.empire = kAi, .accept = true})).ok());
            CHECK((s.stars.i8(0, 0x67 + kAi) == kHuman) == !(repaired && lost));
        }
    }
}

TEST_CASE("diplomacy commands: an exchange of technology names what cannot change hands", "[commands][diplomacy]") {
    const TurnRules rules = classic_rules();
    TurnState s = diplomacy_state();
    const auto before = s.players.bytes();
    Rng rng_before = s.rng;
    // nobody knows anything: the technology asked for is not on the empire's list
    CHECK(apply_command(s, rules, cmd(ExchangeTech{.other = kAi, .give = 12, .take = 130})).refusal ==
          CommandRefusal::not_possible);
    CHECK(s.players.bytes() == before);
    CHECK(s.rng.rnd(1000) == rng_before.rnd(1000));  // no draw was made
}

TEST_CASE("diplomacy commands: an exchange after a demand in the same audience (#1227)",
          "[commands][diplomacy][fixes]") {
    constexpr int kGiven = 129;
    // What was demanded, and the line of the exchange taken after it. A technology can bring a second one (24 brings
    // 14), and a better one of a kind (203) makes a lower one (191) worthless; that one can still be had.
    struct Case {
        int demanded;
        int line;
        bool known;  // the line's technology came with the demand
    };
    for (const Case& c : {Case{130, 130, true}, Case{24, 14, true}, Case{203, 191, false}}) {
        for (const bool fix : {false, true}) {
            CAPTURE(c.demanded, c.line, fix);
            TurnRules rules = classic_rules();
            rules.diplomacy.fix_exchange_demanded_tech = fix;
            TurnState s = poor_and_rich(90);
            s.players.w8(kAi, dip::kAppState + kGiven, 0);
            s.players.w8(kHuman, dip::kAppState + kGiven, 3);
            for (int field = 1; field < kResearchFields; ++field) {
                s.players.w8(kAi, 0xC4 + field, 3);  // far ahead: it says yes sooner
            }
            // The demand: with more and more finished fields on every level, which changes the price, until it says
            // yes.
            CommandResult r;
            TurnState t = s;
            for (int k = 0; k < 5 * kResearchFields && r.answer != 1; ++k) {
                t = s;
                t.difficulty = k % 5;
                for (int field = 2; field <= k / 5; ++field) {
                    t.players.w8(kHuman, 0xC4 + field, 3);
                }
                for (std::uint32_t seed = 1; seed <= 20 && r.answer != 1; ++seed) {
                    TurnState asked = t;
                    asked.rng = Rng(seed * 7919U);
                    r = apply_command(
                        asked, rules,
                        cmd(Demand{.other = kAi, .kind = 6, .target = static_cast<std::uint16_t>(c.demanded)}));
                    REQUIRE(r.ok());
                    if (r.answer == 1) {
                        t = std::move(asked);
                    }
                }
            }
            REQUIRE(r.answer == 1);
            const auto known = [&t](int empire, int app) { return t.players.u8(empire, dip::kAppState + app) == 3; };
            REQUIRE(known(kHuman, c.demanded));
            REQUIRE(known(kHuman, c.line) == c.known);
            const auto gone = [&r](int app) {
                return std::ranges::find(r.exchange_lines_gone, app) != r.exchange_lines_gone.end();
            };
            CHECK(gone(c.demanded) == fix);
            CHECK(gone(c.line) == (fix && c.known));
            // The line of the list that is still open: 1.31 always carries it out, also for nothing.
            const auto before = t.players.bytes();
            r = apply_command(
                t, rules, cmd(ExchangeTech{.other = kAi, .give = kGiven, .take = static_cast<std::uint16_t>(c.line)}));
            const bool done = !fix || !c.known;
            CHECK(r.ok() == done);
            CHECK(known(kAi, kGiven) == done);
            CHECK(known(kHuman, c.line) == (done || c.known));
            CHECK((t.players.bytes() == before) == !done);
        }
    }
}

TEST_CASE("diplomacy commands: a refused demand is war, or a plan when the empire has picked a planet (#270)",
          "[commands][diplomacy]") {
    // Recorded in the running original: two such demands in one game, refused one after the other.
    TurnRules rules = classic_rules();
    struct Try {
        int planet;
        bool secret, revenge, owner;  // any switch: the plan notes the empire it is against (#985, #2583, #2668)
    };
    for (const auto& [planet, secret, revenge, owner] :
         {Try{-1, false, false, false}, Try{50, false, false, false}, Try{-1, true, false, false},
          Try{50, true, false, false}, Try{-1, false, true, false}, Try{50, false, true, false},
          Try{-1, false, false, true}, Try{50, false, false, true}}) {
        const bool fix = secret || revenge || owner;
        CAPTURE(planet, secret, revenge, owner);
        rules.diplomacy.fix_secret_attacks = secret;
        rules.diplomacy.fix_revenge_plan = revenge;
        rules.diplomacy.fix_plan_owner = owner;
        TurnState s = diplomacy_state();
        s.stardate = 35083;
        s.players.w8(kAi, 0x657 + kHuman, 0x6A);
        s.players.w16(kAi, 0x837 + 2 * kHuman, static_cast<std::uint16_t>(planet));
        s.players.w8(kAi, 0x887 + kHuman, 34);
        s.players.w16(kAi, 0x7C7, 0xFFFF);
        s.players.w8(kAi, 0x7CA, 0xFF);
        const CommandResult r = apply_command(s, rules, cmd(AnswerEmpire{.empire = kAi, .accept = false}));
        INFO(r.message);
        REQUIRE(r.ok());
        CHECK(s.players.u8(kAi, 0x657 + kHuman) == 0);
        CHECK((s.players.u8(kAi, 0x627 + kHuman) >= 4) == (planet < 0));
        CHECK(r.reply == (planet < 0 ? 0xB3 : 0));
        CHECK(s.players.i16(kAi, 0x7C7) == planet);
        CHECK(s.players.i8(kAi, 0x7CA) == (fix && planet >= 0 ? kHuman : -1));
        if (planet >= 0) {
            CHECK(s.players.u8(kAi, 0x7C9) == 34);
        }
    }
}

TEST_CASE("diplomacy commands: after a ruling of the council an audience opens without the exchange's lists (#969)",
          "[commands][diplomacy]") {
    TurnState s = diplomacy_state();
    CHECK(empire_talks(s, kHuman, kAi));
    for (const int mode : {council_human_elected, council_other_elected}) {
        s.diplomacy.mode = mode;
        CHECK_FALSE(empire_talks(s, kHuman, kAi));
        CHECK_FALSE(audience_builds_lists(s, kHuman, kAi));
    }
    s.diplomacy.mode = council_in_session;
    CHECK(empire_talks(s, kHuman, kAi));
}
