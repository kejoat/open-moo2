// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The pure parts of the settings screen (#161) and its keyboard handling (no fonts needed until it draws).
#include "openmoo2/ui/settings_screen.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace openmoo2;
using ui::SettingsRow;

TEST_CASE("settings screen: steps of volumes, choices and boxes", "[ui][settings]") {
    ComfortSettings v;
    CHECK_FALSE(ui::settings_step(v, SettingsRow::music_volume, +1));  // already 100
    CHECK(ui::settings_step(v, SettingsRow::music_volume, -1));
    CHECK(v.music_volume == 90);
    v.effects_volume = 45;
    CHECK(ui::settings_step(v, SettingsRow::effects_volume, +1));
    CHECK(v.effects_volume == 50);
    v.effects_volume = 45;
    CHECK(ui::settings_step(v, SettingsRow::effects_volume, -1));
    CHECK(v.effects_volume == 40);
    CHECK(ui::settings_step(v, SettingsRow::fade_speed, -1));
    CHECK(v.fade_speed == 50);
    CHECK(ui::settings_step(v, SettingsRow::fade_speed, -1));
    CHECK(v.fade_speed == 0);
    CHECK_FALSE(ui::settings_step(v, SettingsRow::fade_speed, -1));
    v.animation_speed = 120;  // hand-edited, between two listed values
    CHECK(ui::settings_step(v, SettingsRow::animation_speed, +1));
    CHECK(v.animation_speed == 150);
    CHECK(ui::settings_step(v, SettingsRow::skip_intro, +1));
    CHECK(v.skip_intro);
    CHECK_FALSE(ui::settings_step(v, SettingsRow::skip_intro, +1));
    CHECK(ui::settings_step(v, SettingsRow::skip_intro, -1));
    CHECK_FALSE(v.skip_intro);
}

TEST_CASE("settings screen: a click sets a slider, picks a choice or switches a box", "[ui][settings]") {
    ComfortSettings v;
    const render::Rect track = ui::settings_volume_track();
    const render::Rect band = ui::settings_row_rect(SettingsRow::effects_volume);
    CHECK(ui::settings_click(v, {track.x + track.w / 2, band.y + 6}));
    CHECK(v.effects_volume == 50);
    const render::Rect fade = ui::settings_row_rect(SettingsRow::fade_speed);
    const render::Rect seg = ui::settings_choice_rect(1);
    CHECK(ui::settings_click(v, {seg.x + 3, fade.y + 8}));
    CHECK(v.fade_speed == 50);
    const render::Rect box = ui::settings_row_rect(SettingsRow::video_letterbox);
    CHECK(ui::settings_click(v, {track.x + 4, box.y + 8}));
    CHECK(v.video_letterbox);
    CHECK_FALSE(ui::settings_click(v, {5, 5}));
}

TEST_CASE("settings screen: keys change values live and Escape saves and closes", "[ui][settings]") {
    int changes = 0;
    int finals = 0;
    ComfortSettings last;
    ui::SettingsScreen screen(nullptr, ComfortSettings{}, [&](const ComfortSettings& v, bool final) {
        (final ? finals : changes)++;
        last = v;
    });
    ui::InputEvent e;
    e.key = ui::Key::left;
    CHECK(screen.handle(e).kind == ui::Transition::Kind::stay);
    CHECK(last.music_volume == 90);
    CHECK(changes == 1);
    e.key = ui::Key::down;
    screen.handle(e);
    CHECK(screen.selected() == SettingsRow::effects_volume);
    e.key = ui::Key::escape;
    CHECK(screen.handle(e).kind == ui::Transition::Kind::pop);
    CHECK(finals == 1);
    CHECK(last.music_volume == 90);
}

TEST_CASE("settings screen: the Defaults button restores the original's values", "[ui][settings]") {
    ComfortSettings s;
    s.music_volume = 10;
    s.fade_speed = 0;
    ui::SettingsScreen screen(nullptr, s, nullptr);
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    const render::Rect r = ui::settings_row_rect(SettingsRow::defaults);
    e.pos = {r.x + 5, r.y + 5};
    screen.handle(e);
    CHECK(screen.values() == default_comfort_settings());
}

TEST_CASE("settings screen: the initiative and overlay rows switch their boxes and stay inside the panel (#170)",
          "[ui][settings]") {
    ComfortSettings v;
    for (const SettingsRow row :
         {SettingsRow::ship_initiative, SettingsRow::overlay_scan_range, SettingsRow::overlay_colony_badges,
          SettingsRow::overlay_fleet_ships, SettingsRow::overlay_arrivals, SettingsRow::overlay_list_growth}) {
        const render::Rect band = ui::settings_row_rect(row);
        CHECK(band.y + band.h <= ui::settings_row_rect(SettingsRow::defaults).y);
        CHECK(ui::settings_row_at({band.x + 5, band.y + 5}) == row);
        CHECK(ui::settings_click(v, {300, band.y + 8}));
    }
    CHECK(v.overlays == OverlaySettings{true, true, true, true, true});
    CHECK(v.ship_initiative);
    CHECK(ui::settings_step(v, SettingsRow::overlay_arrivals, -1));
    CHECK_FALSE(v.overlays.arrivals);
}

TEST_CASE("settings screen: the language row picks English or German (#194)", "[ui][settings]") {
    ComfortSettings v;
    const render::Rect band = ui::settings_row_rect(SettingsRow::language);
    CHECK(band.y + band.h <= ui::settings_row_rect(SettingsRow::defaults).y);
    CHECK(ui::settings_row_at({band.x + 5, band.y + 5}) == SettingsRow::language);
    CHECK(v.language == Language::english);
    CHECK_FALSE(ui::settings_step(v, SettingsRow::language, -1));
    CHECK(ui::settings_step(v, SettingsRow::language, +1));
    CHECK(v.language == Language::german);
    const render::Rect en = ui::settings_language_rect(0);
    CHECK(ui::settings_click(v, {en.x + 3, band.y + 8}));
    CHECK(v.language == Language::english);
    const render::Rect de = ui::settings_language_rect(1);
    CHECK(ui::settings_click(v, {de.x + 3, band.y + 8}));
    CHECK(v.language == Language::german);
    CHECK_FALSE(ui::settings_click(v, {de.x + 3, band.y + 8}));
}

TEST_CASE("settings screen: the widescreen row has three choices (#164)", "[ui][settings]") {
    ComfortSettings v;
    const render::Rect band = ui::settings_row_rect(SettingsRow::widescreen);
    CHECK(ui::settings_row_at({band.x + 5, band.y + 5}) == SettingsRow::widescreen);
    CHECK(v.widescreen == Widescreen::crisp);
    CHECK(ui::settings_step(v, SettingsRow::widescreen, +1));
    CHECK(v.widescreen == Widescreen::fill);
    CHECK_FALSE(ui::settings_step(v, SettingsRow::widescreen, +1));
    for (std::size_t i = 0; i < 3; ++i) {
        const render::Rect r = ui::settings_choice_rect(i);
        CHECK(ui::settings_click(v, {r.x + 3, band.y + 8}));
        CHECK(v.widescreen == static_cast<Widescreen>(i));
    }
}
