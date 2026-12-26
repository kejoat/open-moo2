// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What the player hears about lines of the settings file that are not understood or stand behind a '#'
// (settings_notice.hpp).
#include "openmoo2/app/settings_notice.hpp"

#include <algorithm>
#include <format>
#include <functional>
#include <system_error>
#include <utility>

#include "fleet_handlers.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/options.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/screen_stack.hpp"

namespace openmoo2::app {
namespace {

// What tells these lines from others: their texts, not their numbers, which every new line above them moves.
std::string mark_of(std::span<const ConfigMistake> mistakes) {
    Sha256 sha;
    for (const ConfigMistake& m : mistakes) {
        sha.update(m.text + "\n");
    }
    return to_hex(sha.finish()) + "\n";
}

// "3, 12 and 20", "3, 12, 20, 21, 22 and 4 more".
std::string numbers(std::span<const ConfigMistake> mistakes, bool de) {
    constexpr std::size_t kNamed = 5;
    const std::string_view last = de ? " und " : " and ";
    const std::size_t named = std::min(mistakes.size(), kNamed);
    std::string out;
    for (std::size_t i = 0; i < named; ++i) {
        const bool ends = i + 1 == mistakes.size();
        out += std::format("{}{}",
                           i == 0 ? std::string_view{}
                           : ends ? last
                                  : std::string_view{", "},
                           mistakes[i].line);
    }
    if (mistakes.size() > named) {
        out += std::format("{}{} {}", last, mistakes.size() - named, de ? "weitere" : "more");
    }
    return out;
}

// The line itself, short and without control signs.
std::string shown(const ConfigMistake& mistake) {
    constexpr std::size_t kMostLetters = 80;
    return log::untrusted(to_valid_utf8(mistake.text), kMostLetters);
}

// The words about lines that are not understood.
std::string not_understood(std::span<const ConfigMistake> mistakes, const std::string& name, bool de) {
    if (mistakes.size() > 1) {
        const auto known = static_cast<std::size_t>(std::ranges::count(mistakes, true, &ConfigMistake::known_setting));
        const std::string_view then =
            known == mistakes.size()
                ? (de ? "Für ihre Einstellungen gelten die Standardwerte." : "The defaults count for their settings.")
            : known == 0 ? (de ? "Sie haben keine Wirkung." : "They have no effect.")
                         : (de ? "Für die Einstellungen darunter gelten die Standardwerte, die übrigen "
                                 "Zeilen haben keine Wirkung."
                               : "The defaults count for the settings among them, the other lines have no "
                                 "effect.");
        return de ? std::format("Die Zeilen {} in {} werden nicht verstanden. {}", numbers(mistakes, true), name, then)
                  : std::format("Lines {} in {} are not understood. {}", numbers(mistakes, false), name, then);
    }
    const ConfigMistake& m = mistakes.front();
    const std::string_view then = m.known_setting ? (de ? "Es gilt der Standardwert." : "The default counts.")
                                                  : (de ? "Sie hat keine Wirkung." : "It has no effect.");
    return de ? std::format("Zeile {} in {} wird nicht verstanden:\n{}\n{}", m.line, name, shown(m), then)
              : std::format("Line {} in {} is not understood:\n{}\n{}", m.line, name, shown(m), then);
}

// The words about values of the player's behind a '#' (#1060).
std::string switched_off(std::span<const ConfigMistake> lines, const std::string& name, bool de) {
    if (lines.size() > 1) {
        return de ? std::format(
                        "Vor den Zeilen {} in {} steht ein #, deshalb gelten sie nicht. Nimm das # weg, wenn "
                        "sie gelten sollen.",
                        numbers(lines, true), name)
                  : std::format(
                        "Lines {} in {} have a # in front, so they do not count. Take the # away if they are "
                        "to count.",
                        numbers(lines, false), name);
    }
    const ConfigMistake& m = lines.front();
    return de ? std::format(
                    "Vor Zeile {} in {} steht ein #, deshalb gilt der Standardwert:\n{}\nNimm das # weg, wenn "
                    "sie gelten soll.",
                    m.line, name, shown(m))
              : std::format(
                    "Line {} in {} has a # in front, so the default counts:\n{}\nTake the # away if it is to "
                    "count.",
                    m.line, name, shown(m));
}

}  // namespace

std::string settings_notice(std::span<const ConfigMistake> mistakes, const std::filesystem::path& file,
                            Language language) {
    const bool de = language == Language::german;
    const std::string name = path_to_text(file.filename());
    std::vector<ConfigMistake> wrong(mistakes.begin(), mistakes.end());
    const auto off = std::ranges::stable_partition(wrong, std::logical_not{}, &ConfigMistake::switched_off);
    const std::vector<ConfigMistake> behind(off.begin(), off.end());
    wrong.erase(off.begin(), off.end());
    std::string out = wrong.empty() ? std::string{} : not_understood(wrong, name, de);
    if (!behind.empty()) {
        out += (out.empty() ? "" : "\n") + switched_off(behind, name, de);
    }
    return out;
}

bool settings_notice_due(std::span<const ConfigMistake> mistakes, const std::filesystem::path& told) {
    if (told.empty()) {
        return false;  // nowhere to remember it: better never than at every start
    }
    if (mistakes.empty()) {
        std::error_code ec;
        std::filesystem::remove(told, ec);
        return false;
    }
    const auto before = read_file_text(told, kSmallFile);
    return !before || *before != mark_of(mistakes);
}

void settings_notice_shown(std::span<const ConfigMistake> mistakes, const std::filesystem::path& told) {
    std::error_code ec;  // a first start may be the first to need the player's folder
    std::filesystem::create_directories(told.parent_path(), ec);
    if (const auto problem = replace_file(told, bytes_of(mark_of(mistakes)))) {
        OPENMOO2_LOG_WARN("app", "the notice about the settings file will come again: {}",
                          file_problem_text(*problem, mark_of(mistakes).size()));
    }
}

SettingsNotice settings_notice_at_start(const Options& options, bool classic, std::vector<ConfigMistake> mistakes,
                                        const std::filesystem::path& file, const std::filesystem::path& folder) {
    if (classic || file.empty() || run_by_machine(options)) {
        return {};
    }
    SettingsNotice out{.mistakes = std::move(mistakes), .file = file, .told = folder / "settings-notice.txt"};
    out.waits = settings_notice_due(out.mistakes, out.told);
    return out;
}

void show_settings_notice(Session& session, ui::ScreenStack& stack, SettingsNotice& notice) {
    if (!notice.waits || session.assets == nullptr || stack.empty() || stack.fading() ||
        ui::is_film(stack.top()->name())) {
        return;
    }
    notice.waits = false;
    const std::string text = settings_notice(notice.mistakes, notice.file, session.language);
    if (auto box = note_box(session, render::utf8_to_font_text(text)); box.next) {
        stack.push(std::move(box.next));
        settings_notice_shown(notice.mistakes, notice.told);
    }
}

}  // namespace openmoo2::app
