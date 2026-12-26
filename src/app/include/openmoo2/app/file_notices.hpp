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
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/formats/picture_file.hpp"

namespace openmoo2::ui {
class ScreenStack;
}

namespace openmoo2::app {

struct Session;

struct FileNotice {
    enum class Kind : std::uint8_t {
        settings_unread,     // at the start: the defaults count
        settings_not_saved,  // a change of the player's
        hall_unread,         // the hall of fame is opened
        hall_not_saved,      // the score of a finished game
        picture_refused,     // an own picture whose content cannot be used (#1177)
    };
    Kind kind = Kind::settings_unread;
    std::filesystem::path file{};
    formats::PictureFault fault{};  // only of picture_refused
};

// The notices of a run that wait to be shown.
class FileNotices {
public:
    void add(FileNotice::Kind kind, const std::filesystem::path& file, formats::PictureFault fault = {});
    [[nodiscard]] bool empty() const noexcept { return waiting_.empty(); }
    [[nodiscard]] std::optional<FileNotice> take();

private:
    std::vector<FileNotice> waiting_{};
    std::set<FileNotice::Kind> told_{};
};

// The words of the box, UTF-8, two or three whole sentences.
[[nodiscard]] std::string file_notice_text(const FileNotice& notice, Language language);
// The same on the window of the first import: the folder of the game data may stand in the file that cannot be read.
[[nodiscard]] std::string settings_unread_import_text(const std::filesystem::path& file, Language language);

// Puts the next one over the open screen; called with every picture. A video and a fade come first. `tells`: a person
// plays the Remake; else what waits is dropped.
void show_file_notice(Session& session, ui::ScreenStack& stack, bool tells);

}  // namespace openmoo2::app
