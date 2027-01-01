// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The facts of the information screen (docs/re/info-screen.md, #237): the empires it lists, the chart, the time axis
// and the curves, and the decoder of the turn summary's records. No game text: R string numbers only.
#include "openmoo2/sim/info_view.hpp"

#include <catch2/catch_test_macros.hpp>
#include <initializer_list>
#include <string_view>

#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/summary_messages.hpp"
#include "openmoo2/sim/turn_reports.hpp"

using namespace openmoo2::sim;

namespace {

// Writes a text into a record.
void name(RecordTable& t, int record, int offset, std::string_view text) {
    for (std::size_t k = 0; k < text.size(); ++k) {
        t.w8(record, offset + static_cast<int>(k), text[k]);
    }
}

// Four empires: 1 is met, 2 only heard of, 3 eliminated. Star 1 has planets 4 and 6 (orbits 1 and 3); planet 6 holds
// colony 2 of empire 0, planet 4 colony 3 of empire 1.
TurnState small_state() {
    TurnState s;
    s.num_players = 4;
    s.num_stars = 2;
    s.stardate = 35010;
    for (int p = 0; p < 4; ++p) {
        name(s.players, p, 0x01, std::string{"Ruler"} + static_cast<char>('0' + p));
        name(s.players, p, 0x15, std::string{"Race"} + static_cast<char>('0' + p));
        s.players.w8(p, 0x26, 7 - p);
    }
    s.players.w8(3, 0x24, 1);
    s.players.w8(0, 0x584 + 1, 1);
    s.players.w8(0, 0x58D + 2, 1);
    for (int star = 0; star < 2; ++star) {
        name(s.stars, star, 0, star == 0 ? "Alpha" : "Beta");
        for (int k = 0; k < 5; ++k) {
            s.stars.w16(star, 0x4A + 2 * k, -1);
        }
    }
    s.stars.w16(1, 0x4A + 2, 4);
    s.stars.w16(1, 0x4A + 6, 6);
    for (int p = 0; p < s.planets.count(); ++p) {
        s.planets.w16(p, 0, -1);
    }
    s.planets.w8(4, 2, 1);
    s.planets.w16(4, 0, 3);
    s.planets.w8(6, 2, 1);
    s.planets.w16(6, 0, 2);
    s.colonies.w8(2, 0, 0);
    s.colonies.w8(3, 0, 1);
    name(s.ships, 5, 0, "Scout");
    s.ships.w8(5, 0x10, 2);
    s.ships.w16(5, 0x5E, 77);
    s.ships.w8(5, 0x63, 1);
    name(s.leaders, 3, 0, "Officer");
    return s;
}

// A turn summary record from single bytes.
MessageRecord record(std::initializer_list<int> bytes) {
    MessageRecord r{};
    std::size_t k = 0;
    for (const int b : bytes) {
        r.at(k++) = static_cast<std::uint8_t>(b);
    }
    return r;
}

// The values a record can stand for: a number, a name, a planet.
SummaryValue number(int n) {
    return {.kind = SummaryValue::Kind::number, .value = n};
}
SummaryValue text(std::string_view t) {
    return {.kind = SummaryValue::Kind::name, .name = std::string{t}};
}
SummaryValue race(std::string_view t) {
    return {.kind = SummaryValue::Kind::race, .name = std::string{t}};
}
SummaryValue place(int n) {
    return {.kind = SummaryValue::Kind::planet, .value = n, .name = "Beta"};
}

}  // namespace

TEST_CASE("info view: which empires the graph and the statistics list", "[sim][info]") {
    TurnState s = small_state();
    InfoView v = make_info_view(s, 0);
    REQUIRE(v.graph_empires.size() == 2);
    CHECK(v.graph_empires[1].race == "Race1");
    CHECK(v.graph_empires[1].colour == 6);
    REQUIRE(v.stat_empires.size() == 4);
    CHECK(v.stat_empires[2].empire == 2);
    CHECK(v.stat_empires[3].eliminated);
    SECTION("an all-seeing empire has every living one in its graph") {
        s.players.w8(0, 0x8BA, 1);
        v = make_info_view(s, 0);
        CHECK(v.graph_empires.size() == 3);
        CHECK(v.stat_empires.size() == 4);
    }
    SECTION("a viewer outside the game sees nothing") {
        CHECK(make_info_view(s, 4).graph_empires.empty());
        CHECK(make_info_view(s, -1).stat_empires.empty());
    }
}

TEST_CASE("info view: the kept page and graphs and the money", "[sim][info]") {
    TurnState s = small_state();
    s.players.w8(0, 0xE5F, 0x25);
    s.players.w16(0, 0xAE, 90);
    s.players.w32(0, 0xB4, 130);
    s.players.w16(0, 0xB8, 100);
    s.players.w16(0, 0xC2, 30);
    const InfoView v = make_info_view(s, 0);
    CHECK(v.page == 2);
    CHECK(v.graphs == std::array<bool, 4>{true, false, true, false});
    CHECK(v.net_income == -40);
    CHECK(v.chart == std::array<std::int32_t, 7>{90, 100, 0, 0, 0, 0, 30});
    s.players.w8(0, 0xE5F, 0x70);  // no such page
    CHECK(make_info_view(s, 0).page == 4);
}

TEST_CASE("info view: with the longer tables the net income is the one that is booked (#1764)", "[sim][info][limits]") {
    TurnState s = small_state();
    s.players.w16(0, 0xAE, 50);
    s.players.w32(0, 0xB4, 32867);
    s.players.w16(0, 0xB2, -32768);
    CHECK(make_info_view(s, 0).net_income == -32817);  // the original's: what it makes minus what it pays
    s.ships = RecordTable(kShipRecord, kMostShipSlots);
    CHECK(make_info_view(s, 0).net_income == -32768);
}

TEST_CASE("info chart: percent of the largest value, rounded", "[sim][info]") {
    const InfoChart c = info_chart({90, 45, 1, 0, 0, 0, 30});
    CHECK(c.percent == std::array<std::int32_t, 7>{100, 50, 1, 0, 0, 0, 33});
    CHECK(c.bars == 4);
    CHECK(info_chart({}) == InfoChart{});
    CHECK(info_chart({-5, 0, 0, 0, 0, 0, 0}).bars == 0);
}

TEST_CASE("history graph: the axis gets coarser with the turns and rolls after the last kept one", "[sim][info]") {
    CHECK(history_axis(35000) == HistoryAxis{35000, 5, 10});
    CHECK(history_axis(35035) == HistoryAxis{35000, 5, 10});
    CHECK(history_axis(35036) == HistoryAxis{35000, 10, 5});
    CHECK(history_axis(35071) == HistoryAxis{35000, 25, 2});
    CHECK(history_axis(35176) == HistoryAxis{35000, 50, 1});
    CHECK(history_axis(35350) == HistoryAxis{35000, 50, 1});
    CHECK(history_axis(35351) == HistoryAxis{35000, 50, 1});
    CHECK(history_axis(35360) == HistoryAxis{35010, 50, 1});
}

TEST_CASE("history graph: the sum of the chosen graphs in the units of the scales", "[sim][info]") {
    InfoView v;
    v.stardate = 35004;
    v.scale = {1, 2, 4, 1};
    v.graph_empires.resize(1);
    for (std::size_t t = 0; t < 4; ++t) {
        v.graph_empires[0].history[0][t] = 10;
        v.graph_empires[0].history[1][t] = 20;
    }
    CHECK(history_curves(v, {true, false, false, false}).limit == 25);
    const HistoryCurves both = history_curves(v, {true, true, false, false});  // 10 + 2 x 20 = 50: the next limit
    CHECK(both.limit == 100);
    CHECK(both.heights == std::vector<std::vector<std::uint32_t>>{{125, 125, 125, 125}});
    CHECK(history_curves(v, {}).heights[0] == std::vector<std::uint32_t>{0, 0, 0, 0});
    SECTION("a full history starts at the next write position") {
        v.stardate = 35400;
        v.history_index = 3;  // the oldest value; the curve ends with the three values before it
        for (std::size_t t = 0; t < 4; ++t) {
            v.graph_empires[0].history[0][t] = 200;
        }
        const HistoryCurves full = history_curves(v, {true, false, false, false});
        REQUIRE(full.heights[0].size() == kHistoryTurns);
        CHECK(full.heights[0].front() > 0);
        CHECK(full.heights[0].back() > full.heights[0].at(300));
    }
}

// A save can hold scales up to 65535 per graph: the axis and the curves then pass 32 bits (#2297).
TEST_CASE("history graph: the largest scales keep every curve on the graph", "[sim][info]") {
    InfoView v;
    v.stardate = 36000;
    v.history_index = 7;
    v.scale = {65535, 65535, 65535, 1};
    v.graph_empires.resize(2);
    for (std::size_t t = 0; t < kHistoryTurns; ++t) {
        for (std::size_t g = 0; g < 3; ++g) {
            v.graph_empires[0].history[g][t] = 250;
            v.graph_empires[1].history[g][t] = g < 2 ? 250 : 0;
        }
    }
    const HistoryCurves c = history_curves(v, {true, true, true, false});
    CHECK(c.limit == 49'152'000);
    REQUIRE(c.heights.size() == 2);
    CHECK(c.heights[0] == std::vector<std::uint32_t>(kHistoryTurns, 249));
    CHECK(c.heights[1] == std::vector<std::uint32_t>(kHistoryTurns, 166));
}

TEST_CASE("turn summary: a colony's production with the next item and the click", "[sim][info]") {
    const TurnState s = small_state();
    // Planet 6 is the second of its star: building 10, then trade goods (code -1).
    const SummaryMessage m = summary_message(s, 0, record({0, 50, 6, 1, 10, 0, 0xFE, 0xFF}));
    REQUIRE(m.parts.size() == 2);
    CHECK(m.parts[0] == SummaryPart{82, {place(2), {.kind = SummaryValue::Kind::building, .value = 10}}});
    CHECK(m.parts[1] == SummaryPart{90, {{.kind = SummaryValue::Kind::item, .value = -2}}});
    CHECK(m.colony == 2);
    // Nothing follows; another empire's colony opens nothing.
    const SummaryMessage other = summary_message(s, 0, record({0, 50, 4, 1, 10, 0, 0xFF, 0xFF}));
    CHECK(other.parts.size() == 1);
    CHECK(other.colony == -1);
    // A ship (code -105 = ship 5) and the automatic next item; the androids' codes run backwards.
    const SummaryMessage ship = summary_message(s, 0, record({0, 50, 6, 1, 0x97, 0xFF, 3, 0, 0, 1}));
    CHECK(ship.parts[0] == SummaryPart{83, {place(2), text("Scout")}});
    CHECK(ship.parts[1].r_string == 91);
    CHECK(summary_message(s, 0, record({0, 50, 6, 1, 0xFC, 0xFF, 0xFF, 0xFF})).parts[0].r_string == 86);
    CHECK(summary_message(s, 0, record({0, 50, 6, 1, 0xFA, 0xFF, 0xFF, 0xFF})).parts[0].r_string == 88);
    // Code -2: a spy without room was sold (fix.colony.spy_without_room, #2667).
    const SummaryMessage sold = summary_message(s, 0, record({0, 50, 6, 1, 0xFE, 0xFF, 0xFF, 0xFF}));
    REQUIRE(sold.parts.size() == 1);
    CHECK(sold.parts[0] == SummaryPart{kOwnSpyWithoutRoom, {place(2)}});
    // The war after a refused election names the other empire (#2326).
    const SummaryMessage war = summary_message(s, 0, record({23, 0, 1}));
    REQUIRE(war.parts.size() == 1);
    CHECK(war.parts[0].r_string == kOwnElectionWar);
    CHECK(war.parts[0].values.front().kind == SummaryValue::Kind::race);
    CHECK(summary_records(s, 0, record({23, 0, 1})).empires == std::vector<int>{1});
}

TEST_CASE("turn summary: a finished refit has its own sentence (#933)", "[sim][info]") {
    // As the turn sends it: an ordinary galaxy first, then the tables of a larger one with the planets 6 and 262.
    const auto told = [](TurnState& s, int planet, bool refit) {
        Message m = colony_message(ColonyNote::produced, planet).w(4, -105).w(6, -1);
        m.b(8, m.u8(8) | (refit ? 1 : 0));
        push_message(s, 0, m);
        const auto sent = message_of(s.effects.back());
        REQUIRE(sent.has_value());
        return summary_message(s, 0, message_bytes(sent->second), false);
    };
    TurnState s = small_state();
    CHECK(told(s, 6, true).parts == std::vector<SummaryPart>{{84, {place(2), text("Scout")}}});
    CHECK(told(s, 6, false).parts == std::vector<SummaryPart>{{83, {place(2), text("Scout")}}});
    CHECK(told(s, 6, true).colony == 2);

    s.planets = RecordTable(kPlanetRecord, 600);
    for (int p = 0; p < s.planets.count(); ++p) {
        s.planets.w16(p, 0, -1);
    }
    s.planets.w8(6, 2, 1);
    s.planets.w16(6, 0, 2);
    s.planets.w8(262, 2, 0);  // the first planet of the other star, with a colony of the viewer
    s.planets.w16(262, 0, 4);
    s.colonies.w8(4, 0, 0);
    s.stars.w16(0, 0x4A, 262);
    const SummaryValue far_place{.kind = SummaryValue::Kind::planet, .value = 1, .name = "Alpha"};
    CHECK(told(s, 6, true).parts == std::vector<SummaryPart>{{84, {place(2), text("Scout")}}});
    CHECK(told(s, 6, true).colony == 2);
    CHECK(told(s, 262, false).parts == std::vector<SummaryPart>{{83, {far_place, text("Scout")}}});
    CHECK(told(s, 262, true).parts == std::vector<SummaryPart>{{84, {far_place, text("Scout")}}});
    CHECK(told(s, 262, true).colony == 4);
}

TEST_CASE("turn summary: a rising reads differently for the two empires", "[sim][info]") {
    const TurnState s = small_state();
    const auto part = [&](int viewer, int rebels, int lost) {
        return summary_message(s, viewer, record({0, 50, 6, 9, 1, rebels, lost})).parts.at(0);
    };
    CHECK(part(1, 5, 3) == SummaryPart{105, {number(5), place(2), number(3)}});
    CHECK(part(1, 3, 3) == SummaryPart{106, {number(3), place(2)}});
    CHECK(part(0, 1, 0) == SummaryPart{107, {number(1), race("Race1"), place(2), number(0)}});
    CHECK(part(0, 5, 3) == SummaryPart{108, {number(5), race("Race1"), place(2), number(3)}});
    CHECK(part(0, 1, 1) == SummaryPart{109, {number(1), race("Race1"), place(2)}});
    CHECK(part(0, 4, 4) == SummaryPart{110, {number(4), race("Race1"), place(2)}});
}

TEST_CASE("turn summary: settlers, blockade and population limit", "[sim][info]") {
    const TurnState s = small_state();
    const auto parts = [&](int arrived, int killed, int blockade) {
        return summary_message(s, 0, record({0, 50, 4, 5, arrived, killed, blockade})).parts;
    };
    CHECK(parts(1, 0, 0) == std::vector<SummaryPart>{{97, {number(1), place(1)}}});
    CHECK(parts(3, 0, 1) == std::vector<SummaryPart>{{98, {number(3), place(1)}}, {99, {}}});
    CHECK(parts(3, 1, 0)[1] == SummaryPart{100, {number(1)}});
    CHECK(parts(3, 2, 0)[1] == SummaryPart{101, {number(2)}});
}

// With fix.ui.settlers_lost the record says why nobody has moved in (#1301). What the original reads stays as it was.
TEST_CASE("turn summary: settlers who are lost are not told as arrived", "[sim][info]") {
    const TurnState s = small_state();
    const auto parts = [&](SettlersLost lost, bool blockade) {
        const MessageRecord sent = message_bytes(settlers_message(4, 3, 0, blockade, lost));
        const MessageRecord plain = message_bytes(settlers_message(4, 3, 0, blockade));
        for (std::size_t k = 0; k < sent.size(); ++k) {
            CHECK((sent[k] == plain[k] || k == 7));
        }
        return summary_message(s, 0, sent).parts;
    };
    CHECK(parts(SettlersLost::no, false) == std::vector<SummaryPart>{{98, {number(3), place(1)}}});
    CHECK(parts(SettlersLost::star_closed, false) ==
          std::vector<SummaryPart>{{kOwnSettlersStarClosed, {number(3), place(1)}}});
    CHECK(parts(SettlersLost::colony_gone, false) ==
          std::vector<SummaryPart>{{kOwnSettlersColonyGone, {number(3), place(1)}}});
    CHECK(parts(SettlersLost::no, true).size() == 2);  // a blockade has the original's own words
}

TEST_CASE("turn summary: ships and officers", "[sim][info]") {
    const TurnState s = small_state();
    CHECK(summary_message(s, 0, record({9, 50, 0xFF, 0xFF})).parts == std::vector<SummaryPart>{{114, {}}});
    CHECK(summary_message(s, 0, record({9, 50, 5, 0, 1, 3, 2, 1})).parts ==
          std::vector<SummaryPart>{{115, {text("Scout"), text("Beta")}}, {145, {text("Officer")}}});
    CHECK(summary_message(s, 0, record({9, 50, 5, 0, 1, 3, 2, 0})).parts ==
          std::vector<SummaryPart>{{116, {race("Race1")}}});
    const SummaryValue hull{.kind = SummaryValue::Kind::ship_class, .value = 2};
    CHECK(summary_message(s, 0, record({5, 50, 1, 0, 5, 0, 0xFF, 0})).parts ==
          std::vector<SummaryPart>{{74, {hull, text("Scout"), number(77), text("Beta")}}});
    CHECK(summary_message(s, 0, record({6, 50, 9, 0, 33, 0, 5, 0})).parts[0].r_string == 76);
    CHECK(summary_message(s, 0, record({6, 50, 0, 0, 33, 0, 5, 0})).parts[0].values.back() == number(33));
}

TEST_CASE("turn summary: spies, treaties and kinds without a text", "[sim][info]") {
    const TurnState s = small_state();
    const SummaryValue agent{.kind = SummaryValue::Kind::r_string, .value = 125, .name = "Ruler2"};
    const MessageRecord killed = record({15, 50, 1, 2, 3, 0});
    CHECK(summary_message(s, 0, killed).parts ==
          std::vector<SummaryPart>{{126, {text("Officer"), text("Ruler1"), agent}}});
    CHECK(summary_message(s, 0, killed, true).parts[0].values[1] == agent);
    CHECK(summary_message(s, 1, killed).parts == std::vector<SummaryPart>{{127, {agent}}});
    CHECK(summary_message(s, 0, record({17, 50, 3, 1, 2})).parts ==
          std::vector<SummaryPart>{{132, {race("Race1"), race("Race2")}}});
    CHECK(summary_message(s, 0, record({11, 50, 1, 0})).parts == std::vector<SummaryPart>{{118, {}}});
    CHECK(summary_message(s, 0, record({3, 50})).parts.empty());
    CHECK(summary_message(s, 0, record({200, 50})).parts.empty());
    // Damaged records read empty names, never outside the tables.
    CHECK(summary_message(s, 0, record({5, 50, 0xFF, 0x7F, 0xFF, 0x7F, 0xFF, 0})).parts.size() == 1);
    CHECK(summary_message(s, 0, record({7, 50, 0xFF, 0x7F, 0, 0, 0xFF, 0x7F, 0})).parts.size() == 2);
}
