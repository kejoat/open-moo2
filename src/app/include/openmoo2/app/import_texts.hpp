// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The words of the import screen (issue #292), English and German, and the plain sentences that say what was found in a
// source, what is missing and what that means. The screen draws them with the program's own font
// (render/plain_font.hpp), so they use ASCII and the German umlauts only. No text of the game itself is used or copied
// here; names of editions and files come from the edition table at run time.
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/app/import_flow.hpp"
#include "openmoo2/core/comfort_settings.hpp"

namespace openmoo2::app {

// The fixed words of the screen in one language.
struct ImportLabels {
    std::string_view title;
    std::string_view intro;       // what this screen is for
    std::string_view list_head;   // above the list of sources
    std::string_view add_folder;  // button labels; the hot key is the letter named in *_key
    std::string_view add_image;
    std::string_view add_drive;
    std::string_view add_patch;  // shown while a copy older than 1.31 is selected
    std::string_view texts;      // after the import, over the name of a language
    std::string_view remove;
    std::string_view import_now;
    std::string_view quit;
    std::string_view start_game;
    std::string_view back;
    std::string_view cancel;
    std::string_view stop_check;  // the button while a copy is being checked
    // When the screen was opened again from the settings of the running program:
    std::string_view cancel_screen;  // instead of "Quit": back to the game, nothing changed
    std::string_view restart_game;   // instead of "Start the game": the program restarts with the new data
    std::string_view restart_note;   // on the page after the import
    std::string_view saved_note;     // behind it, when the running game was saved before
    std::string_view hint_keys_back;
    char folder_key;
    char image_key;
    char drive_key;
    char patch_key;
    char texts_key;
    std::string_view empty_searching;  // the list while the program looks for installed copies
    std::string_view empty_stopped;    // the player has stopped that search
    std::string_view empty_none;       // nothing found and nothing added yet
    std::string_view hint_keys;        // one line of keys at the bottom
    std::string_view importing_title;
    std::string_view done_title;
    std::string_view unplayable_title;  // imported, but of version 1.1 or 1.2 (#1799)
    std::string_view failed_title;
    std::string_view dialog_folder_title;
    std::string_view dialog_image_filter;
};

// The labels of the language.
[[nodiscard]] const ImportLabels& import_labels(Language language) noexcept;

// Colour class of a list entry.
enum class Tone : unsigned char { good, caution, bad };

// How the entry is marked in the list.
[[nodiscard]] Tone entry_tone(const content::SourceCheck& check, const EntryRepair& repair = {},
                              const EntryUpgrade& upgrade = {}) noexcept;
// One short word for the list row ("ready", "incomplete", "damaged", "not recognised", "cannot be read").
[[nodiscard]] std::string entry_status(const content::SourceCheck& check, Language language,
                                       const EntryRepair& repair = {}, const EntryUpgrade& upgrade = {});
// A few sentences in plain words: what was found, what is missing, what it means for the player.
[[nodiscard]] std::string describe_entry(const content::SourceCheck& check, Language language,
                                         const EntryRepair& repair = {}, const EntryUpgrade& upgrade = {});
// The importer's own sentence (an error, a note) in the language of the screen.
[[nodiscard]] std::string say(const content::Message& message, Language language);
// While a copy is checked: what is looked at, and the file the worker is on.
[[nodiscard]] std::string describe_checking(const FlowSnapshot& snapshot, Language language);
// The sentence for a notice of the flow (empty for none).
[[nodiscard]] std::string describe_notice(FlowNotice notice, Language language, bool earlier_whole = false);
// The importing page: what happens right now.
[[nodiscard]] std::string describe_progress(const FlowSnapshot& snapshot, Language language);
// The success page. `texts` = the language of the game's texts where the player can choose one with the button (else
// `automatic`), and whether it is still the one the program has found.
[[nodiscard]] std::string describe_result(const FlowSnapshot& snapshot, Language language,
                                          DataLanguage texts = DataLanguage::automatic, bool untouched = true);
// The failure page: the importer's message names the file and the reason.
[[nodiscard]] std::string describe_failure(const FlowSnapshot& snapshot, Language language);
// Whose data folder holds version 1.1 or 1.2: what helps differs.
enum class OldData : std::uint8_t {
    imported,         // an import made it: the patch can be imported over it
    settings_folder,  // no import made it; the configuration file names it
    named_folder      // no import made it; --data or the environment names it
};
// Instead of the main menu for data of version 1.1 or 1.2 without the official patch (#1799): on the import screen, or
// (`here` false) on a screen of its own. `folder`: the data folder, for a folder that no import made.
[[nodiscard]] std::string outdated_data_text(Language language, bool here, OldData whose = OldData::imported,
                                             std::string_view folder = {});
// Instead of the main menu, when files of the imported game are not there that nobody can play without (#1442): on the
// import screen, or (`here` false) on a screen of its own.
[[nodiscard]] std::string needed_files_text(const std::vector<std::string>& missing, Language language, bool here);
// The same in a box over a game that was named at the start and runs without them (#1685).
[[nodiscard]] std::string folder_files_text(const std::vector<std::string>& missing, Language language);
// The game goes, but files are missing that it reads late or in some games only: which, and what will fail; empty for
// none (#1442).
[[nodiscard]] std::string late_files_text(const std::vector<content::LateFile>& missing, Language language);
// Names of the text sets of a data folder ("en", "de" ...) as words.
[[nodiscard]] std::string language_names(const std::vector<std::string>& codes, Language language);

}  // namespace openmoo2::app
