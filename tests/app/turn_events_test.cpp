// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The message log of a turn with synthetic data: a fleet that is still on its way, and the letters of the program's own
// report boxes. With the player's data: turn_events_data_test.cpp.
#include "openmoo2/app/turn_events.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <string>

#include "../save/synthetic_save.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/scouts.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/races_screen.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/turn_state.hpp"

using namespace openmoo2;

namespace {

constexpr std::size_t kHome = 7, kFar = 8, kShip = 2, kStarColonies = 0x38;

// A game of one human, empire 0, who sees every fleet; the only ship on the map belongs to empire 1.
app::Session game() {
    auto parsed = save::parse_save(test::synthetic_galaxy_save_bytes(), "s.gam");
    REQUIRE(parsed.has_value());
    save::SaveFile& g = *parsed;
    g.header.header_u32_0 = save::kFormatVersion;
    g.header.stardate_x10 = 35012;
    g.header.raw[save::kDifficultyOffset] = 2;
    save::set_game_mode(g, save::GameMode::single);
    for (save::Colony& c : g.colonies) {
        c.owner = save::kColonyFreeOwner;
        c.raw[0] = save::kColonyFreeOwner;
    }
    g.header.colony_slot_high_water = 10;
    for (std::size_t p = 0; p < g.players.size(); ++p) {
        g.players[p].race = p == 1 ? "Blues" : "Reds";
        g.players[p].raw[save::kSeatEliminatedOffset] = p < 5 ? 0 : 1;
        g.players[p].raw[save::kSeatControlOffset] = p == 0 ? save::kHumanControl : 0;
        g.players[p].raw[save::kPlayerAllSeeingOffset] = 1;
    }
    for (save::Ship& s : g.ships) {
        s.mode = 5;  // not on the map
    }
    for (save::Star& s : g.stars) {
        s.raw[kStarColonies] = 0;
    }
    g.stars[kHome].raw[kStarColonies] = 1;
    g.stars[kHome].name = "Home";
    g.ships[kShip].owner = 1;
    g.tail[save::kReportsDoneOffset - save::kTailOffset] = 0;     // the reports of the turn are not read yet
    g.tail[save::kSpyReportCountOffset - save::kTailOffset] = 0;  // no deed of a spy
    g.tail[save::kSpyReportCountOffset - save::kTailOffset + 1] = 0;
    app::Session s;
    s.save = std::make_shared<save::SaveFile>(std::move(g));
    s.comforts = ComfortFeatures{};
    s.viewer = 0;
    auto rules = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    s.rules = std::make_shared<content::GameRules>(std::move(*rules));
    return s;
}

// The ship of empire 1 at a place of the map: mode 0 in orbit, 1 on its way, 2 ordered to leave.
void place(app::Session& s, std::uint8_t mode, std::uint16_t word) {
    auto next = std::make_shared<save::SaveFile>(*s.save);
    next->ships[kShip].mode = mode;
    next->ships[kShip].star_or_trip = word;
    next->ships[kShip].x = next->stars[mode == 0 ? word : kFar].x;
    next->ships[kShip].y = next->stars[mode == 0 ? word : kFar].y;
    s.save = std::move(next);
}

// The lines about fleets of the turn.
std::vector<std::string> fleet_lines(app::Session& s) {
    std::vector<std::string> out;
    for (const app::CollectedEvent& e : app::collect_turn_events(s).events) {
        if (e.cause == app::StopCause::fleet) {
            out.push_back(e.event.text);
        }
    }
    return out;
}

}  // namespace

TEST_CASE("turn events: a fleet stands at a star only when it is there", "[app][log]") {
    app::Session s = game();
    place(s, 0, kHome);
    CHECK(fleet_lines(s) == std::vector<std::string>{"Blues: a fleet is at Home."});
    place(s, 1, 500 + kHome);  // still flying
    for (const std::string& line : fleet_lines(s)) {
        INFO(line);
        CHECK(line.find("is at") == std::string::npos);
    }
    place(s, 2, 1000 + kHome);  // still at another star
    for (const std::string& line : fleet_lines(s)) {
        INFO(line);
        CHECK(line.find("is at") == std::string::npos);
    }
}

TEST_CASE("turn events: a fleet that was seen on its way is told again when it is there", "[app][log]") {
    app::Session s = game();
    place(s, 1, 500 + kHome);
    app::note_known_fleets(s);
    place(s, 0, kHome);
    CHECK(fleet_lines(s) == std::vector<std::string>{"Blues: a fleet is at Home."});
    app::note_known_fleets(s);
    CHECK(fleet_lines(s).empty());
}

// A turn without any window to read has its reports marked as read when it ends (sim::update_reports_done).
TEST_CASE("turn events: a turn without a window tells of foreign fleets, too", "[app][log]") {
    app::Session s = game();
    auto quiet = std::make_shared<save::SaveFile>(*s.save);
    quiet->tail[save::kReportsDoneOffset - save::kTailOffset] = 1;  // the bit of empire 0
    s.save = std::move(quiet);
    REQUIRE(save::reports_done(*s.save, 0));
    place(s, 1, 500 + kHome);
    CHECK(fleet_lines(s).size() == 1);
    CHECK(app::collect_turn_events(s).fleets_now.size() == 1);  // else the next turn takes it for a new one
    place(s, 0, kHome);
    CHECK(fleet_lines(s) == std::vector<std::string>{"Blues: a fleet is at Home."});
}

TEST_CASE("turn events: the line about a sabotage leads to the colony where it happened", "[app][log]") {
    constexpr std::uint16_t kColony = 5, kPlanet = 9;
    app::Session s = game();
    auto next = std::make_shared<save::SaveFile>(*s.save);
    for (const std::uint16_t c : {std::uint16_t{0}, kColony}) {
        next->colonies[c].owner = 0;
        next->colonies[c].raw[0] = 0;
    }
    next->planets[kPlanet].colony = kColony;
    next->planets[kPlanet].star = kHome;
    auto state = save::to_turn_state(*next);
    REQUIRE(state.has_value());
    // Told to the victim, empire 0: a sabotage by empire 1 on the planet, building 20.
    state->spy_reports = {{2, 0, 0, 1, 1, 0, kPlanet, 20}};
    REQUIRE_FALSE(save::apply_turn_state(*next, *state).has_value());
    s.save = std::move(next);
    int told = 0;
    for (const app::CollectedEvent& e : app::collect_turn_events(s).events) {
        if (e.cause == app::StopCause::spy) {
            ++told;
            CHECK(e.event.place == EventPlace::colony);
            CHECK(e.event.number == kColony);
        }
    }
    CHECK(told == 1);
}

// The switches name these; with the summary switched off nothing else stops a run for them (#1373).
TEST_CASE("turn events: a record of the summary stops a run as what the switches name", "[app][log]") {
    using app::StopCause;
    using sim::ColonyNote;
    using sim::MessageKind;
    const auto cause = [](MessageKind kind) { return app::record_cause(sim::make_message(kind)); };
    CHECK(cause(MessageKind::treaty) == StopCause::diplomacy);
    CHECK(cause(MessageKind::leader_dismissed) == StopCause::leader);
    for (const MessageKind kind : {MessageKind::spy_lost, MessageKind::defending_spies_lost, MessageKind::spy_caught}) {
        CHECK(cause(kind) == StopCause::spy);
    }
    for (const MessageKind kind : {MessageKind::colony_lost, MessageKind::retreat_losses, MessageKind::ship_scrapped}) {
        CHECK(cause(kind) == StopCause::battle);
    }
    CHECK(cause(MessageKind::monster_born) == StopCause::event);
    CHECK(cause(MessageKind::monster_left) == StopCause::event);
    // Told again in every turn they last: they must not stop every turn.
    for (const MessageKind kind : {MessageKind::flux, MessageKind::anomaly, MessageKind::treasury, MessageKind::joke}) {
        CHECK(cause(kind) == StopCause::none);
    }
    CHECK(app::record_cause(sim::beast_message(0xFFFF, 0, 0xFF, 0, true)) == StopCause::none);
    CHECK(app::record_cause(sim::beast_message(4, 0, 0xFF, 0, false)) == StopCause::none);
    CHECK(app::record_cause(sim::beast_message(4, 0, 0xFF, 0, true)) == StopCause::battle);
    CHECK(app::record_cause(sim::colony_message(ColonyNote::rising, 1)) == StopCause::battle);
    CHECK(app::record_cause(sim::colony_message(ColonyNote::annihilated, 1)) == StopCause::battle);
    for (const ColonyNote note : {ColonyNote::produced, ColonyNote::plague, ColonyNote::boom, ColonyNote::comet}) {
        CHECK(app::record_cause(sim::colony_message(note, 1)) == StopCause::none);
    }
}

TEST_CASE("turn events: the program's own report has readable umlauts in the log", "[app][log]") {
    app::Session s = game();
    s.language = Language::german;
    app::tell_scouts(s, {.done = 1});
    REQUIRE(s.pending_reports.size() == 1);
    app::record_turn_events(s);
    const auto events = s.log.events();
    const auto told = std::ranges::find_if(events, [](const TurnEvent& e) { return e.text.starts_with("Erkundung"); });
    REQUIRE(told != events.end());
    CHECK(told->text.find("Für 1 Schiff") != std::string::npos);
}
