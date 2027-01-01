// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// How the window is left is how it comes back (#535, docs/design/display.md): the small file window.ini beside the hall
// of fame, apart from the player's configuration file, what a start takes from it, and what a choice in the settings
// changes in the configuration file (#601).
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "openmoo2/app/options.hpp"
#include "openmoo2/core/config_file.hpp"
#include "openmoo2/platform/display_plan.hpp"

namespace openmoo2::platform {
class DisplayControl;
class Window;
}  // namespace openmoo2::platform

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
    bool unread = false;                              // `file` is there, but another program holds it (#1113)
    bool size_given = false;                          // the command line or the configuration file sets the window size
    std::string monitor{};                            // the configuration file's monitor; empty = as remembered
    render::Size resolution{};                        // and its resolution; empty = as remembered
};
[[nodiscard]] DisplayStart start_display(const Options& options);

// The choice for the language of the game's texts that the next start of the program goes by (#1588): the command line,
// or what the player picked over it in this run, else the settings, which he may have changed since this start.
[[nodiscard]] DataLanguage texts_of_next_start(const Options& command_line, const Options& now,
                                               const ComfortSettings& stored);

// The options for the start over again after an import from the settings: what the player has changed in them since the
// program started counts as in the file, which only a real start reads.
[[nodiscard]] Options options_of_restart(Options start, const Options& now, const DisplayStart& told,
                                         Language language);

// What to keep of `now`: what the command line or the configuration file asked for and the player did not touch since
// (`at_start`) stays as it was remembered before.
[[nodiscard]] platform::DisplayMemory worth_remembering(const DisplayStart& start,
                                                        const platform::DisplayMemory& at_start,
                                                        platform::DisplayMemory now);

// What the player chose in the settings (not with a key or the mouse).
enum class DisplayChoice : std::uint8_t { shown_as, monitor, size };
// Such a choice has to count at the next start too. Where the configuration file leaves it open (auto), window.ini does
// that; a line that says something else gets the new value. This is the change of the file, with the window as it is
// now.
[[nodiscard]] std::function<void(ProgramSettings&)> display_change(const platform::DisplayControl& display,
                                                                   DisplayChoice choice);

// The resolution the picture is drawn at: the player's in the Remake; Classic keeps the original's picture.
// With a shape (#2934) it is the largest part of the window or of that resolution that has it.
[[nodiscard]] render::Size picture_resolution(const Options& options, const platform::Window& window,
                                              Widescreen setting = Widescreen::fill);

// The shape a setting keeps, as platform::has_shape reads it; empty for crisp and fill.
[[nodiscard]] render::Size shape_of(Widescreen setting) noexcept;
// What the automatic size of a window is a multiple of: 480 rows in the shape of the setting.
[[nodiscard]] render::Size base_size_of(Widescreen setting) noexcept;
// The same for a run: one without the wide screens, as Classic, has the original's 640x480.
[[nodiscard]] render::Size window_base(const Options& options, Widescreen setting) noexcept;
// Whether the player has given the window a shape the setting does not have: then Widescreen::fill takes over.
// `by_hand`: platform::DisplayControl::take_player_size().
[[nodiscard]] bool shape_is_over(const Options& options, Widescreen setting, render::Size by_hand) noexcept;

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
    // From now on this is as the player wants it, whatever the start was told.
    void chosen(DisplayChoice choice);
    // What it was told so far; `earlier`: such a state from before (Cancel in the settings, #902).
    [[nodiscard]] const DisplayStart& told() const noexcept { return start_; }
    void forget_since(DisplayStart earlier) { start_ = std::move(earlier); }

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
