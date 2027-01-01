// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The part "Display" of the settings (#536) on made-up monitors.
#include "openmoo2/app/display_rows.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <string_view>
#include <vector>

#include "../platform/made_up_monitors.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/settings_pages.hpp"
#include "openmoo2/ui/settings_screen.hpp"

using namespace openmoo2;
using render::Rect;
using render::Size;

namespace {

// The rows over a window on the left one of two monitors.
struct Page {
    test::MadeUpDevice device;
    platform::DisplayControl control;
    app::DisplayRows rows;
    ComfortSettings values;

    Page() : control(device, start(device), {}, {640, 480}), rows(control, true) {}
    static platform::StartPlan start(test::MadeUpDevice& device) {
        const platform::StartPlan plan = platform::plan_start(device.all, {.fullscreen = false});
        device.place(plan.window, false);
        return plan;
    }
    const ui::SettingRow& row(std::string_view english) {
        const auto& all = rows.rows();
        const auto at = std::ranges::find_if(all, [&](const ui::SettingRow& r) { return r.label.en == english; });
        INFO("row " << english);
        REQUIRE(at != all.end());
        return *at;
    }
    std::string shown(std::string_view english) {
        rows.refresh();
        return std::string{ui::setting_choice_label(values, row(english)).en};
    }
    void click(std::string_view english) {
        rows.refresh();
        (void)ui::step_setting(values, row(english), 0);
    }
};

}  // namespace

TEST_CASE("display settings: a block of three rows that joins any page", "[app][display][settings]") {
    Page page;
    const auto& block = page.rows.rows();
    REQUIRE(block.size() == 3);
    CHECK(block[0].label.en == "Shown as");
    CHECK(block[1].label.en == "Monitor");
    CHECK(block[2].label.en == "Resolution");
    // On the page Graphics they stand first, and take their choices of today from the block.
    std::vector<ui::SettingRow> all = ui::settings_rows();
    all.insert(all.end(), block.begin(), block.end());
    ui::SettingsList list{.title = {"T", "T"}, .rows = ui::page_rows(ui::SettingsPage::graphics, all)};
    REQUIRE(list.rows.size() > 3);
    CHECK(list.rows[0].key == "start_as");
    CHECK(list.rows[1].key == "monitor");
    CHECK(list.rows[2].key == "resolution");
    page.control.toggle();
    page.rows.refresh(list.rows);
    CHECK(list.rows[2].choices.front().label.en == "Automatic (1920 x 1080)");
    CHECK(list.rows[2].heading.en == "Window");
    // The open settings follow through the hook; the values of the configuration file stay.
    int refreshed = 0;
    ui::SettingsScreen screen(nullptr, {}, {}, std::move(list));
    screen.set_refresh([&](ComfortSettings&, std::vector<ui::SettingRow>& rows) {
        ++refreshed;
        page.rows.refresh(rows);
    });
    ui::InputEvent home;
    home.key = ui::Key::home;
    screen.handle(home);
    CHECK(refreshed == 1);
}

TEST_CASE("display settings: clicks act on the window at once", "[app][display][settings]") {
    Page page;
    CHECK(page.shown("Shown as") == "Window");
    CHECK(page.shown("Monitor") == "1: Left");
    CHECK(page.shown("Resolution") == "Automatic (640 x 480)");
    page.click("Resolution");
    CHECK(page.shown("Resolution") == "1600 x 900");
    CHECK(Size{page.device.now.window.w, page.device.now.window.h} == Size{1600, 900});
    page.click("Shown as");
    CHECK(page.device.full);
    CHECK(page.shown("Resolution") == "Automatic (1920 x 1080)");
    page.click("Resolution");
    CHECK(page.shown("Resolution") == "1280 x 720");
    CHECK(page.control.resolution() == Size{1280, 720});
    CHECK(page.device.now.window == Rect{0, 0, 1920, 1080});  // the desktop and the window stay
    page.click("Monitor");
    CHECK(page.shown("Monitor") == "2: Right");
    CHECK(page.device.now.window == Rect{1920, 0, 2560, 1440});
    page.click("Monitor");
    CHECK(page.shown("Monitor") == "1: Left");
    // Every choice can be reached with clicks, and round again.
    std::size_t clicks = 0;
    do {
        page.click("Resolution");
        ++clicks;
    } while (page.shown("Resolution") != "1280 x 720" && clicks < 50);
    CHECK(clicks == page.row("Resolution").choices.size());
    CHECK(page.values == ComfortSettings{});  // nothing of this is a setting of the configuration file
}

TEST_CASE("display settings: the page follows F11, dragging and new monitors", "[app][display][settings]") {
    Page page;
    page.control.toggle();
    CHECK(page.shown("Shown as") == "Full screen");
    page.control.toggle();
    page.device.now.window = {2100, 100, 1234, 777};
    page.control.look(1);
    CHECK(page.shown("Resolution") == "1234 x 777");
    CHECK(page.shown("Monitor") == "2: Right");
    page.click("Resolution");  // from a size of one's own to the first choice
    CHECK(page.shown("Resolution").starts_with("Automatic"));
    page.device.now.maximized = true;
    page.control.look(2);
    CHECK(page.shown("Resolution") == "Maximized");
    page.device.all.push_back(test::made_up(5, "Third with a very long name", {4480, 0, 1280, 1024}));
    page.control.monitors_changed(3);
    page.rows.refresh();
    CHECK(page.row("Monitor").choices.size() == 3);
    CHECK(page.row("Monitor").choices[2].label.en == "3: Third with a very lo");
}

TEST_CASE("display settings: monitor names and the note on a fixed start", "[app][display][settings]") {
    CHECK(app::monitor_label(0, "") == "1");
    CHECK(app::monitor_label(1, "Bildschirm \xC3\xB6 X") == "2: Bildschirm  X");
    Page page;
    CHECK(page.rows.note(page.row("Shown as")));
    CHECK_FALSE(page.rows.note(page.row("Monitor")));
    CHECK_FALSE(app::DisplayRows(page.control).note(page.row("Shown as")));
}

TEST_CASE("display settings: every text has room in English and German (needs MOO2_LBX_DIR)",
          "[app][ui][native][display][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto metal = ui::load_metal_art(assets);
    REQUIRE(metal);
    ui::Surface surface;
    surface.set_palette((*metal)->palette);
    const ui::NativePainter painter(surface, (*metal)->palette, (*metal)->fonts.get());
    const ui::TextLook body{.font = 2};
    Page page;
    page.device.all[0].name = "WWWWWWWWWWWWWWWWWWWWWWWW";  // the widest letters
    page.device.all[0].pixels = {15360, 8640};
    page.device.all[0].bounds = page.device.all[0].usable = {0, 0, 15360, 8640};
    page.control.monitors_changed(1);
    const ui::SettingsLayout at;
    const std::int32_t room = at.line(0).x + at.line(0).w - at.panel().at.x - ui::kMetalLabelX - 8;
    for (const bool full : {false, true}) {
        page.control.set_full_screen(full);
        page.rows.refresh();
        for (const Language lang : {Language::english, Language::german}) {
            for (const ui::SettingRow& row : page.rows.rows()) {
                const std::int32_t label = painter.width(body, row.label.in(lang));
                for (const ui::SettingChoice& choice : row.choices) {
                    INFO(row.label.in(lang) << ": " << choice.label.in(lang));
                    CHECK(label + 10 + painter.width(body, choice.label.in(lang)) <= room);
                }
                if (row.other) {
                    CHECK(label + 10 + painter.width(body, row.other->in(lang)) <= room);
                }
                INFO(row.help.in(lang));
                CHECK(painter.wrap(body, row.help.in(lang), ui::kPageTextWidth).size() <= 3);
                if (const auto note = page.rows.note(row)) {
                    CHECK(painter.wrap(body, note->in(lang), ui::kPageTextWidth).size() <= 3);
                }
            }
        }
    }
}

TEST_CASE("display settings: with a shape Resolution offers only its sizes, in a window and in full screen (#2934)",
          "[app][display][settings][shape]") {
    struct Shape {
        Widescreen setting;
        std::string_view window, full;  // the first choice, on the owner's 5120x2160
    };
    for (const auto& [setting, in_window, in_full] :
         {Shape{Widescreen::off, "Automatic (1920 x 1440)", "Automatic (2880 x 2160)"},
          Shape{Widescreen::shape_16_9, "Automatic (2562 x 1440)", "Automatic (3840 x 2160)"},
          Shape{Widescreen::shape_21_9, "Automatic (3414 x 1440)", "Automatic (5120 x 2160)"},
          Shape{Widescreen::shape_32_9, "Automatic (3412 x 960)", "Automatic (5120 x 1440)"}}) {
        CAPTURE(static_cast<int>(setting));
        Page page;
        page.device.all = {test::made_up(1, "Wide", {0, 0, 5120, 2160}, true)};
        page.control.monitors_changed(1);
        page.rows.choose_widescreen(setting);
        for (const bool full : {false, true}) {
            CAPTURE(full);
            page.control.set_full_screen(full);
            page.rows.refresh();
            const auto choices = page.row("Resolution").choices;
            REQUIRE(choices.size() > 2);
            CHECK(choices.front().label.en == (full ? in_full : in_window));
            for (const ui::SettingChoice& choice : choices.subspan(1)) {
                const std::string text{choice.label.en};
                CAPTURE(text);
                const Size size{std::stoi(text), std::stoi(text.substr(text.find('x') + 1))};
                CHECK(platform::has_shape(size, app::shape_of(setting)));
                page.values = {};
                page.row("Resolution").set(page.values, choice.value);
                CHECK((full ? page.control.resolution() : page.control.window_size()) == size);
            }
        }
    }
}

TEST_CASE("display settings: Crisp and Fill offer every size, as before (#2934)", "[app][display][settings][shape]") {
    for (const Widescreen setting : {Widescreen::crisp, Widescreen::fill}) {
        Page page;
        page.rows.choose_widescreen(Widescreen::shape_21_9);
        page.rows.choose_widescreen(setting);
        page.rows.refresh();
        std::vector<Size> sizes = platform::window_sizes(*page.control.monitor());
        CHECK(page.row("Resolution").choices.size() == sizes.size() + 1);
    }
}
