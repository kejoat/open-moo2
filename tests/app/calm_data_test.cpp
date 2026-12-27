// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// "Calm pictures" holds what its text promises (#1596, #1597, docs/design/accessibility.md): every screen is opened
// with the player's data (the owner's PC only: MOO2_LBX_DIR names the data folder, MOO2_SAVE_DIR the folder of the
// recorded saves), the pointer goes over all of it, and the pictures of a second are compared. Only what the table
// names may move: the pictures that are alive, such as planets that turn.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../test_tmp.hpp"
#include "battle_play.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/surface.hpp"

using namespace openmoo2;
using namespace openmoo2::test;
namespace fs = std::filesystem;

namespace {

// The switches for one test; all off again afterwards.
struct Calm {
    explicit Calm(bool on) { ui::set_access_look({.calm = on}); }
    Calm(const Calm&) = delete;
    Calm& operator=(const Calm&) = delete;
    Calm(Calm&&) = delete;
    Calm& operator=(Calm&&) = delete;
    ~Calm() { ui::set_access_look({}); }
};

using Opener = std::function<Expected<std::unique_ptr<ui::Screen>, std::string>(app::Session&)>;

// A screen, the way to it from the map and where its picture is alive.
struct Shown {
    std::string name;
    std::vector<render::Point> way{};  // clicks
    std::vector<render::Rect> alive{};
    Opener open{};  // instead of clicks
};

std::vector<Shown> screens() {
    constexpr render::Rect kSystem{303, 16, 325, 183};  // the leaders screen's star system: its planets turn
    constexpr render::Rect kHole{400, 279, 36, 38};     // a black hole of the map: it turns
    return {
        {.name = "galaxy-map", .alive = {kHole}},
        {.name = "colonies-list", .way = {{46, 452}}},
        {.name = "planets-list", .way = {{114, 452}}},
        {.name = "fleets", .way = {{196, 452}}},
        {.name = "leaders", .way = {{356, 452}}, .alive = {kSystem}},
        {.name = "leaders", .way = {{356, 452}, {226, 23}}},
        {.name = "races", .way = {{420, 452}}},
        {.name = "info", .way = {{496, 452}}},
        {.name = "info", .way = {{496, 452}, {100, 62}}},
        {.name = "info", .way = {{496, 452}, {100, 88}}},
        {.name = "info", .way = {{496, 452}, {100, 114}}},
        {.name = "info", .way = {{496, 452}, {100, 140}}},
        {.name = "colony", .way = {{46, 452}, {56, 50}}},
        {.name = "build", .way = {{46, 452}, {56, 50}, {549, 134}}},
        {.name = "fleet-panel", .way = {{374, 38}}, .alive = {kHole}},
        {.name = "report", .open = [](app::Session& s) { return app::open_report_screen(s, s.viewer == 1 ? 0 : 1); }},
        {.name = "ship-design", .open = [](app::Session& s) { return app::open_ship_design_screen(s); }},
        {.name = "hall-of-fame", .open = [](app::Session& s) { return app::open_hall_of_fame(s); }},
    };
}

// The recorded game with that screen open; skips without the data.
std::unique_ptr<Game> game_at(const Shown& screen, const fs::path& folder) {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string saves = content::environment_variable("MOO2_SAVE_DIR");
    if (data.empty() || saves.empty()) {
        SKIP("MOO2_LBX_DIR or MOO2_SAVE_DIR is not set");
    }
    const fs::path save = content::from_utf8(saves) / "SAVE_011.GAM";
    if (!fs::exists(save)) {
        SKIP("the recorded save is not there");
    }
    static const auto rules = [] {
        auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(loaded);
        return std::make_shared<const content::GameRules>(std::move(*loaded));
    }();
    fs::create_directories(folder);
    auto g = open(save, data, save::SidecarMode::modern, rules, folder);
    g->session.hall_file = folder / "hall.txt";
    for (int n = 0; n < 20 && g->shown() != "galaxy-map"; ++n) {
        g->key(ui::Key::escape);  // the choice of the rules over a save of the original
        g->run(30);
    }
    g->run(60);
    // The lines of the courses run on with calm pictures: held here, so that only what blinks is found.
    auto* const map = dynamic_cast<ui::GalaxyMapScreen*>(g->stack.top());
    REQUIRE(map != nullptr);
    map->hold_counters({.lines = std::uint8_t{0}});
    for (const render::Point at : screen.way) {
        g->click(at);
        g->run(90);
    }
    if (screen.open) {
        auto opened = screen.open(g->session);
        INFO((opened ? std::string{} : opened.error()));
        REQUIRE(opened);
        g->stack.push(std::move(*opened));
        g->run(30);
    }
    REQUIRE(g->shown() == screen.name);
    return g;
}

// The picture as the player sees it.
std::vector<formats::Vga6> picture(Game& g) {
    ui::Surface surface;
    g.stack.draw(surface);
    std::vector<formats::Vga6> out;
    out.reserve(surface.pixels().pixels().size());
    for (const std::uint8_t p : surface.pixels().pixels()) {
        out.push_back(surface.palette()[p]);
    }
    return out;
}

// The first pixel outside the living places that changes within a second.
std::optional<render::Point> moving_pixel(Game& g, const std::vector<render::Rect>& alive) {
    const auto first = picture(g);
    for (const int ticks : {7, 9, 13, 14, 17}) {
        g.run(ticks);
        const auto now = picture(g);
        for (std::size_t i = 0; i < std::min(first.size(), now.size()); ++i) {
            const render::Point at{static_cast<std::int32_t>(i % 640), static_cast<std::int32_t>(i / 640)};
            const auto& a = first[i];
            const auto& b = now[i];
            if ((a.r != b.r || a.g != b.g || a.b != b.b) &&
                std::ranges::none_of(alive, [at](const render::Rect& r) { return r.contains(at); })) {
                return at;
            }
        }
    }
    return std::nullopt;
}

// Goes over the screen with the pointer and counts the places where something moves.
int moving_places(Game& g, const std::vector<render::Rect>& alive, std::string& where) {
    int out = 0;
    for (std::int32_t y = 20; y < 480; y += 42) {
        for (std::int32_t x = 20; x < 640; x += 60) {
            ui::InputEvent e;
            e.type = ui::InputEvent::Type::mouse_move;
            e.pos = {x, y};
            g.stack.handle(e);
            g.run(2);
            if (const auto at = moving_pixel(g, alive)) {
                ++out;
                if (out <= 8) {
                    where += " pointer " + std::to_string(x) + "," + std::to_string(y) + ": " + std::to_string(at->x) +
                             "," + std::to_string(at->y) + ";";
                }
            }
        }
    }
    return out;
}

}  // namespace

TEST_CASE("calm pictures: nothing blinks or pulses on any screen of a game", "[app][access][data]") {
    const fs::path folder = unique_root("openmoo2-calm");
    for (const Shown& screen : screens()) {
        const Calm calm(true);
        auto g = game_at(screen, folder);
        std::string where;
        const int moving = moving_places(*g, screen.alive, where);
        INFO(screen.name << ", clicks " << screen.way.size() << ":" << where);
        CHECK(moving == 0);
    }
    fs::remove_all(folder);
}

TEST_CASE("calm pictures: without the switch the same look finds what blinks", "[app][access][data]") {
    const fs::path folder = unique_root("openmoo2-calm-off");
    for (const Shown& screen : screens()) {
        if (screen.name != "planets-list" && screen.name != "fleets" && screen.name != "colony" &&
            screen.name != "fleet-panel") {
            continue;
        }
        const Calm calm(false);
        auto g = game_at(screen, folder);
        std::string where;
        INFO(screen.name);
        CHECK(moving_places(*g, screen.alive, where) > 0);
    }
    fs::remove_all(folder);
}
