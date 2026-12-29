// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The build lists at work (#295) with the player's own data and saves (the owner's PC only): a list on every colony of
// the player, what waits and comes in later, new colonies, the switch, the save. Runs when MOO2_LBX_DIR names the data
// folder and OPENMOO2_TURN_WINDOW_CASES the case file of turn_windows_data_test.cpp.
#include "openmoo2/app/build_lists.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <utility>

#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/save.hpp"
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
