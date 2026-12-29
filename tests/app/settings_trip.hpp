// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the player has answered at Continue, written into a settings file and read back as at the next start (#2103):
// the file refuses a value with signs it does not know, and with it every answer.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <string>

#include "openmoo2/app/settings_store.hpp"

namespace openmoo2::test {

inline void write_answers(const std::filesystem::path& file, const std::string& answers) {
    app::SettingsFile settings(file);
    ComfortSettings values = settings.load().config.comfort;
    values.game.declined_states = answers;
    const std::string error = settings.save(values);
    INFO(error);
    REQUIRE(error.empty());
}

inline std::string read_answers(const std::filesystem::path& file) {
    const app::LoadedConfig loaded = app::load_config(file);
    CHECK(loaded.warnings.empty());
    return loaded.config.comfort.game.declined_states;
}

}  // namespace openmoo2::test
