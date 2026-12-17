// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The comfort settings values and their text file (#161).
#include "openmoo2/core/comfort_settings.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace openmoo2;

TEST_CASE("comfort settings: defaults are the original's behaviour", "[core][settings]") {
    const ComfortSettings d = default_comfort_settings();
    CHECK(d.music_volume == 100);
    CHECK(d.effects_volume == 100);
    CHECK(d.voice_volume == 100);
    CHECK(d.fade_speed == 100);
    CHECK(d.animation_speed == 100);
    CHECK_FALSE(d.skip_intro);
    CHECK_FALSE(d.auto_save_every_turn);
    CHECK_FALSE(d.video_letterbox);
}

TEST_CASE("comfort settings: the formatted file parses back to the same values", "[core][settings]") {
    ComfortSettings s;
    s.music_volume = 30;
    s.effects_volume = 0;
    s.voice_volume = 80;
    s.fade_speed = 0;
    s.animation_speed = 150;
    s.skip_intro = true;
    s.auto_save_every_turn = true;
    s.video_letterbox = true;
    const ComfortParse p = parse_comfort_settings(format_comfort_settings(s));
    CHECK(p.warnings.empty());
    CHECK(p.settings == s);
}

TEST_CASE("comfort settings: bad lines warn and keep the default of that key", "[core][settings]") {
    const ComfortParse p = parse_comfort_settings(
        "# comment\r\nmusic_volume = 140\r\nEFFECTS_VOLUME=40\r\nfade_speed = 10\r\nskip_intro = maybe\r\n"
        "nonsense\r\nunknown_key = 1\r\nanimation_speed = 200\r\n");
    CHECK(p.settings.music_volume == 100);
    CHECK(p.settings.effects_volume == 40);
    CHECK(p.settings.fade_speed == 100);
    CHECK_FALSE(p.settings.skip_intro);
    CHECK(p.settings.animation_speed == 200);
    REQUIRE(p.warnings.size() == 5);
    CHECK(p.warnings[0].find("line 2") != std::string::npos);
    CHECK(p.warnings[0].find("music_volume") != std::string::npos);
    CHECK(p.warnings[0].find("140") != std::string::npos);
}

TEST_CASE("comfort settings: Classic keeps the original's looks and rules, the user's volumes and skip",
          "[core][settings]") {
    ComfortSettings s;
    s.music_volume = 20;
    s.fade_speed = 0;
    s.animation_speed = 200;
    s.skip_intro = true;
    s.auto_save_every_turn = true;
    s.video_letterbox = true;
    const ComfortSettings c = effective_comfort_settings(s, true);
    CHECK(c.music_volume == 20);
    CHECK(c.skip_intro);
    CHECK(c.fade_speed == 100);
    CHECK(c.animation_speed == 100);
    CHECK_FALSE(c.auto_save_every_turn);
    CHECK_FALSE(c.video_letterbox);
    CHECK(effective_comfort_settings(s, false) == s);
}

TEST_CASE("comfort settings: overlays are off by default, round-trip and are forced off in Classic (#170)",
          "[core][settings]") {
    CHECK_FALSE(default_comfort_settings().overlays.any());
    ComfortSettings s;
    s.overlays = {
        .scan_range = true, .colony_badges = true, .fleet_ships = false, .arrivals = true, .list_growth = true};
    const ComfortParse p = parse_comfort_settings(format_comfort_settings(s));
    CHECK(p.warnings.empty());
    CHECK(p.settings.overlays == s.overlays);
    CHECK(effective_comfort_settings(s, false).overlays == s.overlays);
    CHECK_FALSE(effective_comfort_settings(s, true).overlays.any());
    const ComfortParse bad = parse_comfort_settings("overlay_arrivals = perhaps\noverlay_scan_range = on\n");
    CHECK(bad.warnings.size() == 1);
    CHECK(bad.settings.overlays.scan_range);
    CHECK_FALSE(bad.settings.overlays.arrivals);
}
