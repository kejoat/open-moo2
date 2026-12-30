// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The start of the program: command line, configuration file (#318), logs and crash reports (#317), then run().
#include <algorithm>
#include <chrono>
#include <exception>
#include <filesystem>
#include <format>
#include <iostream>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#if !defined(_WIN32)
#include <unistd.h>
#endif

#include "openmoo2/app/after_error.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/crash_info.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/settings_store.hpp"
#include "openmoo2/app/start_box.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/warnings.hpp"
#include "openmoo2/core/config_file.hpp"
#include "openmoo2/core/crash.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/system_info.hpp"
#include "openmoo2/core/version.hpp"
#include "openmoo2/platform/sound_trial.hpp"
#include "openmoo2/sim/rule_options.hpp"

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
    c.small_modules = {"start", "config", "data"};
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

// The folder for reports in the system's one for temporary files; empty = there is none. Where several people share
// that one, each gets his own (#1400).
fs::path spare_crash_folder() {
    std::error_code ec;
    const fs::path temp = fs::temp_directory_path(ec);
    if (ec) {
        return {};
    }
#if defined(_WIN32)
    return temp / "openmoo2-crash";
#else
    return temp / std::format("openmoo2-crash-{}", ::getuid());
#endif
}

// Crash reports go beside the log file, else to the temporary folder.
fs::path crash_folder(const Options& o, const fs::path& logs) {
    if (!o.log_file.empty()) {
        return content::from_utf8(o.log_file).parent_path() / "crash";
    }
    return logs.empty() ? spare_crash_folder() : logs / "crash";
}

// A remembered rule choice as its preset, or what it adds to and takes from the recommended one.
std::string short_rules(std::string_view list, sim::RuleMode mode) {
    std::vector<std::string> ids;
    for (std::size_t at = 0; at < list.size();) {
        const std::size_t comma = std::min(list.find(',', at), list.size());
        std::string_view id = list.substr(at, comma - at);
        while (id.starts_with(' ')) {
            id.remove_prefix(1);
        }
        if (!id.empty()) {
            ids.emplace_back(id);
        }
        at = comma + 1;
    }
    const auto registry = sim::rule_option_registry();
    ids = sim::read_remembered(registry, mode, ids).enabled;
    const sim::RulePreset preset = sim::detect_preset(registry, mode, ids);
    if (preset != sim::RulePreset::custom) {
        return std::format("preset {}", sim::to_string(preset));
    }
    const std::vector<std::string> base = sim::preset_options(registry, mode, sim::RulePreset::recommended);
    constexpr std::size_t kNamed = 6;  // more ids than this are only counted
    std::string out = "recommended";
    const auto differ = [&out](std::string_view word, const std::vector<std::string>& of,
                               const std::vector<std::string>& without) {
        std::size_t count = 0;
        for (const std::string& id : of) {
            if (std::ranges::find(without, id) == without.end() && ++count <= kNamed) {
                out += std::format("{}{}", count == 1 ? std::format(" {} ", word) : std::string{", "}, id);
            }
        }
        if (count > kNamed) {
            out += std::format(" and {} more", count - kNamed);
        }
    };
    differ("plus", ids, base);
    differ("without", base, ids);
    return out;
}

// One changed setting for the small log: short, and without the folders.
std::string short_setting(const std::string& setting) {
    for (const auto& [key, mode] : {std::pair{std::string_view{"last_rules_classic = "}, sim::RuleMode::classic},
                                    std::pair{std::string_view{"last_rules_remake = "}, sim::RuleMode::remake},
                                    std::pair{std::string_view{"custom_rules = "}, sim::RuleMode::remake},
                                    std::pair{std::string_view{"own_rules_1 = "}, sim::RuleMode::remake},
                                    std::pair{std::string_view{"own_rules_2 = "}, sim::RuleMode::remake},
                                    std::pair{std::string_view{"own_rules_3 = "}, sim::RuleMode::remake}}) {
        if (setting.starts_with(key)) {
            return std::string{key} + short_rules(std::string_view{setting}.substr(key.size()), mode);
        }
    }
    return setting;
}

// Leaves the folders of the command line and the configuration out of the log (#450).
void hide_folders(std::span<const std::string_view> args, const ConfigLocation& at, const PlayerConfig& config) {
    for (const std::string_view arg : args) {
        if (!arg.starts_with("--")) {
            const std::filesystem::path path = content::from_utf8(std::string{arg});
            log::hide_folder(path);
            log::hide_folder(path.parent_path());  // of a file: --load, --log-file
        }
    }
    std::error_code ec;
    log::hide_folder(fs::current_path(ec));  // a file of the command line may be named without its folder
    // The program's own folder is another one than that of the file in the portable version and where it is read-only.
    log::hide_folder(content::executable_dir());
    log::hide_folder(content::from_utf8(content::environment_variable("OPENMOO2_RULES_DIR")));
    log::hide_folder(at.file.parent_path());
    log::hide_folder(at.keep_dir);
    log::hide_folder(content::from_utf8(config.program.data_dir));
    log::hide_folder(content::from_utf8(config.comfort.save_dir));
    log::hide_folder(content::from_utf8(content::environment_variable("OPENMOO2_DATA_DIR")));
}

// The first lines of every run: what somebody needs who reads a bug report.
void log_start(const Options& o, std::span<const std::string_view> args, const ConfigLocation& at,
               const ConfigCreation& creation, const PlayerConfig& config) {
    std::string line;
    for (const std::string_view arg : args) {
        line += ' ';
        line += arg;  // folders are left out by the log (hide_folders)
    }
    OPENMOO2_LOG_INFO("start", "OpenMOO2 {} ({}) starts on {}; mode {}{}; command line:{}", full_version(), kBuildKind,
                      system_info(), mode_name(o), o.headless ? ", headless" : "", line.empty() ? " empty" : line);
    if (run_by_machine(o)) {
        OPENMOO2_LOG_INFO(
            "start",
            "a test run ({}): the player's own folders are not used, only named ones; saves {}, data {}, "
            "configuration {}",
            scripted_run(o) ? "by its options" : std::format("video driver '{}'", o.video_driver),
            save_folder(o, config.comfort).empty() ? "none" : "named",
            o.data_dir.empty() && content::environment_variable("OPENMOO2_DATA_DIR").empty() ? "none" : "named",
            at.file.empty() ? "none" : "named");
    }
    if (at.file.empty()) {
        OPENMOO2_LOG_INFO("config", "no configuration file: {}", at.why);
        return;
    }
    OPENMOO2_LOG_INFO("config", "configuration file '{}' ({})", log::path_str(at.file), at.why);
    if (const std::string text = file_beside(at); !text.empty()) {
        OPENMOO2_LOG_INFO("config", "{}", text);
    }
    for (const std::string& text : creation.done) {
        OPENMOO2_LOG_INFO("config", "{}", text);
    }
    for (const std::string& text : creation.problems) {
        OPENMOO2_LOG_WARN("config", "{}", text);
    }
    std::string changed;
    for (const std::string& setting : changed_settings(config)) {
        changed += changed.empty() ? "" : "; ";
        changed += short_setting(setting);
    }
    OPENMOO2_LOG_INFO("config", "settings that differ from the default: {}", changed.empty() ? "none" : changed);
}

// SDL's video driver the environment asks for, empty = SDL chooses.
std::string asked_video_driver() {
    std::string driver = content::environment_variable("SDL_VIDEO_DRIVER");
    // The older name, SDL still takes it.
    return driver.empty() ? content::environment_variable("SDL_VIDEODRIVER") : driver;
}

// What a crash report says about the run: how it was started and which game is played (crash_info.hpp).
crash::AppInfo app_info(const Options& o) {
    crash::AppInfo info{{"mode", std::string{mode_name(o)}},
                        {"headless", o.headless ? "yes" : "no"},
                        {"save", o.load.empty() ? "-" : log::path_str(content::from_utf8(o.load).filename())}};
    std::ranges::move(running_game_info(), std::back_inserter(info));
    return info;
}

// What is known of a start when it fails.
struct Start {
    std::optional<Options> options;
    std::optional<Language> language;
    StartFailure failed;
};

// The whole start; main_entry catches what goes wrong before run() is asked.
int start(std::span<const std::string_view> args, Start& known) {
    const auto started = std::chrono::steady_clock::now();
    ParseResult parsed = parse_options(args);
    if (!parsed.error.empty()) {
        known.failed.reason = parsed.error;
        known.failed.fault = StartFault::options;
        std::cerr << "openmoo2: " << parsed.error << '\n';
        return 2;
    }
    const auto kept = std::make_shared<Options>(std::move(parsed.options));  // a crash report may ask for them later
    Options& o = *kept;
    if (o.show_help) {
        std::cout << usage_text();
        return 0;
    }
    if (o.show_version) {
        std::cout << "OpenMOO2 " << full_version() << '\n';
        return 0;
    }
    if (o.print_config) {
        std::cout << format_config({}, rule_names());
        return 0;
    }

    o.video_driver = asked_video_driver();
    known.options = o;
    known.language = o.language;

    // The configuration file comes before the log, which it sets up; what it has to say is logged below.
    const ConfigLocation at = locate_config(o, config_places());
    ConfigCreation creation = create_config(at);
    ConfigCreation today = refresh_file(at.file);  // of an older version, or with older defaults
    std::ranges::move(today.done, std::back_inserter(creation.done));
    std::ranges::move(today.problems, std::back_inserter(creation.problems));
    LoadedConfig loaded = load_config_in_use(at, creation);  // its warnings come from run(), which reads it again
    PlayerConfig config = std::move(loaded.config);
    if (!known.language && config.comfort.language_chosen) {
        known.language = config.comfort.language;
    }
    apply_program_settings(o, config.program, !content::environment_variable("OPENMOO2_DATA_DIR").empty());
    o.settings_file = content::to_utf8(at.file);
    o.settings_older_counts = !creation.waiting.empty();
    o.settings_older = content::to_utf8(o.settings_older_counts ? creation.waiting : creation.unread);
    o.settings_refused = !creation.refused.empty();  // of an older place; run() finds out about the file itself
    o.settings_fault = content::to_utf8(o.settings_refused ? creation.refused : creation.unread);
    o.keep_dir = content::to_utf8(at.keep_dir);

    const fs::path logs = log_folder(o, at);
    hide_folders(args, at, config);  // before the first line of this run
    const log::Config logging = log_config(o, config.program.log, logs);
    std::string error;
    if (!log::init(logging, &error)) {
        std::cerr << "openmoo2: logging: " << error << '\n';
    } else if (!logging.small_file.empty()) {
        known.failed.logs = logs;
    }
    const bool on_console = logging.console_level <= log::Level::error && log::level("app") <= log::Level::error;
    set_console_shows_errors(on_console);
    crash::Options crash_options;
    crash_options.report_dir = crash_folder(o, logs);
    crash_options.spare_dir = spare_crash_folder();  // a write-protected stick has no room for a report (#1340)
    log::hide_folder(crash_options.spare_dir.parent_path());
    if (!o.test_crash_in.empty()) {
        crash::plan_test_crash(o.test_crash_in, o.test_crash_overflow);
    }
    crash_options.app_info = [kept] { return app_info(*kept); };
    if (!crash::install(crash_options, &error)) {
        OPENMOO2_LOG_WARN("app", "crash handler not installed: {}", error);
    }
    if (!loaded.unread
             .empty()) {  // held by another program: once more, for the mode and the folders stand in it (#1113)
        loaded = load_config_in_use(at, creation);
        o.settings_unread = !loaded.unread.empty();
        o.settings_fault = content::to_utf8(loaded.unread);
        if (!o.settings_unread) {
            config = std::move(loaded.config);
            apply_program_settings(o, config.program, !content::environment_variable("OPENMOO2_DATA_DIR").empty());
            hide_folders(args, at, config);  // those of the first look were the usual ones
        }
    }
    log_start(o, args, at, creation, config);

    int code = 0;
    std::string& failure = known.failed.reason;
    if (failure = option_conflict(o); !failure.empty()) {  // the mode may come from the file
        OPENMOO2_LOG_ERROR("app", "{}", failure);
        known.failed.fault = StartFault::options;
        code = 2;
    } else {
        try {
            code = run(o);
        } catch (const std::exception& e) {
            code = 1;
            take_error(known.failed, e, [](const std::string& reason) {
                OPENMOO2_LOG_FATAL("app", "{}", log::names_only(reason));
                return crash::write_report(reason);  // the last steps of the player, as after a crash (#1337)
            });
        }
    }
    if (!failure.empty() && !on_console) {
        std::cerr << "openmoo2: " << log::printable(failure) << '\n';
    }
    if (code != 0 && failure.empty() && !picture_shown()) {
        failure = start_failure();
        known.failed.fault = start_failed_by_options() ? StartFault::options : StartFault::start;
    }
    const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - started);
    OPENMOO2_LOG_INFO("start", "ends with code {} after {} s", code, seconds.count());
    log::shutdown();
    return code;
}

}  // namespace

// Reads options and configuration, sets up log and crash handler, runs the program; returns the exit code. A start that
// fails says so on the console, in the log and, where nobody would see either, in a box (#1045, #1093).
int main_entry(std::span<const std::string_view> args, const StartBoxHost& host) {
    if (args.size() == 2 && args[0] == platform::kSoundCheckOption) {
        return platform::sound_check(std::string{args[1]});  // started by the game itself, no start of the game (#1579)
    }
    begin_start();
    Start known;
    int code = 1;
    try {
        code = start(args, known);
    } catch (const std::exception& e) {
        if (known.failed.reason.empty()) {  // else an error after the one that counts
            known.failed.reason = e.what();
        }
        OPENMOO2_LOG_FATAL("start", "the program cannot start: {}", log::names_only(e.what()));
        std::cerr << "openmoo2: the program cannot start: " << log::printable(e.what()) << '\n';
        log::shutdown();
    }
    if (code != 0 && (!picture_shown() || known.failed.fault == StartFault::running) && host.show &&
        start_box_wanted(args, known.options ? &*known.options : nullptr, asked_video_driver(), host.output_unseen)) {
        const Language system =
            content::ui_language_from_environment() == content::UiLanguage::de ? Language::german : Language::english;
        host.show(start_box(known.failed.fault, known.failed.reason, known.failed.logs, known.language.value_or(system),
                            after_error(), known.failed.report));
    }
    return code;
}

}  // namespace openmoo2::app
