// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The first start (issue #292): when the program starts without usable game data, it opens the import screen before
// anything else, imports the player's own copy, and goes on into the game. Scripted and headless starts never open it
// on their own (the smoke tests and the comparisons start the program without data); `--import-screen` asks for it.
#include <cstdint>
#include <filesystem>
#include <string>

#include "openmoo2/app/options.hpp"
#include "openmoo2/content/first_start.hpp"
#include "openmoo2/core/comfort_settings.hpp"

namespace openmoo2::app {

class DroppedFiles;  // campaign_drop.hpp of the sources

// How the first start ended.
enum class FirstStart : std::uint8_t {
    not_needed,  // nothing to do, the program goes on
    imported,    // the player imported the game, the program goes on
    quit,        // the player left the screen (or a scripted run ended): the program ends
    failed,      // the screen could not run (a bad input script): the program ends with an error code
};

// The decision, without any I/O: is the import screen opened automatically, given the options, the state of the data
// folder and whether OPENMOO2_DATA_DIR names the folder?
[[nodiscard]] bool first_start_wanted(const Options& options, content::DataState state, bool data_dir_from_env);

// The folder the import goes to: `--data`, else the default (portable or per-user) folder.
[[nodiscard]] std::filesystem::path first_start_data_dir(const Options& options);

// The sentence over the list of the import screen: what is wrong with the settings file, else with the data folder.
// Empty = the usual introduction. One fault only, the screen has four lines (#2164).
[[nodiscard]] std::string first_start_warning(const Options& options, const std::filesystem::path& data_dir,
                                              content::DataState state, Language language, DataLanguage texts);

// Opens the import screen if it is wanted (or requested with --import-screen), runs it with its own window and returns
// what happened. Needs the language the player works in. With `access` (Modern), the last page offers the
// accessibility switches and writes the choice there. `texts` = the language chosen for the game's texts; the last page
// lets the player choose another one, also in Classic (#1565). `dropped` takes the campaigns that are dropped on the
// window meanwhile, for the question in the game (#2829); null in Classic, which takes none.
[[nodiscard]] FirstStart run_first_start(const Options& options, Language language, AccessSettings* access = nullptr,
                                         DataLanguage* texts = nullptr, DroppedFiles* dropped = nullptr);

}  // namespace openmoo2::app
