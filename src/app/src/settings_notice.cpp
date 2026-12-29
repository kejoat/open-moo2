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
#include "openmoo2/sim/remembered_rules.hpp"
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
                ? (de ? "Für ihre Einstellungen gelten die Standardwerte." : "The defaults apply to their settings.")
            : known == 0 ? (de ? "Sie haben keine Wirkung." : "They have no effect.")
                         : (de ? "Für die Einstellungen darunter gelten die Standardwerte, die übrigen "
                                 "Zeilen haben keine Wirkung."
                               : "The defaults apply to the settings among them, the other lines have no "
                                 "effect.");
        return de ? std::format("Die Zeilen {} in {} werden nicht verstanden. {}", numbers(mistakes, true), name, then)
                  : std::format("Lines {} in {} are not understood. {}", numbers(mistakes, false), name, then);
    }
    const ConfigMistake& m = mistakes.front();
    const std::string_view then = m.known_setting ? (de ? "Es gilt der Standardwert." : "The default applies.")
                                                  : (de ? "Sie hat keine Wirkung." : "It has no effect.");
    return de ? std::format("Zeile {} in {} wird nicht verstanden:\n{}\n{}", m.line, name, shown(m), then)
              : std::format("Line {} in {} is not understood:\n{}\n{}", m.line, name, shown(m), then);
}

// The words about key lines with more keys than an action can have (#2230).
std::string more_keys(std::span<const ConfigMistake> lines, const std::string& name, bool de) {
    if (lines.size() > 1) {
        return de ? std::format("Die Zeilen {} in {} nennen mehr als zwei Tasten. Es gelten jeweils die ersten beiden.",
                                numbers(lines, true), name)
                  : std::format("Lines {} in {} name more than two keys. The first two of each count.",
                                numbers(lines, false), name);
    }
    const ConfigMistake& m = lines.front();
    return de ? std::format("Zeile {} in {} nennt mehr als zwei Tasten:\n{}\nEs gelten die ersten beiden.", m.line,
                            name, shown(m))
              : std::format("Line {} in {} names more than two keys:\n{}\nThe first two count.", m.line, name,
                            shown(m));
}

// The words about values of the player's behind a '#' (#1060).
std::string switched_off(std::span<const ConfigMistake> lines, const std::string& name, bool de) {
    if (lines.size() > 1) {
        return de ? std::format(
                        "Vor den Zeilen {} in {} steht ein #, deshalb gelten sie nicht. Nimm das # weg, wenn "
                        "sie gelten sollen.",
                        numbers(lines, true), name)
                  : std::format(
                        "Lines {} in {} have a # in front, so they do not apply. Take the # away if they are "
                        "to apply.",
                        numbers(lines, false), name);
    }
    const ConfigMistake& m = lines.front();
    return de ? std::format(
                    "Vor Zeile {} in {} steht ein #, deshalb gilt der Standardwert:\n{}\nNimm das # weg, wenn "
                    "sie gelten soll.",
                    m.line, name, shown(m))
              : std::format(
                    "Line {} in {} has a # in front, so the default applies:\n{}\nTake the # away if it is to "
                    "apply.",
                    m.line, name, shown(m));
}

// The words about a list of rules that names only a few of them.
std::string rules_in_part(const std::string& name, bool de) {
    return de ? std::format(
                    "last_rules_remake in {} nennt nicht alle Regeln. Es gelten die empfohlenen Regeln mit deinen "
                    "Änderungen. Steht \"none\" mit in der Liste, sind nur die genannten Regeln an.",
                    name)
              : std::format(
                    "last_rules_remake in {} does not name every rule. It applies as the recommended rules with "
                    "your changes. With \"none\" in the list only the rules you name are on.",
                    name);
}

}  // namespace

void note_rules_in_part(std::vector<ConfigMistake>& mistakes, sim::RuleMode mode,
                        const std::optional<std::vector<std::string>>& rules) {
    if (!rules || !sim::read_remembered(sim::rule_option_registry(), mode, *rules).in_part) {
        return;
    }
    const std::string_view key = mode == sim::RuleMode::classic ? "last_rules_classic" : "last_rules_remake";
    std::string line = std::format("{} =", key);
    for (const std::string& id : *rules) {
        line += std::format("{} {}", line.ends_with('=') ? "" : ",", id);
    }
    OPENMOO2_LOG_WARN("app",
                      "settings: {} names only a few rules and is read as the recommended ones with these changes "
                      "(with 'none' in it only the named ones are on): {}",
                      key, log::untrusted(line, 300));
    mistakes.push_back({.text = std::move(line), .known_setting = true, .rules_in_part = true});
}

std::string settings_notice(std::span<const ConfigMistake> mistakes, const std::filesystem::path& file,
                            Language language) {
    const bool de = language == Language::german;
    const std::string name = path_to_text(file.filename());
    std::vector<ConfigMistake> wrong(mistakes.begin(), mistakes.end());
    const bool part = std::erase_if(wrong, [](const ConfigMistake& m) { return m.rules_in_part; }) > 0;
    const auto off = std::ranges::stable_partition(wrong, std::logical_not{}, &ConfigMistake::switched_off);
    const std::vector<ConfigMistake> behind(off.begin(), off.end());
    wrong.erase(off.begin(), off.end());
    const auto extra = std::ranges::stable_partition(wrong, std::logical_not{}, &ConfigMistake::more_keys);
    const std::vector<ConfigMistake> long_keys(extra.begin(), extra.end());
    wrong.erase(extra.begin(), extra.end());
    std::string out = wrong.empty() ? std::string{} : not_understood(wrong, name, de);
    if (!long_keys.empty()) {
        out += (out.empty() ? "" : "\n") + more_keys(long_keys, name, de);
    }
    if (!behind.empty()) {
        out += (out.empty() ? "" : "\n") + switched_off(behind, name, de);
    }
    if (part) {
        out += (out.empty() ? "" : "\n") + rules_in_part(name, de);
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
