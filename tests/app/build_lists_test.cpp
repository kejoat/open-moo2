// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The build lists at work (#295) with the player's own data and saves (the owner's PC only): a list on every colony of
// the player, what waits and comes in later, new colonies, the switch, the save. Runs when MOO2_LBX_DIR names the data
// folder and OPENMOO2_TURN_WINDOW_CASES the case file of turn_windows_data_test.cpp.
#include "openmoo2/app/build_lists.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <set>
#include <sstream>
#include <utility>

#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/build_screen_view.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;
using Items = std::vector<std::int16_t>;

namespace {

// The saves named in a case file.
std::set<std::string> saves_of(const std::string& cases_file) {
    std::ifstream in(content::from_utf8(cases_file));
    std::set<std::string> saves;
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream words(line);
        std::string screen;
        std::string save;
        words >> screen >> save;
        if (!save.empty() && line[0] != '#' && fs::exists(content::from_utf8(save))) {
            saves.insert(save);
        }
    }
    return saves;
}

// The colony's build queue as it stands in the save.
Items queue_of(const app::Session& session, std::uint16_t colony) {
    const auto& q = session.save->colonies[colony].queue;
    return {q.begin(), q.begin() + sim::kQueueSlots};
}

// A game in memory with colonies of empire 0 (a human) and no data: enough for what is forgotten and noted.
std::shared_ptr<save::SaveFile> small_game() {
    auto game = std::make_shared<save::SaveFile>();
    game->players.resize(2);
    game->players[0].raw[0x28] = 100;  // a human
    game->colonies.resize(6);
    game->planets.resize(8);
    for (std::uint16_t c = 0; c < 3; ++c) {
        game->colonies[c].owner = 0;
        game->colonies[c].planet = c;
    }
    return game;
}

}  // namespace

TEST_CASE("build lists: waiting items set again keep their place, so undo sees no change (#1919)",
          "[app][build-lists]") {
    app::Session s;
    app::set_waiting(s, 3, {5});
    app::set_waiting(s, 7, {6});
    const auto before = s.build_waits;
    app::set_waiting(s, 3, {5});
    CHECK(s.build_waits == before);
    app::set_waiting(s, 3, {});
    REQUIRE(s.build_waits.size() == 1);
    CHECK(s.build_waits.front().colony == 7);
}

TEST_CASE("build lists: a plan ends with its colony, also with the comfort off (#2073)", "[app][build-lists]") {
    app::Session session;
    session.comforts = ComfortFeatures{};
    session.comforts.build_lists = false;
    const auto before = small_game();
    session.save = before;
    const auto wait_at = [](std::uint16_t colony) {
        return BuildWait{.empire = 0, .colony = colony, .items = {kListHousing}};
    };
    session.build_waits = {wait_at(0), wait_at(1), wait_at(2), wait_at(5)};
    auto next = std::make_shared<save::SaveFile>(*before);
    next->colonies[0].owner = 1;   // conquered
    next->colonies[1].planet = 4;  // another colony in the same record
    session.save = next;
    app::forget_lost_waits(session, before.get());          // 5 holds no colony
    CHECK(session.build_waits == std::vector{wait_at(2)});  // held all the time: it keeps its plan

    next->colonies[0].owner = 0;  // taken back: nothing of the old plan comes back
    app::forget_lost_waits(session, nullptr);
    CHECK(session.build_waits == std::vector{wait_at(2)});
}

TEST_CASE("build lists: who is noted as a new colony (#2073)", "[app][build-lists]") {
    app::Session session;
    session.comforts = ComfortFeatures{};
    auto game = small_game();
    game->colonies[1].owner = 1;  // of the computer
    session.save = game;
    session.comforts.build_lists = false;
    app::note_joined_colonies(session, {0});
    CHECK(session.build_waits.empty());  // Classic, or switched off
    session.comforts.build_lists = true;
    app::note_joined_colonies(session, {0, 1, 5});
    REQUIRE(session.build_waits.size() == 1);
    CHECK(session.build_waits[0] == BuildWait{.empire = 0, .colony = 0, .items = {}, .new_colony = true});
    CHECK(app::build_wait_lines(session) == std::vector<std::string>{"0 0 new"});
    // A person at another computer has a switch of his own there.
    session.build_waits.clear();
    session.comforts.build_lists = false;
    session.far_people = {0};
    app::note_joined_colonies(session, {0});
    CHECK(session.build_waits.size() == 1);
}

TEST_CASE("build lists: on every colony of real games (needs MOO2_LBX_DIR)", "[app][build-lists][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases = content::environment_variable("OPENMOO2_TURN_WINDOW_CASES");
    if (dir.empty() || cases.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_TURN_WINDOW_CASES is not set");
    }
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded.has_value());
    const auto rules = std::make_shared<const content::GameRules>(std::move(*loaded));

    Items all;
    for (std::int16_t code = 1; code <= kListLastBuilding; ++code) {
        if (build_list_item(code)) {
            all.push_back(code);
        }
    }
    all.push_back(kListTradeGoods);

    int colonies = 0;
    int ordered = 0;
    for (const std::string& name : saves_of(cases)) {
        INFO(name);
        app::Options options;
        options.load = name;
        options.data_dir = dir;
        app::Session session;
        session.rules = rules;
        session.game_mode = save::SidecarMode::classic;
        session.comforts = ComfortFeatures{};
        if (!app::open_galaxy_map(options, session) || !session.save) {
            continue;
        }
        const auto viewer = session.viewer;
        const std::vector<save::Colony> before = session.save->colonies;
        const std::size_t journal = session.sidecar ? session.sidecar->journal.size() : 0;
        std::optional<std::uint16_t> one;
        for (std::uint16_t c = 0; c < before.size(); ++c) {
            const app::ListResult r = app::put_on_colony(session, c, all);
            const Items queue = queue_of(session, c);
            if (!before[c].used() || before[c].owner != viewer || before[c].raw[6] != 0) {
                CHECK(r.added + r.waiting == 0);
                CHECK(session.save->colonies[c].raw == before[c].raw);  // nothing of others changes
                continue;
            }
            ++colonies;
            ordered += r.added;
            one = c;
            // What was ordered is still there, and nothing that stands is built again.
            for (std::size_t i = 0; i < sim::kQueueSlots; ++i) {
                // Only the endless item the list's closing item took the place of may be gone (#460).
                const bool ended = before[c].queue[i] == kListTradeGoods || before[c].queue[i] == kListHousing;
                if (before[c].queue[i] != sim::kQueueEmpty && !(ended && r.replaced > 0)) {
                    CHECK(std::ranges::find(queue, before[c].queue[i]) != queue.end());
                }
            }
            const BuildWait* wait = app::waiting_at(session, c);
            CHECK((wait != nullptr ? static_cast<int>(wait->items.size()) : 0) == r.waiting);
            // Bringing it in at once changes nothing more, unless one item made another possible.
            const app::ListResult again = app::put_on_colony(session, c, wait != nullptr ? wait->items : Items{});
            CHECK(again.waiting <= r.waiting);
        }
        if (session.sidecar && ordered > 0) {
            CHECK(session.sidecar->journal.size() >= journal);
        }
        if (!one) {
            continue;
        }

        // An empty queue takes in what waits, in its order.
        const auto empty = [&] {
            std::array<std::int16_t, sim::kQueueSlots> none{};
            none.fill(sim::kQueueEmpty);
            return app::issue_command(session,
                                      {.player = viewer, .order = sim::SetBuildQueue{.colony = *one, .items = none}})
                .ok();
        };
        if (!empty()) {
            continue;  // bought this turn
        }
        app::forget_waiting(session, *one);
        CHECK(app::waiting_at(session, *one) == nullptr);
        {
            // Work on the planet that is done is neither ordered nor waits, also when it waited already (#2283).
            constexpr std::int16_t kSoil = 37;
            const auto worked = std::make_shared<save::SaveFile>(*session.save);
            worked->planets[worked->colonies[*one].planet].raw[16] |= 2;  // the turn state is made of the raw bytes
            const auto kept = std::exchange(session.save, worked);
            session.build_waits = {{.empire = static_cast<std::uint8_t>(viewer), .colony = *one, .items = {kSoil}}};
            app::bring_in_waiting(session);
            CHECK(app::waiting_at(session, *one) == nullptr);
            const app::ListResult done = app::put_on_colony(session, *one, {kSoil});
            CHECK(done.added + done.waiting == 0);
            session.save = kept;
        }
        session.build_waits = {{.empire = static_cast<std::uint8_t>(viewer), .colony = *one, .items = {kListHousing}},
                               {.empire = static_cast<std::uint8_t>(viewer + 1), .colony = *one, .items = {1}},
                               {.empire = static_cast<std::uint8_t>(viewer), .colony = 249, .items = {1}}};
        session.comforts.build_lists = false;
        app::bring_in_waiting(session);
        CHECK(session.build_waits.size() == 3);  // Classic: nothing happens
        CHECK(queue_of(session, *one)[0] == sim::kQueueEmpty);
        session.comforts.build_lists = true;
        app::bring_in_waiting(session);
        CHECK(queue_of(session, *one)[0] == kListHousing);
        REQUIRE(session.build_waits.size() == 1);  // the other human's stays, that of a lost colony goes
        CHECK(session.build_waits[0].empire == viewer + 1);

        // Put on by the player the list's housing replaces the trade goods; what only waited does not (#460).
        REQUIRE(empty());
        app::forget_waiting(session, *one);
        CHECK(app::put_on_colony(session, *one, {kListTradeGoods}).added == 1);
        const app::ListResult waited = app::put_on_colony(session, *one, {kListHousing}, false);
        CHECK(waited.replaced == 0);
        CHECK(queue_of(session, *one)[0] == kListTradeGoods);
        CHECK(app::put_on_colony(session, *one, {kListHousing}).replaced == 1);
        CHECK(queue_of(session, *one)[0] == kListHousing);

        // A new colony takes the list for its kind.
        REQUIRE(empty());
        const std::uint16_t planet = session.save->colonies[*one].planet;
        app::start_new_colony(session, planet);
        CHECK(queue_of(session, *one)[0] == sim::kQueueEmpty);  // no list, no orders
        session.build_lists = {{.name = "all", .start = BuildListStart::every, .items = {kListTradeGoods}}};
        app::start_new_colony(session, planet);
        CHECK(queue_of(session, *one)[0] == kListTradeGoods);

        // The lines of the save and back.
        const auto lines = app::build_wait_lines(session);
        const auto waits = session.build_waits;
        if (!session.sidecar) {
            session.sidecar.emplace();
        }
        session.sidecar->build_waits = lines;
        session.sidecar->build_waits.emplace_back("nonsense");
        app::restore_build_waits(session);
        CHECK(session.build_waits == waits);
    }
    CHECK(colonies > 0);
    CHECK(ordered > 0);
}

TEST_CASE("build lists: natives who join are a new colony for the list (needs MOO2_LBX_DIR, #2073)",
          "[app][build-lists][data]") {
    constexpr int kStarSpecial = 0x28, kPlanetSpecial = 0xF, kNatives = 7;
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases = content::environment_variable("OPENMOO2_TURN_WINDOW_CASES");
    if (dir.empty() || cases.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_TURN_WINDOW_CASES is not set");
    }
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded.has_value());
    const auto rules = std::make_shared<const content::GameRules>(std::move(*loaded));

    int joined = 0;
    for (const std::string& name : saves_of(cases)) {
        if (joined >= 3) {
            break;
        }
        INFO(name);
        app::Options options;
        options.load = name;
        options.data_dir = dir;
        app::Session session;
        session.rules = rules;
        session.game_mode = save::SidecarMode::modern;
        session.comforts = ComfortFeatures{};
        if (!app::open_galaxy_map(options, session) || !session.save ||
            session.save->header.raw[save::kGameModeOffset] != 0) {
            continue;
        }
        const auto viewer = static_cast<std::uint8_t>(session.viewer);
        // A star with a free planet where nobody else is: a warship of the viewer finds natives there.
        const auto ship = std::ranges::find_if(session.save->ships, [&](const save::Ship& s) {
            return s.used() && s.owner == viewer && s.mode == 0 && s.raw[0x11] == 0;
        });
        if (ship == session.save->ships.end()) {
            continue;
        }
        const std::size_t star = ship->star_or_trip;
        std::optional<std::uint16_t> planet;
        for (const std::uint16_t p : session.save->stars[star].orbit) {
            if (p < session.save->planets.size() && session.save->planets[p].colony == 0xFFFF) {
                planet = p;
                break;
            }
        }
        if (!planet) {
            continue;
        }
        auto next = std::make_shared<save::SaveFile>(*session.save);
        auto state = save::to_turn_state(*next, name);
        REQUIRE(state.has_value());
        for (const std::uint16_t p : next->stars[star].orbit) {
            if (p < next->planets.size() && state->planets.u8(p, kPlanetSpecial) == kNatives) {
                state->planets.w8(p, kPlanetSpecial, 0);
            }
        }
        state->planets.w8(*planet, kPlanetSpecial, kNatives);
        state->planets.w8(*planet, 4, 3);  // a world to live on
        state->stars.w8(static_cast<int>(star), kStarSpecial, kNatives);
        REQUIRE_FALSE(save::apply_turn_state(*next, *state, name));
        session.save = next;
        session.build_lists = {{.name = "all", .start = BuildListStart::every, .items = {kListHousing}}};
        if (!app::end_turn(session).empty()) {
            continue;
        }
        const std::uint16_t colony = session.save->planets[*planet].colony;
        if (colony >= session.save->colonies.size() || session.save->colonies[colony].owner != viewer) {
            continue;  // another empire came first, or the ship did not stay
        }
        ++joined;
        CHECK(queue_of(session, colony)[0] == kListHousing);
        CHECK(app::waiting_at(session, colony) == nullptr);
        const auto orders = std::ranges::count_if(session.journal, [&](const std::string& line) {
            return line.find(std::format(" {} ", colony)) != std::string::npos;
        });
        CHECK(orders >= 1);  // the order is in the journal
    }
    CHECK(joined > 0);
}

TEST_CASE("build lists: switched off at his turn a new colony's note is dropped (#2085)", "[app][build-lists]") {
    app::Session session;
    session.comforts = ComfortFeatures{};
    session.comforts.build_lists = false;
    session.save = small_game();
    const BuildWait items{.empire = 0, .colony = 1, .items = {kListHousing}};
    const BuildWait others{.empire = 1, .colony = 2, .items = {}, .new_colony = true};
    session.build_waits = {{.empire = 0, .colony = 0, .items = {}, .new_colony = true}, items, others};
    app::bring_in_waiting(session);
    CHECK(session.build_waits == std::vector{items, others});  // what waited waits on, another human's note stays
}
