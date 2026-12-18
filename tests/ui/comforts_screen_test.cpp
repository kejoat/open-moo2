// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The second page of the settings and the layer with messages and tooltips (#234). No game data.
#include "openmoo2/ui/comforts_screen.hpp"

#include <catch2/catch_test_macros.hpp>

#include "openmoo2/ui/comfort_layer.hpp"
#include "openmoo2/ui/settings_screen.hpp"

using namespace openmoo2;

namespace {

ui::InputEvent key(ui::Key k) {
    ui::InputEvent e;
    e.key = k;
    return e;
}
ui::InputEvent click(render::Rect r) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.pos = {r.x + r.w / 2, r.y + r.h / 2};
    return e;
}

}  // namespace

TEST_CASE("comforts page: a row for every switch, inside the panel, with texts in both languages", "[ui][comforts]") {
    ui::ComfortsScreen screen(nullptr, ComfortSettings{}, nullptr);
    const auto& rows = screen.rows();
    CHECK(rows.size() == kComfortFlags.size() + kMoreOverlayFlags.size() + 3);  // two headings, the number of files
    const render::Rect back = screen.row_rect(rows.size());
    for (std::size_t i = 0; i < rows.size(); ++i) {
        CHECK_FALSE(ui::comfort_row_label(rows[i], Language::english).empty());
        CHECK_FALSE(ui::comfort_row_label(rows[i], Language::german).empty());
        const bool heading = rows[i].kind == ui::ComfortRow::Kind::heading;
        CHECK(ui::comfort_row_help(rows[i], Language::english).empty() == heading);
        CHECK(ui::comfort_row_help(rows[i], Language::german).empty() == heading);
        const render::Rect band = screen.row_rect(i);
        CHECK(band.y + band.h <= back.y);
        if (i > 0) {
            CHECK(band.y == screen.row_rect(i - 1).y + band.h);
        }
    }
}

TEST_CASE("comforts page: clicks and keys change every switch and report it", "[ui][comforts]") {
    int calls = 0;
    ComfortSettings last;
    ui::ComfortsScreen screen(nullptr, ComfortSettings{}, [&](const ComfortSettings& v) {
        ++calls;
        last = v;
    });
    CHECK(screen.selected() == 1);  // the first row is a heading
    int expected = 0;
    for (std::size_t i = 0; i < screen.rows().size(); ++i) {
        const bool heading = screen.rows()[i].kind == ui::ComfortRow::Kind::heading;
        screen.handle(click(screen.row_rect(i)));
        expected += heading ? 0 : 1;
        CHECK(calls == expected);
    }
    const ComfortSettings fresh;
    for (const ComfortFlag& f : kComfortFlags) {
        CHECK(last.comforts.*(f.member) != fresh.comforts.*(f.member));
    }
    for (const OverlayFlag& f : kMoreOverlayFlags) {
        CHECK(last.overlays.*(f.member));
    }
    CHECK(last.comforts.autosave_slots == 2);
    // The keys skip the headings and wrap around.
    for (std::size_t n = 0; n < screen.rows().size() * 2; ++n) {
        screen.handle(key(ui::Key::down));
        if (screen.selected() < screen.rows().size()) {
            CHECK(screen.rows()[screen.selected()].kind != ui::ComfortRow::Kind::heading);
        }
    }
    CHECK(screen.handle(key(ui::Key::escape)).kind == ui::Transition::Kind::pop);
    CHECK(screen.handle(click(screen.row_rect(screen.rows().size()))).kind == ui::Transition::Kind::pop);
}

TEST_CASE("comforts page: the number of auto-save files stays in its range", "[ui][comforts]") {
    ComfortSettings v;
    const ui::ComfortRow row{ui::ComfortRow::Kind::autosave_slots, 0};
    CHECK_FALSE(ui::comfort_row_step(v, row, -1));
    for (int i = kAutosaveSlotsMin; i < kAutosaveSlotsMax; ++i) {
        CHECK(ui::comfort_row_step(v, row, 1));
    }
    CHECK_FALSE(ui::comfort_row_step(v, row, 1));
    CHECK(v.comforts.autosave_slots == kAutosaveSlotsMax);
    ui::comfort_row_toggle(v, row);
    CHECK(v.comforts.autosave_slots == kAutosaveSlotsMin);
}

TEST_CASE("settings screen: the More button opens the page and passes its changes on", "[ui][settings][comforts]") {
    ComfortSettings last;
    ui::SettingsScreen settings(nullptr, ComfortSettings{}, [&](const ComfortSettings& v, bool) { last = v; });
    ui::Transition t = settings.handle(click(ui::settings_row_rect(ui::SettingsRow::more)));
    REQUIRE(t.kind == ui::Transition::Kind::push);
    auto* page = dynamic_cast<ui::ComfortsScreen*>(t.next.get());
    REQUIRE(page != nullptr);
    page->handle(click(page->row_rect(1)));
    CHECK_FALSE(last.comforts.screen_keys);
    CHECK(settings.values() == last);
    // The three buttons do not overlap.
    const render::Rect a = ui::settings_row_rect(ui::SettingsRow::defaults);
    const render::Rect b = ui::settings_row_rect(ui::SettingsRow::more);
    const render::Rect c = ui::settings_row_rect(ui::SettingsRow::close);
    CHECK(a.x + a.w < b.x);
    CHECK(b.x + b.w < c.x);
}

TEST_CASE("comfort layer: a hint box stays inside the picture and away from the pointer", "[ui][comforts]") {
    for (const render::Size screen : {render::Size{640, 480}, render::Size{960, 480}}) {
        for (std::int32_t y = 0; y < screen.h; y += 37) {
            for (std::int32_t x = 0; x < screen.w; x += 41) {
                const render::Rect r = ui::hint_rect({200, 45}, {x, y}, screen);
                CHECK(r.x >= 0);
                CHECK(r.y >= 0);
                CHECK(r.x + r.w <= screen.w);
                CHECK(r.y + r.h <= screen.h);
                CHECK_FALSE(r.contains({x, y}));
            }
        }
    }
}

TEST_CASE("comfort layer: a tooltip waits for the pointer to rest and leaves with it", "[ui][comforts]") {
    ui::ComfortLayer layer;
    layer.set_source([](render::Point p) { return p.x < 100 ? std::string{"left"} : std::string{}; });
    const auto rest = [&] {
        for (int i = 0; i < ui::kTooltipDelayTicks; ++i) {
            layer.tick();
        }
    };
    layer.pointer({10, 10});
    layer.tick();
    CHECK(layer.shown_tooltip().empty());
    rest();
    CHECK(layer.shown_tooltip() == "left");
    layer.pointer({20, 10});  // still the same thing
    CHECK(layer.shown_tooltip() == "left");
    layer.pointer({200, 10});
    CHECK(layer.shown_tooltip().empty());
    rest();
    CHECK(layer.shown_tooltip().empty());
    layer.pointer({10, 10});
    rest();
    layer.hide_tooltip();
    rest();
    CHECK(layer.shown_tooltip().empty());  // after a click it waits for the next move
    layer.message("saved");
    for (int i = 0; i < ui::kMessageTicks; ++i) {
        CHECK(layer.shown_message() == "saved");
        layer.tick();
    }
    CHECK(layer.shown_message().empty());
}
