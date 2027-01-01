// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The settings dialog and its pages (#161, #233, #540): the rows, the layout, clicks, keys and scrolling. No game data:
// without pictures the screen works the same and draws nothing.
#include "openmoo2/ui/settings_screen.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "click_parts.hpp"
#include "lost_press.hpp"
#include "openmoo2/core/setting_places.hpp"
#include "openmoo2/ui/options_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/settings_pages.hpp"

using namespace openmoo2;
using ui::SettingKind;
using Kind = ui::Transition::Kind;

namespace {

constexpr auto kDown = ui::InputEvent::Type::mouse_down;
constexpr auto kUp = ui::InputEvent::Type::mouse_up;
constexpr auto kMove = ui::InputEvent::Type::mouse_move;

// Input events and the middle of a rectangle.
ui::InputEvent mouse(ui::InputEvent::Type type, render::Point p, ui::MouseButton button = ui::MouseButton::left) {
    ui::InputEvent e;
    e.type = type;
    e.pos = p;
    e.button = button;
    return e;
}
// Input events for the screen under test.
ui::InputEvent key(ui::Key k) {
    ui::InputEvent e;
    e.key = k;
    return e;
}
render::Point middle(render::Rect r) {
    return {r.x + r.w / 2, r.y + r.h / 2};
}

// The row of a key.
const ui::SettingRow& row_of(std::string_view key) {
    const auto& rows = ui::settings_rows();
    const auto it = std::ranges::find(rows, key, &ui::SettingRow::key);
    INFO(key);
    REQUIRE(it != rows.end());
    return *it;
}

// All six pages below each other: a long list with every row and heading.
ui::SettingsList all_pages() {
    ui::SettingsList list{.title = {"All", "Alle"}};
    for (const ui::SettingsPageInfo& page : ui::kSettingsPages) {
        for (ui::SettingRow& row : ui::page_rows(page.page, ui::settings_rows())) {
            list.rows.push_back(std::move(row));
        }
    }
    return list;
}
ui::SettingsList one_page(ui::SettingsPage page) {
    return {.title = ui::settings_page_info(page).title, .rows = ui::page_rows(page, ui::settings_rows())};
}

// The settings the dialog reported, and how often.
struct Fixture {
    int changes = 0;
    int finals = 0;
    ComfortSettings last{};
    ui::SettingsScreen screen;
    explicit Fixture(ComfortSettings initial = {}, std::shared_ptr<const ui::MetalArt> art = nullptr,
                     ui::SettingsList list = all_pages())
        : screen(
              std::move(art), std::move(initial),
              [this](const ComfortSettings& v, bool final) {
                  (final ? finals : changes)++;
                  last = v;
              },
              std::move(list)) {}
    [[nodiscard]] const ui::SettingsLayout& at() const { return screen.layout(); }
    // The visible line of a row, scrolled into view.
    std::size_t line_of(std::string_view key_name) {
        screen.handle(key(ui::Key::home));
        for (int page = 0; page < 12; ++page) {
            for (std::size_t v = 0; v < at().visible(); ++v) {
                const ui::SettingsLine* line = screen.line_at(v);
                if (line != nullptr && !line->heading && screen.rows()[line->row].key == key_name) {
                    return v;
                }
            }
            screen.handle(key(ui::Key::page_down));
        }
        FAIL_CHECK("no line for " << key_name);
        return at().visible();
    }
    Kind click(render::Point p) {
        const Kind down = screen.handle(mouse(kDown, p)).kind;
        const Kind up = screen.handle(mouse(kUp, p)).kind;
        return down == Kind::stay ? up : down;
    }
};

}  // namespace

TEST_CASE("settings: every row is complete, and a click changes its value only", "[ui][settings]") {
    for (const ui::SettingRow& r : ui::settings_rows()) {
        INFO(r.key);
        CHECK_FALSE(r.label.en.empty());
        CHECK_FALSE(r.label.de.empty());
        CHECK_FALSE(r.help.en.empty());
        CHECK_FALSE(r.help.de.empty());
        CHECK((r.kind == SettingKind::choice) == !r.choices.empty());
        CHECK(std::is_sorted(r.choices.begin(), r.choices.end(),
                             [](const ui::SettingChoice& a, const ui::SettingChoice& b) { return a.value < b.value; }));
        if (r.kind == SettingKind::action) {  // no value: it only names what it asks the app to do
            CHECK(is_window_row(r.key));
            CHECK_FALSE(ui::setting_action(r).empty());
            continue;
        }
        if (r.topic == "monitor" && r.kind == SettingKind::volume) {
            continue;  // 0 to start with, and a change also changes the preset: tested on its own (#307)
        }
        // A click changes exactly this value, and stepping back restores it.
        ComfortSettings v;
        CHECK(ui::step_setting(v, r, r.kind == SettingKind::volume ? -1 : 0));
        CHECK_FALSE(v == ComfortSettings{});
        r.set(v, r.get(ComfortSettings{}));
        if (r.reset && *r.reset) {
            (*r.reset)(v);  // a window of a battle's panel that came on again stands first now (#891)
        }
        CHECK(v == ComfortSettings{});
    }
}

TEST_CASE("settings pages: names, titles, and the order and headings of the one table (#540)", "[ui][settings]") {
    std::vector<std::string_view> sections;
    for (const SettingPlace& p : kSettingPlaces) {
        if (sections.empty() || sections.back() != p.section) {
            sections.push_back(p.section);
        }
    }
    REQUIRE(sections.size() > ui::kSettingsPages.size());
    for (std::size_t i = 0; i < ui::kSettingsPages.size(); ++i) {
        const ui::SettingsPageInfo& page = ui::kSettingsPages[i];
        INFO(page.name);
        CHECK(page.name == sections[i]);
        CHECK(static_cast<std::size_t>(page.page) == i);
        CHECK(ui::settings_page_named(page.name) == page.page);
        CHECK_FALSE(page.title.de.empty());
        CHECK_FALSE(page.about.de.empty());
        const auto rows = ui::page_rows(page.page, ui::settings_rows());
        REQUIRE_FALSE(rows.empty());
        std::size_t last = 0;
        for (const ui::SettingRow& row : rows) {
            INFO(row.key);
            const std::size_t place = setting_place(row.key);
            CHECK(place >= last);
            last = place;
            CHECK(kSettingPlaces[place].section == page.name);
            CHECK(row.heading.en == kSettingPlaces[place].heading);
            CHECK(ui::has_setting_heading(row.heading.en));
        }
        // Every heading stands once: its rows are together.
        std::set<std::string_view> headings;
        for (const ui::SettingsLine& line : ui::settings_lines(rows)) {
            if (line.heading) {
                CHECK(headings.insert(line.heading->en).second);
                CHECK_FALSE(line.heading->de.empty());
            }
        }
    }
    CHECK_FALSE(ui::settings_page_named("program"));
    CHECK_FALSE(ui::settings_page_named(""));
}

TEST_CASE("settings pages: no row without a place, none twice (#540)", "[ui][settings]") {
    std::map<std::string_view, int> shown;
    for (const ui::SettingRow& row : all_pages().rows) {
        ++shown[row.key];
    }
    CHECK(shown.size() == ui::settings_rows().size());
    for (const ui::SettingRow& row : ui::settings_rows()) {
        INFO(row.key);
        CHECK(shown[row.key] == 1);
    }
}

TEST_CASE("settings pages: a short page is a lower dialog around the same middle (#540)", "[ui][settings]") {
    const render::Rect full = ui::SettingsLayout{}.panel().rect();
    std::size_t before = 0;
    for (std::size_t lines = 1; lines <= 40; ++lines) {
        const ui::SettingsLayout at{lines};
        INFO(lines << " lines");
        CHECK(at.visible() >= std::min(lines, ui::SettingsLayout::kMostLines));
        CHECK(at.visible() >= before);
        before = at.visible();
        const render::Rect panel = at.panel().rect();
        CHECK(panel.x == full.x);
        CHECK(panel.w == full.w);
        CHECK(2 * panel.y + panel.h == 2 * full.y + full.h);
        CHECK((full.h - panel.h) % ui::kMetalPieceHeight == 0);
        // The list ends above the line, the explanation and the buttons keep their distance to the lower edge.
        CHECK(at.line(at.visible() - 1).y + ui::kMetalRowPitch <= panel.y + at.rule_down());
        CHECK(panel.h - at.rule_down() == full.h - ui::SettingsLayout{}.rule_down());
    }
    CHECK(Fixture({}, nullptr, one_page(ui::SettingsPage::sound)).at().visible() <= ui::SettingsLayout::kMostLines);
    CHECK(Fixture({}, nullptr, one_page(ui::SettingsPage::sound)).screen.scroller().scrolls());  // since #1880
    CHECK_FALSE(Fixture({}, nullptr, one_page(ui::SettingsPage::accessibility)).screen.scroller().scrolls());
    CHECK(Fixture({}, nullptr, one_page(ui::SettingsPage::interface_page)).screen.scroller().scrolls());
}

TEST_CASE("settings pages: Defaults sets back the shown page only (#540)", "[ui][settings]") {
    ComfortSettings changed;
    changed.music_volume = 10;
    changed.game.animations = false;
    changed.game.auto_save = false;
    changed.game.last_slot = 3;
    changed.game.battle.grid = true;
    changed.monitor.set(&MonitorValues::glow, 70);
    changed.overlays.arrivals = true;
    changed.keys.keys[0][0] = {};
    changed.comforts.wheel_lists = false;
    changed.access.calm = true;
    changed.access.signs = true;
    changed.language = Language::german;
    const auto after = [&](ui::SettingsPage page) {
        Fixture f(changed, nullptr, one_page(page));
        f.click(middle(f.at().button(ui::PageButton::standard)));
        CHECK(f.changes == 1);
        f.click(middle(f.at().button(ui::PageButton::standard)));  // nothing left to restore
        CHECK(f.changes == 1);
        return f.last;
    };
    ComfortSettings expected = changed;
    expected.music_volume = kVolumeAuto;
    CHECK(after(ui::SettingsPage::sound) == expected);
    expected = changed;
    expected.game.animations = true;
    expected.monitor = {};
    CHECK(after(ui::SettingsPage::graphics) == expected);
    expected = changed;
    expected.game.auto_save = true;
    CHECK(after(ui::SettingsPage::gameplay) == expected);
    expected = changed;
    expected.comforts.wheel_lists = true;  // the player's own keys stay: their page has a Default of its own
    CHECK(after(ui::SettingsPage::controls) == expected);
    expected = changed;
    expected.overlays.arrivals = false;
    expected.game.battle.grid = false;
    CHECK(after(ui::SettingsPage::interface_page) == expected);
    expected = changed;
    expected.access = {};
    CHECK(after(ui::SettingsPage::accessibility) == expected);
}

TEST_CASE("settings pages: with nothing but own keys changed there is nothing to set back (#902)", "[ui][settings]") {
    ComfortSettings own;
    own.keys.keys[0][0] = {};
    Fixture f(own, nullptr, one_page(ui::SettingsPage::controls));
    CHECK(f.screen.click_sound(middle(f.at().button(ui::PageButton::standard))) == ui::ClickSound::none);
    f.click(middle(f.at().button(ui::PageButton::standard)));
    CHECK(f.changes == 0);
    CHECK(f.screen.values().keys == own.keys);
}

TEST_CASE("settings pages: a row that cannot be changed now says why (#540)", "[ui][settings]") {
    Fixture f({}, nullptr, one_page(ui::SettingsPage::gameplay));
    std::vector<std::string> asked;
    f.screen.set_action_handler([&](std::string_view what) {
        asked.emplace_back(what);
        return ui::Transition::stay();
    });
    f.screen.set_lock([](const ui::SettingRow& row) -> std::optional<ui::Bilingual> {
        return row.key == "game_turn_wait" || row.key == "open:replay"
                   ? std::optional{ui::Bilingual{"not now", "nicht jetzt"}}
                   : std::nullopt;
    });
    const render::Point locked = middle(f.at().line(f.line_of("game_turn_wait")));
    CHECK(f.screen.click_sound(locked) == ui::ClickSound::none);
    f.click(locked);
    f.screen.handle(key(ui::Key::right));
    f.screen.handle(key(ui::Key::space));
    CHECK(f.changes == 0);
    REQUIRE(f.screen.focus());
    CHECK(f.screen.explanation(*f.screen.focus()).de == "nicht jetzt");
    // A window can still be opened, to read.
    f.click(middle(f.at().line(f.line_of("open:replay"))));
    CHECK(asked == std::vector<std::string>{"replay"});
    // The others work, and Defaults leaves the locked one alone.
    ComfortSettings v;
    v.game.turn_wait = false;
    Fixture g(v, nullptr, one_page(ui::SettingsPage::gameplay));
    CHECK(g.screen.click_sound(middle(g.at().button(ui::PageButton::standard))) == ui::ClickSound::button);
    g.screen.set_lock([](const ui::SettingRow& row) -> std::optional<ui::Bilingual> {
        return row.key == "game_turn_wait" ? std::optional{ui::Bilingual{"no", "nein"}} : std::nullopt;
    });
    CHECK(g.screen.click_sound(middle(g.at().button(ui::PageButton::standard))) == ui::ClickSound::none);
}

TEST_CASE("settings pages: the dialog that only leads on has one button and opens with Enter (#540)",
          "[ui][settings]") {
    ui::SettingsList menu{.title = {"Settings", "Einstellungen"}, .menu = true};
    for (const ui::SettingsPageInfo& page : ui::kSettingsPages) {
        menu.rows.push_back(ui::action_row(page.name, page.title, page.about));
    }
    ui::SettingsScreen screen(nullptr, {}, nullptr, std::move(menu));
    std::vector<std::string> asked;
    screen.set_action_handler([&](std::string_view what) {
        asked.emplace_back(what);
        return ui::Transition::stay();
    });
    CHECK(screen.gives_place());
    CHECK(screen.takes_menu_place());
    CHECK_FALSE(screen.line_at(0)->heading);
    screen.handle(key(ui::Key::down));
    screen.handle(key(ui::Key::down));
    CHECK(screen.handle(key(ui::Key::enter)).kind == Kind::stay);
    CHECK(asked == std::vector<std::string>{"sound"});
    screen.handle(mouse(kDown, middle(screen.layout().only_button())));
    CHECK(screen.handle(mouse(kUp, middle(screen.layout().only_button()))).kind == Kind::pop);
}

TEST_CASE("settings: steps of volumes, choices and switches", "[ui][settings]") {
    ComfortSettings v;
    const ui::SettingRow& music = row_of("music_volume");
    CHECK_FALSE(ui::step_setting(v, music, +1));  // already 100
    CHECK(ui::step_setting(v, music, -1));
    CHECK(v.music_volume == 90);
    v.music_volume = 45;
    CHECK(ui::step_setting(v, music, +1));
    CHECK(v.music_volume == 50);
    v.music_volume = 45;
    CHECK(ui::step_setting(v, music, -1));
    CHECK(v.music_volume == 40);
    const ui::SettingRow& fades = row_of("fade_speed");
    CHECK(ui::step_setting(v, fades, -1));
    CHECK(v.fade_speed == 50);
    CHECK(ui::step_setting(v, fades, -1));
    CHECK(v.fade_speed == 0);
    CHECK_FALSE(ui::step_setting(v, fades, -1));
    const ui::SettingRow& pace = row_of("animation_speed");
    v.animation_speed = 120;  // hand-edited, between two listed values
    CHECK(ui::setting_choice_label(v, pace).en == "Normal");
    CHECK(ui::step_setting(v, pace, +1));
    CHECK(v.animation_speed == 150);
    v.animation_speed = 120;
    CHECK(ui::step_setting(v, pace, -1));
    CHECK(v.animation_speed == 100);
    v.animation_speed = 200;
    CHECK_FALSE(ui::step_setting(v, pace, +1));
    CHECK(ui::step_setting(v, pace, 0));  // a click goes around
    CHECK(v.animation_speed == 50);
    const ui::SettingRow& intro = row_of("skip_intro");
    CHECK(ui::step_setting(v, intro, +1));
    CHECK(v.skip_intro);
    CHECK_FALSE(ui::step_setting(v, intro, +1));
    CHECK(ui::step_setting(v, intro, 0));
    CHECK_FALSE(v.skip_intro);
    const ui::SettingRow& language = row_of("language");
    CHECK(ui::step_setting(v, language, 0));
    CHECK(v.language == Language::german);
    CHECK(ui::setting_choice_label(v, language).de == "Deutsch");
}

TEST_CASE("settings: the row for colour blindness sets the switches below it and shows an own mix (#463)",
          "[ui][settings][access]") {
    ComfortSettings v;
    const ui::SettingRow& sight = row_of("access_colour_sight");
    const ui::SettingRow& signs = row_of("access_signs");
    const ui::SettingRow& lines = row_of("access_line_colours");
    CHECK(ui::setting_choice_label(v, sight).en == "No help");
    CHECK(ui::step_setting(v, sight, +1));
    CHECK(ui::setting_choice_label(v, sight).de == "Rot-Grün");
    CHECK((signs.get(v) == 1 && lines.get(v) == 1));
    CHECK(ui::step_setting(v, signs, 0));
    CHECK(ui::setting_choice_label(v, sight).en == "Custom");
    CHECK_FALSE(ui::step_setting(v, sight, +1));  // an own mix is not offered as a value
    CHECK(ui::step_setting(v, sight, 0));         // a click starts again at "no help"
    CHECK(v == ComfortSettings{});
    CHECK_FALSE(ui::step_setting(v, sight, -1));
}

TEST_CASE("settings: everything lies inside the dialog and nothing overlaps", "[ui][settings]") {
    const auto within = [](render::Rect r, render::Rect outer) { return render::intersect(r, outer) == r; };
    for (const std::size_t lines : {3U, 9U, 12U, 40U}) {
        const ui::SettingsLayout at{lines};
        INFO(lines << " lines");
        const render::Rect panel = at.panel().rect();
        CHECK(within(panel, {0, 0, 640, 480}));
        const render::Rect list = at.panel().list();
        CHECK(within(list, panel));
        CHECK(within(at.line(0), list));
        CHECK(within(at.line(at.visible() - 1), list));
        CHECK(within(at.scroll(), list));
        CHECK(within(at.volume(3), at.line(3)));
        CHECK(render::intersect(at.line(0), at.scroll()).empty());
        for (const render::Rect button : {at.button(ui::PageButton::accept), at.button(ui::PageButton::standard),
                                          at.button(ui::PageButton::cancel), at.only_button()}) {
            CHECK(within(button, panel));
            CHECK(render::intersect(button, list).empty());
        }
        CHECK(render::intersect(at.button(ui::PageButton::accept), at.button(ui::PageButton::standard)).empty());
        CHECK(render::intersect(at.button(ui::PageButton::standard), at.button(ui::PageButton::cancel)).empty());
    }
}

TEST_CASE("settings: clicks switch, cycle and set volumes", "[ui][settings]") {
    Fixture f;
    const auto fades = f.at().line(f.line_of("fade_speed"));
    f.click(middle(fades));
    CHECK(f.last.fade_speed == 200);
    f.click(middle(fades));
    CHECK(f.last.fade_speed == 0);
    const auto videos = f.at().line(f.line_of("video_letterbox"));
    f.click({videos.x + 4, videos.y + 4});  // on the switch itself
    CHECK_FALSE(f.last.video_letterbox);
    f.click(middle(videos));
    CHECK(f.last.video_letterbox);

    const render::Rect bar = f.at().volume(f.line_of("effects_volume"));
    f.screen.handle(mouse(kDown, {bar.x + bar.w / 2 - 2, bar.y + 4}));
    CHECK(f.last.effects_volume == 50);
    f.screen.handle(mouse(kMove, {bar.x + bar.w + 40, 0}));  // dragging works outside the row too
    CHECK(f.last.effects_volume == 100);
    f.screen.handle(mouse(kMove, {bar.x - 1, 0}));
    CHECK(f.last.effects_volume == 0);
    f.screen.handle(mouse(kUp, {bar.x - 1, 0}));
    f.screen.handle(mouse(kMove, {bar.x + 20, bar.y + 4}));
    CHECK(f.last.effects_volume == 0);
    // A click on the name of a volume changes nothing.
    const int before = f.changes;
    f.click({f.at().line(0).x + 40, bar.y + 4});
    CHECK(f.changes == before);
    CHECK(f.finals == 0);
}

TEST_CASE("settings: the map overlays have a row each (#170)", "[ui][settings]") {
    Fixture f;
    for (const std::string_view name : {"overlay_scan_range", "overlay_colony_badges", "overlay_fleet_ships",
                                        "overlay_arrivals", "overlay_list_growth"}) {
        f.click(middle(f.at().line(f.line_of(name))));
    }
    CHECK(f.last.overlays == OverlaySettings{true, true, true, true, true});
}

TEST_CASE("settings: every switch of the comforts and of the further overlays has a row (#234)",
          "[ui][settings][comforts]") {
    Fixture f;
    const ComfortSettings fresh;
    int expected = 0;
    const auto click_row = [&](std::string_view name) {
        INFO(name);
        f.click(middle(f.at().line(f.line_of(name))));
        CHECK(f.changes == ++expected);
    };
    for (const ComfortFlag& flag : kComfortFlags) {
        click_row(flag.key);
        CHECK(f.last.comforts.*(flag.member) != fresh.comforts.*(flag.member));
        CHECK(row_of(flag.key).label.de == flag.german);
        CHECK(row_of(flag.key).help.en == flag.help_english);
        CHECK(row_of(flag.key).help.de == flag.help_german);
    }
    for (const OverlayFlag& flag : kMoreOverlayFlags) {
        click_row(flag.key);
        CHECK(f.last.overlays.*(flag.member) != fresh.overlays.*(flag.member));
        CHECK(row_of(flag.key).label.de == flag.german);
        CHECK(row_of(flag.key).help.en == flag.help_english);
        CHECK(row_of(flag.key).help.de == flag.help_german);
    }
    CHECK(fresh.overlays.areas == MapAreaStyle::off);
    click_row("overlay_areas");
    CHECK(f.last.overlays.areas == MapAreaStyle::soft);
    click_row("autosave_slots");
    CHECK(f.last.comforts.autosave_slots == fresh.comforts.autosave_slots + 1);
    CHECK(f.screen.values() == f.last);
    // Defaults brings all of them back.
    f.click(middle(f.at().button(ui::PageButton::standard)));
    CHECK(f.last == fresh);
}

TEST_CASE("settings: the original's own switches have rows, Defaults keeps folders and slots (#236, #540)",
          "[ui][settings]") {
    ComfortSettings v;
    const auto check = [&v](std::string_view key_name, bool& value) {
        INFO(key_name);
        const bool before = value;
        CHECK(row_of(key_name).get(v) == (before ? 1 : 0));
        CHECK(ui::step_setting(v, row_of(key_name), 0));
        CHECK(value != before);
    };
    for (const GameOptionField& f : kGameOptionFields) {
        // Without effect, in the original too; a rule of each game in the Remake (#940): no rows.
        if (f.key != "game_enemy_moves" && f.key != "ship_initiative") {
            check(f.key, v.game.*f.field);
        }
    }
    for (const BattleSwitchField& f : kBattleSwitchFields) {
        if (f.field != &BattleSwitches::fast) {
            check(f.key, v.game.battle.*f.field);
        }
    }
    // The fast animations have a place between (#2427): off, half, on, and off again.
    const ui::SettingRow& pace = row_of("battle_fast");
    CHECK(ui::setting_choice_label(v, pace).de == "Aus");
    CHECK(ui::step_setting(v, pace, 0));
    CHECK((v.game.battle.half_fast && !v.game.battle.fast));
    CHECK(ui::setting_choice_label(v, pace).de == "Halb");
    CHECK(ui::step_setting(v, pace, 0));
    CHECK((!v.game.battle.half_fast && v.game.battle.fast));
    CHECK(ui::setting_choice_label(v, pace).en == "On");
    CHECK(ui::step_setting(v, pace, 0));
    CHECK((!v.game.battle.half_fast && !v.game.battle.fast));
    v.game.battle.half_fast = true;  // "Defaults" below takes it back
    for (const std::string_view none : {"game_enemy_moves", "ship_initiative"}) {
        CHECK(std::ranges::find(ui::settings_rows(), none, &ui::SettingRow::key) == ui::settings_rows().end());
    }
    v.save_dir = "somewhere";
    v.game.last_slot = 4;
    v.game.enemy_moves = true;
    Fixture f(v);
    f.click(middle(f.at().button(ui::PageButton::standard)));
    CHECK(f.last.save_dir == "somewhere");
    CHECK(f.last.game.last_slot == 4);
    ComfortSettings fresh;
    fresh.save_dir = v.save_dir;
    fresh.game.last_slot = 4;
    fresh.game.enemy_moves = true;
    CHECK(f.last == fresh);
}

TEST_CASE("settings: the number of auto-save files stays in its range", "[ui][settings][comforts]") {
    ComfortSettings v;
    const ui::SettingRow& row = row_of("autosave_slots");
    CHECK_FALSE(ui::step_setting(v, row, -1));
    for (int i = kAutosaveSlotsMin; i < kAutosaveSlotsMax; ++i) {
        CHECK(ui::step_setting(v, row, +1));
        CHECK(v.comforts.autosave_slots == i + 1);
    }
    CHECK_FALSE(ui::step_setting(v, row, +1));
    CHECK(ui::step_setting(v, row, 0));  // a click goes around
    CHECK(v.comforts.autosave_slots == kAutosaveSlotsMin);
}

TEST_CASE("settings: a number of the player's own file is shown as it is (#1158)", "[ui][settings]") {
    ComfortSettings v = default_comfort_settings();
    const auto shown = [&v](std::string_view key, Language language) {
        const auto row = std::ranges::find(ui::settings_rows(), key, &ui::SettingRow::key);
        REQUIRE(row != ui::settings_rows().end());
        return ui::setting_choice_text(v, *row, language);
    };
    CHECK(shown("run_limit", Language::english) == "20");
    v.comforts.run_limit = 7;  // the choices are 5, 10, 20 ...
    v.comforts.log_keep = 1500;
    CHECK(shown("run_limit", Language::english) == "7");
    CHECK(shown("log_keep", Language::german) == "1500");
    v.fade_speed = 60;  // words stay words: the nearest one
    CHECK(shown("fade_speed", Language::german) == "Langsam");
}

TEST_CASE("settings: the sizes of the pointer go from 50 to 200 percent (#2615)", "[ui][settings][pointer]") {
    const auto row = std::ranges::find(ui::settings_rows(), "pointer_scale", &ui::SettingRow::key);
    REQUIRE(row != ui::settings_rows().end());
    std::vector<int> sizes;
    for (const ui::SettingChoice& choice : row->choices) {
        sizes.push_back(choice.value);
        CHECK(choice.label.in(Language::english) == std::to_string(choice.value) + "%");
        CHECK(choice.label.in(Language::german) == std::to_string(choice.value) + " %");
        CHECK(choice.value >= kPointerSizeMin);
        CHECK(choice.value <= kPointerSizeMax);
    }
    CHECK(sizes == std::vector{50, 75, 100, 125, 150, 200});
}

TEST_CASE("settings: keys move, change, scroll and leave", "[ui][settings]") {
    Fixture f;
    CHECK_FALSE(f.screen.focus());
    f.screen.handle(key(ui::Key::space));  // nothing chosen yet
    CHECK(f.changes == 0);
    f.screen.handle(key(ui::Key::down));
    CHECK(f.screen.focus() == 0);
    f.screen.handle(key(ui::Key::left));
    CHECK(f.last.widescreen == Widescreen::crisp);
    CHECK(f.changes == 1);
    for (std::size_t i = 0; i < ui::settings_rows().size() + 3; ++i) {
        f.screen.handle(key(ui::Key::down));
    }
    CHECK(f.screen.focus() == ui::settings_rows().size() - 1);
    const auto& s = f.screen.scroller();
    CHECK(s.first() + s.visible() == ui::settings_lines(f.screen.rows()).size());  // the last line is in view
    f.screen.handle(key(ui::Key::home));
    CHECK(s.first() == 0);
    CHECK(f.screen.handle(key(ui::Key::enter)).kind == Kind::pop);  // keeps
    CHECK(f.finals == 1);
    CHECK(f.last.widescreen == Widescreen::crisp);
    CHECK(Fixture{}.screen.handle(key(ui::Key::escape)).kind == Kind::pop);
    ui::InputEvent f10 = key(ui::Key::function);
    f10.number = 10;
    CHECK(Fixture{}.screen.handle(f10).kind == Kind::pop);
    f10.number = 1;
    CHECK(Fixture{}.screen.handle(f10).kind == Kind::stay);
}

TEST_CASE("settings: the wheel scrolls and the explanation follows the pointer", "[ui][settings]") {
    Fixture f;
    f.screen.handle(mouse(kMove, middle(f.at().line(0))));
    CHECK_FALSE(f.screen.focus());  // a heading
    f.screen.handle(mouse(kMove, middle(f.at().line(1))));
    CHECK(f.screen.focus() == 0);
    ui::InputEvent wheel = mouse(ui::InputEvent::Type::mouse_wheel, middle(f.at().line(1)));
    wheel.wheel = -60;
    f.screen.handle(wheel);
    const std::size_t lines = ui::settings_lines(f.screen.rows()).size();
    REQUIRE(lines > f.at().visible());
    CHECK(f.screen.scroller().first() == lines - f.at().visible());
    const ui::SettingsLine* line = f.screen.line_at(1);
    REQUIRE(line != nullptr);
    CHECK(f.screen.focus() == (line->heading ? std::nullopt : std::optional{line->row}));
    CHECK(f.changes == 0);
}

TEST_CASE("settings: Defaults restores the original's values and is dimmed when there is nothing to restore",
          "[ui][settings]") {
    ComfortSettings s;
    s.music_volume = 10;
    s.fade_speed = 0;
    s.language = Language::german;
    s.last_rules_remake = std::vector<std::string>{"fix.a.b"};
    Fixture f(s);
    const render::Point defaults = middle(f.at().button(ui::PageButton::standard));
    CHECK(f.screen.click_sound(defaults) == ui::ClickSound::button);
    f.screen.handle(mouse(kDown, defaults));
    CHECK(f.changes == 0);  // a button acts on the release
    f.screen.handle(mouse(kUp, defaults));
    CHECK(f.last.music_volume == kVolumeAuto);
    CHECK(f.last.fade_speed == 100);
    CHECK(f.last.language == Language::german);  // no matter of taste: stays
    CHECK(f.last.last_rules_remake == s.last_rules_remake);
    CHECK(f.changes == 1);
    f.click(defaults);
    CHECK(f.changes == 1);
    CHECK(f.screen.click_sound(defaults) == ui::ClickSound::none);
}

TEST_CASE("settings: Accept keeps, every other way out takes the changes back (#902)", "[ui][settings]") {
    const auto right = [](Fixture& g, render::Point p) {
        return g.screen.handle(mouse(kDown, p, ui::MouseButton::right)).kind;
    };
    const auto character = [](char c) {
        ui::InputEvent e = key(ui::Key::character);
        e.character = c;
        return e;
    };
    ui::InputEvent f10 = key(ui::Key::function);
    f10.number = 10;
    ComfortSettings opened;
    opened.music_volume = 30;
    // One way out after two changes: whether the page closed, and what the program was told last.
    struct Left {
        bool closed = false;
        bool accepted = false;
        ComfortSettings values{};
    };
    using Way = std::function<Kind(Fixture&)>;
    const auto leave = [&](Language language, const Way& way) {
        ComfortSettings start = opened;
        start.language = language;
        Fixture f(start, nullptr, one_page(ui::SettingsPage::sound));
        f.screen.handle(key(ui::Key::down));
        f.screen.handle(key(ui::Key::down));  // the music, below the volume of everything
        f.screen.handle(key(ui::Key::right));
        f.screen.handle(key(ui::Key::down));
        f.screen.handle(key(ui::Key::left));
        CHECK(f.changes == 2);
        const Kind kind = way(f);
        f.last.language = Language::english;
        return Left{kind == Kind::pop, f.finals == 1, f.last};
    };
    ComfortSettings changed = opened;
    changed.music_volume = 40;
    changed.effects_volume = 90;
    const auto button = [](ui::PageButton b) -> Way {
        return [b](Fixture& f) { return f.click(middle(f.at().button(b))); };
    };
    const auto pressed = [](ui::InputEvent e) -> Way { return [e](Fixture& f) { return f.screen.handle(e).kind; }; };
    using Ways = std::vector<std::pair<Language, Way>>;
    for (const auto& [language, way] : Ways{{Language::english, button(ui::PageButton::accept)},
                                            {Language::english, pressed(key(ui::Key::enter))},
                                            {Language::english, pressed(character('a'))},
                                            {Language::german, pressed(character('u'))}}) {
        const Left left = leave(language, way);
        CHECK(left.closed);
        CHECK(left.accepted);
        CHECK(left.values == changed);
    }
    const Way beside = [&](Fixture& f) { return right(f, {5, 5}); };
    const Way heading = [&](Fixture& f) { return right(f, middle(f.at().line(0))); };
    // Default changes the page only until it is cancelled.
    const Way after_default = [&](Fixture& f) {
        f.click(middle(f.at().button(ui::PageButton::standard)));
        CHECK(f.last.music_volume == kVolumeAuto);
        return f.screen.handle(key(ui::Key::escape)).kind;
    };
    for (const auto& [language, way] : Ways{{Language::english, button(ui::PageButton::cancel)},
                                            {Language::english, pressed(key(ui::Key::escape))},
                                            {Language::english, pressed(f10)},
                                            {Language::english, pressed(character('c'))},
                                            {Language::german, pressed(character('a'))},
                                            {Language::english, beside},
                                            {Language::english, heading},
                                            {Language::english, after_default}}) {
        const Left left = leave(language, way);
        CHECK(left.closed);
        CHECK_FALSE(left.accepted);
        CHECK(left.values == opened);
    }
    // The left button beside the page closes it only as long as nothing is changed.
    const Left stays = leave(Language::english, [](Fixture& f) {
        CHECK(f.screen.click_sound({5, 5}) == ui::ClickSound::none);
        return f.click({5, 5});
    });
    CHECK_FALSE(stays.closed);
    CHECK(stays.values == changed);
    Fixture f;
    CHECK(f.screen.click_sound({5, 5}) == ui::ClickSound::field);
    CHECK(f.click({5, 5}) == Kind::pop);
    CHECK(f.changes + f.finals == 0);
    CHECK(Fixture{}.click({f.at().panel().at.x + 30, f.at().panel().at.y + 15}) == Kind::stay);  // the title
    // Letters: D (S in German) sets the page back, a letter of no button does nothing.
    ComfortSettings quiet;
    quiet.music_volume = 0;
    Fixture d(quiet, nullptr, one_page(ui::SettingsPage::sound));
    CHECK(d.screen.handle(character('x')).kind == Kind::stay);
    CHECK(d.changes == 0);
    CHECK(d.screen.handle(character('d')).kind == Kind::stay);
    CHECK(d.last.music_volume == kVolumeAuto);
}

TEST_CASE("settings: what Cancel does is the program's, once, and only after a change (#902)", "[ui][settings]") {
    Fixture f;
    int undone = 0;
    f.screen.set_cancel([&] { ++undone; });
    CHECK(f.screen.handle(key(ui::Key::escape)).kind == Kind::pop);
    CHECK(undone == 0);
    Fixture g;
    g.screen.set_cancel([&] { ++undone; });
    // A change from a window the page opened counts too (the rules, the keys).
    g.screen.change([](ComfortSettings& v) { v.last_rules_remake = std::vector<std::string>{}; });
    CHECK(g.screen.handle(key(ui::Key::escape)).kind == Kind::pop);
    CHECK(undone == 1);
    CHECK(g.finals == 0);
    CHECK(g.changes == 1);
    CHECK_FALSE(g.screen.values().last_rules_remake);
}

TEST_CASE("settings: the help of the rows and of the keys", "[ui][settings]") {
    const auto right = [](Fixture& g, render::Point p) {
        return g.screen.handle(mouse(kDown, p, ui::MouseButton::right));
    };
    // On a row it asks for the help box instead.
    auto art = std::make_shared<ui::MetalArt>();
    art->help = std::make_shared<ui::HelpBoxArt>();
    ComfortSettings german;
    german.language = Language::german;
    Fixture b(german, art, one_page(ui::SettingsPage::sound));
    ui::Transition t = right(b, middle(b.at().line(b.line_of("music_volume"))));
    REQUIRE(t.kind == Kind::push);
    const auto* help = dynamic_cast<const ui::HelpBoxScreen*>(t.next.get());
    REQUIRE(help != nullptr);
    CHECK(help->title() == "Musik");
    CHECK(help->text() == row_of("music_volume").help.de);
    // F1: what the keys do.
    ui::InputEvent f1 = key(ui::Key::function);
    f1.number = 1;
    t = b.screen.handle(f1);
    REQUIRE(t.kind == Kind::push);
    help = dynamic_cast<const ui::HelpBoxScreen*>(t.next.get());
    REQUIRE(help != nullptr);
    CHECK(help->title() == "Tasten");
    CHECK(b.finals == 0);
    CHECK_FALSE(b.screen.opaque());  // the screen below stays visible
}

TEST_CASE("settings: a list with few rows needs no scroll bar", "[ui][settings]") {
    ui::SettingsList list{
        .title = {"T", "T"},
        .rows = {ui::switch_row("a", {"A", "A"}, {"a", "a"}, &ComfortSettings::skip_intro),
                 ui::switch_row("b", {"B", "B"}, {"b", "b"}, &ComfortSettings::overlays, &OverlaySettings::arrivals)}};
    list.rows[0].heading = list.rows[1].heading = {"H", "U"};
    ui::SettingsScreen screen(nullptr, {}, nullptr, std::move(list));
    CHECK_FALSE(screen.scroller().scrolls());
    REQUIRE(screen.line_at(0)->heading);
    CHECK(screen.line_at(0)->heading->de == "U");
    CHECK(screen.line_at(3) == nullptr);
    screen.handle(mouse(kDown, middle(screen.layout().line(2))));
    CHECK(screen.values().overlays.arrivals);
    CHECK(screen.click_sound(middle(screen.layout().line(3))) == ui::ClickSound::none);
    ui::Surface s;
    screen.draw(s);  // without pictures it draws nothing
    CHECK(s.pixels().at({320, 240}) == 0);
}

TEST_CASE("settings: the widescreen row has the three ways and three shapes (#164, #2934)", "[ui][settings]") {
    const ui::SettingRow& row = row_of("widescreen");
    ComfortSettings v;
    CHECK(v.widescreen == Widescreen::fill);
    CHECK(ui::setting_choice_label(v, row).en == "Fill");
    CHECK(ui::step_setting(v, row, -1));
    CHECK(v.widescreen == Widescreen::crisp);
    CHECK(ui::setting_choice_label(v, row).en == "Crisp");
    Fixture f;
    const render::Point at = middle(f.at().line(f.line_of("widescreen")));
    for (const Widescreen expected : {Widescreen::shape_16_9, Widescreen::shape_21_9, Widescreen::shape_32_9,
                                      Widescreen::off, Widescreen::crisp, Widescreen::fill}) {  // a click: the next one
        f.click(at);
        CHECK(f.screen.values().widescreen == expected);
    }
}

TEST_CASE("settings: the row 'other copy of the game' asks the app, it changes no value", "[ui][settings]") {
    Fixture f;
    std::vector<std::string> asked;
    f.screen.set_action_handler([&asked](std::string_view action) {
        asked.emplace_back(action);
        return ui::Transition::stay();
    });
    const std::size_t line = f.line_of("open:import");
    REQUIRE(line < f.at().visible());
    // A click on the row, and Space with the row chosen by the keys, both ask once; nothing is "changed".
    f.click(middle(f.at().line(line)));
    REQUIRE(asked.size() == 1);
    CHECK(asked[0] == "import");
    CHECK(f.changes == 0);
    f.screen.handle(key(ui::Key::space));
    CHECK(asked.size() == 2);
    // Without a handler (a screen of a test, Classic has no settings screen) the row does nothing.
    Fixture bare;
    CHECK(bare.click(middle(bare.at().line(bare.line_of("open:import")))) == Kind::stay);
    CHECK(bare.changes == 0);
    // The question comes with the row's own help text in both languages.
    const ui::SettingRow& row = row_of("open:import");
    CHECK(row.kind == ui::SettingKind::action);
    CHECK_FALSE(row.help.de.empty());
}

TEST_CASE("settings: the old monitor rows and what the program says about them (#307)", "[ui][settings][monitor]") {
    ComfortSettings v = default_comfort_settings();
    const std::vector<ui::SettingRow> rows = one_page(ui::SettingsPage::graphics).rows;
    std::vector<std::size_t> monitor;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        if (rows[i].topic == "monitor") {
            monitor.push_back(i);
        }
    }
    REQUIRE(monitor.size() == 7);
    const ui::SettingRow& look = rows[monitor.front()];
    CHECK(look.kind == ui::SettingKind::choice);
    CHECK(ui::step_setting(v, look, 0));
    CHECK(v.monitor.preset == MonitorPreset::light);
    const ui::SettingRow& curve = rows[monitor[5]];
    CHECK(rows[monitor.back()].key == "monitor_tone");
    CHECK(curve.get(v) == 0);
    CHECK(ui::step_setting(v, curve, 1));
    CHECK(v.monitor.preset == MonitorPreset::own);
    CHECK(v.monitor.values() == MonitorValues{30, 0, 20, 20, 10});

    ui::SettingsScreen screen(nullptr, v, {}, one_page(ui::SettingsPage::graphics));
    CHECK(screen.explanation(monitor.front()).in(Language::english) == look.help.in(Language::english));
    screen.set_note([](const ui::SettingRow& row) -> std::optional<ui::Bilingual> {
        return row.topic == "monitor" ? std::optional{ui::Bilingual{"no card", "keine Karte"}} : std::nullopt;
    });
    CHECK(screen.explanation(monitor.back()).in(Language::german) == "keine Karte");
    CHECK(screen.explanation(0).in(Language::english) == rows[0].help.in(Language::english));
}

TEST_CASE("settings: a volume that is dragged stays where it is when a box opens over it (#911)", "[ui][settings]") {
    const auto art = std::make_shared<ui::MetalArt>();
    art->help = std::make_shared<const ui::HelpBoxArt>();
    // The box that a right click or F1 opens gets the release of the left button.
    for (const bool by_key : {false, true}) {
        CAPTURE(by_key);
        Fixture f({}, art, one_page(ui::SettingsPage::sound));
        const std::size_t v = f.line_of("music_volume");
        const render::Rect bar = f.at().volume(v);
        f.screen.handle(mouse(kDown, {bar.x + bar.w / 2, bar.y + 3}));
        const int chosen = f.screen.values().music_volume;
        CHECK(chosen == 50);
        ui::InputEvent f1 = key(ui::Key::function);
        f1.number = 1;
        const auto opened = f.screen.handle(by_key ? f1 : mouse(kDown, middle(f.at().line(v)), ui::MouseButton::right));
        REQUIRE(opened.kind == Kind::push);
        f.screen.handle(mouse(kMove, {bar.x + 2, bar.y + 90}));
        CHECK(f.screen.values().music_volume == chosen);
    }
}

TEST_CASE("settings: Down without a mark goes on from what is in sight, not from the top (#1391)", "[ui][settings]") {
    Fixture f;
    f.screen.handle(key(ui::Key::page_down));
    REQUIRE_FALSE(f.screen.focus());
    const std::size_t scrolled = f.screen.scroller().first();
    REQUIRE(scrolled > 1);
    f.screen.handle(key(ui::Key::down));
    CHECK(f.screen.focus().value_or(0) > 0);
    CHECK(f.screen.scroller().first() + 1 >= scrolled);  // at most the heading above it comes into sight
}

TEST_CASE("settings: after a page of scrolling Space changes a row in sight (#1387)", "[ui][settings]") {
    // Whether the marked row is one of the lines shown.
    const auto in_sight = [](const ui::SettingsScreen& s) {
        for (std::size_t v = 0; v < s.layout().visible(); ++v) {
            const ui::SettingsLine* line = s.line_at(v);
            if (line != nullptr && !line->heading && line->row == s.focus()) {
                return true;
            }
        }
        return false;
    };
    Fixture f;
    f.screen.handle(key(ui::Key::page_down));
    CHECK_FALSE(f.screen.focus());  // no mark before, none after
    f.screen.handle(key(ui::Key::home));
    f.screen.handle(key(ui::Key::down));
    REQUIRE(f.screen.focus() == 0);
    for (const ui::Key k : {ui::Key::page_down, ui::Key::end, ui::Key::page_up, ui::Key::home, ui::Key::end}) {
        f.screen.handle(key(k));
        INFO("key " << static_cast<int>(k) << ", first line " << f.screen.scroller().first());
        CHECK(in_sight(f.screen));
    }
    const ui::SettingRow& first = f.screen.rows()[0];
    const auto before = first.get(f.screen.values());
    f.screen.handle(key(ui::Key::space));
    CHECK(first.get(f.screen.values()) == before);
    // The scroll bar pulled to the top as well.
    const render::Rect track = f.screen.scroller().track();
    f.screen.handle(mouse(kDown, {track.x + 5, track.y + track.h / 2}));
    f.screen.handle(mouse(kMove, {track.x + 5, track.y}));
    f.screen.handle(mouse(kUp, {track.x + 5, track.y}));
    REQUIRE(f.screen.scroller().first() == 0);
    CHECK(in_sight(f.screen));
}

TEST_CASE("lost press: settings (#1507)", "[ui][lost-press]") {
    int acts = 0;
    lost_press::check<ui::SettingsScreen>(
        [&] {
            return std::make_unique<ui::SettingsScreen>(
                nullptr, ComfortSettings{}, [&acts](const ComfortSettings&, bool) { ++acts; }, all_pages());
        },
        {.acts = [&acts] { return acts; }});
    lost_press::check<ui::SettingsScreen>(
        [&] {
            return std::make_unique<ui::SettingsScreen>(
                nullptr, ComfortSettings{}, [&acts](const ComfortSettings&, bool) { ++acts; },
                one_page(ui::SettingsPage::sound));
        },
        {.acts = [&acts] { return acts; }});
}

TEST_CASE("settings: the bars of clicks and films move with that of the effects until they are set (#1873)",
          "[ui][settings]") {
    Fixture f({}, nullptr, one_page(ui::SettingsPage::sound));
    std::vector<std::string_view> order;
    for (const ui::SettingRow& row : f.screen.rows()) {
        order.push_back(row.key);
    }
    REQUIRE(order.size() >= 5);
    order.resize(5);
    CHECK(order == std::vector<std::string_view>{"master_volume", "music_volume", "effects_volume", "clicks_volume",
                                                 "films_volume"});
    const auto shown = [&](std::string_view name) { return row_of(name).get(f.screen.values()); };
    CHECK(shown("clicks_volume") == 100);
    const render::Rect bar = f.at().volume(f.line_of("effects_volume"));
    f.click({bar.x + bar.w / 2, bar.y + 3});
    CHECK(shown("effects_volume") == 50);
    CHECK(shown("clicks_volume") == 50);
    CHECK(shown("films_volume") == 50);
    CHECK(f.last.clicks_volume == kVolumeAuto);
    // A step from what the bar shows; from then on it stays where the player has put it.
    ComfortSettings values = f.last;
    CHECK(ui::step_setting(values, row_of("clicks_volume"), -1));
    CHECK(values.clicks_volume == 40);
    values.effects_volume = 90;
    CHECK(row_of("clicks_volume").get(values) == 40);
    CHECK(row_of("films_volume").get(values) == 90);
    row_of("clicks_volume").reset.value()(values);
    CHECK(row_of("clicks_volume").get(values) == 90);
}

// The windows of the settings follow the held button themselves, in Classic as well (#2437).
TEST_CASE("settings: a volume and a button of the menu follow the held button in Classic",
          "[ui][settings][classic][clicks]") {
    using openmoo2::test::mouse_part;
    ui::ScreenStack stack;
    stack.set_original_keys([] { return true; });
    stack.push(std::make_unique<openmoo2::test::Ground>());
    auto made =
        std::make_unique<ui::SettingsScreen>(nullptr, ComfortSettings{}, nullptr, one_page(ui::SettingsPage::sound));
    const ui::SettingsScreen& page = *made;
    stack.push(std::move(made));
    std::size_t line = 0;
    while (line < page.layout().visible() && (page.line_at(line) == nullptr || page.line_at(line)->heading ||
                                              page.rows()[page.line_at(line)->row].key != "music_volume")) {
        ++line;
    }
    REQUIRE(line < page.layout().visible());
    const render::Rect bar = page.layout().volume(line);
    mouse_part(stack, kDown, {bar.x + bar.w / 2, bar.y + 3});
    CHECK(page.values().music_volume == 50);
    mouse_part(stack, kMove, {bar.x + bar.w / 4, bar.y + 3});
    const int quarter = page.values().music_volume;
    CHECK(quarter < 40);
    mouse_part(stack, kUp, {bar.x + bar.w / 4, bar.y + 3});
    CHECK(page.values().music_volume == quarter);

    auto art = std::make_shared<ui::OptionsScreenArt>();
    auto face = std::make_shared<render::Sprite>();
    face->size = {60, 20};
    for (auto& button : art->buttons) {
        button.front() = face;
    }
    int opened = 0;
    auto menu = std::make_unique<ui::OptionsScreen>(art, [&opened](ui::MenuWord) {
        ++opened;
        return ui::Transition::stay();
    });
    const ui::OptionsScreen& buttons = *menu;
    stack.push(std::move(menu));
    render::Point on{0, 0};
    while (on.y < 480 && !buttons.word_at(on)) {
        on = on.x < 639 ? render::Point{on.x + 1, on.y} : render::Point{0, on.y + 1};
    }
    REQUIRE(buttons.word_at(on));
    mouse_part(stack, kDown, on);
    CHECK(buttons.active());  // it looks pressed
    CHECK(opened == 0);
    mouse_part(stack, kUp, on);
    CHECK(opened == 1);
}

namespace {

// One notch or more of the wheel over `at`; up is positive.
ui::InputEvent wheel_at(render::Point at, int rows) {
    ui::InputEvent e = mouse(ui::InputEvent::Type::mouse_wheel, at);
    e.wheel = rows;
    return e;
}
// Places on a line: over its value at the right, and over its text.
render::Point on_value(const ui::SettingsLayout& at, std::size_t line) {
    return {at.volume(line).x + 30, middle(at.line(line)).y};
}
render::Point on_text(const ui::SettingsLayout& at, std::size_t line) {
    return {at.line(line).x + 60, middle(at.line(line)).y};
}
ComfortSettings with_wheel() {
    ComfortSettings s;
    s.comforts.wheel_settings = true;
    return s;
}

}  // namespace

TEST_CASE("settings wheel: off at first, and then it only scrolls (#2982)", "[ui][settings][wheel]") {
    CHECK_FALSE(default_comfort_settings().comforts.wheel_settings);
    Fixture f;
    const std::size_t v = f.line_of("pointer_scale");
    const std::size_t first = f.screen.scroller().first();
    REQUIRE(first > 0);
    f.screen.handle(wheel_at(on_value(f.at(), v), 1));
    CHECK(f.changes == 0);
    CHECK(f.screen.scroller().first() < first);
}

TEST_CASE("settings wheel: over a value it changes that one by a step for each notch, up to both ends (#2982)",
          "[ui][settings][wheel]") {
    Fixture f(with_wheel());
    const std::size_t v = f.line_of("pointer_scale");
    const std::size_t first = f.screen.scroller().first();
    const render::Point at = on_value(f.at(), v);
    f.screen.handle(wheel_at(at, 1));
    CHECK(f.last.pointer_size == 125);
    CHECK(f.screen.focus() == f.screen.line_at(v)->row);
    f.screen.handle(wheel_at(at, 2));
    CHECK(f.last.pointer_size == 200);
    CHECK(f.changes == 2);
    f.screen.handle(wheel_at(at, 1));  // the end: neither round nor on with scrolling
    CHECK(f.changes == 2);
    f.screen.handle(wheel_at(at, -1));
    CHECK(f.last.pointer_size == 150);
    f.screen.handle(wheel_at(at, -20));
    CHECK(f.last.pointer_size == 50);
    f.screen.handle(wheel_at(at, -1));
    CHECK(f.last.pointer_size == 50);
    CHECK(f.screen.scroller().first() == first);

    // A volume goes by its segments.
    const std::size_t volume = f.line_of("music_volume");
    f.screen.handle(wheel_at(on_value(f.at(), volume), -3));
    CHECK(f.last.music_volume == 70);
    f.screen.handle(wheel_at(on_value(f.at(), volume), 9));
    CHECK(f.last.music_volume == 100);
}

TEST_CASE("settings wheel: over the text, a switch or an action it scrolls (#2982)", "[ui][settings][wheel]") {
    for (const auto& [key_name, text] : {std::pair<std::string_view, bool>{"pointer_scale", true},
                                         {"music_volume", true},
                                         {"wheel_lists", false},
                                         {"open:keys", false}}) {
        CAPTURE(key_name);
        Fixture f(with_wheel());
        const std::size_t v = f.line_of(key_name);
        const std::size_t first = f.screen.scroller().first();
        bool asked = false;
        f.screen.set_action_handler([&asked](std::string_view) {
            asked = true;
            return ui::Transition::stay();
        });
        const render::Point at = text ? on_text(f.at(), v) : on_value(f.at(), v);
        f.screen.handle(wheel_at(at, first > 0 ? 1 : -1));
        CHECK(f.changes == 0);
        CHECK_FALSE(asked);
        CHECK(f.screen.scroller().first() != first);
    }
}

// A row slides under the resting pointer while the page is scrolled: it must not change by accident.
TEST_CASE("settings wheel: a run goes on with what it has begun until the pointer moves (#2982)",
          "[ui][settings][wheel]") {
    Fixture f(with_wheel());
    const std::size_t v = f.line_of("wheel_lists");
    const render::Point at = on_value(f.at(), v);
    for (int notch = 0; notch < 60; ++notch) {
        f.screen.handle(wheel_at(at, 1));
    }
    for (int notch = 0; notch < 60; ++notch) {
        f.screen.handle(wheel_at(at, -1));
    }
    CHECK(f.changes == 0);
    f.screen.handle(key(ui::Key::home));
    const std::size_t size = f.line_of("pointer_scale");
    f.screen.handle(mouse(kMove, on_value(f.at(), size)));
    f.screen.handle(wheel_at(on_value(f.at(), size), 1));
    CHECK(f.changes == 1);
}

TEST_CASE("settings wheel: a dimmed row keeps its value (#2982)", "[ui][settings][wheel]") {
    Fixture f(with_wheel());
    f.screen.set_lock([](const ui::SettingRow& row) {
        return row.key == "pointer_scale" ? std::optional{ui::Bilingual{"no", "nein"}} : std::nullopt;
    });
    const std::size_t v = f.line_of("pointer_scale");
    f.screen.handle(wheel_at(on_value(f.at(), v), 1));
    f.screen.handle(wheel_at(on_value(f.at(), v), -1));
    CHECK(f.changes == 0);
}

// What gives the window another size changes once for each picture the player sees, as quick as the wheel may turn.
TEST_CASE("settings wheel: the window gets one change for each picture (#2982)", "[ui][settings][wheel]") {
    ComfortSettings start = with_wheel();
    int size = 2;
    int set = 0;
    constexpr std::array<ui::SettingChoice, 5> kSizes{
        {{0, {"a", "a"}}, {1, {"b", "b"}}, {2, {"c", "c"}}, {3, {"d", "d"}}, {4, {"e", "e"}}}};
    ui::SettingRow row{"resolution",
                       SettingKind::choice,
                       {"Size", "Größe"},
                       {"help", "Hilfe"},
                       [&size](const ComfortSettings&) { return size; },
                       [&size, &set](ComfortSettings&, int n) {
                           size = n;
                           ++set;
                       },
                       kSizes};
    row.window = true;
    row.falls = true;
    row.reset = std::function<void(ComfortSettings&)>{};  // or the page asks for its default, too
    Fixture f(start, nullptr, {.title = {"Page", "Seite"}, .rows = {row}});
    const render::Point at = on_value(f.at(), f.line_of("resolution"));
    f.screen.handle(wheel_at(at, 3));
    f.screen.handle(wheel_at(at, 3));
    CHECK(set == 1);
    CHECK(size == 1);  // the largest comes first in such a list, and up means larger
    ui::Surface surface;
    f.screen.draw(surface);
    f.screen.handle(wheel_at(at, -1));
    CHECK(size == 2);
}

TEST_CASE("settings wheel: never in Classic (#2982)", "[core][settings][classic][wheel]") {
    const ComfortSettings on = with_wheel();
    CHECK(effective_comfort_settings(on, false).comforts.wheel_settings);
    CHECK_FALSE(effective_comfort_settings(on, true).comforts.wheel_settings);
    CHECK(parse_comfort_settings(format_comfort_settings(on)).settings.comforts.wheel_settings);
}
