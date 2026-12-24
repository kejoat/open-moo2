// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The configuration file on the disk: its place, the first start, reading and saving (#318).
#include "openmoo2/app/settings_store.hpp"

#include <algorithm>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>

#include "openmoo2/content/error.hpp"
#include "openmoo2/content/first_start.hpp"
#include "openmoo2/content/paths.hpp"

namespace openmoo2::app {
namespace fs = std::filesystem;
namespace {

// The user's configuration folder of the program; empty when the system names none.
fs::path user_config_dir() {
#if defined(_WIN32)
    if (const std::string appdata = content::environment_variable("APPDATA"); !appdata.empty()) {
        return fs::path(appdata) / "OpenMOO2";
    }
#else
    if (const std::string xdg = content::environment_variable("XDG_CONFIG_HOME"); !xdg.empty()) {
        return fs::path(xdg) / "OpenMOO2";
    }
    if (const std::string home = content::environment_variable("HOME"); !home.empty()) {
#if defined(__APPLE__)
        return fs::path(home) / "Library" / "Application Support" / "OpenMOO2";
#else
        return fs::path(home) / ".config" / "OpenMOO2";
#endif
    }
#endif
    return {};
}

// The program's folder, unless files there would be lost or break the package.
fs::path own_folder() {
    const fs::path dir = content::executable_dir();
    if (!content::environment_variable("APPIMAGE").empty() || !content::environment_variable("APPDIR").empty()) {
        return {};  // an AppImage runs from a folder that goes away
    }
    if (dir.filename() == "MacOS" && dir.parent_path().filename() == "Contents") {
        return {};  // a macOS bundle is signed as a whole
    }
    return dir;
}

// Tries it out: rights, read-only drives and the like cannot be told in a portable way.
bool can_write_in(const fs::path& dir) {
    const fs::path probe = dir / "openmoo2-write-test.tmp";
    bool ok = false;
    {
        std::ofstream out(probe, std::ios::binary | std::ios::trunc);
        out << 'x';
        out.flush();
        ok = out.good();
    }
    std::error_code ec;
    fs::remove(probe, ec);
    return ok;
}

// File helpers of the configuration file.
// The whole file; nullopt when it cannot be read.
std::optional<std::string> read_text(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return in.bad() ? std::nullopt : std::optional{std::move(text)};
}

// Replaces `file` through a temporary file; the error text, empty on success.
std::string write_text(const fs::path& file, const std::string& text) {
    std::error_code ec;
    if (file.has_parent_path()) {
        fs::create_directories(file.parent_path(), ec);
        if (ec) {
            return std::format("cannot create the folder of '{}': {}", content::to_utf8(file), ec.message());
        }
    }
    fs::path tmp = file;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out << text;
        out.flush();
        if (!out) {
            return std::format("cannot write '{}'", content::to_utf8(tmp));
        }
    }
    fs::rename(tmp, file, ec);
    if (ec) {
        const std::string reason = ec.message();
        fs::remove(tmp, ec);
        return std::format("cannot replace '{}': {}", content::to_utf8(file), reason);
    }
    return {};
}

}  // namespace

// The places a configuration file may be in on this computer.
ConfigPlaces config_places() {
    ConfigPlaces p;
    if (const std::string dir = content::environment_variable("OPENMOO2_CONFIG_DIR"); !dir.empty()) {
        p.env_dir = content::from_utf8(dir);
    }
    p.portable = content::portable_root();
    p.program_dir = own_folder();
    p.user_dir = user_config_dir();
    return p;
}

// Which file is read and written: --settings, else the environment's folder, portable, the program's or the user's.
ConfigLocation locate_config(const Options& options, const ConfigPlaces& places) {
    if (!options.settings_file.empty()) {
        const fs::path file = content::from_utf8(options.settings_file);
        return {.place = ConfigPlace::command_line, .file = file, .keep_dir = file.parent_path(), .why = "--settings"};
    }
    // `dir` keeps everything: the file, an older one, the hall of fame.
    const auto all_in = [](ConfigPlace place, const fs::path& dir, std::string why) {
        return ConfigLocation{.place = place,
                              .file = dir / kConfigFileName,
                              .older = {dir / kOldSettingsName},
                              .keep_dir = dir,
                              .why = std::move(why)};
    };
    if (!places.env_dir.empty()) {
        return all_in(ConfigPlace::environment, places.env_dir, "OPENMOO2_CONFIG_DIR");
    }
    if (run_by_machine(options)) {
        return {.why = "a test run reads and writes none without --settings or OPENMOO2_CONFIG_DIR"};
    }
    if (!places.portable.empty()) {
        return all_in(ConfigPlace::portable, places.portable, "portable mode");
    }
    if (!places.program_dir.empty() && can_write_in(places.program_dir)) {
        ConfigLocation at{.place = ConfigPlace::program,
                          .file = places.program_dir / kConfigFileName,
                          .keep_dir = places.user_dir,
                          .why = "next to the program"};
        if (!places.user_dir.empty()) {
            at.older = {places.user_dir / kConfigFileName, places.user_dir / kOldSettingsName};
        }
        return at;
    }
    if (!places.user_dir.empty()) {
        return all_in(ConfigPlace::user, places.user_dir,
                      places.program_dir.empty() ? "the user's folder: this package keeps no files beside the program"
                                                 : "the user's folder: the program's folder cannot be written to");
    }
    return {.why = "no folder for it is known; the defaults are used"};
}

// Reads a configuration file; what is not understood becomes a warning.
LoadedConfig load_config(const fs::path& file) {
    LoadedConfig out;
    std::error_code ec;
    if (!fs::exists(file, ec)) {
        return out;
    }
    out.found = true;
    const std::optional<std::string> text = read_text(file);
    if (!text) {
        out.warnings.push_back(std::format("cannot read '{}'; the default settings are used", content::to_utf8(file)));
        return out;
    }
    ConfigParse parsed = parse_config(*text);
    out.config = std::move(parsed.config);
    for (const std::string& w : parsed.warnings) {
        out.warnings.push_back(std::format("'{}' {}", content::to_utf8(file), w));
    }
    return out;
}

// Writes a missing file, taking over the settings of an older one.
ConfigCreation create_config(const ConfigLocation& at) {
    ConfigCreation out;
    std::error_code ec;
    if (at.file.empty() || fs::exists(at.file, ec)) {
        return out;
    }
    PlayerConfig config;
    std::string from = "with the defaults";
    for (const fs::path& older : at.older) {
        if (!fs::exists(older, ec)) {
            continue;
        }
        const std::optional<std::string> text = read_text(older);
        if (!text) {
            // Not written now: the next start tries again, else the player's settings would be forgotten.
            out.problems.push_back(std::format("cannot read '{}', so '{}' is not written yet and the defaults are used",
                                               content::to_utf8(older), content::to_utf8(at.file)));
            return out;
        }
        ConfigParse parsed = parse_config(*text);
        config = std::move(parsed.config);
        for (const std::string& w : parsed.warnings) {
            out.problems.push_back(std::format("'{}' {}", content::to_utf8(older), w));
        }
        from = std::format("with the settings of '{}' (that file stays as it is and is not used any more)",
                           content::to_utf8(older));
        break;
    }
    if (const std::string error = write_text(at.file, format_config(config)); !error.empty()) {
        out.problems.push_back(error);
    } else {
        out.done.push_back(std::format("'{}' written {}", content::to_utf8(at.file), from));
    }
    return out;
}

// Saves the comfort settings; the player's other lines and sections stay.
std::string save_settings(const fs::path& file, const ComfortSettings& settings) {
    std::error_code ec;
    if (!fs::exists(file, ec)) {
        return write_text(file, format_config({.comfort = settings}));
    }
    const std::optional<std::string> text = read_text(file);
    if (!text) {
        return std::format("cannot read '{}'; the settings are not saved", content::to_utf8(file));
    }
    PlayerConfig config = parse_config(*text).config;  // the other sections as the player has them now
    config.comfort = settings;
    const std::string updated = update_config(*text, config);
    return updated == *text ? std::string{} : write_text(file, updated);
}

std::string replace_file(const fs::path& file, const std::string& text) {
    return write_text(file, text);
}

// Fills what the command line leaves open from the [program] settings.
void apply_program_settings(Options& o, const ProgramSettings& s, bool data_dir_in_env) {
    if (!o.mode_given) {
        o.presentation = s.mode == GameMode::classic ? Presentation::classic : Presentation::modern;
    }
    if (o.data_dir.empty() && !data_dir_in_env && !s.data_dir.empty()) {
        o.data_dir = s.data_dir;
        o.data_dir_from_config = true;
    }
    if (!o.fullscreen_given && !(o.window_size == render::Size{})) {
        o.fullscreen = false;  // --window alone asks for a window
        o.fullscreen_given = true;
    }
    if (o.window_size == render::Size{}) {
        o.window_size = {s.window_width, s.window_height};
    }
    if (!o.fullscreen_given && (s.start_as != StartAs::automatic || s.old_fullscreen)) {
        o.fullscreen = s.start_as != StartAs::window;
        o.fullscreen_given = true;
    }
    if (!o.vsync_given) {
        o.vsync = s.vsync;
    }
    if (!o.pointer && s.pointer != PointerChoice::automatic) {
        o.pointer = s.pointer == PointerChoice::original ? PointerStyle::original : PointerStyle::system;
    }
}

// The data folder of a run: the named one, else the user's, which a run by a machine never takes.
fs::path data_folder(const Options& options) {
    if (!options.data_dir.empty()) {
        return content::from_utf8(options.data_dir);
    }
    if (run_by_machine(options) && content::environment_variable("OPENMOO2_DATA_DIR").empty()) {
        throw content::ImportError(
            "io-error", "a test run does not use the player's data folder (use --data or OPENMOO2_DATA_DIR)");
    }
    return content::default_data_dir();
}

// The saves folder beside the imported data; empty when there is none.
fs::path default_saves_dir() {
    try {
        return content::default_data_dir().parent_path() / "saves";
    } catch (const content::ImportError&) {
        return {};
    }
}

}  // namespace openmoo2::app
