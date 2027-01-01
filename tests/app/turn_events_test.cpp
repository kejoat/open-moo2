// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The message log of a turn with synthetic data: a fleet that is still on its way, and the letters of the program's own
// report boxes. With the player's data: turn_events_data_test.cpp.
#include "openmoo2/app/turn_events.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "../save/synthetic_save.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/door.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/open_windows.hpp"
#include "openmoo2/app/scouts.hpp"
#include "openmoo2/app/turn_reports.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/races_screen.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2;

namespace {

constexpr std::size_t kHome = 7, kFar = 8, kShip = 2, kStarColonies = 0x38;

// A network game is open, and whoever plays elsewhere is not there at the moment.
struct NobodyThere final : app::TurnGuests {
    int turn_begins() override { return 1; }
    void turn_over(int /*turn*/) override {}
    void look_after() noexcept override {}
    bool takes(const app::BattleQuestion& /*q*/) override { return false; }
    [[nodiscard]] const std::string& fault() const override { return none; }
    void waits_here(std::optional<sim::PlayerId> /*person*/) override {}
    std::optional<std::pair<int, int>> said() override { return std::nullopt; }
    [[nodiscard]] bool waits() const override { return false; }
    std::string none{};
};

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

TEST_CASE("turn events: the invaders are not called a monster (#1768)", "[app][log]") {
    app::Session s = game();
    place(s, 0, kHome);
    const auto told = [&s](std::uint8_t owner, Language language) {
        auto next = std::make_shared<save::SaveFile>(*s.save);
        next->ships[kShip].owner = owner;
        s.save = std::move(next);
        s.language = language;
        return fleet_lines(s);
    };
    CHECK(told(8, Language::english) == std::vector<std::string>{"Invaders: a fleet is at Home."});
    CHECK(told(8, Language::german) == std::vector<std::string>{"Invasoren: Eine Flotte steht bei Home."});
    CHECK(told(10, Language::english) == std::vector<std::string>{"Monster: a fleet is at Home."});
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

// A view of the galaxy costs some milliseconds, and a war turn brings many new fleets (#2096).
TEST_CASE("turn events: the lines of many new fleets share one view of the galaxy (#2096)", "[app][log]") {
    const auto recorded = [](int fleets) {
        app::Session s = game();
        auto next = std::make_shared<save::SaveFile>(*s.save);
        for (int i = 0; i < fleets; ++i) {
            const auto star = static_cast<std::uint16_t>(kHome + static_cast<std::size_t>(i));
            next->stars[star].raw[kStarColonies] = 1;
            save::Ship& ship = next->ships[kShip + static_cast<std::size_t>(i)];
            ship.owner = 1;
            ship.mode = i % 2 == 0 ? 0 : 1;  // in orbit, or on its way
            ship.star_or_trip = static_cast<std::uint16_t>(i % 2 == 0 ? star : 500 + star);
            ship.x = next->stars[i % 2 == 0 ? star : kFar].x;
            ship.y = next->stars[i % 2 == 0 ? star : kFar].y;
        }
        s.save = std::move(next);
        s.comforts.message_log = true;
        app::record_turn_events(s);
        const std::uint64_t views = s.views_built;
        int lines = 0;
        for (const TurnEvent& told : s.log.events()) {
            if (told.place != EventPlace::fleet) {
                continue;
            }
            ++lines;
            TurnEvent alone = told;
            app::anchor_place(s, alone);  // one message by itself
            CHECK(alone.anchor == told.anchor);
            CHECK(alone.owner == told.owner);
            CHECK(told.anchor >= 0);
        }
        CHECK(lines >= fleets);
        return views;
    };
    CHECK(recorded(4) == recorded(1));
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

TEST_CASE("turn events: no line is left out after a turn with very many first arrivals and idle colonies (#1513)",
          "[app][log]") {
    constexpr std::uint16_t kIdle = 200;
    app::Session s = game();
    auto next = std::make_shared<save::SaveFile>(*s.save);
    for (std::uint16_t c = 0; c < kIdle; ++c) {
        save::Colony& colony = next->colonies[c];
        colony.owner = 0;
        std::ranges::fill(colony.raw, std::uint8_t{0});
        colony.planet = c;
        colony.raw[2] = static_cast<std::uint8_t>(c);
        colony.queue.fill(-1);
        for (std::size_t at = 0x115; at < 0x115 + 14; ++at) {
            colony.raw[at] = 0xFF;  // nothing to build
        }
        next->planets[c].colony = c;
    }
    next->header.colony_slot_high_water = kIdle;
    next->planet_count = std::max(next->planet_count, kIdle);
    s.save = std::move(next);
    const auto events = app::collect_turn_events(s).events;
    CHECK(std::ranges::count_if(events, [](const app::CollectedEvent& e) {
              return e.event.place == EventPlace::colony && e.cause == app::StopCause::question;
          }) == kIdle);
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
    CHECK(cause(MessageKind::election_war) == StopCause::diplomacy);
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

namespace {
// Empire `owner` has the colony record `colony` on `planet` of star kHome; the record of a lost one is free.
void settle(app::Session& s, std::uint16_t colony, std::uint16_t planet, std::uint8_t owner) {
    auto next = std::make_shared<save::SaveFile>(*s.save);
    next->colonies[colony].owner = owner;
    next->colonies[colony].raw[0] = owner;
    next->colonies[colony].planet = planet;
    next->planets[planet].colony = owner == save::kColonyFreeOwner ? std::uint16_t{0xFFFF} : colony;
    next->planets[planet].star = kHome;
    s.save = std::move(next);
}
}  // namespace

TEST_CASE("turn events: an old line leads to its own colony, never to another one with its number (#1144)",
          "[app][log]") {
    constexpr std::uint16_t kColony = 5, kPlanet = 9, kOtherPlanet = 12, kOtherColony = 6;
    app::Session s = game();
    settle(s, kColony, kPlanet, 0);
    const auto view = app::session_galaxy_view(s);
    REQUIRE(view.has_value());
    TurnEvent line{
        .kind = EventKind::colony, .turn = 1, .place = EventPlace::colony, .number = kColony, .text = "a colony"};
    const TurnEvent of_before = line;  // as a save of before has it
    app::anchor_place(s, line);
    CHECK(line.anchor == kPlanet);
    CHECK(app::place_now(s, *view, line) == line);

    // The colony is lost: the line leads to the star.
    settle(s, kColony, kPlanet, save::kColonyFreeOwner);
    CHECK(app::place_now(s, *view, line).place == EventPlace::star);
    CHECK(app::place_now(s, *view, line).number == kHome);

    // Another colony of his gets the free number: still the star. A line of before knows no better.
    settle(s, kColony, kOtherPlanet, 0);
    CHECK(app::place_now(s, *view, line).place == EventPlace::star);
    CHECK(app::place_now(s, *view, line).number == kHome);
    CHECK(app::place_now(s, *view, of_before) == of_before);

    // He settles the planet again, under another number: the line leads there.
    settle(s, kOtherColony, kPlanet, 0);
    CHECK(app::place_now(s, *view, line).place == EventPlace::colony);
    CHECK(app::place_now(s, *view, line).number == kOtherColony);

    // It is another empire's now; for that one at the same computer it would be his colony.
    settle(s, kOtherColony, kPlanet, 1);
    CHECK(app::place_now(s, *view, line).place == EventPlace::star);
    s.viewer = 1;
    CHECK(app::place_now(s, *view, line).place == EventPlace::colony);
    s.viewer = 0;

    // A damaged number of the planet: as a line of before.
    line.anchor = 30000;
    CHECK(app::place_now(s, *view, line) == line);
}

TEST_CASE("turn events: an old line leads to its own fleet, else to the star (#1144)", "[app][log]") {
    app::Session s = game();
    place(s, 1, 500 + kHome);  // on its way
    app::record_turn_events(s);
    const auto events = s.log.events();
    const auto told = std::ranges::find(events, EventPlace::fleet, &TurnEvent::place);
    REQUIRE(told != events.end());
    const TurnEvent line = *told;
    CHECK(line.number == kShip);
    CHECK(line.anchor == kHome);
    CHECK(line.owner == 1);
    const auto now = [&] {
        const auto view = app::session_galaxy_view(s);
        REQUIRE(view.has_value());
        return app::place_now(s, *view, line);
    };
    CHECK(now() == line);
    place(s, 0, kHome);  // it has arrived
    CHECK(now() == line);

    const auto star = [&] {
        const TurnEvent to = now();
        return to.place == EventPlace::star && to.number == static_cast<std::int32_t>(kHome);
    };
    place(s, 0, kFar);  // it is at another star, or another fleet of that empire has its number
    CHECK(star());
    place(s, save::kShipFreeMode, kHome);  // gone
    CHECK(star());
    place(s, 0, kHome);  // the number is a ship's of somebody else
    auto next = std::make_shared<save::SaveFile>(*s.save);
    next->ships[kShip].owner = 2;
    s.save = std::move(next);
    CHECK(star());
}

TEST_CASE("turn events: the log offers no way that leads nowhere (#1351)", "[app][log]") {
    app::Session s = game();
    place(s, 0, kHome);
    const auto shown = [&s](const TurnEvent& line) {
        const auto view = app::session_galaxy_view(s);
        REQUIRE(view.has_value());
        return app::reachable_place(s, *view, line);
    };
    // Lines of an older save: the number alone.
    const TurnEvent fleet{
        .kind = EventKind::fleet, .turn = 1, .place = EventPlace::fleet, .number = kShip, .text = "a fleet"};
    CHECK(shown(fleet) == fleet);
    auto next = std::make_shared<save::SaveFile>(*s.save);
    next->ships[kShip].owner = 0;  // his own new ship has the number: the line was about somebody else's
    s.save = std::move(next);
    CHECK(shown(fleet).place == EventPlace::none);
    CHECK(shown(fleet).text == fleet.text);
    place(s, save::kShipFreeMode, kHome);
    CHECK(shown(fleet).place == EventPlace::none);
    const TurnEvent colony{
        .kind = EventKind::colony, .turn = 1, .place = EventPlace::colony, .number = 5, .text = "a colony"};
    CHECK(shown(colony).place == EventPlace::none);  // lost
    settle(s, 5, 9, 0);
    CHECK(shown(colony) == colony);
    // A line of today leads to the star, and says so.
    TurnEvent today = colony;
    app::anchor_place(s, today);
    settle(s, 5, 9, save::kColonyFreeOwner);
    CHECK(shown(today).place == EventPlace::star);
    CHECK(shown(today).number == static_cast<std::int32_t>(kHome));
}

TEST_CASE("turn events: a fleet of monsters in German (#1355)", "[app][log]") {
    app::Session s = game();
    s.language = Language::german;
    auto next = std::make_shared<save::SaveFile>(*s.save);
    next->ships[kShip].owner = 10;
    s.save = std::move(next);
    place(s, 0, kHome);
    CHECK(fleet_lines(s) == std::vector<std::string>{"Monster: Eine Flotte steht bei Home."});
}

TEST_CASE("destroyed planets: the owner is told what is left, and he alone (#1499)", "[app][log][reports]") {
    app::Session s = game();
    s.game_mode = save::SidecarMode::modern;
    auto state = save::to_turn_state(*s.save);
    REQUIRE(state.has_value());
    state->effects.push_back({25, sim::kPlanetDestroyed, {9, 0, 1}});  // a planet of the human, by empire 1
    state->effects.push_back({25, sim::kPlanetDestroyed, {9, 1, 2}});  // between two computer empires
    app::tell_mind_control(s, *state);
    CHECK(s.pending_reports.empty());
    app::tell_destroyed_planets(s, *state);
    REQUIRE(s.pending_reports.size() == 1);
    CHECK(s.pending_reports[0].find("(Blues) broke up the whole planet. Only an asteroid field") != std::string::npos);
    // The last person of a game sits at another computer: it waits for him as the line that travels, and nothing of it
    // is shown here (#1722, #2482). When he is back before he has read it: words.
    const std::string words = std::exchange(s.pending_reports, {}).front();
    s.far_people.insert(std::uint16_t{0});
    app::tell_destroyed_planets(s, *state);
    CHECK(s.pending_reports.empty());
    REQUIRE(s.loaded_windows.size() == 1);
    CHECK(s.loaded_windows[0].empire == 0);
    REQUIRE(s.loaded_windows[0].reports.size() == 1);
    CHECK(app::is_lost_planet_box(s.loaded_windows[0].reports[0]));
    s.far_people.clear();
    app::restore_waiting_windows(s);
    REQUIRE(s.pending_reports.size() == 1);
    CHECK(s.pending_reports[0] == words);
    s.pending_reports.clear();
    s.game_mode = save::SidecarMode::classic;
    app::tell_destroyed_planets(s, *state);
    CHECK(s.pending_reports.empty());
}

TEST_CASE("spies: whoever loses them for want of money is told how many, and he alone (#2216)", "[app][log][reports]") {
    app::Session s = game();
    s.game_mode = save::SidecarMode::modern;
    auto state = save::to_turn_state(*s.save);
    REQUIRE(state.has_value());
    const auto told = [&](std::int64_t empire, std::int64_t number) {
        s.pending_reports.clear();
        state->effects = {{31, sim::kSpiesLeft, {empire, number}}};
        app::tell_left_spies(s, *state);
        return s.pending_reports;
    };
    using Boxes = std::vector<std::string>;
    CHECK(told(0, 5) == Boxes{"The money has run out: 5 of your spies have left you."});
    CHECK(told(0, 1) == Boxes{"The money has run out: one of your spies has left you."});
    CHECK(told(1, 5).empty());  // a computer empire
    s.language = Language::german;
    CHECK(told(0, 1) == Boxes{"Das Geld ist ausgegangen: Ein Spion hat dich verlassen."});
    CHECK(told(0, 5) == Boxes{"Das Geld ist ausgegangen: 5 Spione haben dich verlassen."});
    // It stands in the message log and stops a run of turns, as every box.
    const app::CollectedTurn turn = app::collect_turn_events(s);
    CHECK(std::ranges::any_of(turn.events, [](const app::CollectedEvent& e) {
        return e.logged && e.cause == app::StopCause::notice && e.event.text.starts_with("Das Geld ist");
    }));
    // Classic is silent, as the original.
    s.game_mode = save::SidecarMode::classic;
    CHECK(told(0, 5).empty());
    // Several people: it waits for him; for one at another computer as a number, in the words of the place he sits at.
    s.game_mode = save::SidecarMode::modern;
    auto seats = std::make_shared<save::SaveFile>(*s.save);
    save::set_game_mode(*seats, save::GameMode::hotseat);
    s.save = std::move(seats);
    // In a network game also for one who is played for here: he can be back before he reads it (#2724).
    enum class Sits : std::uint8_t { here, elsewhere, gone };
    for (const Sits sits : {Sits::here, Sits::elsewhere, Sits::gone}) {
        const bool far = sits != Sits::here;
        CAPTURE(static_cast<int>(sits));
        s.far_people.clear();
        s.guests = sits == Sits::gone ? std::make_shared<NobodyThere>() : nullptr;
        if (sits == Sits::elsewhere) {
            s.far_people.insert(std::uint16_t{0});
        }
        s.loaded_windows.clear();
        CHECK(told(0, 12).empty());
        REQUIRE(s.loaded_windows.size() == 1);
        CHECK(s.loaded_windows[0].empire == 0);
        REQUIRE(s.loaded_windows[0].reports.size() == 1);
        CHECK(app::is_lost_planet_box(s.loaded_windows[0].reports[0]) == far);
        app::restore_waiting_windows(s);
        CHECK(s.pending_reports == Boxes{"Das Geld ist ausgegangen: 12 Spione haben dich verlassen."});
    }
}

TEST_CASE("mind control: the Remake tells the former owner, and him alone (#1269)", "[app][log][reports]") {
    app::Session s = game();
    s.game_mode = save::SidecarMode::modern;
    auto state = save::to_turn_state(*s.save);
    REQUIRE(state.has_value());
    state->effects.push_back({25, sim::kMindTaken, {9, 0, 1}});  // from the human to empire 1
    state->effects.push_back({25, sim::kMindTaken, {9, 1, 2}});  // between two computer empires
    app::tell_mind_control(s, *state);
    REQUIRE(s.pending_reports.size() == 1);
    CHECK(s.pending_reports[0].find("mind control (Blues)") != std::string::npos);
    s.pending_reports.clear();
    // Classic is silent, as the original.
    s.game_mode = save::SidecarMode::classic;
    app::tell_mind_control(s, *state);
    CHECK(s.pending_reports.empty());
    // Several people: it waits for the one who lost the colony, and leaves him the news of the turn.
    s.game_mode = save::SidecarMode::modern;
    auto seats = std::make_shared<save::SaveFile>(*s.save);
    save::set_game_mode(*seats, save::GameMode::hotseat);
    s.save = std::move(seats);
    app::tell_mind_control(s, *state);
    CHECK(s.pending_reports.empty());
    REQUIRE(s.loaded_windows.size() == 1);
    CHECK(s.loaded_windows[0].empire == 0);
    s.pending_news = {{.kind = 6, .intro = "a", .text = "b"}};
    app::restore_waiting_windows(s);
    CHECK(s.pending_reports.size() == 1);
    CHECK(s.pending_news.size() == 1);
    CHECK(s.loaded_windows.empty());
}

// With French, Spanish, Italian and German data a bar in a name is a letter: it must not end the name (#2217).
TEST_CASE("lost planets: the box for another computer keeps a star's name with a bar", "[app][log][reports][net]") {
    app::Session s = game();
    s.game_mode = save::SidecarMode::modern;
    auto seats = std::make_shared<save::SaveFile>(*s.save);
    save::set_game_mode(*seats, save::GameMode::hotseat);
    seats->stars[kHome].name = "Espa|a";
    seats->planets[9].star = seats->planets[9].raw[2] = kHome;
    s.save = std::move(seats);
    s.far_people.insert(std::uint16_t{0});
    auto state = save::to_turn_state(*s.save);
    REQUIRE(state.has_value());
    state->effects.push_back({25, sim::kMindTaken, {9, 0, 1}});
    app::tell_mind_control(s, *state);
    REQUIRE(s.loaded_windows.size() == 1);
    REQUIRE(s.loaded_windows[0].reports.size() == 1);
    const std::string line = s.loaded_windows[0].reports[0];
    CAPTURE(line);
    CHECK(app::is_lost_planet_box(line));
    const std::string words = app::lost_planet_words(s, line);
    CHECK(words.find("Espa|a") != std::string::npos);
    CHECK(words.find("mind control (Blues)") != std::string::npos);
    // The line of a save from before, with a bar between the names.
    const std::string before = app::lost_planet_words(s,
                                                      "\x01"
                                                      "1|2|Star|Race");
    CHECK(before.find("Star") == 0);
    CHECK(before.find("mind control (Race)") != std::string::npos);
}

TEST_CASE("lost leaders: the Remake tells the employer alone that his leader died with the colony (#2192)",
          "[app][log][reports]") {
    app::Session s = game();
    s.game_mode = save::SidecarMode::modern;
    auto state = save::to_turn_state(*s.save);
    REQUIRE(state.has_value());
    constexpr int kLeader = 7;
    constexpr std::string_view kName = "Somebody";
    for (std::size_t k = 0; k <= kName.size(); ++k) {
        state->leaders.w8(kLeader, static_cast<int>(k), k < kName.size() ? static_cast<unsigned char>(kName[k]) : 0);
    }
    state->effects.push_back({25, sim::kLeaderLost, {9, 0, kLeader}});  // a leader of the human
    state->effects.push_back({25, sim::kLeaderLost, {9, 1, 8}});        // one of a computer empire
    app::tell_mind_control(s, *state);
    app::tell_destroyed_planets(s, *state);
    CHECK(s.pending_reports.empty());
    app::tell_lost_leaders(s, *state);
    REQUIRE(s.pending_reports.size() == 1);
    CHECK(s.pending_reports[0].ends_with(" is lost. Your leader Somebody died there."));
    s.pending_reports.clear();
    s.language = Language::german;
    app::tell_lost_leaders(s, *state);
    REQUIRE(s.pending_reports.size() == 1);
    CHECK(s.pending_reports[0].find(" ist verloren. Von deinen Anf") != std::string::npos);
    CHECK(s.pending_reports[0].ends_with("hrern starb dort Somebody."));
    s.language = Language::english;
    s.pending_reports.clear();
    // Classic is silent, as the original.
    s.game_mode = save::SidecarMode::classic;
    app::tell_lost_leaders(s, *state);
    CHECK(s.pending_reports.empty());
    // Several people: it waits for his employer; for one at another computer as numbers and names.
    s.game_mode = save::SidecarMode::modern;
    auto seats = std::make_shared<save::SaveFile>(*s.save);
    save::set_game_mode(*seats, save::GameMode::hotseat);
    s.save = std::move(seats);
    enum class Sits : std::uint8_t { here, elsewhere, gone };  // #2724, as for the spies above
    for (const Sits sits : {Sits::here, Sits::elsewhere, Sits::gone}) {
        const bool far = sits != Sits::here;
        CAPTURE(static_cast<int>(sits));
        s.far_people.clear();
        s.guests = sits == Sits::gone ? std::make_shared<NobodyThere>() : nullptr;
        if (sits == Sits::elsewhere) {
            s.far_people.insert(std::uint16_t{0});
        }
        app::tell_lost_leaders(s, *state);
        CHECK(s.pending_reports.empty());
        REQUIRE(s.loaded_windows.size() == 1);
        CHECK(s.loaded_windows[0].empire == 0);
        REQUIRE(s.loaded_windows[0].reports.size() == 1);
        CHECK(app::is_lost_planet_box(s.loaded_windows[0].reports[0]) == far);
        app::restore_waiting_windows(s);
        REQUIRE(s.pending_reports.size() == 1);
        CHECK(s.pending_reports[0].ends_with(" is lost. Your leader Somebody died there."));
        s.pending_reports.clear();
    }
}

// A save of a version before holds a long message as one cut line: the message is known by it and not told again
// (#1843).
TEST_CASE("turn events: the cut line of an older save stands for the long message", "[app][log]") {
    TurnEvent event;
    for (int k = 0; k < 60; ++k) {
        event.text += "Technology " + std::to_string(k) + ", ";
    }
    TurnEvent cut = event;
    std::vector<std::string> known{openmoo2::event_to_line(cut)};
    CHECK(openmoo2::app::take_known_line(known, event));
    CHECK(known.empty());
    for (const std::string& part : openmoo2::message_parts(event.text)) {
        cut.text = part;
        known.push_back(openmoo2::event_to_line(cut));
    }
    CHECK(openmoo2::app::take_known_line(known, event));
    CHECK(known.empty());
    CHECK_FALSE(openmoo2::app::take_known_line(known, event));
}

TEST_CASE("turn events: fleets that stay while the log is off are not new later (#2224)", "[app][log]") {
    for (const bool seat : {false, true}) {
        INFO("seat " << seat);
        app::Session s = game();
        s.comforts.message_log = false;
        const auto turn = [&] { seat ? app::record_seat_events(s) : app::record_turn_events(s); };
        place(s, 0, kHome);
        turn();
        CHECK(fleet_lines(s).empty());  // neither a line later nor a stop of a run
        CHECK(s.log.size() == 0);
        place(s, save::kShipFreeMode, kHome);  // it leaves
        turn();
        place(s, 0, kHome);
        CHECK(fleet_lines(s).size() == 1);  // and coming back it is news
    }
    // The end of a turn of several humans is for all of them: each hears of the fleet when they sit down.
    app::Session s = game();
    s.comforts.message_log = false;
    auto seats = std::make_shared<save::SaveFile>(*s.save);
    save::set_game_mode(*seats, save::GameMode::hotseat);
    s.save = std::move(seats);
    place(s, 0, kHome);
    app::record_turn_events(s);
    CHECK(s.log.seen_fleets.empty());
}

TEST_CASE("turn events: a loaded hot seat with the log off knows the fleets of who is done (#2234)", "[app][log]") {
    app::Session s = game();
    s.comforts.message_log = false;
    place(s, 0, kHome);
    auto seats = std::make_shared<save::SaveFile>(*s.save);
    save::set_game_mode(*seats, save::GameMode::hotseat);
    save::set_turn_done(*seats, 0, true);
    s.save = std::move(seats);
    s.sidecar.emplace();
    app::restore_seat_logs(s);
    REQUIRE(s.seats != nullptr);
    CHECK(s.seats->views[0].log.seen_fleets.size() == 1);
}
