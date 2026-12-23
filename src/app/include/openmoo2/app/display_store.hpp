// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// How the window is left is how it comes back (#535, docs/design/display.md): the small file window.ini beside the hall
// of fame, apart from the player's configuration file, and what a start takes from it.
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include "openmoo2/app/options.hpp"
#include "openmoo2/platform/display_plan.hpp"

namespace openmoo2::platform {
class Window;
}

namespace openmoo2::app {

inline constexpr std::string_view kDisplayFileName = "window.ini";

[[nodiscard]] std::string format_display_memory(const platform::DisplayMemory& memory);
// Nullopt when the text does not say on which monitor and how; single unusable values are passed over.
[[nodiscard]] std::optional<platform::DisplayMemory> parse_display_memory(std::string_view text);

// What this run starts with. Headless, scripted and measured runs start in a window and remember nothing.
struct DisplayStart {
    std::optional<bool> fullscreen = false;           // empty = as remembered
    std::optional<platform::DisplayMemory> memory{};  // read from `file`
    std::filesystem::path file{};                     // empty = nothing is remembered
    bool size_given = false;                          // the command line or the configuration file sets the window size
};
[[nodiscard]] DisplayStart start_display(const Options& options);

// What to keep of `now`: what the command line or the configuration file asked for and the player did not touch since
// (`at_start`) stays as it was remembered before.
[[nodiscard]] platform::DisplayMemory worth_remembering(const DisplayStart& start,
                                                        const platform::DisplayMemory& at_start,
                                                        platform::DisplayMemory now);

// The resolution the picture is drawn at: the player's in the Remake; Classic keeps the original's picture.
[[nodiscard]] render::Size picture_resolution(const Options& options, const platform::Window& window);

// Writes the file a moment after every change and at the end.
class DisplayKeeper {
public:
    DisplayKeeper(const platform::Window& window, DisplayStart start);
    DisplayKeeper(const DisplayKeeper&) = delete;
    DisplayKeeper& operator=(const DisplayKeeper&) = delete;
    DisplayKeeper(DisplayKeeper&&) = delete;
    DisplayKeeper& operator=(DisplayKeeper&&) = delete;
    ~DisplayKeeper();
    void look();  // once per frame

private:
    void save();

    const platform::Window& window_;
    DisplayStart start_;
    platform::DisplayMemory at_start_;
    platform::DisplayMemory seen_;
    std::optional<platform::DisplayMemory> written_;
    int still_frames_ = 0;
};

}  // namespace openmoo2::app
