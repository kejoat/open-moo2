// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The configuration file on the disk: its place, the first start, reading and saving (#318).
#include "openmoo2/app/settings_store.hpp"

#include <algorithm>
#include <cerrno>
#include <format>
#include <fstream>
#include <optional>

#include "openmoo2/content/error.hpp"
#include "openmoo2/content/first_start.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/folder_lock.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/sim/galaxy_settings.hpp"
#include "openmoo2/sim/rule_options.hpp"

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
    if (const fs::path xdg = content::xdg_folder("XDG_CONFIG_HOME"); !xdg.empty()) {
        return xdg / "OpenMOO2";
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
    if (content::runs_in_appimage(dir, content::environment_variable("APPDIR"))) {
        return {};  // an AppImage runs from a folder that goes away
    }
    if (dir.filename() == "MacOS" && dir.parent_path().filename() == "Contents") {
        return {};  // a macOS bundle is signed as a whole
    }
    return dir;
}

// Tries it out: rights, read-only drives and the like cannot be told in a portable way. A full disk is no reason to
// look for the settings elsewhere (#1528): it is enough that a file can be made, or that only the room for it is
// missing.
bool can_write_in(const fs::path& dir) {
    const fs::path probe = dir / "openmoo2-write-test.tmp";
    bool ok = false;
    {
        errno = 0;
        const std::ofstream out(probe, std::ios::binary | std::ios::trunc);
        ok = out.is_open() || errno == ENOSPC;
    }
    std::error_code ec;
    fs::remove(probe, ec);
    return ok;
}

// File helpers of the configuration file.
// The whole file; nullopt when it cannot be read.
std::optional<std::string> read_text(const fs::path& file, std::chrono::milliseconds patience = {}) {
    auto text = read_file_text(file, kMostSettingsBytes, patience);
    return text ? std::optional{std::move(*text)} : std::nullopt;
}

// The file that is written for `file`: what a link names, so that the link stays one (#1582). A link into a
// folder that is gone is itself replaced.
fs::path behind_links(const fs::path& file) {
    constexpr int kMostLinks = 40;  // as many as Linux follows
    fs::path at = file;
    std::error_code ec;
    for (int i = 0; i < kMostLinks; ++i) {
        if (!fs::is_symlink(fs::symlink_status(at, ec))) {
            return at == file || fs::is_directory(at.parent_path(), ec) ? at : file;
        }
        const fs::path next = fs::read_symlink(at, ec);
        if (ec) {
            return file;
        }
        at = at.parent_path() / next;  // an absolute one stands for itself
    }
    return file;
}

// The folder whose lock stands for `file`: that of the file which is written, so that a program that names a link and
// one that names its target wait for each other.
fs::path lock_folder(const fs::path& file) {
    std::error_code ec;
    const fs::path target = behind_links(file);
    const fs::path whole = fs::absolute(target, ec);  // a bare name has no folder of its own
    return (ec ? target : whole).parent_path();
}

// Why nothing is written while another still has the folder: it would be made from what was read beside its writing.
constexpr std::string_view kBusy = "another OpenMOO2 is still writing there";

// Replaces `file` through a temporary file; the error text, empty on success.
std::string write_text(const fs::path& file, const std::string& text) {
    std::error_code ec;
    if (file.has_parent_path()) {
        fs::create_directories(file.parent_path(), ec);
        if (ec) {
            return std::format("cannot create the folder of '{}': {}", content::to_utf8(file), ec.message());
        }
    }
    const fs::path target = behind_links(file);
    const fs::file_status before = fs::status(target, ec);
    if (const auto problem = openmoo2::replace_file(target, bytes_of(text))) {
        return std::format("'{}': {}", content::to_utf8(target), file_problem_text(*problem, text.size()));
    }
    if (target != file && fs::exists(before)) {  // a file elsewhere may be private, or shared with a group
        fs::permissions(target, before.permissions(), ec);
        if (ec) {
            OPENMOO2_LOG_WARN("config", "'{}' does not keep its rights: {}", log::path_str(target), ec.message());
        }
    }
    return {};
}

// Writes the settings `text` over a file that held `bytes`. When `text` was not made from these very bytes (another
// encoding, no text at all, #669) or leaves something of an older version out (#1060), they are kept in a copy first;
// without a copy nothing is written. `lock`: the folder, which the caller holds.
std::string write_over(const FolderLock& lock, const fs::path& file, const std::string& bytes, bool as_it_was,
                       const std::string& text) {
    if (as_it_was) {
        return write_text(file, text);
    }
    const auto kept = keep_old_copy(file, bytes_of(bytes));
    if (!kept) {
        return std::format("'{}' is not changed: {}", content::to_utf8(file), kept.error());
    }
    std::string error = write_text(file, text);
    if (error.empty()) {
        OPENMOO2_LOG_INFO("app", "'{}' is written anew; the file as it was is '{}'", log::path_str(file),
                          log::path_str(kept->file.filename()));
    } else if (kept->made && lock.held()) {  // else another program may rely on this copy by now
        std::error_code ec;
        fs::remove(kept->file, ec);
    }
    return error;
}

// What the log says about a file whose bytes are no UTF-8 (#1045); empty for every other one.
std::string encoding_note(const fs::path& file, const std::string& bytes) {
    const std::size_t line = first_line_not_utf8(bytes);
    if (line == 0) {
        return {};
    }
    return std::format(
        "'{}' is not written as UTF-8 (line {}); {}. Save the file as UTF-8 to be sure of its umlauts "
        "and accents",
        content::to_utf8(file), line,
        kNamesAreText ? "such lines are read in the old encoding of this Windows" : "such lines count as they are");
}

// The log says when the player's notes could not be taken along; the copy beside the file has them.
void report_left_out(const fs::path& file, const WrittenConfig& written) {
    for (const std::string& line : written.taken_out) {
        OPENMOO2_LOG_INFO("config", "'{}' {}", log::path_str(file), line);
    }
    if (!written.problem.empty()) {
        OPENMOO2_LOG_WARN("config", "'{}' gets its settings alone, without the notes in it: {}", log::path_str(file),
                          written.problem);
    }
}

// Whether there is anything in a file at all: a power failure can leave an empty one.
bool says_nothing(const std::string& text) {
    return text.find_first_not_of(" \t\r\n") == std::string::npos;
}

// A file the player protected is not to be changed; replacing it would work on some systems all the same.
bool write_protected(const fs::path& file) {
    std::error_code ec;
    const fs::file_status status = fs::status(file, ec);
    return !ec && (status.permissions() & fs::perms::owner_write) == fs::perms::none;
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
        if (places.program_dir.empty()) {
            return all_in(ConfigPlace::user, places.user_dir,
                          "the user's folder: this package keeps no files beside the program");
        }
        ConfigLocation at =
            all_in(ConfigPlace::user, places.user_dir, "the user's folder: the program's folder cannot be written to");
        at.beside = places.program_dir / kConfigFileName;
        return at;
    }
    return {.why = "no folder for it is known; the defaults are used"};
}

// A start as administrator leaves such a file behind (#1345).
std::string file_beside(const ConfigLocation& at) {
    std::error_code ec;
    if (at.beside.empty() || !fs::exists(at.beside, ec)) {
        return {};
    }
    const std::optional<std::string> bytes = read_text(at.beside);
    const std::optional<std::string> text = bytes ? config_text(*bytes) : std::nullopt;
    const std::string holds = text ? std::format("{} of its settings are not the default",
                                                 changed_settings(parse_config(*text).config).size())
                                   : std::string{"it cannot be read"};
    return std::format(
        "the file '{}' beside the program does not count: this start cannot change it, so it is not the "
        "player's own; {}",
        content::to_utf8(at.beside), holds);
}

// Reads a configuration file; what is not understood becomes a warning.
LoadedConfig load_config(const fs::path& file, std::chrono::milliseconds patience) {
    LoadedConfig out;
    const FolderLock lock(lock_folder(file));  // an open file could not be exchanged by another program
    const auto text = read_file_text(file, kMostSettingsBytes, patience);
    if (!text) {
        const ReadError& error = text.error();
        if (error.why == ReadError::Why::missing) {
            return out;
        }
        out.found = true;
        out.config = silent_file_config();  // the player is not a new one
        (error.why == ReadError::Why::unreadable ? out.unread : out.refused) = file;
        out.warnings.push_back(
            std::format("cannot read '{}': {}; the default settings are used", content::to_utf8(file), error.text()));
        return out;
    }
    out.found = true;
    out.config = silent_file_config();  // as above
    const std::optional<std::string> plain = config_text(*text);
    if (!plain || says_nothing(*plain)) {
        out.refused = file;
        out.warnings.push_back(std::format("'{}' is {}; the default settings are used", content::to_utf8(file),
                                           plain ? "empty" : "no text this program can read (save it as UTF-8)"));
        return out;
    }
    if (std::string note = encoding_note(file, *text); !note.empty()) {
        out.warnings.push_back(std::move(note));
    }
    ConfigParse parsed = parse_config(*plain);
    out.config = std::move(parsed.config);
    out.mistakes = std::move(parsed.mistakes);
    for (const std::string& w : parsed.warnings) {
        out.warnings.push_back(std::format("'{}' {}", content::to_utf8(file), w));
    }
    return out;
}

// Writes a missing file, taking over the settings of an older one.
ConfigCreation create_config(const ConfigLocation& at) {
    ConfigCreation out;
    // Only a file that is certainly not there is written: a folder that does not answer is no missing file (#1113).
    if (at.file.empty()) {
        return out;
    }
    const FolderLock lock(lock_folder(at.file));
    if (lock.busy()) {  // another program may be making this very file; an older one counts for this run
        std::error_code missing;
        for (const fs::path& older : at.older) {
            if (fs::exists(older, missing)) {
                out.waiting = older;
                break;
            }
        }
        out.problems.push_back(std::format("'{}' is not written yet: {}", content::to_utf8(at.file), kBusy));
        return out;
    }
    if (const auto there = read_file_text(at.file, 0); there || there.error().why != ReadError::Why::missing) {
        return out;
    }
    std::error_code ec;
    std::string fresh = format_config({}, rule_names());
    std::string from = "with the defaults";
    fs::path taken_from;
    for (const fs::path& older : at.older) {
        if (!fs::exists(older, ec)) {
            continue;
        }
        const auto bytes = read_file_text(older, kMostSettingsBytes, kPatience);
        const std::optional<std::string> text = bytes ? config_text(*bytes) : std::nullopt;
        if (!text || says_nothing(*text)) {
            // Not written now: the next start tries again, else the player's settings would be forgotten.
            (!bytes && bytes.error().why == ReadError::Why::unreadable ? out.unread : out.refused) = older;
            out.problems.push_back(std::format("cannot read '{}', so '{}' is not written yet and the defaults are used",
                                               content::to_utf8(older), content::to_utf8(at.file)));
            return out;
        }
        if (std::string note = encoding_note(older, *bytes); !note.empty()) {
            out.problems.push_back(std::move(note));
        }
        ConfigParse parsed = parse_config(*text);
        // Its comments and unknown lines come along; when that cannot be done safely, its values alone.
        RefreshedConfig today = refresh_config(*text, rule_names());
        switch (today.state) {
            case RefreshedConfig::State::done:
                fresh = std::move(today.text);
                break;
            case RefreshedConfig::State::up_to_date:
                fresh = *text;
                break;
            case RefreshedConfig::State::refused:
                out.problems.push_back(std::format("the comments of '{}' are not taken over, only its settings: {}",
                                                   content::to_utf8(older), today.problem));
                [[fallthrough]];
            case RefreshedConfig::State::nothing:
                fresh = format_config(parsed.config, rule_names());
                break;
        }
        for (const std::string& w : parsed.warnings) {
            out.problems.push_back(std::format("'{}' {}", content::to_utf8(older), w));
        }
        taken_from = older;
        from = std::format("with the settings of '{}' (that file stays as it is and is not used any more)",
                           content::to_utf8(older));
        break;
    }
    if (const std::string error = write_text(at.file, fresh); !error.empty()) {
        out.problems.push_back(error);
        if (!taken_from.empty()) {
            out.waiting = taken_from;
            out.problems.push_back(std::format("the settings of '{}' count until '{}' can be written",
                                               content::to_utf8(taken_from), content::to_utf8(at.file)));
        }
    } else {
        out.done.push_back(std::format("'{}' written {}", content::to_utf8(at.file), from));
    }
    return out;
}

LoadedConfig load_config_in_use(const ConfigLocation& at, const ConfigCreation& creation) {
    LoadedConfig loaded = load_config(at.file);
    return loaded.found || creation.waiting.empty() ? loaded : load_config(creation.waiting);
}

// Brings the file up to date; one of an older version is kept beside it.
ConfigCreation refresh_file(const fs::path& file) {
    ConfigCreation out;
    std::error_code ec;
    if (file.empty() || !fs::exists(file, ec)) {
        return out;
    }
    const std::string name = content::to_utf8(file);
    const auto leave = [&](std::string_view why) {
        out.problems.push_back(
            std::format("'{}' is not brought up to date and stays as it is; all its settings count: {}", name, why));
        return out;
    };
    const FolderLock lock(lock_folder(file));  // two programs that start at once bring it up to date one by one
    if (lock.busy()) {
        return leave(kBusy);
    }
    const std::optional<std::string> bytes = read_text(file, kPatience);
    const std::optional<std::string> text = bytes ? config_text(*bytes) : std::nullopt;
    if (!text) {
        return out;  // load_config says it
    }
    const RefreshedConfig today = refresh_config(*text, rule_names());
    if (today.state == RefreshedConfig::State::refused) {
        return leave(today.problem);
    }
    if (today.state != RefreshedConfig::State::done) {
        return out;
    }
    if (write_protected(file)) {
        return leave("it is write-protected");
    }
    // A file whose explanations alone are old needs no copy: nothing of the player is changed.
    OldCopy old;
    if (today.copy || *text != *bytes || first_line_not_utf8(*bytes) != 0) {
        auto kept = keep_old_copy(file, bytes_of(*bytes));
        if (!kept) {
            return leave(kept.error());
        }
        old = std::move(*kept);
    }
    if (const std::string error = write_text(file, today.text); !error.empty()) {
        if (old.made && lock.held()) {  // as in write_over
            fs::remove(old.file, ec);
        }
        return leave(error);
    }
    for (const std::string& line : today.taken_out) {
        out.done.push_back(std::format("'{}' {}", name, line));
    }
    if (old.file.empty()) {
        out.done.push_back(std::format("'{}' has the explanations and defaults of this version now", name));
        return out;
    }
    if (std::string note = encoding_note(old.file, *bytes); !note.empty()) {
        out.problems.push_back(std::move(note));  // the new file is UTF-8: nobody else would say it
    }
    out.done.push_back(
        std::format("'{}' written in the form of this version; every changed setting, note and unknown line is kept, "
                    "the old file is '{}'",
                    name, content::to_utf8(old.file.filename())));
    return out;
}

// The registry of the rules for the comment in the file: what can be chosen, fixes first.
RuleNames rule_names() {
    static const std::vector<RuleName> names = [] {
        std::vector<RuleName> out;
        for (const sim::RuleOptionDef& rule : sim::rule_option_registry()) {
            if (rule.implemented && !sim::earlier_shape(rule.id)) {
                out.push_back({.id = rule.id,
                               .name = rule.name_en,
                               .recommended = rule.recommended,
                               .held_back = sim::held_back(rule.id)});
            }
        }
        return out;
    }();
    return names;
}

// The one change in the player's file.
std::string change_program_settings(const fs::path& file, const std::function<void(ProgramSettings&)>& change) {
    std::error_code ec;
    if (file.empty() || !fs::exists(file, ec)) {
        return {};
    }
    const FolderLock lock(lock_folder(file));
    if (lock.busy()) {
        return std::format("'{}': {}; the choice is not saved", content::to_utf8(file), kBusy);
    }
    const std::optional<std::string> text = read_text(file);
    if (!text) {
        return std::format("cannot read '{}'; the choice is not saved", content::to_utf8(file));
    }
    const std::optional<std::string> plain = config_text(*text);
    if (!plain) {
        return std::format("'{}' is no text this program can read; the choice is not saved", content::to_utf8(file));
    }
    const PlayerConfig before = parse_config(*plain).config;
    PlayerConfig config = before;
    change(config.program);
    if (config == before) {
        return {};
    }
    const WrittenConfig written = write_config(*plain, before, config, rule_names());
    report_left_out(file, written);
    return write_over(lock, file, *text, plain == text && !written.copy, written.text);
}

std::vector<std::string> SettingsFile::typed_defaults() const {
    if (file_.empty()) {
        return {};
    }
    const FolderLock lock(lock_folder(file_));
    const std::optional<std::string> bytes = read_text(file_);
    const std::optional<std::string> text = bytes ? config_text(*bytes) : std::nullopt;
    return text ? openmoo2::typed_defaults(*text) : std::vector<std::string>{};
}

LoadedConfig SettingsFile::load() {
    LoadedConfig loaded = load_config(file_);
    if (!older_.empty() && !loaded.found) {
        if (older_counts_) {
            loaded = load_config(older_);
        } else {
            loaded.unread = older_;
        }
    }
    known_ = loaded.config;
    return loaded;
}

// Saves what this run has changed; everything else of the player stays as it is in the file now.
std::string SettingsFile::save(const ComfortSettings& settings, std::chrono::milliseconds patience,
                               std::span<const std::string> released) {
    if (file_.empty()) {
        return {};
    }
    const auto refused = [](const fs::path& file, const ReadError& why) {
        return std::format("cannot read '{}': {}; the settings are not saved", content::to_utf8(file), why.text());
    };
    if (const auto there = read_file_text(file_, 0);
        !there && there.error().why == ReadError::Why::missing && !older_.empty()) {
        // The player's settings of an older place come first, else they would be forgotten behind this new file.
        const ConfigCreation taken = create_config({.file = file_, .older = {older_}});
        if (!taken.unread.empty()) {
            return refused(older_, ReadError{});
        }
        if (!taken.waiting.empty()) {  // still no room: a small new file would hide the older one for good
            return taken.problems.back();
        }
        for (const std::string& line : taken.done) {
            OPENMOO2_LOG_INFO("config", "{}", line);
        }
        for (const std::string& line : taken.problems) {
            OPENMOO2_LOG_WARN("config", "{}", line);
        }
        older_.clear();
    }
    const FolderLock lock(lock_folder(file_));  // what another program writes comes before this look or after it
    if (lock.busy()) {
        return std::format("'{}': {}; the settings are not saved", content::to_utf8(file_), kBusy);
    }
    auto text = read_file_text(file_, kMostSettingsBytes, patience);
    std::string error;
    fs::path aside;
    if (!text && text.error().why == ReadError::Why::too_large) {  // no settings, and no copy of it is made
        auto renamed = set_aside(file_);
        if (!renamed) {
            return std::format("'{}' is not changed: {}", content::to_utf8(file_), renamed.error());
        }
        aside = std::move(*renamed);
        text = Unexpected{ReadError{.why = ReadError::Why::missing}};
    }
    if (!text && text.error().why != ReadError::Why::missing) {
        return refused(file_, text.error());
    }
    PlayerConfig now = known_;
    now.comfort = settings;
    const std::optional<std::string> plain = text ? config_text(*text) : std::nullopt;
    if (!text) {
        error = write_text(file_, format_config(now, rule_names()));
        if (!error.empty() && !aside.empty()) {
            std::error_code ec;
            fs::rename(aside, file_, ec);  // as it was
        }
    } else if (!plain) {  // nothing of it counts: a whole new file
        error = write_over(lock, file_, *text, false, format_config(now, rule_names()));
    } else if (const WrittenConfig written = write_config(*plain, known_, now, rule_names(), released);
               written.text != *plain) {
        report_left_out(file_, written);
        error = write_over(lock, file_, *text, *plain == *text && !written.copy, written.text);
    }
    if (error.empty()) {
        known_ = std::move(now);
    }
    return error;
}

std::string SettingsFile::change_program(const std::function<void(ProgramSettings&)>& change) {
    std::string error = change_program_settings(file_, change);
    if (error.empty()) {
        change(known_.program);
    }
    return error;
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
        o.fullscreen_from_config = true;
    }
    o.monitor = s.monitor;
    o.resolution = {s.resolution_width, s.resolution_height};
    if (!o.vsync_given) {
        o.vsync = s.vsync;
    }
    if (!o.pointer && s.pointer != PointerChoice::automatic) {
        o.pointer = s.pointer == PointerChoice::original ? PointerStyle::original : PointerStyle::system;
        o.pointer_from_config = true;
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
