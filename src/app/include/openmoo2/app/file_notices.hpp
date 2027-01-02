// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the player hears about a file of his that could not be read, used or written (#1113, docs/design/held-files.md):
// one plain sentence, once a run of the program (the hall of fame each time it is opened). Remake only; in Classic the
// log alone says it.
#include <cstdint>
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/formats/own_sound.hpp"
#include "openmoo2/formats/picture_file.hpp"

namespace openmoo2::ui {
class ScreenStack;
}

namespace openmoo2::app {

struct Session;
struct Options;

struct FileNotice {
    enum class Kind : std::uint8_t {
        settings_unread,     // at the start: the defaults count
        settings_not_saved,  // a change of the player's
        hall_unread,         // the hall of fame is opened
        hall_not_saved,      // the score of a finished game
        picture_refused,     // an own picture whose content cannot be used (#1177)
        sound_refused,       // an own sound whose file cannot be used (#1883)
        pointer_refused,     // an own mouse pointer whose file cannot be used (#2426)
        places_refused,      // an own picture of the council without its text file, or with a wrong one
        settings_refused,    // at the start: nothing in the file can be used, the defaults count
        hall_damaged,        // the hall of fame is opened or filled, and its file is no table
        race_unread,         // a new game cannot offer the custom race used last: its file is held
        race_damaged,        // the same, the file is damaged
    };
    Kind kind = Kind::settings_unread;
    std::filesystem::path file{};
    formats::PictureFault fault{};      // only of picture_refused
    formats::SoundFault sound_fault{};  // only of sound_refused
};

// The notices of a run that wait to be shown.
class FileNotices {
public:
    void add(FileNotice::Kind kind, const std::filesystem::path& file, formats::PictureFault fault = {});
    void add_sound(const std::filesystem::path& file, formats::SoundFault fault);
    [[nodiscard]] bool empty() const noexcept { return waiting_.empty(); }
    [[nodiscard]] std::optional<FileNotice> take();

private:
    std::vector<FileNotice> waiting_{};
    std::set<FileNotice::Kind> told_{};
};

// Why an own picture or sound cannot be used and what helps: whole sentences, UTF-8.
[[nodiscard]] std::string_view picture_fault_text(formats::PictureFault fault, bool de);
[[nodiscard]] std::string_view sound_fault_text(formats::SoundFault fault, bool de);
// The words of the box, UTF-8, two or three whole sentences.
[[nodiscard]] std::string file_notice_text(const FileNotice& notice, Language language);
// The same on the window of the first import: the folder of the game data may stand in the file that cannot be read.
[[nodiscard]] std::string settings_unread_import_text(const std::filesystem::path& file, Language language);

// The same when nothing in the settings file can be used.
[[nodiscard]] std::string settings_refused_import_text(const std::filesystem::path& file, Language language);
// Why the game that was imported before is not found: the folder cannot be read, or the settings name one that is not
// there (`named`). Empty = it is simply not there.
// `tells_length`: a path that is only too long is called so (#2150); not in Classic, which keeps its sentences.
[[nodiscard]] std::string data_folder_import_text(const std::filesystem::path& folder, bool named, Language language,
                                                  bool tells_length = true);

// The language of a sentence that comes before any game data are open: the chosen one, else that of the computer, as
// on the import screen (#2162).
[[nodiscard]] Language language_without_data(std::optional<Language> chosen);
// What a person reads when the data folder of the run is empty or not there (#2160), or when its path is only too long
// (#2150, not in Classic). Nothing = a run by a machine,
// which keeps the test picture.
[[nodiscard]] std::optional<std::string> no_data_screen_text(const Options& options, Language language);

// Puts the next one over the open screen; called with every picture. A video and a fade come first. `tells`: a person
// plays the Remake; else what waits is dropped.
void show_file_notice(Session& session, ui::ScreenStack& stack, bool tells);

}  // namespace openmoo2::app
