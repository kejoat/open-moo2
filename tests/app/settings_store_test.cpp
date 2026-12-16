// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The per-user settings file (#161).
#include "openmoo2/app/settings_store.hpp"

#include <catch2/catch_test_macros.hpp>
#include <fstream>

#include "../test_tmp.hpp"

using namespace openmoo2;

TEST_CASE("settings store: a missing file gives the defaults without a warning", "[app][settings]") {
    const auto dir = test::unique_root("settings-missing");
    const app::LoadedSettings l = app::load_settings(dir / "none.ini");
    CHECK_FALSE(l.found);
    CHECK(l.warnings.empty());
    CHECK(l.settings == default_comfort_settings());
}

TEST_CASE("settings store: save creates the folder and load reads the values back", "[app][settings]") {
    const auto dir = test::unique_root("settings-roundtrip");
    const auto file = dir / "deep" / "settings.ini";
    ComfortSettings s;
    s.music_volume = 40;
    s.skip_intro = true;
    s.fade_speed = 200;
    CHECK(app::save_settings(file, s).empty());
    CHECK_FALSE(std::filesystem::exists(dir / "deep" / "settings.ini.tmp"));
    const app::LoadedSettings l = app::load_settings(file);
    CHECK(l.found);
    CHECK(l.warnings.empty());
    CHECK(l.settings == s);
    s.music_volume = 70;  // overwriting an existing file works
    CHECK(app::save_settings(file, s).empty());
    CHECK(app::load_settings(file).settings.music_volume == 70);
}

TEST_CASE("settings store: warnings name the file", "[app][settings]") {
    const auto dir = test::unique_root("settings-warn");
    std::filesystem::create_directories(dir);
    {
        std::ofstream out(dir / "s.ini");
        out << "music_volume = loud\n";
    }
    const app::LoadedSettings l = app::load_settings(dir / "s.ini");
    REQUIRE(l.warnings.size() == 1);
    CHECK(l.warnings[0].find("s.ini") != std::string::npos);
    CHECK(l.warnings[0].find("loud") != std::string::npos);
}
