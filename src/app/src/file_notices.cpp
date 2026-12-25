// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The sentences about files of the player that another program holds (file_notices.hpp).
#include "openmoo2/app/file_notices.hpp"

#include <format>
#include <string_view>
#include <utility>

#include "fleet_handlers.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/screen_stack.hpp"

namespace openmoo2::app {

void FileNotices::add(FileNotice::Kind kind, const std::filesystem::path& file) {
    if (told_.insert(kind).second) {
        waiting_.push_back({.kind = kind, .file = file});
    }
}

std::optional<FileNotice> FileNotices::take() {
    if (waiting_.empty()) {
        return std::nullopt;
    }
    FileNotice next = std::move(waiting_.front());
    waiting_.erase(waiting_.begin());
    return next;
}

std::string file_notice_text(const FileNotice& notice, Language language) {
    const bool de = language == Language::german;
    const std::string name = path_to_text(notice.file.filename());
    // Nobody knows for sure why a file cannot be written.
    const auto not_written = [&](std::string_view what) {
        return de ? std::format(
                        "{} Vielleicht ist der Datenträger voll, oder {} ist schreibgeschützt oder in einem anderen "
                        "Programm geöffnet.",
                        what, name)
                  : std::format("{} Perhaps the disk is full, or {} is write-protected or open in another program.",
                                what, name);
    };
    switch (notice.kind) {
        case FileNotice::Kind::settings_unread:
            return de ? std::format(
                            "{} lässt sich gerade nicht lesen. Vielleicht hat ein anderes Programm die Datei geöffnet. "
                            "Bis zum nächsten Start gelten die Standardwerte, und deine Datei bleibt, wie sie ist.",
                            name)
                      : std::format(
                            "{} cannot be read now. Perhaps another program has the file open. The default settings "
                            "count until the next start, and your file stays as it is.",
                            name);
        case FileNotice::Kind::settings_not_saved:
            return not_written(de ? "Deine Einstellungen konnten nicht gespeichert werden."
                                  : "Your settings could not be saved.") +
                   (de ? " Beim Beenden versucht OpenMOO2 es noch einmal."
                       : " OpenMOO2 tries it again when you leave.");
        case FileNotice::Kind::hall_unread:
            return de ? std::format(
                            "Die Ruhmeshalle lässt sich gerade nicht lesen. Vielleicht hat ein anderes Programm {} "
                            "geöffnet. Versuche es gleich noch einmal.",
                            name)
                      : std::format(
                            "The hall of fame cannot be read now. Perhaps another program has {} open. Try again in a "
                            "moment.",
                            name);
        case FileNotice::Kind::hall_not_saved:
            break;
    }
    return not_written(de ? "Das Ergebnis konnte nicht in die Ruhmeshalle eingetragen werden."
                          : "The score could not be entered in the hall of fame.");
}

void show_file_notice(Session& session, ui::ScreenStack& stack, bool tells) {
    if (session.file_notices.empty()) {
        return;
    }
    if (!tells) {
        while (session.file_notices.take()) {  // the log has it
        }
        return;
    }
    if (session.assets == nullptr || stack.empty() || stack.fading() || stack.top()->name() == "video") {
        return;
    }
    if (const auto notice = session.file_notices.take()) {
        const std::string text = render::utf8_to_font_text(file_notice_text(*notice, session.language));
        if (auto box = note_box(session, text); box.next) {
            stack.push(std::move(box.next));
        }
    }
}

}  // namespace openmoo2::app
