// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The diplomacy screen view from a crafted save (no game data): which empires are listed and in which order, the
// facts of a panel (docs/re/diplomacy-screen.md).
#include "openmoo2/save/races_screen.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <vector>

#include "../new_game_input.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "synthetic_save.hpp"

using namespace openmoo2;

namespace {

// The rule groups the view reads.
struct Rules {
    sim::EconomyRules economy;
    sim::ResearchRules research;
    sim::DiplomacyRules diplomacy;
    sim::EspionageRules espionage;
};

// The classic rules from data/rules.
Rules classic_rules() {
    const auto game = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(game.has_value());
    return {game->economy, game->research, game->diplomacy, game->espionage};
}

// Writes a little-endian value into the save image.
void put16(save::Bytes& b, std::size_t at, std::uint16_t v) {
    b[at] = static_cast<std::uint8_t>(v & 0xFF);
    b[at + 1] = static_cast<std::uint8_t>(v >> 8);
}

// Where a player record starts.
std::size_t player_at(std::size_t p) {
    return save::kPlayerOffset + p * save::kPlayerSize;
}

// Eight empires (the human is 0), all fields the screen reads cleared, each with its own leader name and race.
save::Bytes crafted_save() {
    save::Bytes b = test::synthetic_galaxy_save_bytes(11);
    b[save::kDifficultyOffset] = 1;
    put16(b, 0x25B, 0);  // no colonies
    put16(b, save::kPlayerCountOffset, 8);
    for (std::size_t p = 0; p < 8; ++p) {
        std::fill_n(b.begin() + static_cast<std::ptrdiff_t>(player_at(p)), save::kPlayerSize, std::uint8_t{0});
        b[player_at(p) + 1] = static_cast<std::uint8_t>('A' + p);
        b[player_at(p) + 0x15] = static_cast<std::uint8_t>('a' + p);  // the race's name
        b[player_at(p) + save::kPlayerRaceOffset] = static_cast<std::uint8_t>(p + 1);
        b[player_at(p) + save::kPlayerColourOffset] = static_cast<std::uint8_t>(p);
    }
    return b;
}

// Lets player 0 and another know each other.
void meet(save::Bytes& b, std::size_t other) {
    b[player_at(0) + save::kPlayerContactOffset + other] = 1;
    b[player_at(other) + save::kPlayerContactOffset] = 1;
}

// The races view of that image for one player.
sim::RacesView view_of(const save::Bytes& bytes, sim::PlayerId viewer = 0) {
    const auto file = save::parse_save(bytes, "crafted");
    REQUIRE(file);
    const Rules rules = classic_rules();
    auto view =
        save::to_races_view(*file, viewer, rules.economy, rules.research, rules.diplomacy, rules.espionage, "crafted");
    if (!view) {
        FAIL(view.error().message);
    }
    return *view;
}

}  // namespace

TEST_CASE("races screen view: the met empires are listed in empire order", "[save][races]") {
    save::Bytes b = crafted_save();
    meet(b, 5);
    meet(b, 2);
    meet(b, 7);
    const sim::RacesView v = view_of(b);
    REQUIRE(v.rows.size() == 3);
    CHECK(v.rows[0].empire == 2);
    CHECK(v.rows[1].empire == 5);
    CHECK(v.rows[2].empire == 7);
    CHECK(v.rows[0].race == 3);
    CHECK(v.rows[0].colour == 2);
    CHECK(v.rows[0].leader == "C");
    CHECK(v.rows[0].contact);
    CHECK_FALSE(v.sees_all);
}

TEST_CASE("races screen view: eliminated empires follow the met ones, an unmet living empire is not listed",
          "[save][races]") {
    save::Bytes b = crafted_save();
    meet(b, 6);
    meet(b, 3);
    b[player_at(3) + save::kPlayerEliminatedOffset] = 1;  // met but gone: second group
    b[player_at(1) + save::kPlayerEliminatedOffset] = 1;  // never met and gone: second group
    const sim::RacesView v = view_of(b);
    REQUIRE(v.rows.size() == 3);
    CHECK(v.rows[0].empire == 6);
    CHECK_FALSE(v.rows[0].eliminated);
    CHECK(v.rows[1].empire == 1);
    CHECK(v.rows[1].eliminated);
    CHECK_FALSE(v.rows[1].contact);
    CHECK(v.rows[2].empire == 3);
    CHECK(v.rows[2].eliminated);
    CHECK(v.rows[2].contact);
}

TEST_CASE("races screen view: the lore skill lists every other empire, at most seven", "[save][races]") {
    save::Bytes b = crafted_save();
    meet(b, 4);
    b[player_at(0) + save::kPlayerGalacticLoreOffset] = 1;
    const sim::RacesView v = view_of(b);
    CHECK(v.sees_all);
    REQUIRE(v.rows.size() == 7);
    CHECK(v.rows[0].empire == 4);  // the met one first
    CHECK(v.rows[1].empire == 1);
    CHECK_FALSE(v.rows[1].contact);
    CHECK(v.rows[6].empire == 7);
}

TEST_CASE("races screen view: the race pick lists every other empire too, without it only the met ones (#1435)",
          "[save][races]") {
    save::Bytes b = crafted_save();
    meet(b, 4);
    const sim::RacesView without = view_of(b);
    CHECK_FALSE(without.sees_all);
    CHECK(without.rows.size() == 1);
    b[player_at(0) + save::kPlayerAllSeeingOffset] = 1;
    const sim::RacesView v = view_of(b);
    CHECK(v.sees_all);
    REQUIRE(v.rows.size() == 7);
    CHECK(v.rows[0].empire == 4);
    CHECK(v.rows[1].empire == 1);
    CHECK_FALSE(v.rows[1].contact);
}

TEST_CASE("races screen view: the treaty facts, the spies and the ignore mark of a panel", "[save][races]") {
    save::Bytes b = crafted_save();
    meet(b, 2);
    const std::size_t me = player_at(0);
    b[me + save::kPlayerAttitudeOffset + 2] = 0x9C;  // -100
    b[me + save::kPlayerTreatyOffset + 2] = 3;
    b[me + save::kPlayerTradeFlagOffset + 2] = 1;
    put16(b, me + save::kPlayerTradeBcOffset + 4, 0xFFFC);  // -4
    b[me + save::kPlayerResearchFlagOffset + 2] = 1;
    put16(b, me + save::kPlayerResearchRpOffset + 4, 18);
    put16(b, me + save::kPlayerTributeOffset + 4, 1);
    put16(b, player_at(2) + save::kPlayerTributeOffset, 2);
    b[me + save::kPlayerSpiesOffset + 2] = 0x40 | 5;  // five spies in sabotage mode
    b[me + save::kPlayerIgnoreMaskOffset] = 0x04;
    const sim::RacesView v = view_of(b);
    REQUIRE(v.rows.size() == 1);
    const sim::RaceRow& r = v.rows[0];
    CHECK(r.attitude == -100);
    CHECK(r.treaty == 3);
    CHECK(r.trade);
    CHECK(r.trade_bc == -4);
    CHECK(r.research);
    CHECK(r.research_rp == 18);
    CHECK(r.tribute_paid == 1);
    CHECK(r.tribute_taken == 2);
    CHECK(r.spies == 5);
    CHECK(r.spy_mode == 1);
    CHECK(r.ignored);
}

TEST_CASE("races screen view: the spy values come from the espionage port (government and tech bonus)",
          "[save][races]") {
    save::Bytes b = crafted_save();
    b[player_at(0) + 0x89F] = 2;  // government 2 (the espionage port's field)
    const sim::RacesView v = view_of(b);
    const Rules rules = classic_rules();
    CHECK(v.spy_attack == 0);
    CHECK(v.spy_defence == rules.espionage.gov_defence[2]);
}

TEST_CASE("races screen view: a spy leader at the star of a blackout does not count, as in the turn (#1155)",
          "[save][races]") {
    constexpr std::size_t kLeader = 5, kStar = 3, kBlackout = 25, kEventSize = 9;
    save::Bytes b = crafted_save();
    const std::size_t leader = save::kLeaderOffset + kLeader * 59;
    std::fill_n(b.begin() + static_cast<std::ptrdiff_t>(leader), 59, std::uint8_t{0});
    b[leader + 0x23] = 1;     // a colony leader of empire 0
    b[leader + 0x27] = 0x40;  // the plain spy skill: 2 at the first level
    b[leader + 0x39] = 1;     // at his post
    put16(b, leader + 0x35, kStar);
    CHECK(view_of(b).spy_attack == 2);
    const std::size_t event = save::kEventOffset + kBlackout * kEventSize;
    put16(b, event + 3, kStar);
    b[event + 1] = 4;  // the event runs
    CHECK(view_of(b).spy_attack == 0);
    put16(b, event + 3, kStar + 1);  // at another star
    CHECK(view_of(b).spy_attack == 2);
    put16(b, event + 3, kStar);
    b[leader + 0x37] = 2;  // still on his way there
    CHECK(view_of(b).spy_attack == 2);
}

TEST_CASE("audience view: the menu flags follow the treaties, the greeting kind the attitude", "[save][audience]") {
    save::Bytes b = crafted_save();
    meet(b, 2);
    const sim::TurnRules rules = test::turn_rules();
    const auto audience = [&] {
        const auto file = save::parse_save(b, "crafted");
        REQUIRE(file);
        auto v = save::to_audience_view(*file, 0, 2, rules, "crafted", sim::ViewOptions{});
        if (!v) {
            FAIL(v.error().message);
        }
        return *v;
    };
    const auto flag = [](const sim::AudienceView& v, sim::AudienceEntry e) {
        return v.enabled[static_cast<std::size_t>(e)];
    };
    sim::AudienceView v = audience();
    CHECK(v.empire == 2);
    CHECK(v.race == 3);
    CHECK(v.colour == 2);
    CHECK(v.leader == "C");
    CHECK(v.race_name == "c");
    CHECK(v.viewer_race_name == "a");
    CHECK(v.viewer_leader == "A");
    // The greeting's wording: the generator three draws after the save's state.
    sim::Rng rng(save::parse_save(b, "crafted")->header.rng_seed);
    for (int k = 0; k < 3; ++k) {
        (void)rng.next_raw();
    }
    CHECK(v.greeting_wording == rng.seed());
    // The first of them picks the music for hostile words (#1004): one of the themes 14, 15 and 16.
    std::vector<int> themes;
    for (std::uint32_t seed = 1; seed < 0xF0000000U; seed += 0x07654321U) {
        save::Bytes other = b;
        for (std::size_t k = 0; k < 4; ++k) {
            other[save::kRngSeedOffset + k] = static_cast<std::uint8_t>(seed >> (8 * k));
        }
        const auto file = save::parse_save(other, "crafted");
        REQUIRE(file);
        const auto drawn = save::to_audience_view(*file, 0, 2, rules, "crafted", sim::ViewOptions{});
        REQUIRE(drawn);
        sim::Rng first(seed);
        CHECK(drawn->hostile_theme == 13 + first.rnd(3));
        themes.push_back(drawn->hostile_theme);
    }
    CHECK(std::ranges::min(themes) == 14);
    CHECK(std::ranges::max(themes) == 16);
    CHECK(v.talks);
    CHECK_FALSE(v.dislikes);
    // no treaty at all: proposals, demand, gift, declare war and good bye are usable, breaking is not
    CHECK(flag(v, sim::AudienceEntry::propose_treaty));
    CHECK_FALSE(flag(v, sim::AudienceEntry::break_treaty));
    CHECK(flag(v, sim::AudienceEntry::demand));
    CHECK(flag(v, sim::AudienceEntry::offer_gift));
    CHECK_FALSE(flag(v, sim::AudienceEntry::exchange_tech));  // no technology is known by anybody in the crafted save
    CHECK(flag(v, sim::AudienceEntry::declare_war));
    CHECK(flag(v, sim::AudienceEntry::good_bye));
    // an alliance can be broken; a running war allows neither demand nor declare war
    b[player_at(0) + save::kPlayerTreatyOffset + 2] = 2;
    CHECK(flag(audience(), sim::AudienceEntry::break_treaty));
    b[player_at(0) + save::kPlayerTreatyOffset + 2] = 5;
    v = audience();
    CHECK_FALSE(flag(v, sim::AudienceEntry::demand));
    CHECK_FALSE(flag(v, sim::AudienceEntry::declare_war));
    CHECK(flag(v, sim::AudienceEntry::offer_gift));
    // an attitude below -12 gives the second kind of greeting
    b[player_at(0) + save::kPlayerAttitudeOffset + 2] = static_cast<std::uint8_t>(-30);
    CHECK(audience().dislikes);
    // a viewer that votes for another empire in the council cannot surrender
    b[player_at(0) + save::kPlayerCouncilVoteOffset] = 1;
    CHECK_FALSE(flag(audience(), sim::AudienceEntry::surrender));
    // without the exchange's lists (the restricted menu, or talks refused) one draw less before the greeting (#458)
    sim::Rng less(save::parse_save(b, "crafted")->header.rng_seed);
    (void)less.next_raw();
    (void)less.next_raw();
    b[player_at(2) + save::kPlayerRestrictedPickOffset] = 1;
    CHECK(audience().greeting_wording == less.seed());
    b[player_at(2) + save::kPlayerRestrictedPickOffset] = 0;
    CHECK(audience().greeting_wording == rng.seed());
    // another human at the computer: the scene draws once less before the greeting (#411)
    b[player_at(2) + 0x28] = 100;
    sim::Rng two(save::parse_save(b, "crafted")->header.rng_seed);
    (void)two.next_raw();
    (void)two.next_raw();
    CHECK(audience().greeting_wording == two.seed());
}

TEST_CASE("race report view: title bytes, allies and wars come from the empire's record", "[save][report]") {
    save::Bytes b = crafted_save();
    b[player_at(3) + save::kPlayerPersonalityOffset] = 4;
    b[player_at(3) + save::kPlayerObjectiveOffset] = 2;
    b[player_at(3) + save::kPlayerTreatyOffset + 1] = 2;  // alliance with empire 1 (race 2)
    b[player_at(3) + save::kPlayerTreatyOffset + 4] = 5;  // war with empire 4 (race 5)
    b[player_at(3) + save::kPlayerTreatyOffset + 6] = 5;  // war with the eliminated empire 6: not listed
    b[player_at(6) + save::kPlayerEliminatedOffset] = 1;
    b[player_at(3) + save::kPlayerTreatyOffset + 7] = 3;  // peace: in neither list
    const auto file = save::parse_save(b, "crafted");
    REQUIRE(file);
    auto v = save::to_report_view(*file, 3, "crafted");
    REQUIRE(v);
    CHECK(v->empire == 3);
    CHECK(v->race == 4);
    CHECK(v->colour == 3);
    CHECK(v->leader == "D");
    CHECK(v->personality == 4);
    CHECK(v->objective == 2);
    REQUIRE(v->allies.size() == 1);
    CHECK(v->allies[0] == "b");  // the name in the record, not the string table's
    REQUIRE(v->wars.size() == 1);
    CHECK(v->wars[0] == "e");
    CHECK(save::to_report_view(*file, 9, "crafted")->leader.empty());  // an empire outside the game: an empty view
}

TEST_CASE("races view: the spies at home are the viewer's own (#935)", "[save][races]") {
    save::Bytes b = crafted_save();
    meet(b, 1);
    b[player_at(0) + save::kPlayerSpiesOffset] = 21 | 1 << 6;  // the task bits of this byte mean nothing
    b[player_at(1) + save::kPlayerSpiesOffset + 1] = 63;       // another empire's stay unseen
    b[player_at(1) + save::kPlayerSpiesOffset] = 8;            // and so do those it has at him
    CHECK(view_of(b).spies_home == 21);
    CHECK(view_of(b).rows.at(0).spies == 0);
    CHECK(view_of(b, 1).spies_home == 63);
    CHECK(view_of(b, 1).rows.at(0).spies == 8);
}

TEST_CASE("race report view: the spies are the empire's at the one who looks, never his own at it (#903)",
          "[save][report]") {
    save::Bytes b = crafted_save();
    const auto put_spies = [&b](std::size_t owner, std::size_t at, int count, int mode) {
        b[player_at(owner) + save::kPlayerSpiesOffset + at] = static_cast<std::uint8_t>(count | mode << 6);
    };
    put_spies(3, 0, 8, 1);  // the empire's at the first person, on sabotage: the mode is not part of the number
    put_spies(3, 1, 63, 2);
    put_spies(3, 3, 11, 0);  // at home
    put_spies(0, 3, 5, 0);   // the first person's at the empire
    put_spies(1, 3, 7, 0);
    put_spies(0, 4, 9, 0);  // empire 4 has none at him, he has nine there
    put_spies(0, 0, 21, 0);
    auto file = save::parse_save(b, "crafted");
    REQUIRE(file);
    const auto spies = [&file](std::size_t empire) {
        const auto view = save::to_report_view(*file, empire, "crafted");
        REQUIRE(view);
        return static_cast<int>(view->active_spies);
    };
    CHECK(spies(3) == 8);
    CHECK(spies(4) == 0);
    CHECK(spies(0) == 0);  // of his own empire: those at home are no spies at him
    // Two people at one computer: the second one reads about the spies at himself.
    save::set_current_player(*file, 1);
    CHECK(spies(3) == 63);
    CHECK(spies(0) == 0);
}

TEST_CASE("races screen: the picker's star crosses by star kind and holder", "[save][races]") {
    CHECK(save::picker_dot_colour(2, false, 0) == -1);  // nobody shown: white
    CHECK(save::picker_dot_colour(2, true, 4) == 4);    // a holder the viewer knows: its colour
    CHECK(save::picker_dot_colour(5, true, 4) == -1);   // kind 5 stays white
    CHECK(save::picker_dot_colour(6, false, 0) == 9);   // kind 6 has its own cross, held or not
    CHECK(save::picker_dot_colour(6, true, 4) == 9);
    CHECK(save::picker_dot_colour(5, true, 4, true) == 4);  // with fix.ui.star_and_planet_icons (#860)
    CHECK(save::picker_dot_colour(5, false, 4, true) == -1);
    CHECK(save::picker_dot_colour(6, true, 4, true) == 9);
}

TEST_CASE("audience view: when a campaign's lock ends, the treaties can be proposed again (#1720)",
          "[save][audience][campaign]") {
    save::Bytes b = crafted_save();
    meet(b, 2);
    const sim::TurnRules rules = test::turn_rules();
    constexpr std::uint32_t kEnd = 35105;
    constexpr std::size_t kPeace = 2, kPact = 3, kAlliance = 4;  // the places in the menu
    for (const auto& [treaty, entry] :
         {std::pair{5, kPeace}, std::pair{0, kPact}, std::pair{3, kPact}, std::pair{1, kAlliance}}) {
        b[player_at(0) + save::kPlayerTreatyOffset + 2] = static_cast<std::uint8_t>(treaty);
        b[player_at(2) + save::kPlayerTreatyOffset] = static_cast<std::uint8_t>(treaty);
        for (const std::uint32_t now : {35000U, kEnd - 1, kEnd, kEnd + 1, kEnd + 200}) {
            CAPTURE(treaty, now);
            auto file = save::parse_save(b, "crafted");
            REQUIRE(file);
            auto state = save::to_turn_state(*file, "crafted");
            REQUIRE(state);
            state->stardate = static_cast<int>(now);
            sim::lock_treaty(state->players, 0, 2, kEnd);
            REQUIRE_FALSE(save::apply_turn_state(*file, *state, "crafted"));
            const auto view = save::to_audience_view(*file, 0, 2, rules, "crafted", sim::ViewOptions{});
            REQUIRE(view);
            CHECK(view->treaty_enabled[entry] == (now >= kEnd));
        }
    }
}

TEST_CASE("audience view: after a ruling of the council nobody talks to the viewer (#969)", "[save][audience]") {
    save::Bytes b = crafted_save();
    meet(b, 2);
    const sim::TurnRules rules = test::turn_rules();
    for (const int word : {0, 1, 2, 3}) {
        CAPTURE(word);
        b[save::kCouncilSessionOffset] = static_cast<std::uint8_t>(word);
        b[save::kCouncilSessionOffset + 1] = 0;
        const auto file = save::parse_save(b, "crafted");
        REQUIRE(file);
        const auto v = save::to_audience_view(*file, 0, 2, rules, "crafted", sim::ViewOptions{});
        REQUIRE(v);
        CHECK(v->talks == (word < 2));
        CHECK(v->refusal_message == 0x7F);
        // The scene draws the music and the wording twice, and the exchange's lists only for an empire that talks.
        sim::Rng rng(file->header.rng_seed);
        for (int k = 0; k < (word < 2 ? 3 : 2); ++k) {
            (void)rng.next_raw();
        }
        CHECK(v->greeting_wording == rng.seed());
    }
}
