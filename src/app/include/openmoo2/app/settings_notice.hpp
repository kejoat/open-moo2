// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The notice about lines of the settings file that are not understood (#1092), about values the player has written
// without taking the '#' away (#1060) and about a list of rules written by hand that names only a few (#1491). Remake
// only; once, and again only when these lines have changed. The log says all of them at every start.
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/core/config_file.hpp"
#include "openmoo2/sim/rule_options.hpp"

namespace openmoo2::ui {
class ScreenStack;
}

namespace openmoo2::app {

struct Options;
struct Session;

// The words of the box, UTF-8; `file` is the name of the settings file.
[[nodiscard]] std::string settings_notice(std::span<const ConfigMistake> mistakes, const std::filesystem::path& file,
                                          Language language);

// Whether the player has not heard of these very lines yet; `told` is the small file that remembers it. Without a
// mistake it is taken away, so the same one is told again when it comes back.
[[nodiscard]] bool settings_notice_due(std::span<const ConfigMistake> mistakes, const std::filesystem::path& told);
void settings_notice_shown(std::span<const ConfigMistake> mistakes, const std::filesystem::path& told);

// Adds a line when the remembered rules of the mode that is started were written by hand and name only a few: the log
// and the box say how they are read.
void note_rules_in_part(std::vector<ConfigMistake>& mistakes, sim::RuleMode mode,
                        const std::optional<std::vector<std::string>>& rules);

// The notice of one start of the program.
struct SettingsNotice {
    std::vector<ConfigMistake> mistakes{};
    std::filesystem::path file{};  // the settings file
    std::filesystem::path told{};  // see settings_notice_due; empty = nobody is told
    bool waits = false;            // still to be shown
};
// `folder` is the player's own folder, where the program remembers what it has said. Classic says nothing, like the
// original, and neither does a run by a machine; both leave the folder alone.
[[nodiscard]] SettingsNotice settings_notice_at_start(const Options& options, bool classic,
                                                      std::vector<ConfigMistake> mistakes,
                                                      const std::filesystem::path& file,
                                                      const std::filesystem::path& folder);
// Puts the box over the open screen, once; called with every picture. The start videos and a fade come first.
void show_settings_notice(Session& session, ui::ScreenStack& stack, SettingsNotice& notice);

}  // namespace openmoo2::app
