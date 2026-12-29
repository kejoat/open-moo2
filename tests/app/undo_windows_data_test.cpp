// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Taking back the orders given in the windows after a turn (#1229), on real games (MOO2_LBX_DIR and
// OPENMOO2_SCOUT_SAVES): the build list of a colony without a project and the choice after a finished research field
// come back on the map, the marks of the windows stay, and the recording plays to the same game. The question about
// conquered people is asked again (#2255).
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/replay_player.hpp"
#include "openmoo2/app/running_rules.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/player_marks.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

// One game with its screens, as the main loop runs them.
struct Player {
    app::Options options{};
    app::Session session{};
    ui::ScreenStack stack{};
    int builds = 0;           // orders to colonies without a project
    std::uint16_t built = 0;  // the last of them
    int choices = 0;          // of a research field, in the windows
    bool heard = false;       // another empire spoke: that ends the chain

    bool open(const std::string& dir, const fs::path& save, const std::shared_ptr<const content::GameRules>& rules) {
        options.load = content::to_utf8(save);
        options.data_dir = dir;
        session.rules = rules;
        session.program_mode = save::SidecarMode::modern;
        session.comforts = ComfortFeatures{};
        stack.set_fade_speed(0);
        return app::open_galaxy_map(options, session).has_value() && session.game_mode == save::SidecarMode::modern;
    }
    ui::GalaxyMapScreen* map() { return dynamic_cast<ui::GalaxyMapScreen*>(stack.top()); }
    bool order(const sim::SetBuildQueue& list) {
        const bool ok = app::issue_command(session, {.player = session.viewer, .order = list}).ok();
        session.undo.observe(session);
        return ok;
    }
    // The first colony that takes an empty build list, so it asks after the turn.
    bool empty_a_list() {
        for (std::size_t c = 0; c < session.save->colonies.size(); ++c) {
            if (session.save->colonies[c].owner == session.viewer &&
                order(sim::SetBuildQueue{.colony = static_cast<std::uint16_t>(c)})) {
                return true;
            }
        }
        return false;
    }
    // So many points that the field in research is finished in this turn.
    void finish_field() {
        auto next = std::make_shared<save::SaveFile>(*session.save);
        next->players[session.viewer].research_accumulated = 1'000'000;
        session.save = std::move(next);
    }
    // The people of the first own colony are conquered; its screen has not been open since. The government is one that
    // may kill them, or nobody is asked.
    std::optional<std::uint16_t> conquer() {
        constexpr std::size_t kGovernment = 0x89F, kFate = 0x12F, kConqueredByte = 0x0C + 1,
                              kReports = save::kReportsDoneOffset;
        auto next = std::make_shared<save::SaveFile>(*session.save);
        for (std::size_t c = 0; c < next->colonies.size(); ++c) {
            save::Colony& colony = next->colonies[c];
            if (colony.owner == session.viewer && colony.raw[save::kColonyOutpostOffset] == 0) {
                next->players[session.viewer].raw[kGovernment] = 2;
                colony.raw[kFate] = 4;
                colony.raw[kConqueredByte] |= 4;
                colony.pop_job[0] |= 0x400;  // the same mark in the field the rules read
                next->tail.at(kReports - save::kTailOffset) &= static_cast<std::uint8_t>(~(1U << session.viewer));
                session.save = std::move(next);
                return static_cast<std::uint16_t>(c);
            }
        }
        return std::nullopt;
    }
    // Ends the turn and opens the new map with what waits.
    bool turn(bool conquered = false) {
        if (!app::end_turn(session).empty() || session.game_end) {
            return false;
        }
        if (conquered && !conquer()) {
            return false;
        }
        auto next = app::build_galaxy_map(session, "test");
        REQUIRE(next.has_value());
        app::arm_research_prompt(session, **next);
        stack.push(std::move(*next));
        session.undo.observe(session);
        return true;
    }
    // Opens the screen of a colony from the map and leaves it.
    void look_at(std::uint16_t colony) {
        auto screen = app::open_colony_screen(session, colony);
        REQUIRE(screen.has_value());
        stack.push(std::move(*screen));
        for (int n = 0; n < 100 && map() == nullptr; ++n) {
            ui::InputEvent leave;
            leave.type = ui::InputEvent::Type::key_down;
            leave.key = ui::Key::escape;
            stack.tick();
            stack.handle(leave);
            session.undo.observe(session);
        }
        REQUIRE(map() != nullptr);
    }
    // How often the journal says what becomes of conquered people.
    [[nodiscard]] std::ptrdiff_t fates() const {
        return std::ranges::count_if(
            session.journal, [](const std::string& line) { return line.find(" conquered ") != std::string::npos; });
    }
    [[nodiscard]] std::ptrdiff_t fields_chosen() const {
        return std::ranges::count_if(
            session.journal, [](const std::string& line) { return line.find(" research ") != std::string::npos; });
    }
    // Clicks the windows away until the map is free. `build`: the colony without a project gets something to build.
    bool windows(bool build) {
        int quiet = 0;
        int tried = 0;  // clicks on the choice of a field
        const auto before = fields_chosen();
        for (int n = 0; n < 20'000; ++n) {
            stack.tick();
            session.undo.observe(session);
            if (map() != nullptr && !map()->has_start_prompt()) {
                choices += static_cast<int>(fields_chosen() - before);
                return true;
            }
            if (map() != nullptr || ++quiet < 6) {
                continue;
            }
            quiet = 0;
            const std::string name{stack.top()->name()};
            heard = heard || name == "audience";
            if (build && name == "colony" && session.idle_colony_shown) {
                sim::SetBuildQueue list{.colony = *session.idle_colony_shown};
                list.items[0] = sim::kQueueHousing;
                builds += order(list) ? 1 : 0;
                built = list.colony;
                build = false;
            }
            ui::InputEvent leave;
            leave.type = ui::InputEvent::Type::key_down;
            leave.key = ui::Key::escape;
            stack.handle(leave);
            ui::InputEvent click;
            click.pos = {320, 240};
            if (name == "research-advisor") {  // somewhere on it is a line; both games click alike
                click.pos = {100 + tried * 37 % 440, 60 + tried * 53 % 360};
                ++tried;
            }
            for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
                if (map() == nullptr) {
                    click.type = type;
                    stack.handle(click);
                }
            }
            session.undo.observe(session);
        }
        return false;
    }
};

// The recording of the game plays to the game itself.
void check_recording(const app::Session& s) {
    auto player = app::ReplayPlayer::open(s);
    REQUIRE(player.has_value());
    while ((*player)->step()) {
    }
    CHECK((*player)->problem().empty());
    CHECK((*player)->at_end());
    CHECK(app::replay_image(*(*player)->session().save) == app::replay_image(*s.save));
}

}  // namespace

TEST_CASE("undo: orders in the windows after a turn come back on the map (#1229, needs MOO2_LBX_DIR)",
          "[app][undo][replay][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string folder = content::environment_variable("OPENMOO2_SCOUT_SAVES");
    if (dir.empty() || folder.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_SCOUT_SAVES is not set");
    }
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded.has_value());
    const auto rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    std::vector<fs::path> saves;
    for (const auto& entry : fs::directory_iterator(content::from_utf8(folder))) {
        if (entry.path().extension() == ".GAM") {
            saves.push_back(entry.path());
        }
    }
    std::ranges::sort(saves);
    int lists = 0;
    int fields = 0;
    for (const fs::path& path : saves) {
        if (lists >= 4 && fields >= 3) {
            break;
        }
        INFO(content::to_utf8(path));
        // The same turn twice: once the colony gets something to build, once its screen is only left.
        Player given;
        Player left;
        if (!given.open(dir, path, rules) || !left.open(dir, path, rules)) {
            continue;
        }
        given.finish_field();
        left.finish_field();
        if (!given.empty_a_list() || !left.empty_a_list() || !given.turn() || !left.turn() || !given.windows(true) ||
            !left.windows(false) || given.heard || given.builds == 0) {
            continue;
        }
        app::Session& s = given.session;
        if (s.undo.size() == 0) {
            continue;  // an offer was answered or something was drawn
        }
        given.look_at(given.built);  // once more, later in the turn (#2268)
        left.look_at(given.built);
        CHECK(s.undo.take_back(s) == app::UndoWhat::build_list);
        CHECK(app::replay_image(*s.save) == app::replay_image(*left.session.save));
        CHECK(s.journal == left.session.journal);
        CHECK_FALSE(s.undo.research_back());
        CHECK_FALSE(app::rules_fixed_now(s, true).has_value());  // the reports of the turn stay read
        check_recording(s);
        ++lists;
        if (given.choices == 0 || s.undo.size() == 0) {
            continue;
        }
        // The choice of the field goes back, too; TURN then asks for it before it ends the turn.
        const auto chosen = given.fields_chosen();
        CHECK(s.undo.take_back(s) == app::UndoWhat::research);
        CHECK(given.fields_chosen() == chosen - 1);
        CHECK(s.undo.research_back());
        // Nothing is open on the map, so the rules say what they wait for (#1094).
        const auto fixed = app::rules_fixed_now(s, true);
        REQUIRE(fixed.has_value());
        CHECK(fixed->en.find("choose your research again") != std::string_view::npos);
        check_recording(s);
        REQUIRE(given.map() != nullptr);
        const auto date = s.save->header.stardate_x10;
        CHECK(given.map()->press_turn().kind == ui::Transition::Kind::stay);
        CHECK(given.map()->has_start_prompt());
        REQUIRE(given.windows(false));
        CHECK(given.fields_chosen() == chosen);
        CHECK(s.save->header.stardate_x10 == date);
        // Chosen again the turn ends as ever, and the chain with it.
        REQUIRE(app::end_turn(s).empty());
        CHECK_FALSE(s.undo.research_back());
        check_recording(s);
        ++fields;
    }
    WARN("build lists taken back " << lists << ", research choices " << fields);
    CHECK(lists > 0);
    CHECK(fields > 0);
}

TEST_CASE("undo: the question about conquered people comes back with TURN (#2255, needs MOO2_LBX_DIR)",
          "[app][undo][replay][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string folder = content::environment_variable("OPENMOO2_SCOUT_SAVES");
    if (dir.empty() || folder.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_SCOUT_SAVES is not set");
    }
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded.has_value());
    const auto rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    int games = 0;
    for (const auto& entry : fs::directory_iterator(content::from_utf8(folder))) {
        if (entry.path().extension() != ".GAM" || games >= 3) {
            continue;
        }
        INFO(content::to_utf8(entry.path()));
        Player p;
        if (!p.open(dir, entry.path(), rules) || !p.turn(true)) {
            continue;
        }
        const bool through = p.windows(false);
        if (!through || p.fates() != 1 || p.session.undo.size() == 0) {
            UNSCOPED_INFO("not asked: windows through " << through << ", on " << p.stack.top()->name() << ", fates "
                                                        << p.fates() << ", steps " << p.session.undo.size());
            continue;
        }
        app::Session& s = p.session;
        while (s.undo.size() > 0 && p.fates() > 0) {
            REQUIRE(s.undo.take_back(s).has_value());
        }
        REQUIRE(p.fates() == 0);
        ++games;
        const auto fixed = app::rules_fixed_now(s, true);
        REQUIRE(fixed.has_value());
        CHECK(fixed->en.find("conquered people again") != std::string_view::npos);
        REQUIRE(p.map() != nullptr);
        const auto date = s.save->header.stardate_x10;
        CHECK(p.map()->press_turn().kind == ui::Transition::Kind::stay);
        REQUIRE(p.map()->has_start_prompt());
        REQUIRE(p.windows(false));
        CHECK(p.fates() == 1);
        CHECK(s.save->header.stardate_x10 == date);
        CHECK_FALSE(app::rules_fixed_now(s, true).has_value());
        check_recording(s);
        REQUIRE(app::end_turn(s).empty());
        check_recording(s);
    }
    WARN("answers taken back " << games);
    CHECK(games > 0);
}
