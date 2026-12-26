// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What a player sees when the program cannot start (#1093) or an unexpected error ends it (#1337): one plain box of the
// system with the reason, what to do and the folder of the log file. A start from the desktop has no console, so nobody
// would read the reason there. The text and the decision stand here; the box itself is opened by the function main()
// hands over, so no test can ever open one.
#include <cstdint>
#include <exception>
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <string_view>

#include "openmoo2/app/after_error.hpp"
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

// What went wrong: it says what the player can do.
enum class StartFault : std::uint8_t {
    options,  // the command line; also a file dropped onto the program
    start,    // everything else before the first picture
    running,  // an error ended the program after it had shown a picture
};

// The box. `reason` is a sentence of the program or of the system, in English; empty = only the log knows. `logs`: the
// folder of the log file, empty = there is none. `game`: what became of the running game (`running` only). `report`:
// the file of the crash report, empty = none was written.
[[nodiscard]] StartBox start_box(StartFault fault, std::string_view reason, const std::filesystem::path& logs,
                                 Language language, const AfterError& game = {},
                                 const std::filesystem::path& report = {});

// What the box needs to know of a start that failed.
struct StartFailure {
    StartFault fault = StartFault::start;
    std::string reason{};            // why it ended before the first picture, or with an error later
    std::filesystem::path logs{};    // the folder of the log file, once there is one
    std::filesystem::path report{};  // the crash report of a caught error
};

// Notes an error that has left run(). `write_report` logs it, writes the report and returns its file. What happened is
// noted first and nothing leaves this function: when memory is gone, the report may fail as well, the box still comes.
void take_error(StartFailure& failure, const std::exception& error,
                const std::function<std::filesystem::path(const std::string&)>& write_report) noexcept;

}  // namespace openmoo2::app
