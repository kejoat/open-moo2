// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What a player sees when the program cannot start (#1093): one plain box of the system with the reason and the folder
// of the log file. A start from the desktop has no console, so nobody would read the reason there. The text and the
// decision stand here; the box itself is opened by the function main() hands over, so no test can ever open one.
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <string_view>

#include "openmoo2/app/options.hpp"
#include "openmoo2/core/comfort_settings.hpp"

namespace openmoo2::app {

struct StartBox {
    std::string title;
    std::string text;  // UTF-8, lines
    friend bool operator==(const StartBox&, const StartBox&) = default;
};

// What main() knows and gives. Without `show` there is no box, whatever happens.
struct StartBoxHost {
    std::function<void(const StartBox&)> show{};
    bool output_unseen = false;  // the messages on the console can be read by nobody (drop_own_console)
};

// Whether a person sits there who would learn nothing otherwise. Never with --headless, also when the options cannot be
// read at all, never in a run by a machine and never when somebody reads the console. `options`: as far as they are
// known; `video_driver`: the one the environment asks for.
[[nodiscard]] bool start_box_wanted(std::span<const std::string_view> args, const Options* options,
                                    std::string_view video_driver, bool output_unseen);

// The box. `reason` is a sentence of the program or of the system, in English; empty = only the log knows. `logs`: the
// folder of the log file, empty = there is none.
[[nodiscard]] StartBox start_box(std::string_view reason, const std::filesystem::path& logs, Language language);

}  // namespace openmoo2::app
