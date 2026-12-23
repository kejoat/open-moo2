// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The settings dialog (#161, #233): its table of rows, the layout, clicks, keys and scrolling. No game data: without
// pictures the screen works the same and draws nothing.
#include "openmoo2/ui/settings_screen.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <string_view>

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

// The dialog's row with that English label.
const ui::SettingRow& row_named(std::string_view english) {
    const auto& rows = ui::settings_rows();
    const auto it =
        std::find_if(rows.begin(), rows.end(), [&](const ui::SettingRow& r) { return r.label.en == english; });
    REQUIRE(it != rows.end());
    return *it;
}

// The settings the dialog reported, and how often.
struct Fixture {
    int changes = 0;
    int finals = 0;
    ComfortSettings last{};
    ui::SettingsScreen screen;
    explicit Fixture(ComfortSettings initial = {}, std::shared_ptr<const ui::MetalArt> art = nullptr)
        : screen(std::move(art), std::move(initial), [this](const ComfortSettings& v, bool final) {
              (final ? finals : changes)++;
              last = v;
          }) {}
    // The visible line of a row, scrolled into view.
    std::size_t line_of(std::string_view english) {
        screen.handle(key(ui::Key::home));
        for (int page = 0; page < 10; ++page) {
            for (std::size_t v = 0; v < ui::kSettingsLinesVisible; ++v) {
                const ui::SettingsLine* line = screen.line_at(v);
                if (line != nullptr && !line->heading && ui::settings_rows()[line->row].label.en == english) {
                    return v;
                }
            }
            screen.handle(key(ui::Key::page_down));
        }
        FAIL_CHECK("no line for " << english);
        return ui::kSettingsLinesVisible;
    }
    Kind click(render::Point p) {
        const Kind down = screen.handle(mouse(kDown, p)).kind;
        const Kind up = screen.handle(mouse(kUp, p)).kind;
        return down == Kind::stay ? up : down;
    }
};

}  // namespace

TEST_CASE("settings: every row of the table is complete", "[ui][settings]") {
    const auto& rows = ui::settings_rows();
    REQUIRE(rows.size() >= 14);
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const ui::SettingRow& r = rows[i];
        INFO(r.label.en);
        CHECK_FALSE(r.label.en.empty());
        CHECK_FALSE(r.label.de.empty());
        CHECK_FALSE(r.help.en.empty());
        CHECK_FALSE(r.help.de.empty());
        CHECK((r.kind == SettingKind::choice) == !r.choices.empty());
        CHECK(std::is_sorted(r.choices.begin(), r.choices.end(),
                             [](const ui::SettingChoice& a, const ui::SettingChoice& b) { return a.value < b.value; }));
        CHECK_FALSE(ui::setting_group_title(r.group).en.empty());
        CHECK_FALSE(ui::setting_group_title(r.group).de.empty());
        if (i > 0) {
            CHECK(rows[i - 1].group <= r.group);  // one heading per group
        }
        if (r.kind == SettingKind::action) {  // no value: it only names what it asks the app to do
            CHECK_FALSE(r.action.empty());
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
        CHECK(v == ComfortSettings{});
    }
}

TEST_CASE("settings: steps of volumes, choices and switches", "[ui][settings]") {
    ComfortSettings v;
    const ui::SettingRow& music = row_named("Music");
    CHECK_FALSE(ui::step_setting(v, music, +1));  // already 100
    CHECK(ui::step_setting(v, music, -1));
    CHECK(v.music_volume == 90);
    v.music_volume = 45;
    CHECK(ui::step_setting(v, music, +1));
    CHECK(v.music_volume == 50);
    v.music_volume = 45;
    CHECK(ui::step_setting(v, music, -1));
    CHECK(v.music_volume == 40);
    const ui::SettingRow& fades = row_named("Screen fades");
    CHECK(ui::step_setting(v, fades, -1));
    CHECK(v.fade_speed == 50);
    CHECK(ui::step_setting(v, fades, -1));
    CHECK(v.fade_speed == 0);
    CHECK_FALSE(ui::step_setting(v, fades, -1));
    const ui::SettingRow& pace = row_named("Animations");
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
    const ui::SettingRow& intro = row_named("Skip the intro");
    CHECK(ui::step_setting(v, intro, +1));
    CHECK(v.skip_intro);
    CHECK_FALSE(ui::step_setting(v, intro, +1));
    CHECK(ui::step_setting(v, intro, 0));
    CHECK_FALSE(v.skip_intro);
    const ui::SettingRow& language = row_named("Language");
    CHECK(ui::step_setting(v, language, 0));
    CHECK(v.language == Language::german);
    CHECK(ui::setting_choice_label(v, language).de == "Deutsch");
}

TEST_CASE("settings: the row for colour blindness sets the switches below it and shows an own mix (#463)",
          "[ui][settings][access]") {
    ComfortSettings v;
    const ui::SettingRow& sight = row_named("Colour blindness");
    const ui::SettingRow& signs = row_named("Signs beside the colours");
    const ui::SettingRow& lines = row_named("Blue and orange lines");
    CHECK(ui::setting_choice_label(v, sight).en == "No help");
    CHECK(ui::step_setting(v, sight, +1));
    CHECK(ui::setting_choice_label(v, sight).de == "Rot-Grün");
    CHECK((signs.get(v) == 1 && lines.get(v) == 1));
    CHECK(ui::step_setting(v, signs, 0));
    CHECK(ui::setting_choice_label(v, sight).en == "Own choice");
    CHECK_FALSE(ui::step_setting(v, sight, +1));  // an own mix is not offered as a value
    CHECK(ui::step_setting(v, sight, 0));         // a click starts again at "no help"
    CHECK(v == ComfortSettings{});
    CHECK_FALSE(ui::step_setting(v, sight, -1));
}

TEST_CASE("settings: everything lies inside the dialog and nothing overlaps", "[ui][settings]") {
    const render::Rect panel = ui::kSettingsPanel.rect();
    CHECK(panel.x >= 0);
    CHECK(panel.y >= 0);
    CHECK(panel.x + panel.w <= 640);
    CHECK(panel.y + panel.h <= 480);
    const render::Rect list = ui::kSettingsPanel.list();
    const auto within = [](render::Rect r, render::Rect outer) { return render::intersect(r, outer) == r; };
    CHECK(within(list, panel));
    CHECK(within(ui::settings_line_rect(0), list));
    CHECK(within(ui::settings_line_rect(ui::kSettingsLinesVisible - 1), list));
    CHECK(within(ui::settings_scroll_rect(), list));
    CHECK(within(ui::settings_volume_rect(3), ui::settings_line_rect(3)));
    CHECK(render::intersect(ui::settings_line_rect(0), ui::settings_scroll_rect()).empty());
    for (std::size_t i = 0; i < 2; ++i) {
        CHECK(within(ui::settings_button_rect(i), panel));
        CHECK(render::intersect(ui::settings_button_rect(i), list).empty());
    }
    CHECK(render::intersect(ui::settings_button_rect(0), ui::settings_button_rect(1)).empty());
}

TEST_CASE("settings: clicks switch, cycle and set volumes", "[ui][settings]") {
    Fixture f;
    const auto fades = ui::settings_line_rect(f.line_of("Screen fades"));
    f.click(middle(fades));
    CHECK(f.last.fade_speed == 200);
    f.click(middle(fades));
    CHECK(f.last.fade_speed == 0);
    const auto videos = ui::settings_line_rect(f.line_of("Enlarge videos"));
    f.click({videos.x + 4, videos.y + 4});  // on the switch itself
    CHECK(f.last.video_letterbox);
    f.click(middle(videos));
    CHECK_FALSE(f.last.video_letterbox);

    const render::Rect bar = ui::settings_volume_rect(f.line_of("Sound effects"));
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
    f.click({ui::settings_line_rect(0).x + 40, bar.y + 4});
    CHECK(f.changes == before);
    CHECK(f.finals == 0);
}

TEST_CASE("settings: the map overlays have a row each (#170)", "[ui][settings]") {
    Fixture f;
    for (const std::string_view name :
         {"Scanner range", "Colonies per star", "Ships per fleet", "Arrival of fleets", "Growth in the colony list"}) {
        f.click(middle(ui::settings_line_rect(f.line_of(name))));
    }
    CHECK(f.last.overlays == OverlaySettings{true, true, true, true, true});
}

TEST_CASE("settings: every switch of the comforts and of the further overlays has a row (#234)",
          "[ui][settings][comforts]") {
    Fixture f;
    const ComfortSettings fresh;
    int expected = 0;
    const auto click_row = [&](std::string_view name, ui::SettingGroup group) {
        INFO(name);
        CHECK(row_named(name).group == group);
        f.click(middle(ui::settings_line_rect(f.line_of(name))));
        CHECK(f.changes == ++expected);
    };
    for (const ComfortFlag& flag : kComfortFlags) {
        click_row(flag.english, ui::SettingGroup::controls);
        CHECK(f.last.comforts.*(flag.member) != fresh.comforts.*(flag.member));
        CHECK(row_named(flag.english).label.de == flag.german);
        CHECK(row_named(flag.english).help.en == flag.help_english);
        CHECK(row_named(flag.english).help.de == flag.help_german);
    }
    for (const OverlayFlag& flag : kMoreOverlayFlags) {
        click_row(flag.english, ui::SettingGroup::overlays);
        CHECK(f.last.overlays.*(flag.member) != fresh.overlays.*(flag.member));
        CHECK(row_named(flag.english).label.de == flag.german);
        CHECK(row_named(flag.english).help.en == flag.help_english);
        CHECK(row_named(flag.english).help.de == flag.help_german);
    }
    click_row("Auto-save files to keep", ui::SettingGroup::game);
    CHECK(f.last.comforts.autosave_slots == fresh.comforts.autosave_slots + 1);
    CHECK(f.screen.values() == f.last);
    // Defaults brings all of them back.
    f.click(middle(ui::settings_button_rect(0)));
    CHECK(f.last == fresh);
}

TEST_CASE("settings: Defaults keeps the save folder and the switches of the GAME menu (#236)", "[ui][settings]") {
    Fixture f;
    CHECK(std::ranges::none_of(ui::settings_rows(),
                               [](const ui::SettingRow& r) { return r.label.en == "Ship initiative"; }));
    ComfortSettings v;
    v.save_dir = "somewhere";
    v.game.ship_initiative = true;
    v.music_volume = 10;
    ComfortSettings last;
    ui::SettingsScreen screen(nullptr, v, [&](const ComfortSettings& now, bool) { last = now; });
    ui::InputEvent e;
    e.button = ui::MouseButton::left;
    e.pos = middle(ui::settings_button_rect(0));
    e.type = ui::InputEvent::Type::mouse_down;
    screen.handle(e);
    e.type = ui::InputEvent::Type::mouse_up;
    screen.handle(e);
    CHECK(last.music_volume == 100);
    CHECK(last.save_dir == "somewhere");
    CHECK(last.game.ship_initiative);
}

TEST_CASE("settings: the number of auto-save files stays in its range", "[ui][settings][comforts]") {
    ComfortSettings v;
    const ui::SettingRow& row = row_named("Auto-save files to keep");
    CHECK_FALSE(ui::step_setting(v, row, -1));
    for (int i = kAutosaveSlotsMin; i < kAutosaveSlotsMax; ++i) {
        CHECK(ui::step_setting(v, row, +1));
        CHECK(v.comforts.autosave_slots == i + 1);
    }
    CHECK_FALSE(ui::step_setting(v, row, +1));
    CHECK(ui::step_setting(v, row, 0));  // a click goes around
    CHECK(v.comforts.autosave_slots == kAutosaveSlotsMin);
}

TEST_CASE("settings: keys move, change, scroll and leave", "[ui][settings]") {
    Fixture f;
    CHECK_FALSE(f.screen.focus());
    f.screen.handle(key(ui::Key::space));  // nothing chosen yet
    CHECK(f.changes == 0);
    f.screen.handle(key(ui::Key::down));
    CHECK(f.screen.focus() == 0);
    f.screen.handle(key(ui::Key::left));
    CHECK(f.last.music_volume == 90);
    CHECK(f.changes == 1);
    for (std::size_t i = 0; i < ui::settings_rows().size() + 3; ++i) {
        f.screen.handle(key(ui::Key::down));
    }
    CHECK(f.screen.focus() == ui::settings_rows().size() - 1);
    const auto& s = f.screen.scroller();
    CHECK(s.first() + s.visible() == ui::settings_lines(ui::settings_rows()).size());  // the last line is in view
    f.screen.handle(key(ui::Key::home));
    CHECK(s.first() == 0);
    CHECK(f.screen.handle(key(ui::Key::escape)).kind == Kind::pop);
    CHECK(f.finals == 1);
    CHECK(f.last.music_volume == 90);
    CHECK(Fixture{}.screen.handle(key(ui::Key::enter)).kind == Kind::pop);
    ui::InputEvent f10 = key(ui::Key::function);
    f10.number = 10;
    CHECK(Fixture{}.screen.handle(f10).kind == Kind::pop);
    f10.number = 1;
    CHECK(Fixture{}.screen.handle(f10).kind == Kind::stay);
}

TEST_CASE("settings: the wheel scrolls and the explanation follows the pointer", "[ui][settings]") {
    Fixture f;
    f.screen.handle(mouse(kMove, middle(ui::settings_line_rect(0))));
    CHECK_FALSE(f.screen.focus());  // a heading
    f.screen.handle(mouse(kMove, middle(ui::settings_line_rect(1))));
    CHECK(f.screen.focus() == 0);
    ui::InputEvent wheel = mouse(ui::InputEvent::Type::mouse_wheel, middle(ui::settings_line_rect(1)));
    wheel.wheel = -40;
    f.screen.handle(wheel);
    const std::size_t lines = ui::settings_lines(ui::settings_rows()).size();
    REQUIRE(lines > ui::kSettingsLinesVisible);
    CHECK(f.screen.scroller().first() == lines - ui::kSettingsLinesVisible);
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
    const render::Point defaults = middle(ui::settings_button_rect(0));
    CHECK(f.screen.click_sound(defaults) == ui::ClickSound::button);
    f.screen.handle(mouse(kDown, defaults));
    CHECK(f.changes == 0);  // a button acts on the release
    f.screen.handle(mouse(kUp, defaults));
    CHECK(f.last.music_volume == 100);
    CHECK(f.last.fade_speed == 100);
    CHECK(f.last.language == Language::german);  // no matter of taste: stays
    CHECK(f.last.last_rules_remake == s.last_rules_remake);
    CHECK(f.changes == 1);
    f.click(defaults);
    CHECK(f.changes == 1);
    CHECK(f.screen.click_sound(defaults) == ui::ClickSound::none);
}

TEST_CASE("settings: Accept, a click beside the dialog and the right button leave it", "[ui][settings]") {
    Fixture f;
    CHECK(f.click(middle(ui::settings_button_rect(1))) == Kind::pop);
    CHECK(f.finals == 1);
    CHECK(Fixture{}.click({5, 5}) == Kind::pop);
    CHECK(Fixture{}.click({ui::kSettingsPanel.at.x + 30, ui::kSettingsPanel.at.y + 15}) == Kind::stay);  // the title
    const auto right = [](Fixture& g, render::Point p) {
        return g.screen.handle(mouse(kDown, p, ui::MouseButton::right));
    };
    Fixture a;
    CHECK(right(a, {5, 5}).kind == Kind::pop);
    CHECK(a.finals == 1);
    // On a row it asks for the help box instead.
    auto art = std::make_shared<ui::MetalArt>();
    art->help = std::make_shared<ui::HelpBoxArt>();
    ComfortSettings german;
    german.language = Language::german;
    Fixture b(german, art);
    ui::Transition t = right(b, middle(ui::settings_line_rect(1)));
    REQUIRE(t.kind == Kind::push);
    const auto* help = dynamic_cast<const ui::HelpBoxScreen*>(t.next.get());
    REQUIRE(help != nullptr);
    CHECK(help->title() == "Musik");
    CHECK(help->text() == ui::settings_rows()[0].help.de);
    CHECK(b.finals == 0);
    CHECK_FALSE(b.screen.opaque());  // the screen below stays visible
}

TEST_CASE("settings: a table with few rows needs no scroll bar, a new row is one line", "[ui][settings]") {
    const std::vector<ui::SettingRow> rows{
        ui::switch_row(ui::SettingGroup::game, {"A", "A"}, {"a", "a"}, &ComfortSettings::skip_intro),
        ui::switch_row(ui::SettingGroup::game, {"B", "B"}, {"b", "b"}, &ComfortSettings::overlays,
                       &OverlaySettings::arrivals)};
    ui::SettingsScreen screen(nullptr, {}, nullptr, rows);
    CHECK_FALSE(screen.scroller().scrolls());
    CHECK(screen.line_at(0)->heading == ui::SettingGroup::game);
    CHECK(screen.line_at(3) == nullptr);
    screen.handle(mouse(kDown, middle(ui::settings_line_rect(2))));
    CHECK(screen.values().overlays.arrivals);
    CHECK(screen.click_sound(middle(ui::settings_line_rect(3))) == ui::ClickSound::none);
    ui::Surface s;
    screen.draw(s);  // without pictures it draws nothing
    CHECK(s.pixels().at({320, 240}) == 0);
}

TEST_CASE("settings: the widescreen row has three choices (#164)", "[ui][settings]") {
    const ui::SettingRow& row = row_named("Widescreen");
    ComfortSettings v;
    CHECK(v.widescreen == Widescreen::crisp);
    CHECK(ui::step_setting(v, row, +1));
    CHECK(v.widescreen == Widescreen::fill);
    CHECK(ui::setting_choice_label(v, row).en == "Fill");
    Fixture f;
    const render::Point at = middle(ui::settings_line_rect(f.line_of("Widescreen")));
    for (const Widescreen expected : {Widescreen::fill, Widescreen::off, Widescreen::crisp}) {  // a click: the next one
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
    const std::size_t line = f.line_of("Other copy of the game...");
    REQUIRE(line < ui::kSettingsLinesVisible);
    // A click on the row, and Space with the row chosen by the keys, both ask once; nothing is "changed".
    f.click(middle(ui::settings_line_rect(line)));
    REQUIRE(asked.size() == 1);
    CHECK(asked[0] == "import");
    CHECK(f.changes == 0);
    f.screen.handle(key(ui::Key::space));
    CHECK(asked.size() == 2);
    // Without a handler (a screen of a test, Classic has no settings screen) the row does nothing.
    Fixture bare;
    CHECK(bare.click(middle(ui::settings_line_rect(bare.line_of("Other copy of the game...")))) == Kind::stay);
    CHECK(bare.changes == 0);
    // The question comes with the row's own help text in both languages.
    const ui::SettingRow& row = row_named("Other copy of the game...");
    CHECK(row.kind == ui::SettingKind::action);
    CHECK_FALSE(row.help.de.empty());
}

TEST_CASE("settings: the old monitor rows and what the program says about them (#307)", "[ui][settings][monitor]") {
    ComfortSettings v = default_comfort_settings();
    const std::vector<ui::SettingRow>& rows = ui::settings_rows();
    std::vector<std::size_t> monitor;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        if (rows[i].group == ui::SettingGroup::monitor) {
            monitor.push_back(i);
        }
    }
    REQUIRE(monitor.size() == 6);
    const ui::SettingRow& look = rows[monitor.front()];
    CHECK(look.kind == ui::SettingKind::choice);
    CHECK(ui::step_setting(v, look, 0));
    CHECK(v.monitor.preset == MonitorPreset::light);
    const ui::SettingRow& curve = rows[monitor.back()];
    CHECK(curve.get(v) == 0);
    CHECK(ui::step_setting(v, curve, 1));
    CHECK(v.monitor.preset == MonitorPreset::own);
    CHECK(v.monitor.values() == MonitorValues{30, 0, 20, 20, 10});

    ui::SettingsScreen screen(nullptr, v, {});
    CHECK(screen.explanation(monitor.front()).in(Language::english) == look.help.in(Language::english));
    screen.set_note([](const ui::SettingRow& row) -> std::optional<ui::Bilingual> {
        return row.topic == "monitor" ? std::optional{ui::Bilingual{"no card", "keine Karte"}} : std::nullopt;
    });
    CHECK(screen.explanation(monitor.back()).in(Language::german) == "keine Karte");
    CHECK(screen.explanation(0).in(Language::english) == rows[0].help.in(Language::english));
}
