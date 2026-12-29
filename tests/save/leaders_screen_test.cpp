// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The leaders screen view from a crafted save (no game data): which leaders are listed, their order, level, cost and
// skill lines, the places and the star map (docs/re/leaders-screen.md).
#include "openmoo2/save/leaders_screen.hpp"

#include <catch2/catch_test_macros.hpp>
#include <filesystem>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/planets_list.hpp"
#include "openmoo2/ui/leaders_screen.hpp"
#include "synthetic_save.hpp"

using namespace openmoo2;

namespace {

// The rule groups the view reads.
struct Rules {
    sim::EconomyRules economy;
    sim::LeaderRules leaders;
};

// The classic rules from data/rules.
Rules classic_rules() {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto economy = sim::EconomyRules::from_rule_file(*file);
    REQUIRE(economy.has_value());
    const auto leaders = sim::LeaderRules::from_rule_file(*file);
    REQUIRE(leaders.has_value());
    return {*economy, *leaders};
}

// Writes little-endian values into the save image.
void put16(save::Bytes& b, std::size_t at, std::uint16_t v) {
    b[at] = static_cast<std::uint8_t>(v & 0xFF);
    b[at + 1] = static_cast<std::uint8_t>(v >> 8);
}

void put32(save::Bytes& b, std::size_t at, std::uint32_t v) {
    put16(b, at, static_cast<std::uint16_t>(v & 0xFFFF));
    put16(b, at + 2, static_cast<std::uint16_t>(v >> 16));
}

// Where a record starts in the save image.
std::size_t leader_at(std::size_t record) {
    return save::kLeaderOffset + record * 59;
}
std::size_t star_at(std::size_t s) {
    return save::kStarOffset + s * save::kStarSize;
}
std::size_t player_at(std::size_t p) {
    return save::kPlayerOffset + p * save::kPlayerSize;
}

// Leader records: all in the pool, then the ones a test sets.
struct Leader {
    std::size_t record;
    std::uint8_t kind;      // 0 ship officer, 1 colony leader
    std::uint8_t status;    // 0 idle, 1 at work, 2 on the screen, 4 offered, 0xFF pool
    std::uint8_t employer;  // empire
    std::uint16_t experience = 0;
    std::uint8_t timer = 0;
    std::int16_t assigned = -1;
    std::uint32_t common = 0;
    std::uint32_t special = 0;
};

// A synthetic save holding the given leaders.
save::Bytes crafted_save(const std::vector<Leader>& leaders) {
    save::Bytes b = test::synthetic_galaxy_save_bytes(11);
    b[save::kDifficultyOffset] = 1;
    put16(b, 0x25B, 0);  // no colonies
    put16(b, save::kPlayerCountOffset, 2);
    for (std::size_t r = 0; r < 67; ++r) {
        std::fill_n(b.begin() + static_cast<std::ptrdiff_t>(leader_at(r)), 59, std::uint8_t{0});
        b[leader_at(r) + 0x39] = 0xFF;
        b[leader_at(r) + 0x3A] = 0xFF;
        put16(b, leader_at(r) + 0x35, 0xFFFF);
        b[leader_at(r) + 0] = static_cast<std::uint8_t>('A' + r % 26);
    }
    for (const Leader& l : leaders) {
        const std::size_t at = leader_at(l.record);
        b[at + 0x23] = l.kind;
        b[at + 0x39] = l.status;
        b[at + 0x3A] = l.employer;
        put16(b, at + 0x24, l.experience);
        b[at + 0x37] = l.timer;
        put16(b, at + 0x35, static_cast<std::uint16_t>(l.assigned));
        put32(b, at + 0x26, l.common);
        put32(b, at + 0x2A, l.special);
        b[at + 0x32] = 6;  // hire value
    }
    for (std::size_t s = 0; s < 72; ++s) {
        b[star_at(s) + 0x42] = 0xFF;
        b[star_at(s) + 0x14] = 0xFF;
    }
    for (std::size_t p = 0; p < 2; ++p) {
        b[player_at(p) + 0x26] = static_cast<std::uint8_t>(p);
        b[player_at(p) + 0x8BD] = 0;
    }
    return b;
}

// The leaders view of that image for one player.
sim::LeadersView view_of(const save::Bytes& bytes, sim::PlayerId viewer = 0) {
    const auto file = save::parse_save(bytes, "crafted");
    REQUIRE(file);
    const Rules rules = classic_rules();
    auto view = save::to_leaders_view(*file, viewer, rules.economy, rules.leaders, "crafted", -1,
                                      save::WaitingHeroes::listed, {});
    if (!view) {
        FAIL(view.error().message);
    }
    return *view;
}

}  // namespace

TEST_CASE("leaders rules: the skill table has 54 rows with the documented first and last entries", "[sim][leaders]") {
    const Rules rules = classic_rules();
    // Row layout: kind, mask, value, divisor, E string number of the name, print format.
    CHECK(rules.leaders.skills[0] == std::array<std::int32_t, 6>{0, 1, 20, 1, 724, 0});
    CHECK(rules.leaders.skills[12][0] == 2);  // colony
    CHECK(rules.leaders.skills[12][1] == 4);
    CHECK(rules.leaders.skills[30][3] == 2);  // the navigation pair has divisor 2
    CHECK(rules.leaders.skills[53] == std::array<std::int32_t, 6>{1, 32768, 75, 1, 775, 1});
    std::int32_t last_format = 0;
    for (const auto& row : rules.leaders.skills) {
        CHECK(row[0] >= 0);
        CHECK(row[0] <= 2);
        CHECK(row[3] >= 1);
        last_format = std::max(last_format, row[5]);
    }
    CHECK(last_format == 6);
}

TEST_CASE("leaders: two common skills are printed without a percent sign, the table keeps its format (#1012)",
          "[ui][leaders]") {
    const Rules rules = classic_rules();
    // A recording plays only with the same rules number, so the exception must not stand in the table.
    for (const std::size_t skill : {4U, 5U}) {
        CHECK(rules.leaders.skills[skill][5] == 2);
        CHECK(ui::leader_skill_value(rules.leaders, skill, 20) == "+20");
    }
    for (const std::size_t skill : {44U, 45U, 48U, 49U, 50U, 51U}) {
        CHECK(rules.leaders.skills[skill][5] == 2);
        CHECK(ui::leader_skill_value(rules.leaders, skill, 20) == "+20%");
    }
    CHECK(ui::leader_skill_value(rules.leaders, 0, 4) == "4%");
    CHECK(ui::leader_skill_value(rules.leaders, 2, 4) == "+4");
}

TEST_CASE("leaders screen view: the first four hired or offered leaders of each kind, in record order",
          "[save][leaders]") {
    const sim::LeadersView v = view_of(crafted_save({
        {2, 0, 0, 0},           // officer, idle
        {3, 0, 1, 1},           // another empire's officer
        {5, 0, 4, 0},           // offered officer
        {7, 1, 1, 0, 0, 0, 3},  // colony leader at star 3
        {8, 1, 0xFF, 0},        // in the pool although the employer is set: not listed
        {9, 0, 2, 0},           // on the screen (limbo)
        {10, 0, 0, 0},          // 4th officer
        {11, 0, 0, 0},          // 5th officer: not listed
    }));
    REQUIRE(v.rows[0].size() == 4);
    CHECK(v.rows[0][0].record == 2);
    CHECK(v.rows[0][1].record == 5);
    CHECK(v.rows[0][2].record == 9);
    CHECK(v.rows[0][3].record == 10);
    REQUIRE(v.rows[1].size() == 1);
    CHECK(v.rows[1][0].record == 7);
    CHECK(v.offer_waiting[0]);
    CHECK_FALSE(v.offer_waiting[1]);
    CHECK(v.rows[0][1].status == 4);
}

TEST_CASE("leaders screen view: an offer that finds no panel still lights HIRE", "[save][leaders]") {
    const sim::LeadersView v =
        view_of(crafted_save({{1, 1, 0, 0}, {2, 1, 0, 0}, {3, 1, 0, 0}, {4, 1, 0, 0}, {5, 1, 4, 0}}));
    CHECK(v.rows[1].size() == 4);
    CHECK(v.offer_waiting[1]);
    CHECK_FALSE(v.offer_waiting[0]);
}

TEST_CASE("leader offer view: a leader who waits for an answer and has no place says so (#2117)", "[save][leaders]") {
    // Four colony leaders serve empire 0; record 5 waits for the answer (still in the pool, only the employer is set).
    for (const int serving : {4, 3}) {
        CAPTURE(serving);
        std::vector<Leader> leaders{{1, 1, 0, 0}, {2, 1, 0, 0}, {3, 1, 0, 0}, {5, 1, 0xFF, 0}};
        if (serving == 4) {
            leaders.push_back({4, 1, 0, 0});
        }
        save::Bytes b = crafted_save(leaders);
        b[player_at(0) + 0x5A1] = 5;  // the leader who waits
        const auto file = save::parse_save(b, "crafted");
        REQUIRE(file);
        Rules rules = classic_rules();
        rules.leaders.stop_sums = true;  // numbers of its own
        const auto offer = save::to_leader_offer_view(*file, 0, rules.economy, rules.leaders, "crafted");
        REQUIRE(offer);
        REQUIRE(offer->has_value());
        CHECK((*offer)->row.no_place == (serving == 4));
    }
}

TEST_CASE("leaders screen view: the level follows the experience and the skill lines list the kind's skills first",
          "[save][leaders]") {
    // Colony leader with the common skill bit 0x100 (wealth, table row 28) and the colony skill bit 0x04 (row 12).
    const sim::LeadersView v = view_of(crafted_save({
        {4, 1, 0, 0, 320, 0, -1, 0x100, 0x04},
        {6, 0, 0, 0, 0, 0, -1, 0, 0x40},  // officer: helm bit 0x40 (row 20)
    }));
    REQUIRE(v.rows[1].size() == 1);
    const sim::LeaderRow& c = v.rows[1][0];
    CHECK(c.level == 3);  // 320 experience: below 500, from 300 (levels end at 60, 150, 300, 500)
    REQUIRE(c.skills.size() == 2);
    CHECK(c.skills[0].skill == 12);  // the colony skill comes first, then the common one
    CHECK(c.skills[0].value == (3 + 1) * 100 / 10);
    CHECK(c.skills[1].skill == 28);
    CHECK(c.skills[1].value == (3 + 1) * 100 / 10);
    REQUIRE(v.rows[0].size() == 1);
    REQUIRE(v.rows[0][0].skills.size() == 1);
    CHECK(v.rows[0][0].skills[0].skill == 20);
    CHECK(v.rows[0][0].level == 0);
    CHECK(v.rows[0][0].skills[0].value == (0 + 1) * 50 / 10);
}

TEST_CASE("leaders screen view: the place of a working leader and the star line", "[save][leaders]") {
    save::Bytes b = crafted_save({{4, 1, 1, 0, 0, 2, 5}});
    b[star_at(5) + 0x42] = 4;  // empire 0's colony leader at star 5 is record 4
    const sim::LeadersView v = view_of(b);
    REQUIRE(v.rows[1].size() == 1);
    CHECK(v.rows[1][0].timer == 2);
    CHECK(v.rows[1][0].place == v.stars[5].map.name);
    CHECK(v.stars[5].leader_eta == 2);
    CHECK_FALSE(v.stars[5].leader.empty());
    CHECK(v.stars[4].leader.empty());
}

TEST_CASE("leaders screen view: a star not visited is known with either way to see everything (#1436)",
          "[save][leaders]") {
    constexpr std::size_t kStar = 3;
    for (const std::size_t byte : {std::size_t{0}, save::kPlayerAllSeeingOffset, save::kPlayerGalacticLoreOffset}) {
        CAPTURE(byte);
        save::Bytes b = crafted_save({});
        b[star_at(kStar) + save::kStarExploredOffset] = 0;   // not visited
        b[player_at(0) + save::kPlayerAllSeeingOffset] = 0;  // the crafted record is not empty there
        b[player_at(0) + save::kPlayerGalacticLoreOffset] = 0;
        if (byte != 0) {
            b[player_at(0) + byte] = 1;
        }
        const sim::LeadersView v = view_of(b);
        CHECK(v.stars[kStar].map.explored == (byte != 0));
    }
}

TEST_CASE("leaders screen view: the colony page's system displays cover the capital's star", "[save][leaders]") {
    const sim::LeadersView v = view_of(crafted_save({}));
    CHECK(v.has_colony.size() == v.stars.size());
    // The crafted save has no colonies: the capital's star (when the save names one) is the only system to show.
    if (v.capital_star >= 0) {
        REQUIRE(v.systems.size() == 1);
        CHECK(v.systems[0].star == static_cast<std::uint16_t>(v.capital_star));
    } else {
        CHECK(v.systems.empty());
    }
    CHECK(v.fleets.stars.size() == v.stars.size());
}

TEST_CASE("leaders view: a hero nobody has found yet is listed only on request (#595)", "[save][leaders]") {
    // Records 3 .. 7: the hero stands before the fourth own leader and takes a panel where he is listed.
    const save::Bytes bytes =
        crafted_save({{.record = 2, .kind = 1, .status = 0, .employer = 0},
                      {.record = 3, .kind = 1, .status = 5, .employer = 0, .timer = 14, .assigned = 1},
                      {.record = 4, .kind = 1, .status = 0, .employer = 0},
                      {.record = 5, .kind = 1, .status = 0, .employer = 0},
                      {.record = 6, .kind = 1, .status = 0, .employer = 0}});
    const auto file = save::parse_save(bytes, "crafted");
    REQUIRE(file);
    const Rules rules = classic_rules();
    const auto records = [&](save::WaitingHeroes waiting) {
        const auto view = save::to_leaders_view(*file, 0, rules.economy, rules.leaders, "crafted", -1, waiting, {});
        REQUIRE(view);
        std::vector<int> out;
        for (const auto& row : view->rows[1]) {
            out.push_back(row.record);
        }
        return out;
    };
    CHECK(records(save::WaitingHeroes::listed) == std::vector<int>{2, 3, 4, 5});
    CHECK(records(save::WaitingHeroes::hidden) == std::vector<int>{2, 4, 5, 6});
}

TEST_CASE("leaders screen view: an officer whose ship is being refitted knows the star of the dock (#973)",
          "[save][leaders]") {
    constexpr std::size_t kShip = 4, kStar = 2;
    save::Bytes b = crafted_save({{.record = 3, .kind = 0, .status = 1, .employer = 0, .assigned = kShip}});
    const std::size_t ship = save::kShipOffset + kShip * save::kShipSize;
    put16(b, ship + 0x65, kStar);
    for (const int mode : {0, 4}) {  // in orbit, in the dock
        CAPTURE(mode);
        b[ship + 0x64] = static_cast<std::uint8_t>(mode);
        const auto file = save::parse_save(b, "crafted");
        REQUIRE(file);
        const sim::LeadersView view = view_of(b);
        REQUIRE(view.rows[0].size() == 1);
        CHECK(view.rows[0][0].place_index == static_cast<std::int16_t>(kShip));
        CHECK(view.rows[0][0].refit_at == (mode == 4 ? file->stars[kStar].name : std::string{}));
    }
}
