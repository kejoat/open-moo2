// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A build list used over the open build screen, in the real windows: what was clicked before counts as with OK, with
// its question about endless orders (#1711), and refused edits are told (#1712). Data-gated: MOO2_LBX_DIR.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../new_game_input.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/build_lists.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/ui/build_screen.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;

namespace {

constexpr std::int16_t kTradeGoods = -2;

// A new game whose first human builds trade goods at home, with the build screen open.
struct Building {
    app::Session session{};
    std::uint16_t home = 0;
    ui::ScreenStack stack{};

    Building(const std::string& data, bool drop_endless) {
        auto built = save::build_new_game_save(test::make_input(5, 1, 1, 0x13572468), "test");
        REQUIRE(built.has_value());
        const auto own =
            std::ranges::find_if(built->colonies, [](const save::Colony& c) { return c.used() && c.owner == 0; });
        REQUIRE(own != built->colonies.end());
        home = static_cast<std::uint16_t>(own - built->colonies.begin());
        constexpr std::size_t kTechnologies = 0x117;
        for (const auto technology : test::rules().ai.building_tech) {
            if (technology > 0) {
                built->players[0].raw[kTechnologies + static_cast<std::size_t>(technology)] = 3;  // known
            }
        }
        session.rules = std::make_shared<const content::GameRules>(test::rules());
        session.save = std::make_shared<const save::SaveFile>(std::move(*built));
        session.save_name = "test";
        session.game_mode = save::SidecarMode::modern;
        session.program_mode = save::SidecarMode::modern;
        session.comforts = ComfortFeatures{};
        session.options.drop_endless_items = drop_endless;
        session.files = std::make_unique<content::DataFiles>(content::from_utf8(data));
        app::open_assets(session);
        REQUIRE(app::issue_command(session, {.player = 0,
                                             .order = sim::SetBuildQueue{.colony = home,
                                                                         .items = {kTradeGoods, -1, -1, -1, -1, -1, -1},
                                                                         .autobuild = false}})
                    .ok());
        auto screen = app::open_build_screen(session, home);
        INFO((screen ? std::string{} : screen.error()));
        REQUIRE(screen.has_value());
        stack.set_fade_speed(0);
        stack.push(std::move(*screen));
        wait();
    }
    void wait() {
        for (int n = 0; n < 30; ++n) {
            stack.tick();
        }
    }
    void send(ui::InputEvent::Type type, render::Point at) {
        ui::InputEvent e;
        e.type = type;
        e.pos = at;
        e.button = ui::MouseButton::left;
        stack.handle(e);
    }
    void press(ui::Key key) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::key_down;
        e.key = key;
        stack.handle(e);
        wait();
    }
    [[nodiscard]] ui::BuildScreen& screen() {
        INFO("on top: " << stack.top()->name());
        auto* top = dynamic_cast<ui::BuildScreen*>(stack.top());
        REQUIRE(top != nullptr);
        return *top;
    }
    // Clicks a building in its list.
    void choose(std::int16_t building) {
        for (std::int32_t y = 4; y < 476; y += 4) {
            for (const std::int32_t x : {60, 100}) {
                send(ui::InputEvent::Type::mouse_move, {x, y});
                if (screen().state().hover_code == building) {
                    send(ui::InputEvent::Type::mouse_down, {x, y});
                    send(ui::InputEvent::Type::mouse_up, {x, y});
                    wait();
                    REQUIRE(screen().editor().in_queue(building));
                    return;
                }
            }
        }
        const bool found = false;
        INFO("building " << building << " is not in the list");
        REQUIRE(found);
    }
    // Q and USE.
    void use(std::vector<std::int16_t> items) {
        session.build_lists = {BuildList{.name = "Start", .start = BuildListStart::none, .items = std::move(items)}};
        stack.request(app::open_build_lists(session, *stack.top(), [](const std::string&, const std::string&) {}));
        wait();
        REQUIRE(stack.top()->name() == "build-lists");
        press(ui::Key::down);
        press(ui::Key::enter);
    }
    [[nodiscard]] std::vector<std::int16_t> queue() const {
        std::vector<std::int16_t> out;
        for (std::size_t k = 0; k < sim::kQueueSlots; ++k) {
            if (const std::int16_t q = session.save->colonies[home].queue[k]; q != -1) {
                out.push_back(q);
            }
        }
        return out;
    }
};

std::string data_folder() {
    std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    return data;
}

}  // namespace

TEST_CASE(
    "build lists: what was clicked before USE does not end behind trade goods unasked (#1711, needs MOO2_LBX_DIR)",
    "[app][build-lists][data]") {
    const std::string data = data_folder();
    enum class Way : std::uint8_t { setting, yes, no };
    for (const Way way : {Way::setting, Way::yes, Way::no}) {
        INFO("way " << static_cast<int>(way));
        Building game(data, way == Way::setting);
        const std::vector<std::int16_t> ids = game.screen().view().building_ids;
        REQUIRE(ids.size() >= 2);
        const std::int16_t clicked = ids[0];
        const std::int16_t listed = ids[1];
        game.choose(clicked);
        game.use({listed});
        const auto* question = dynamic_cast<const ui::ConfirmBoxScreen*>(game.stack.top());
        CHECK((question != nullptr) == (way != Way::setting));
        if (question != nullptr) {
            CHECK(game.queue() == std::vector<std::int16_t>{kTradeGoods});  // nothing is ordered before the answer
            game.press(way == Way::yes ? ui::Key::enter : ui::Key::escape);
        }
        CHECK(game.queue() == (way == Way::no ? std::vector<std::int16_t>{listed, kTradeGoods, clicked}
                                              : std::vector<std::int16_t>{clicked, listed}));
        // The build screen is open again and shows it.
        CHECK(game.screen().editor().in_queue(listed));
        CHECK(game.screen().editor().in_queue(clicked));
    }
}

TEST_CASE("build lists: refused edits get the message of OK and the list is not put on (#1712, needs MOO2_LBX_DIR)",
          "[app][build-lists][data]") {
    Building game(data_folder(), true);
    const std::vector<std::int16_t> ids = game.screen().view().building_ids;
    REQUIRE(ids.size() >= 2);
    game.choose(ids[0]);
    // The rules refuse the building now: it stands already.
    auto changed = std::make_shared<save::SaveFile>(*game.session.save);
    changed->colonies[game.home].raw[save::kColonyBuildingOffset + static_cast<std::size_t>(ids[0])] = 1;
    game.session.save = changed;
    game.use({ids[1]});
    const auto* told = dynamic_cast<const ui::NoticeBoxScreen*>(game.stack.top());
    INFO("on top: " << game.stack.top()->name());
    REQUIRE(told != nullptr);
    CHECK(game.queue() == std::vector<std::int16_t>{kTradeGoods});
    game.press(ui::Key::enter);
    CHECK(game.screen().editor().in_queue(ids[0]));  // the edits are still there
}
