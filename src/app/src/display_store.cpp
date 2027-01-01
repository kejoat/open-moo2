// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/app/display_store.hpp"

#include <array>
#include <charconv>
#include <format>
#include <utility>

#include "openmoo2/app/settings_store.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/config_file.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/platform/display_control.hpp"
#include "openmoo2/platform/window.hpp"
#include "wide_stage.hpp"

namespace openmoo2::app {
namespace fs = std::filesystem;
namespace {

constexpr int kStillFrames = 60;  // about a second without a change, so a dragged window is written once

std::string_view trim(std::string_view s) {
    const auto first = s.find_first_not_of(" \t\r");
    return first == std::string_view::npos ? std::string_view{}
                                           : s.substr(first, s.find_last_not_of(" \t\r") - first + 1);
}

// "x y w h", each within a desktop's possible range.
std::optional<render::Rect> parse_rect(std::string_view text) {
    constexpr std::int32_t kFar = 100000;
    std::array<std::int32_t, 4> n{};
    for (std::int32_t& v : n) {
        text = trim(text);
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), v);
        if (error != std::errc{} || v < -kFar || v > kFar) {
            return std::nullopt;
        }
        text.remove_prefix(static_cast<std::size_t>(end - text.data()));
    }
    const render::Rect r{n[0], n[1], n[2], n[3]};
    return trim(text).empty() && !r.empty() ? std::optional{r} : std::nullopt;
}

std::string rect_text(render::Rect r) {
    return std::format("{} {} {} {}", r.x, r.y, r.w, r.h);
}

// The name of a monitor on one line.
std::string one_line(std::string name) {
    for (char& c : name) {
        if (static_cast<unsigned char>(c) < ' ') {
            c = ' ';
        }
    }
    return std::string{trim(name)};
}

}  // namespace

std::string format_display_memory(const platform::DisplayMemory& m) {
    return std::format(
        "# OpenMOO2: how the window was left. Written by the program; delete it to start as the first time.\n"
        "# Your own settings are in openmoo2.ini.\n"
        "state = {}\nmaximized = {}\nmonitor = {}\nmonitor_place = {}\nwindow = {}\nresolution = {}\n",
        m.fullscreen ? "fullscreen" : "window", m.maximized ? "true" : "false", one_line(m.monitor.name),
        rect_text(m.monitor.bounds), rect_text(m.window),
        m.resolution.w > 0 ? std::format("{}x{}", m.resolution.w, m.resolution.h) : "auto");
}

std::optional<platform::DisplayMemory> parse_display_memory(std::string_view text) {
    platform::DisplayMemory m;
    bool state = false;
    while (!text.empty()) {
        const auto end = text.find('\n');
        const std::string_view line = trim(text.substr(0, end));
        text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
        const auto eq = line.find('=');
        if (line.starts_with('#') || eq == std::string_view::npos) {
            continue;
        }
        const std::string_view key = trim(line.substr(0, eq));
        const std::string_view value = trim(line.substr(eq + 1));
        if (key == "state") {
            state = value == "fullscreen" || value == "window";
            m.fullscreen = value == "fullscreen";
        } else if (key == "maximized") {
            m.maximized = value == "true";
        } else if (key == "monitor") {
            m.monitor.name = value;
        } else if (key == "monitor_place") {
            m.monitor.bounds = parse_rect(value).value_or(render::Rect{});
        } else if (key == "window") {
            m.window = parse_rect(value).value_or(render::Rect{});
        } else if (key == "resolution") {
            (void)parse_window_size(value, m.resolution.w, m.resolution.h);  // "auto" stays empty
        }
    }
    return state ? std::optional{std::move(m)} : std::nullopt;
}

DisplayStart start_display(const Options& o) {
    DisplayStart start;
    start.size_given = o.window_size.w > 0;
    if (scripted_run(o)) {
        start.fullscreen = o.fullscreen && o.window_shot.empty() && !o.real_time;
        return start;
    }
    start.monitor = o.monitor;
    start.resolution = o.resolution;
    start.fullscreen = o.fullscreen_given ? std::optional{o.fullscreen} : std::nullopt;
    const fs::path dir = !o.keep_dir.empty()        ? content::from_utf8(o.keep_dir)
                         : !o.settings_file.empty() ? content::from_utf8(o.settings_file).parent_path()
                                                    : fs::path{};  // a run by a machine that names none
    if (dir.empty()) {
        return start;
    }
    start.file = dir / kDisplayFileName;
    const auto text = read_file_text(start.file, kSmallFile, kPatience);
    if (text) {
        start.memory = parse_display_memory(*text);
        if (!start.memory) {
            OPENMOO2_LOG_WARN("config", "'{}' is damaged; the window starts as the first time",
                              log::path_str(start.file));
        }
    } else if (text.error().why == ReadError::Why::unreadable) {
        start.unread = true;
        OPENMOO2_LOG_WARN("config", "'{}': {}; the window starts as the first time", log::path_str(start.file),
                          text.error().text());
    }
    return start;
}

DataLanguage texts_of_next_start(const Options& command_line, const Options& now, const ComfortSettings& stored) {
    return command_line.data_language ? now.data_language.value_or(stored.data_language) : stored.data_language;
}

Options options_of_restart(Options start, const Options& now, const DisplayStart& told, Language language) {
    start.vsync = now.vsync;
    start.monitor_look = now.monitor_look;  // gone when the player has changed the look himself
    const bool named = start.pointer && !start.pointer_from_config;  // --pointer: its row goes on saying so
    start.pointer = now.pointer;
    start.pointer_from_config = now.pointer.has_value() && !named;
    if (start.language) {
        start.language = language;  // --language, or what the player picked over it
    }
    if (start.data_language) {
        start.data_language = now.data_language;  // --data-language, or what the player picked over it
    }
    if (scripted_run(now)) {
        return start;  // `told` knows nothing of the window
    }
    if (!told.fullscreen) {  // chosen in the settings: window.ini has it
        start.fullscreen_given = false;
        start.fullscreen_from_config = false;
    }
    if (!told.size_given) {
        start.window_size = {};
    }
    start.monitor = told.monitor;
    start.resolution = told.resolution;
    return start;
}

platform::DisplayMemory worth_remembering(const DisplayStart& start, const platform::DisplayMemory& at_start,
                                          platform::DisplayMemory now) {
    const platform::DisplayMemory before = start.memory.value_or(platform::DisplayMemory{});
    if (start.fullscreen && now.fullscreen == at_start.fullscreen) {
        now.fullscreen = before.fullscreen;
    }
    if (start.resolution.w > 0 && now.resolution == at_start.resolution) {
        now.resolution = before.resolution;
    }
    if ((start.size_given || !start.monitor.empty()) && start.memory && now.window == at_start.window &&
        now.monitor == at_start.monitor) {
        now.window = before.window;
        now.maximized = before.maximized;
        now.monitor = before.monitor;
    }
    return now;
}

// Changes the one line of the choice, and only when it names a value.
std::function<void(ProgramSettings&)> display_change(const platform::DisplayControl& display, DisplayChoice choice) {
    const bool full = display.full_screen();
    switch (choice) {
        case DisplayChoice::shown_as:
            return [full](ProgramSettings& p) {
                if (p.start_as != StartAs::automatic || p.old_fullscreen) {
                    p.start_as = full ? StartAs::fullscreen : StartAs::window;
                }
            };
        case DisplayChoice::monitor: {
            const platform::Monitor* here = display.monitor();
            return [name = here != nullptr ? platform::monitor_text(display.monitors(), *here)
                                           : std::string{}](ProgramSettings& p) {
                if (!name.empty() && !p.monitor.empty()) {
                    p.monitor = name;
                }
            };
        }
        case DisplayChoice::size: {
            const render::Size size = full                         ? display.chosen_resolution()
                                      : display.automatic_window() ? render::Size{}
                                                                   : display.window_size();
            return [full, size](ProgramSettings& p) {
                int& width = full ? p.resolution_width : p.window_width;
                if (width > 0) {
                    width = size.w;
                    (full ? p.resolution_height : p.window_height) = size.h;
                }
            };
        }
    }
    return [](ProgramSettings&) {};
}

render::Size picture_resolution(const Options& options, const platform::Window& window, Widescreen setting) {
    if (options.presentation == Presentation::classic) {
        return {};
    }
    const render::Size chosen = window.display().resolution();
    // Off draws the original's picture with bars of its own.
    if (!keeps_shape(setting) || setting == Widescreen::off || !uses_wide_stage(options, setting) ||
        options.canvas_width > 0) {
        return chosen;
    }
    const render::Size area = platform::no_size(chosen) ? window.output_size() : chosen;
    const render::Size part = platform::largest_of_shape(area, shape_of(setting));
    return part == area ? chosen : part;
}

render::Size shape_of(Widescreen setting) noexcept {
    switch (setting) {
        case Widescreen::off:
            return {4, 3};
        case Widescreen::shape_16_9:
            return {16, 9};
        case Widescreen::shape_21_9:
            return {64, 27};
        case Widescreen::shape_32_9:
            return {32, 9};
        case Widescreen::crisp:
        case Widescreen::fill:
            break;
    }
    return {};
}

render::Size window_base(const Options& options, Widescreen setting) noexcept {
    return uses_wide_stage(options, Widescreen::fill) && options.canvas_width == 0 ? base_size_of(setting)
                                                                                   : render::kClassicSize;
}

render::Size base_size_of(Widescreen setting) noexcept {
    switch (setting) {
        case Widescreen::off:
            return render::kClassicSize;
        case Widescreen::shape_21_9:
            return {1138, 480};
        case Widescreen::shape_32_9:
            return {1706, 480};
        case Widescreen::crisp:
        case Widescreen::fill:
        case Widescreen::shape_16_9:
            break;
    }
    return {854, 480};
}

bool shape_is_over(const Options& options, Widescreen setting, render::Size by_hand) noexcept {
    // Classic's setting reads off, too, and stays; a run whose picture has a fixed size follows no window.
    return !platform::no_size(by_hand) && keeps_shape(setting) && options.canvas_width == 0 &&
           uses_wide_stage(options, Widescreen::fill) && !platform::has_shape(by_hand, shape_of(setting));
}

DisplayKeeper::DisplayKeeper(const platform::Window& window, DisplayStart start)
    : window_(window),
      start_(std::move(start)),
      at_start_(window.display().memory()),
      seen_(at_start_),
      // A file that could not be read is written over only when the player changes something about the window.
      written_(start_.unread ? std::optional{worth_remembering(start_, at_start_, at_start_)} : start_.memory) {}

DisplayKeeper::~DisplayKeeper() {
    seen_ = window_.display().memory();
    save();
}

void DisplayKeeper::look() {
    platform::DisplayMemory now = window_.display().memory();
    if (!(now == seen_)) {
        seen_ = std::move(now);
        still_frames_ = 0;
    } else if (still_frames_ <= kStillFrames && ++still_frames_ == kStillFrames) {
        save();
    }
}

void DisplayKeeper::chosen(DisplayChoice choice) {
    switch (choice) {
        case DisplayChoice::shown_as:
            start_.fullscreen.reset();
            break;
        case DisplayChoice::monitor:
            start_.monitor.clear();
            break;
        case DisplayChoice::size:
            if (window_.display().full_screen()) {
                start_.resolution = {};
            } else {
                start_.size_given = false;
            }
            break;
    }
}

// A failure is only logged: the game goes on without remembering.
void DisplayKeeper::save() {
    if (start_.file.empty()) {
        return;
    }
    platform::DisplayMemory keep = worth_remembering(start_, at_start_, seen_);
    if (written_ == keep) {
        return;
    }
    if (const std::string error = replace_file(start_.file, format_display_memory(keep)); !error.empty()) {
        OPENMOO2_LOG_WARN("config", "the window's place is not remembered yet: {}", error);
        return;  // tried again after the next change and at the end
    }
    OPENMOO2_LOG_DEBUG("config", "window remembered in '{}'", log::path_str(start_.file));
    written_ = std::move(keep);
}

}  // namespace openmoo2::app
