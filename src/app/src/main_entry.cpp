// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The start of the program: command line, configuration file (#318), logs and crash reports (#317), then run().
#include <chrono>
#include <exception>
#include <filesystem>
#include <format>
#include <iostream>
#include <span>
#include <string>
#include <string_view>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/settings_store.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/config_file.hpp"
#include "openmoo2/core/crash.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/system_info.hpp"
#include "openmoo2/core/version.hpp"

namespace openmoo2::app {
namespace fs = std::filesystem;
namespace {

constexpr std::string_view kBuildKind =
#ifdef NDEBUG
    "release build";
#else
    "debug build";
#endif

// The mode's name for the log and crash reports.
std::string_view mode_name(const Options& o) {
    return o.presentation == Presentation::classic ? "classic" : "remake";
}

// The folder `logs` beside the configuration file. Empty for a run without one, and for a test that only named a
// settings file: that one gets no small log.
fs::path log_folder(const Options& o, const ConfigLocation& at) {
    if (at.file.empty() || (o.headless && at.place == ConfigPlace::command_line)) {
        return {};
    }
    return at.file.parent_path() / "logs";
}

// The log's setup from the command line, the environment and the configuration file.
log::Config log_config(const Options& o, const LogSettings& s, const fs::path& folder) {
    constexpr std::size_t kMegabyte = std::size_t{1024} * 1024;
    const auto megabytes = [](int n) { return static_cast<std::size_t>(n) * kMegabyte; };
    const auto older = [](int files) { return static_cast<std::size_t>(files) - 1; };  // besides the current one
    log::Config c;
    c.console = true;
    if (!folder.empty()) {
        c.small_file = folder / "openmoo2.log";
    }
    c.small_max_bytes = megabytes(s.small_size_mb);
    c.small_max_files = older(s.small_files);
    c.small_modules = {"start", "config"};
    if (!o.log_file.empty()) {
        c.file = content::from_utf8(o.log_file);
    } else if (s.detailed && !folder.empty()) {
        c.file = folder / "openmoo2-detail.log";
    }
    c.max_file_bytes = megabytes(s.size_mb);
    c.max_files = older(s.files);
    // Levels: --log, then OPENMOO2_LOG, then the configuration file. Only the first two ask for lines on the console;
    // else it shows warnings and errors.
    const bool asked = !o.log_levels.empty() || !content::environment_variable("OPENMOO2_LOG").empty();
    if (!c.file.empty()) {
        c.default_levels = s.modules.empty() ? s.level : s.level + "," + s.modules;
    } else if (!asked) {
        c.default_levels = "warn";
    }
    c.levels = o.log_levels;
    if (!asked) {
        c.console_level = log::Level::warn;
    }
    return c;
}

// Crash reports go beside the log file, else to the temporary folder.
fs::path crash_folder(const Options& o, const fs::path& logs) {
    if (!o.log_file.empty()) {
        return content::from_utf8(o.log_file).parent_path() / "crash";
    }
    return logs.empty() ? fs::temp_directory_path() / "openmoo2-crash" : logs / "crash";
}

// The first lines of every run: what somebody needs who reads a bug report.
void log_start(const Options& o, std::span<const std::string_view> args, const ConfigLocation& at,
               const ConfigCreation& creation, const PlayerConfig& config) {
    std::string line;
    for (const std::string_view arg : args) {
        line += ' ';
        line += arg;
    }
    OPENMOO2_LOG_INFO("start", "{} ({}) starts on {}; mode {}{}; command line:{}", version_string(), kBuildKind,
                      system_info(), mode_name(o), o.headless ? ", headless" : "", line.empty() ? " empty" : line);
    if (at.file.empty()) {
        OPENMOO2_LOG_INFO("config", "no configuration file: {}", at.why);
        return;
    }
    OPENMOO2_LOG_INFO("config", "configuration file '{}' ({})", log::path_str(at.file), at.why);
    for (const std::string& text : creation.done) {
        OPENMOO2_LOG_INFO("config", "{}", text);
    }
    for (const std::string& text : creation.problems) {
        OPENMOO2_LOG_WARN("config", "{}", text);
    }
    std::string changed;
    for (const std::string& setting : changed_settings(config)) {
        changed += changed.empty() ? "" : "; ";
        changed += setting;
    }
    OPENMOO2_LOG_INFO("config", "settings that differ from the default: {}", changed.empty() ? "none" : changed);
}

}  // namespace

// Reads options and configuration, sets up log and crash handler, runs the program; returns the exit code.
int main_entry(std::span<const std::string_view> args) {
    const auto started = std::chrono::steady_clock::now();
    ParseResult parsed = parse_options(args);
    if (!parsed.error.empty()) {
        std::cerr << "openmoo2: " << parsed.error << '\n';
        return 2;
    }
    Options& o = parsed.options;
    if (o.show_help) {
        std::cout << usage_text();
        return 0;
    }
    if (o.show_version) {
        std::cout << version_string() << '\n';
        return 0;
    }
    if (o.print_config) {
        std::cout << format_config({});
        return 0;
    }

    // The configuration file comes before the log, which it sets up; what it has to say is logged below.
    const ConfigLocation at = locate_config(o, config_places());
    const ConfigCreation creation = create_config(at);
    PlayerConfig config = load_config(at.file).config;  // its warnings come from run(), which reads it again
    apply_program_settings(o, config.program, !content::environment_variable("OPENMOO2_DATA_DIR").empty());
    o.settings_file = content::to_utf8(at.file);
    o.keep_dir = content::to_utf8(at.keep_dir);

    const fs::path logs = log_folder(o, at);
    const log::Config logging = log_config(o, config.program.log, logs);
    std::string error;
    if (!log::init(logging, &error)) {
        std::cerr << "openmoo2: logging: " << error << '\n';
    }
    const bool on_console = logging.console_level <= log::Level::error && log::level("app") <= log::Level::error;
    set_console_shows_errors(on_console);
    crash::Options crash_options;
    crash_options.report_dir = crash_folder(o, logs);
    crash_options.app_info = [&o] {
        return crash::AppInfo{{"mode", std::string{mode_name(o)}},
                              {"headless", o.headless ? "yes" : "no"},
                              {"save", o.load.empty() ? "-" : crash::hide_home_folder(o.load, crash::home_folder())}};
    };
    if (!crash::install(crash_options, &error)) {
        OPENMOO2_LOG_WARN("app", "crash handler not installed: {}", error);
    }
    log_start(o, args, at, creation, config);

    int code = 0;
    std::string failure;
    if (failure = option_conflict(o); !failure.empty()) {  // the mode may come from the file
        OPENMOO2_LOG_ERROR("app", "{}", failure);
        code = 2;
    } else {
        try {
            code = run(o);
        } catch (const std::exception& e) {
            failure = std::format("unhandled error: {}", e.what());
            OPENMOO2_LOG_FATAL("app", "{}", failure);
            code = 1;
        }
    }
    if (!failure.empty() && !on_console) {
        std::cerr << "openmoo2: " << failure << '\n';
    }
    const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - started);
    OPENMOO2_LOG_INFO("start", "ends with code {} after {} s", code, seconds.count());
    log::shutdown();
    return code;
}

}  // namespace openmoo2::app
