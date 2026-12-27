// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What an empire sees and what stays hidden from it in a game with 13 empires (#434, #565): the empires 8 to 12 see and
// hide what the empires with lower numbers do. Generated states, the same game with 8 and with 13 empires.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <random>
#include <string>
#include <vector>

#include "openmoo2/sim/explore.hpp"
#include "openmoo2/sim/fleet_panel_view.hpp"
#include "openmoo2/sim/info_view.hpp"
#include "openmoo2/sim/map_overlay.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/sim/turn_reports.hpp"
#include "openmoo2/sim/turn_windows.hpp"
#include "wide_support.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
using namespace openmoo2::sim::test;

namespace {

// The empires keep their order (an equal number of colonies goes to the lowest number) and reach the last number.
constexpr Places kUpTo12{2, 3, 5, 8, 9, 10, 11, 12};

std::uint8_t place(int owner, const Places& to) {
    return static_cast<std::uint8_t>(owner < 8    ? to[static_cast<std::size_t>(owner)]
                                     : owner < 15 ? owner - kLayout8.special_base + kLayout13.special_base
                                                  : owner);
}

EmpireMask moved(unsigned mask, const Places& to) {
    unsigned out = 0;
    for (std::size_t e = 0; e < 8; ++e) {
        out |= ((mask >> e) & 1U) != 0 ? 1U << to[e] : 0U;
    }
    return static_cast<EmpireMask>(out);
}

template <class T>
PerEmpire<T> moved_entries(const PerEmpire<T>& a, const Places& to, T none) {
    PerEmpire<T> out = for_each_empire(none);
    for (std::size_t e = 0; e < 8; ++e) {
        out[static_cast<std::size_t>(to[e])] = a[e];
    }
    return out;
}

// A map with eight empires, everything that decides what they see drawn by lot.
GameState drawn_state(std::uint32_t seed) {
    std::mt19937 rng(seed);
    const auto below = [&rng](unsigned n) { return static_cast<unsigned>(rng() % n); };
    GameState g;
    g.galaxy.width = 1012;
    g.galaxy.height = 800;
    for (unsigned s = 0; s < 40; ++s) {
        Star star{.name = "S" + std::to_string(s),
                  .x = static_cast<std::uint16_t>(below(1000)),
                  .y = static_cast<std::uint16_t>(below(790))};
        star.explored_by = static_cast<EmpireMask>(below(256));
        star.gate_first_empires = static_cast<EmpireMask>(below(256));
        star.gate_second_empires = static_cast<EmpireMask>(below(256));
        star.wormhole = below(4) == 0 ? static_cast<std::uint8_t>(below(40)) : std::uint8_t{0xFF};
        for (std::size_t e = 0; e < 8; ++e) {
            star.colonies[e] = static_cast<std::uint8_t>(below(4) == 0 ? below(4) : 0);
            star.relocation[e] = static_cast<std::uint16_t>(below(3) == 0 ? below(40) : 0xFFFF);
            star.promised_to[e] = below(3) == 0 ? static_cast<std::uint8_t>(below(8)) : kNoOwner;
            for (int c = 0; c < star.colonies[e]; ++c) {
                g.colonies.push_back({.owner = static_cast<std::uint8_t>(e),
                                      .star = static_cast<std::uint16_t>(s),
                                      .range_bonus = static_cast<std::uint8_t>(below(4))});
            }
        }
        g.galaxy.stars.push_back(star);
    }
    for (unsigned e = 0; e < 8; ++e) {
        Empire empire{.colour = static_cast<std::uint8_t>(e), .known = static_cast<EmpireMask>(below(256) | 1U << e)};
        empire.scanner_state = {static_cast<std::uint8_t>(below(4)), static_cast<std::uint8_t>(below(4)), 0};
        empire.racial_stealth = below(5) == 0;
        empire.all_seeing = below(8) == 0;
        empire.galactic_lore = below(8) == 0;
        empire.fuel_range = static_cast<std::uint16_t>(4 + below(6));
        empire.allies = static_cast<EmpireMask>(below(256) & ~(1U << e));
        g.empires.push_back(empire);
    }
    for (unsigned i = 0; i < 90; ++i) {
        const unsigned at = below(40);
        const unsigned mode = below(3);
        const Star& star = g.galaxy.stars[at];
        Ship ship{.owner = static_cast<std::uint8_t>(below(4) == 0 ? 8 + below(7) : below(8)),
                  .mode = static_cast<std::uint8_t>(mode),
                  .star_or_trip = static_cast<std::uint16_t>(at + (mode == 1   ? 500
                                                                   : mode == 2 ? 1000
                                                                               : 0)),
                  .x = mode == 1 ? static_cast<std::uint16_t>(below(1000)) : star.x,
                  .y = mode == 1 ? static_cast<std::uint16_t>(below(790)) : star.y,
                  .trip_turns_left = static_cast<std::uint8_t>(1 + below(5)),
                  .hull = static_cast<std::uint8_t>(below(6)),
                  .name = "ship " + std::to_string(i)};
        ship.parsecs = static_cast<std::uint8_t>(below(2));
        g.ships.push_back(ship);
    }
    return g;
}

// The same map in a game with 13 empires; the numbers in between belong to nobody the others have met.
GameState wide_map(const GameState& g, const Places& to) {
    GameState w = g;
    w.layout = kLayout13;
    w.empires.assign(13, Empire{.colour = 7});
    for (std::size_t e = 0; e < g.empires.size(); ++e) {
        Empire& there = w.empires[static_cast<std::size_t>(to[e])];
        there = g.empires[e];
        there.known = moved(there.known, to);
        there.allies = moved(there.allies, to);
    }
    for (Star& s : w.galaxy.stars) {
        s.explored_by = moved(s.explored_by, to);
        s.gate_first_empires = moved(s.gate_first_empires, to);
        s.gate_second_empires = moved(s.gate_second_empires, to);
        s.colonies = moved_entries<std::uint8_t>(s.colonies, to, 0);
        s.relocation = moved_entries<std::uint16_t>(s.relocation, to, 0xFFFF);
        for (auto& p : s.promised_to) {
            p = p < 8 ? place(p, to) : p;
        }
        s.promised_to = moved_entries<std::uint8_t>(s.promised_to, to, kNoOwner);
    }
    for (Ship& s : w.ships) {
        s.owner = place(s.owner, to);
    }
    for (ColonySite& c : w.colonies) {
        c.owner = place(c.owner, to);
    }
    return w;
}

// Both views tell the same; returns how many stars and fleets differ.
int differences(const GalaxyView& a, const GalaxyView& b, const Places& to) {
    int bad = a.stars.size() == b.stars.size() && a.fleets.size() == b.fleets.size() ? 0 : 1000;
    for (std::size_t i = 0; bad < 1000 && i < a.stars.size(); ++i) {
        const StarSight& p = a.stars[i];
        const StarSight& q = b.stars[i];
        const bool shares = std::ranges::equal(p.shares, q.shares, [](const StarShare& x, const StarShare& y) {
            return x.colour == y.colour && x.colonies == y.colonies;
        });
        bad += p.name_tone == q.name_tone && p.owner_colour == q.owner_colour && p.explored == q.explored &&
                       p.wormhole_to == q.wormhole_to && p.relocation_to == q.relocation_to &&
                       p.foreign_unexplored == q.foreign_unexplored && shares &&
                       p.promised_to_colour == q.promised_to_colour && p.gate_first == q.gate_first &&
                       p.gate_second == q.gate_second
                   ? 0
                   : 1;
    }
    for (std::size_t i = 0; bad < 1000 && i < a.fleets.size(); ++i) {
        const FleetSight& p = a.fleets[i];
        const FleetSight& q = b.fleets[i];
        bad += place(p.owner, to) == q.owner && p.picture == q.picture && p.spot == q.spot && p.star == q.star &&
                       p.ships == q.ships && p.counts == q.counts && p.members == q.members && p.line_to == q.line_to &&
                       p.eta == q.eta && p.range == q.range
                   ? 0
                   : 1;
    }
    return bad;
}

// A turn state with records for 13 empires, everybody in the game.
TurnState wide_turn() {
    TurnState t;
    t.players = RecordTable(wide::kPlayer, wide::kSlots);
    t.stars = RecordTable(wide::kStar, kStarSlotCount);
    t.colonies = RecordTable(wide::kColony, kColonySlotCount);
    t.num_players = 13;
    t.num_stars = 4;
    t.stardate = 35010;
    for (int p = 0; p < 13; ++p) {
        t.players.w8(p, 0x5A1, 0xFF);  // no offer of a leader
        t.players.w8(p, 0x321, 1);     // researches something
        t.players.w8(p, 0x28, p == 3 || p == 12 ? 100 : 0);
    }
    for (int c = 0; c < kColonySlotCount; ++c) {
        t.colonies.w8(c, 0, 0xFF);
        t.colonies.w16(c, 2, 0xFFFF);
    }
    return t;
}

}  // namespace

TEST_CASE("sight with 13 empires: every empire sees on the map what it sees with 8", "[sim][view][empires]") {
    int stars = 0;
    int fleets = 0;
    int hidden = 0;
    for (std::uint32_t seed = 1; seed <= 40; ++seed) {
        const GameState narrow = drawn_state(seed);
        const GameState wide = wide_map(narrow, kUpTo12);
        for (std::size_t e = 0; e < 8; ++e) {
            const auto there = static_cast<PlayerId>(kUpTo12[e]);
            const GalaxyView a = galaxy_view(narrow, static_cast<PlayerId>(e), {});
            const GalaxyView b = galaxy_view(wide, there, {});
            INFO("seed " << seed << ", empire " << e << " is " << there);
            CHECK(differences(a, b, kUpTo12) == 0);
            const MapOverlayView oa = map_overlay_view(narrow, a);
            const MapOverlayView ob = map_overlay_view(wide, b);
            CHECK(oa.supply == ob.supply);
            CHECK(oa.ship_range == ob.ship_range);
            stars += static_cast<int>(a.stars.size());
            fleets += static_cast<int>(a.fleets.size());
            hidden += static_cast<int>(
                std::ranges::count_if(a.stars, [](const StarSight& s) { return s.name_tone == NameTone::hidden; }));
        }
        // An empire nobody has met and that has met nobody sees what an empty number sees: no names, no foreign marks.
        const GalaxyView stranger = galaxy_view(wide, 7, {});
        CHECK(std::ranges::all_of(stranger.stars, [](const StarSight& s) {
            return s.name_tone == NameTone::hidden && !s.explored && !s.gate_first && !s.gate_second &&
                   s.shares.empty() && s.promised_to_colour == 0xFF;
        }));
    }
    CHECK(stars == 40 * 8 * 40);
    CHECK(fleets > 1000);
    CHECK(hidden > 1000);
}

TEST_CASE("sight with 13 empires: a warship of empire 12 or of the invaders shows its class, a monster its name",
          "[sim][view][empires]") {
    FleetPanelView v;
    v.viewer = 3;
    v.hull_names = {"small", "large"};
    v.ships.resize(1);
    v.ships[0].name = "Secret";
    v.ships[0].hull = 1;
    v.layout = kLayout13;
    for (const auto& [owner, label] : std::array<std::pair<int, const char*>, 6>{
             {{3, "Secret"}, {8, "large"}, {9, "large"}, {12, "large"}, {24, "large"}, {25, "Secret"}}}) {
        v.owner = static_cast<std::uint8_t>(owner);
        INFO("owner " << owner);
        CHECK(v.ship_label(0) == label);
    }
    v.layout = kLayout8;
    for (const auto& [owner, label] :
         std::array<std::pair<int, const char*>, 4>{{{3, "Secret"}, {7, "large"}, {8, "large"}, {9, "Secret"}}}) {
        v.owner = static_cast<std::uint8_t>(owner);
        INFO("owner " << owner);
        CHECK(v.ship_label(0) == label);
    }
}

TEST_CASE("sight with 13 empires: a find is told to the empire that made it, to nobody else", "[sim][turn][empires]") {
    // With 8 empires the marks are the rule table's plus the number; with 13 each kind of find has room for all.
    for (const EmpireLayout* lay : {&kLayout8, &kLayout13}) {
        for (int kind = 0; kind < 5; ++kind) {
            for (int e = 0; e < lay->slots; ++e) {
                const int mark = lay->find_mark(50 + 10 * kind, e);
                CHECK(EmpireLayout::is_find(mark));
                CHECK(mark < 128);  // read as a signed byte
                CHECK(lay->finder(mark) == e);
                CHECK(lay->find_kind(mark) == kind);
                CHECK((lay->slots == 13 || mark == 50 + 10 * kind + e));
            }
        }
    }
    TurnState t = wide_turn();
    constexpr std::array<int, 5> kShown{2, 3, 7, 8, 10};
    for (int kind = 0; kind < 5; ++kind) {
        t.stars.w8(1, 0x28, kLayout13.find_mark(50 + 10 * kind, 12));
        for (int p = 0; p < 13; ++p) {
            const auto report = next_arrival_report(t, static_cast<PlayerId>(p));
            INFO("kind " << kind << ", empire " << p);
            CHECK(report.has_value() == (p == 12));
            if (report) {
                CHECK(report->star == 1);
                CHECK(report->special == kShown[static_cast<std::size_t>(kind)]);
            }
        }
    }
    // A fleet's arrival: the bit of the empire.
    t.stars.w8(1, 0x28, 0);
    t.stars.set_mask(2, 0x34, 1 << 12);
    for (int p = 0; p < 13; ++p) {
        CHECK(next_arrival_report(t, static_cast<PlayerId>(p)).has_value() == (p == 12));
    }
}

TEST_CASE("sight with 13 empires: the reports of the turn are done for each human on his own", "[sim][turn][empires]") {
    TurnState t = wide_turn();
    t.stars.w8(1, 0x28, kLayout13.find_mark(50, 12));  // something waits for empire 12 only
    update_reports_done(t);
    CHECK(t.reports_done == 1U << 3);
    t.stars.w8(1, 0x28, kLayout13.find_mark(50, 3));
    t.reports_done = 0;
    update_reports_done(t);
    CHECK(t.reports_done == 1U << 12);
    // Hot seat: only the human at the computer.
    t.stars.w8(1, 0x28, 0);
    t.reports_done = 0;
    t.game_mode = kHotseatMode;
    t.current_player = 12;
    update_reports_done(t);
    CHECK(t.reports_done == 1U << 12);
}

TEST_CASE("sight with 13 empires: danger is what the view shows, for every number and colour",
          "[sim][explore][empires]") {
    GalaxyView view;
    view.layout = kLayout13;
    view.stars.resize(5);
    view.fleets.resize(3);
    view.fleets[0] = {.owner = 12, .spot = FleetSpot::star_primary, .star = 1};  // at war
    view.fleets[1] = {.owner = 9, .spot = FleetSpot::star_primary, .star = 2};   // an empire at peace, no guardian
    view.fleets[2] = {.owner = 25, .spot = FleetSpot::star_primary, .star = 3};  // the guardian
    view.stars[4].shares = {{.colour = 11}};
    PerEmpire<bool> owners{};
    PerEmpire<bool> colours{};
    owners[12] = true;
    colours[11] = true;
    CHECK(known_danger(view, owners, colours) == std::vector<bool>{false, true, false, true, true});
}

TEST_CASE("sight with 13 empires: the warning of a wave goes to the empire it heads for", "[sim][turn][empires]") {
    RecordTable ships(kShipRecord, 3);
    RecordTable stars(wide::kStar, 3);
    ships.w8(0, 0x63, 8);  // an empire's ship, no invader
    ships.w8(0, 0x64, 1);
    ships.w16(0, 0x65, 501);
    ships.w8(0, 0x6D, 9);
    ships.w8(1, 0x63, kLayout13.code(SpecialOwner::invaders));
    ships.w8(1, 0x64, 1);
    ships.w16(1, 0x65, 502);
    ships.w8(1, 0x6D, 5);
    stars.set_mask(2, 0x38, 1 << 12);
    int told = 0;
    for (std::uint32_t seed = 1; seed <= 50; ++seed) {
        Rng rng;
        rng.set_seed(seed * 7919U);
        const auto notice = invader_notice(kLayout13, ships, 2, stars, 35011, 35010, 12, rng);
        REQUIRE(notice.has_value());
        told += notice->room ? 1 : 0;
        for (const int other : {3, 4, 8}) {  // 4 = the number 12 has when it is cut to three bits
            const auto none = invader_notice(kLayout13, ships, 2, stars, 35011, 35010, other, rng);
            REQUIRE(none.has_value());
            CHECK_FALSE(none->room);
        }
    }
    CHECK(told > 5);
}

TEST_CASE("sight with 13 empires: the information screen lists whom an empire has met", "[sim][info][empires]") {
    TurnState t = wide_turn();
    t.players.w8_of(12, 0x584, 3, 1);
    t.players.w8_of(12, 0x584, 9, 1);
    t.players.w8_of(3, 0x584, 12, 1);
    CHECK(make_info_view(t, 12).graph_empires.size() == 3);
    CHECK(make_info_view(t, 3).graph_empires.size() == 2);
    CHECK(make_info_view(t, 4).graph_empires.size() == 1);
    t.players.w8(9, 0x24, 1);  // out of the game: only in the statistics, and there for everybody
    CHECK(make_info_view(t, 12).graph_empires.size() == 2);
    CHECK(make_info_view(t, 4).stat_empires.size() == 2);
}
