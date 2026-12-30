// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The help areas of the screens (docs/re/help-areas.md): every table lies on its screen, the stack opens a box before
// the screen gets the right click, also on wide canvases. The last case needs the player's own data (MOO2_LBX_DIR).
#include "openmoo2/ui/help_areas.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/ui/design_boxes.hpp"
#include "openmoo2/ui/fleet_panel.hpp"
#include "openmoo2/ui/game_menu.hpp"
#include "openmoo2/ui/help_window.hpp"
#include "openmoo2/ui/info_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;

namespace {

using Named = std::pair<std::string, ui::ScreenHelp>;

// Every help table of the program, with its screen's name.
std::vector<Named> all_tables() {
    namespace help = ui::help;
    std::vector<Named> out{{"main menu", help::main_menu()},
                           {"race select", help::race_select()},
                           {"custom race", help::custom_race()},
                           {"galaxy map", help::galaxy_map()},
                           {"colony", help::colony()},
                           {"colonists sent", help::colony_send()},
                           {"colonies", help::colonies()},
                           {"build", help::build()},
                           {"refit", help::refit()},
                           {"planets", help::planets()},
                           {"races", help::races()},
                           {"research", help::research()},
                           {"research advisor", help::research_advisor()},
                           {"ground combat", help::ground_combat()}};
    for (int level = 0; level < 3; ++level) {
        out.emplace_back("new game", help::new_game(level));
    }
    for (const auto page :
         {ui::GameMenuPage::main, ui::GameMenuPage::settings, ui::GameMenuPage::load, ui::GameMenuPage::save}) {
        out.emplace_back("game menu", help::game_menu(page, false));
    }
    for (const std::size_t ships : {0U, 1U, 19U, 20U}) {
        out.emplace_back("fleets", help::fleets(ships));
    }
    const std::array<int, 4> skills{0, 1, 2, 3};
    for (const std::size_t ships : {0U, 1U, 14U, 15U}) {
        out.emplace_back("ship officers", help::leaders(true, skills, ships));
    }
    out.emplace_back("colony leaders", help::leaders(false, skills, 0));
    out.emplace_back("ship design", help::ship_design(0, 0));
    out.emplace_back("ship design", help::ship_design(8, 8));
    const ui::DesignPartBox computers{.computer = true, .options = std::vector<sim::DesignPartOption>(6)};
    out.emplace_back("ship design, computers", computers.help());
    out.emplace_back("ship design, shields", ui::DesignPartBox{}.help());
    out.emplace_back("ship design, specials", ui::DesignSpecialBox{}.help());
    ui::DesignWeaponBox weapons;
    out.emplace_back("ship design, weapons", weapons.help());
    weapons.rows.resize(10);
    out.emplace_back("ship design, all weapons", weapons.help());
    std::array<std::int8_t, 31> picks{};
    std::fill(picks.begin(), picks.begin() + 12, std::int8_t{1});  // no race has many more
    picks[15] = -1;
    const std::array<help::StatisticsHelp, 1> shown{{{{226, 86}, picks}}};
    for (const auto page :
         {ui::InfoPage::history, ui::InfoPage::technology, ui::InfoPage::summary, ui::InfoPage::reference}) {
        ui::InfoState state;
        state.page = page;
        out.emplace_back("information", help::information(state, {}));
    }
    ui::InfoState races;
    races.page = ui::InfoPage::races;
    out.emplace_back("statistics", help::information(races, shown));
    const std::array<std::int16_t, 10> demands{588, 589, 590, 591, 592, 593, 594, 595, 596, 613};
    out.emplace_back("audience", help::audience(demands, 139, 21, 17));
    const std::array<std::int16_t, 8> lines{104, 78, 100, -1, 1, 20, 23, 25};
    out.emplace_back("battle", help::battle(lines, false));
    out.emplace_back("battle", help::battle(lines, true));
    for (const std::int16_t record : {help::kTurnSummary, help::kRaceReport, help::kPlayerAttacked, help::kNewColony,
                                      help::kPlanetChoice, help::kNamePrompt, help::kBannerChoice, help::kAudience}) {
        out.emplace_back("whole screen", help::whole_screen(record));
    }
    sim::FleetPanelView view;
    view.ships.resize(4);
    view.outpost = view.colonize = view.engage = view.transport = view.attack = true;
    out.emplace_back("fleet panel", help::fleet_panel(ui::fleet_panel_layout(view, {100, 100}), {640, 480}, {0, 0}));
    return out;
}

// A screen with one help area that says which events reach it.
class Plate final : public ui::Screen {
public:
    explicit Plate(int& clicks) : clicks_(&clicks) {}
    [[nodiscard]] std::string_view name() const noexcept override { return "plate"; }
    [[nodiscard]] ui::ScreenHelp help() const override { return {{{7, 10, 10, 20, 20}}, ui::HelpLook::colony}; }
    ui::Transition handle(const ui::InputEvent&) override {
        ++*clicks_;
        return ui::Transition::stay();
    }
    void draw(ui::Surface&) override {}

private:
    int* clicks_;
};

// Input events for the screen under test.
ui::InputEvent press(render::Point at, ui::MouseButton button) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.pos = at;
    e.button = button;
    return e;
}

}  // namespace

TEST_CASE("help areas: every area lies on the 640x480 screen", "[ui][help]") {
    for (const auto& [name, help] : all_tables()) {
        INFO(name);
        CHECK_FALSE(help.areas.empty());
        for (const ui::HelpArea& a : help.areas) {
            INFO("record " << a.record << " at " << a.x1 << "," << a.y1 << " " << a.x2 << "," << a.y2);
            CHECK(a.x1 >= 0);
            CHECK(a.y1 >= 0);
            CHECK(a.x1 <= a.x2);
            CHECK(a.y1 <= a.y2);
            CHECK(a.x2 <= 639);
            CHECK(a.y2 <= 479);
        }
    }
}

TEST_CASE("help areas: the first area with the point wins and unused ones are passed over", "[ui][help]") {
    const ui::ScreenHelp help{{{-1, 0, 0, 50, 50}, {3, 0, 0, 10, 10}, {4, 0, 0, 50, 50}}};
    CHECK(help.record_at({10, 10}) == 3U);
    CHECK(help.record_at({11, 10}) == 4U);
    CHECK_FALSE(help.record_at({51, 10}));
}

TEST_CASE("help areas: the lists of the ship design answer below their lines", "[ui][help]") {
    CHECK(ui::help::ship_design(0, 0).record_at({300, 160}) == 383U);
    const ui::ScreenHelp help = ui::help::ship_design(1, 1);
    CHECK_FALSE(help.record_at({300, 175}));  // the weapon's line
    CHECK(help.record_at({300, 200}) == 383U);
    CHECK_FALSE(help.record_at({300, 325}));
    CHECK(help.record_at({300, 400}) == 385U);
}

TEST_CASE("help areas: the plates of the map move with the canvas", "[ui][help]") {
    for (std::int32_t width = 640; width <= 1280; width += 2) {
        INFO("canvas " << width);
        const ui::ScreenHelp help = ui::help::galaxy_map({width, 480});
        for (const ui::HelpArea& a : help.areas) {
            CHECK(a.x1 >= 0);
            CHECK(a.x2 < width);
        }
        CHECK(help.record_at({width - 60, 80}) == 286U);  // the first plate of the right panel
        // A box whose frame is centred sees the same plates from its own corner.
        const std::int32_t frame = (width - 640) / 2;
        CHECK(ui::help::map_popup({width, 480}, {frame, 0}).record_at({width - 60 - frame, 80}) == 286U);
    }
}

TEST_CASE("help areas: a right click on an area opens the box and does not reach the screen", "[ui][help]") {
    int clicks = 0;
    std::size_t opened = 0;
    ui::HelpLook look = ui::HelpLook::plain;
    int other = 0;
    ui::ScreenStack stack;
    stack.push(std::make_unique<Plate>(clicks));
    stack.handle(press({15, 15}, ui::MouseButton::right));
    CHECK(clicks == 1);  // no help boxes: the screen's own meaning
    stack.set_help_opener([&](std::size_t record, ui::HelpLook l) -> std::unique_ptr<ui::Screen> {
        opened = record;
        look = l;
        return std::make_unique<Plate>(other);
    });
    stack.handle(press({15, 15}, ui::MouseButton::left));
    stack.handle(press({21, 15}, ui::MouseButton::right));
    CHECK(clicks == 3);
    CHECK(stack.size() == 1);
    stack.handle(press({20, 20}, ui::MouseButton::right));
    CHECK(clicks == 3);
    CHECK(stack.size() == 2);
    CHECK(opened == 7U);
    CHECK(look == ui::HelpLook::colony);
}

TEST_CASE("help areas: the player's help archive has every record (needs MOO2_LBX_DIR)", "[ui][help][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files(content::from_utf8(dir));
    REQUIRE(files.error() == "");
    ui::Assets assets(files);
    for (const auto& [name, help] : all_tables()) {
        for (const ui::HelpArea& a : help.areas) {
            if (a.record < 0) {
                continue;
            }
            INFO(name << ", record " << a.record);
            const auto art = ui::load_help_window(assets, static_cast<std::size_t>(a.record));
            REQUIRE(art.has_value());
            CHECK_FALSE((*art)->pages.front().title.empty());
            CHECK_FALSE((*art)->pages.front().text.empty());
            // The Remake shows every box whole; the original cuts two French ones (#2481).
            const auto remake = ui::load_help_window(assets, static_cast<std::size_t>(a.record), true);
            REQUIRE(remake.has_value());
            const render::Rect box = ui::HelpWindow(*remake, help.look).box();
            CHECK(box.y >= 0);
            CHECK(box.y + box.h <= 480);
        }
    }
}

TEST_CASE(
    "help areas: the Remake's boxes of the new game buttons have no picture and a title of one line, Classic's stay "
    "(#2456, needs MOO2_LBX_DIR)",
    "[ui][help][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files(content::from_utf8(dir));
    REQUIRE(files.error() == "");
    ui::Assets assets(files);
    const auto fonts = assets.fonts();
    REQUIRE(fonts.has_value());
    render::TextStyle face;
    face.font = 4;  // of the titles
    int buttons = 0;
    for (std::size_t record = 0; record < ui::help_record_count(assets); ++record) {
        INFO("record " << record);
        const auto classic = ui::load_help_window(assets, record);
        const auto remake = ui::load_help_window(assets, record, false, true);
        REQUIRE(classic.has_value());
        REQUIRE(remake.has_value());
        REQUIRE((*classic)->pages.size() == (*remake)->pages.size());
        for (std::size_t k = 0; k < (*classic)->pages.size(); ++k) {
            const ui::HelpPage& before = (*classic)->pages[k];
            const ui::HelpPage& after = (*remake)->pages[k];
            CHECK(after.title == before.title);
            CHECK(after.text == before.text);
            if (!before.new_game_button) {
                CHECK(after.picture == before.picture);  // every other picture stays
                continue;
            }
            ++buttons;
            CHECK(before.picture != nullptr);
            CHECK(after.picture == nullptr);
            CHECK(render::text_width(**fonts, face, after.title) <= 339);  // the whole width of the box
            CHECK(ui::HelpWindow(*remake, ui::HelpLook::plain).box().h <=
                  ui::HelpWindow(*classic, ui::HelpLook::plain).box().h);
        }
    }
    CHECK(buttons == 5);  // three switches, Accept and Cancel
}

TEST_CASE("help areas: the replacement boxes of the ship design explain themselves and how to leave them (#246, #258)",
          "[ui][help]") {
    ui::DesignPartBox part{.computer = true, .options = std::vector<sim::DesignPartOption>(2)};
    CHECK(part.help().record_at({557, 297}) == 686U);
    CHECK(part.help().record_at({300, 300}) == 684U);
    CHECK(part.help().record_at({300, 20}) == 685U);
    CHECK(part.help().record_at({100, 189}) == 693U);
    CHECK_FALSE(part.help().record_at({100, 203}));  // a component
    part.computer = false;
    CHECK(part.help().record_at({300, 300}) == 681U);

    ui::DesignSpecialBox special;
    special.options.resize(2);
    CHECK(special.help().record_at({557, 275}) == 687U);
    CHECK(special.help().record_at({100, 228}) == 691U);
    CHECK_FALSE(special.help().record_at({100, 244}));
    CHECK(special.help().record_at({100, 400}) == 689U);

    ui::DesignWeaponBox weapon;
    weapon.rows.resize(4);
    weapon.choice.weapon = 1;
    CHECK(weapon.help().record_at({110, 245}) == 392U);
    CHECK(weapon.help().record_at({570, 363}) == 397U);
    CHECK(weapon.help().record_at({160, 340}) == 398U);
    weapon.kind = 1;
    CHECK(weapon.help().record_at({160, 340}) == 399U);
    CHECK(weapon.help().record_at({100, 145}) == 690U);
    CHECK_FALSE(weapon.help().record_at({100, 159}));
    CHECK(weapon.help().record_at({300, 30}) == 688U);
}

TEST_CASE(
    "help areas: the Remake wraps the lines of a table text that use no column, Classic does not (#312, needs "
    "MOO2_LBX_DIR)",
    "[ui][help][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files(content::from_utf8(dir));
    REQUIRE(files.error() == "");
    ui::Assets assets(files);
    const auto fonts = assets.fonts();
    REQUIRE(fonts.has_value());
    constexpr char kColumnCode = 7;
    constexpr std::int32_t kBoxText = 339;
    render::TextStyle face;
    face.font = 2;
    int tables = 0;
    int too_wide = 0;
    for (std::size_t record = 0; record < ui::help_record_count(assets); ++record) {
        const auto classic = ui::load_help_window(assets, record, false);
        const auto remake = ui::load_help_window(assets, record, true);
        REQUIRE(classic.has_value());
        REQUIRE(remake.has_value());
        bool long_plain_line = false;
        bool table = false;
        for (const ui::HelpPage& page : (*classic)->pages) {
            if (page.text.find(kColumnCode) == std::string::npos) {
                continue;
            }
            table = true;
            std::string_view text = page.text;
            while (!text.empty()) {
                const std::string_view line = text.substr(0, std::min(text.find('\n'), text.size()));
                text.remove_prefix(std::min(line.size() + 1, text.size()));
                long_plain_line = long_plain_line || (line.find(kColumnCode) == std::string_view::npos &&
                                                      render::text_width(**fonts, face, line) > kBoxText);
            }
        }
        const render::Rect a = ui::HelpWindow(*classic, ui::HelpLook::plain).box();
        const render::Rect b = ui::HelpWindow(*remake, ui::HelpLook::plain).box();
        tables += table ? 1 : 0;
        too_wide += long_plain_line ? 1 : 0;
        INFO("record " << record);
        if (a.y >= 0) {                             // a box that is whole in Classic, too (#2481)
            CHECK(b.h >= a.h);                      // wrapping never makes the box lower
            CHECK((b.h > a.h) == long_plain_line);  // and makes it higher exactly when a plain line is too long
        }
        CHECK(b.y >= 0);
        CHECK(b.y + b.h <= 480);
    }
    CHECK(tables > 0);
    CHECK(too_wide > 0);
}
