// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Logging implementation: module registry and levels, line formatting, spdlog sinks, in-memory ring buffer.
#include "openmoo2/core/log.hpp"

#include <spdlog/logger.h>
#include <spdlog/sinks/dist_sink.h>
#include <spdlog/sinks/rotating_file_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <deque>
#include <exception>
#include <iterator>
#include <memory>
#include <mutex>
#include <system_error>
#include <thread>
#include <utility>

#include "log_internal.hpp"
#include "openmoo2/core/crash.hpp"
#include "openmoo2/core/folder_lock.hpp"
#include "openmoo2/core/utf8.hpp"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <pthread.h>
#else
#include <sys/syscall.h>
#include <unistd.h>
#endif

#ifndef OPENMOO2_SOURCE_ROOT
#define OPENMOO2_SOURCE_ROOT ""
#endif

namespace openmoo2::log {

// Grants log.cpp access to Module internals without exposing setters publicly.
struct ModuleAccess {
    static void set(Module& mod, Level sink_level, Level ring_level, Level small_level) noexcept {
        mod.level_.store(sink_level, std::memory_order_relaxed);
        mod.small_.store(small_level, std::memory_order_relaxed);
        mod.gate_.store(std::min({sink_level, ring_level, small_level}), std::memory_order_relaxed);
    }
    static Level sink_level(const Module& mod) noexcept { return mod.level_.load(std::memory_order_relaxed); }
    static Level small_level(const Module& mod) noexcept { return mod.small_.load(std::memory_order_relaxed); }
};

namespace {

constexpr std::size_t kRingLineChars = 512;  // longer lines are truncated in the ring (not in the file)

// Fixed-size slots so the crash path can read them without allocating.
class RingBuffer {
public:
    void reset(std::size_t capacity) {
        const std::scoped_lock lock{mutex_};
        slots_.assign(std::max<std::size_t>(capacity, 1), {});
        lengths_.assign(slots_.size(), 0);
        written_ = 0;
    }

    void push(std::string_view line) noexcept {
        const std::scoped_lock lock{mutex_};
        if (slots_.empty()) {
            return;
        }
        const std::size_t index = written_ % slots_.size();
        auto& slot = slots_[index];
        const std::size_t n = std::min(line.size(), slot.size());
        std::ranges::copy(line.substr(0, n), slot.begin());
        lengths_[index] = n;
        ++written_;
    }

    std::vector<std::string> lines() {
        const std::scoped_lock lock{mutex_};
        std::vector<std::string> result;
        for_each_unlocked([&](std::string_view line) { result.emplace_back(line); });
        return result;
    }

    std::size_t write_crash_safe(const internal::RawOut& out) noexcept {
        // The crashing thread may hold the lock; give other threads a moment, then read without it.
        bool locked = false;
        for (int attempt = 0; attempt < 100 && !locked; ++attempt) {
            locked = mutex_.try_lock();
            if (!locked) {
                std::this_thread::yield();
            }
        }
        // Folders nobody has named to hide_folder() stand in the lines as they are; a report shows none (#1400).
        // Static: one thread at a time writes a report, and its stack may be nearly used up.
        static std::array<char, kRingLineChars> shown{};
        std::size_t count = 0;
        for_each_unlocked([&](std::string_view line) {
            std::copy_n(line.begin(), line.size(), shown.begin());
            const std::size_t size = internal::hide_home(shown.data(), line.size());
            out({shown.data(), internal::only_names(shown.data(), size, line.size() == shown.size())});
            out("\n");
            ++count;
        });
        if (locked) {
            mutex_.unlock();
        }
        return count;
    }

private:
    template <class F>
    void for_each_unlocked(F&& visit) {
        const std::size_t capacity = slots_.size();
        if (capacity == 0) {
            return;
        }
        const std::size_t count = std::min(written_, capacity);
        for (std::size_t i = written_ - count; i < written_; ++i) {
            const std::size_t index = i % capacity;
            visit(std::string_view{slots_[index].data(), lengths_[index]});
        }
    }

    std::mutex mutex_;
    std::vector<std::array<char, kRingLineChars>> slots_;
    std::vector<std::size_t> lengths_;
    std::size_t written_ = 0;
};

// One rotating file and how many older ones it keeps.
struct LogFile {
    std::filesystem::path path{};
    std::size_t max_files = 0;
};

// Everything the logger keeps: modules and their levels, the two files and the ring.
struct State {
    State()
        : dist{std::make_shared<spdlog::sinks::dist_sink_mt>()},
          logger{"openmoo2", dist},
          small{std::make_shared<spdlog::sinks::dist_sink_mt>()},
          small_logger{"openmoo2-small", small} {
        logger.set_level(spdlog::level::trace);  // filtering happens in Module
        logger.flush_on(spdlog::level::warn);
        small_logger.set_level(spdlog::level::trace);
        small_logger.flush_on(spdlog::level::trace);  // few lines, and each may be the last one
        ring.reset(Config{}.recent_capacity);
    }

    std::mutex mutex;  // guards modules, levels and file
    std::deque<Module> modules;
    Level default_level = build_default_level();
    std::vector<std::pair<std::string, Level>> overrides;
    Level recent_level = Config{}.recent_level;
    std::vector<std::pair<std::string, Level>> recent_modules = Config{}.recent_modules;
    std::vector<LogFile> files;
    std::unique_ptr<FolderLock> folder;  // of the log files, while this program writes them (#1856)
    bool small_on = false;
    std::vector<std::string> small_modules;

    std::shared_ptr<spdlog::sinks::dist_sink_mt> dist;  // thread-safe sink list, swapped by init()
    spdlog::logger logger;
    std::shared_ptr<spdlog::sinks::dist_sink_mt> small;  // the small log, as above
    spdlog::logger small_logger;
    RingBuffer ring;
};

// The one instance, created on first use.
State& state() {
    static State instance;
    return instance;
}

// A module's level, and the levels of its three sinks (the lock is held).
Level effective_level(const State& st, std::string_view name) {
    for (const auto& [mod, lvl] : st.overrides) {
        if (mod == name) {
            return lvl;
        }
    }
    return st.default_level;
}

void apply_level_locked(const State& st, Module& mod) {
    const bool named = std::ranges::find(st.small_modules, mod.name()) != st.small_modules.end();
    const Level small = !st.small_on ? Level::off : named ? Level::info : Level::error;
    const auto own = std::ranges::find(st.recent_modules, mod.name(), &std::pair<std::string, Level>::first);
    const Level recent = own == st.recent_modules.end() ? st.recent_level : own->second;
    ModuleAccess::set(mod, effective_level(st, mod.name()), recent, small);
}

void apply_levels_locked(State& st) {
    for (auto& mod : st.modules) {
        apply_level_locked(st, mod);
    }
}

// Opens (and creates) a rotating file; throws when that fails.
spdlog::sink_ptr open_rotating(const std::filesystem::path& file, std::size_t max_bytes, std::size_t max_files) {
    if (file.has_parent_path()) {
        std::filesystem::create_directories(file.parent_path());
    }
    // spdlog takes narrow (ANSI code page on Windows) names; path::string() converts or throws.
    auto sink = std::make_shared<spdlog::sinks::rotating_file_sink_mt>(file.string(), max_bytes, max_files);
    sink->set_pattern("%v");
    return sink;
}

spdlog::level::level_enum to_spdlog(Level lvl) noexcept {
    switch (lvl) {
        case Level::trace:
            return spdlog::level::trace;
        case Level::debug:
            return spdlog::level::debug;
        case Level::info:
            return spdlog::level::info;
        case Level::warn:
            return spdlog::level::warn;
        case Level::error:
            return spdlog::level::err;
        case Level::fatal:
            return spdlog::level::critical;
        case Level::off:
            break;
    }
    return spdlog::level::off;
}

char lower_ascii(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

bool equals_ignore_case(std::string_view a, std::string_view b) noexcept {
    return a.size() == b.size() &&
           std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return lower_ascii(x) == lower_ascii(y); });
}

std::string_view trim(std::string_view s) noexcept {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) {
        s.remove_prefix(1);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) {
        s.remove_suffix(1);
    }
    return s;
}

bool valid_module_name(std::string_view name) noexcept {
    return !name.empty() && std::ranges::all_of(name, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' ||
               c == '.';
    });
}

std::string read_env(const char* name) {
#if defined(_WIN32)
    char* value = nullptr;
    std::size_t size = 0;
    if (_dupenv_s(&value, &size, name) != 0 || value == nullptr) {
        return {};
    }
    const std::unique_ptr<char, decltype(&std::free)> owner{value, &std::free};
    return std::string{value};
#else
    const char* value = std::getenv(name);  // NOLINT(concurrency-mt-unsafe): read once during init
    return value == nullptr ? std::string{} : std::string{value};
#endif
}

// What Mark and Quiet set for this thread.
thread_local const char* g_mark = nullptr;
thread_local int g_quiet = 0;

// The folders of hide_folder(), with '/' as their separator, longest first.
struct Hidden {
    std::mutex mutex;
    std::vector<std::string> folders;
};
Hidden& hidden() {
    static Hidden instance;
    return instance;
}

// The same character in a path: either separator, and on Windows either case.
bool same_in_path(char a, char b) noexcept {
    a = a == '\\' ? '/' : a;
    b = b == '\\' ? '/' : b;
#if defined(_WIN32)
    return lower_ascii(a) == lower_ascii(b);
#else
    return a == b;
#endif
}

// Takes the hidden folders out of the text from `from` on.
void strip_folders(std::string& line, std::size_t from) {
    auto& h = hidden();
    const std::scoped_lock lock{h.mutex};
    for (const std::string& folder : h.folders) {
        const std::size_t leaf = folder.find_last_of('/') + 1;
        std::size_t at = from;
        while (at + folder.size() <= line.size()) {
            const auto found = std::search(line.begin() + static_cast<std::ptrdiff_t>(at), line.end(), folder.begin(),
                                           folder.end(), same_in_path);
            if (found == line.end()) {
                break;
            }
            at = static_cast<std::size_t>(found - line.begin());
            const std::size_t end = at + folder.size();
            const bool starts = at == from || std::string_view{" '\"=(:["}.find(line[at - 1]) != std::string_view::npos;
            const bool below = end < line.size() && (line[end] == '/' || line[end] == '\\');
            const bool alone =
                end >= line.size() || std::string_view{" '\":;,)]"}.find(line[end]) != std::string_view::npos;
            if (starts && below) {
                line.erase(at, folder.size() + 1);
            } else if (starts && alone) {
                line.erase(at, leaf);
                at += folder.size() - leaf;
            } else {
                ++at;
            }
        }
    }
}

// Bytes of one message. A value out of a file may have any length (#1115): the log keeps the beginning. Of a folder
// that the cut goes through only a part is there, which is not known as one to hide: so the last bytes before it go as
// well.
constexpr std::size_t kLongestMessage = 8 * 1024;
constexpr std::size_t kAtTheCut = 1024;

// Ends a message that was cut: whole letters, then how long it was.
void end_message(std::string& line, std::size_t message, std::size_t bytes) {
    const std::size_t there = line.size() - message;
    std::size_t end = message + std::min(kLongestMessage, there - std::min(there, kAtTheCut));
    while (end > message && (static_cast<unsigned char>(line[end]) & 0xC0U) == 0x80U) {
        --end;
    }
    line.resize(end);
    std::format_to(std::back_inserter(line), "...({} bytes)", bytes);
}

// Control signs from `from` on as printable() writes them. One of the second row (U+0080 to U+009F) has two bytes.
void clean_signs(std::string& text, std::size_t from, bool mark_lines) {
    const auto sign_at = [&](std::size_t i) -> std::size_t {  // bytes of the sign, 0 = none
        const auto c = static_cast<unsigned char>(text[i]);
        if (c == '\n') {
            return mark_lines ? 1 : 0;
        }
        if (c < 0x20 || c == 0x7F) {
            return c == '\t' ? 0 : 1;
        }
        const auto next = i + 1 < text.size() ? static_cast<unsigned char>(text[i + 1]) : 0U;
        return c == 0xC2 && next >= 0x80 && next < 0xA0 ? 2 : 0;
    };
    std::size_t at = from;
    while (at < text.size() && sign_at(at) == 0) {
        ++at;
    }
    if (at == text.size()) {
        return;  // nearly always
    }
    std::string rest;
    for (std::size_t i = at; i < text.size();) {
        const std::size_t bytes = sign_at(i);
        if (bytes == 0) {
            rest += text[i++];
        } else if (text[i] == '\n') {
            rest += "\n    | ";
            ++i;
        } else {
            std::format_to(std::back_inserter(rest), "\\x{:02x}", static_cast<unsigned char>(text[i + bytes - 1]));
            i += bytes;
        }
    }
    text.replace(at, std::string::npos, rest);
}

void set_error(std::string* error, std::string text) {
    if (error != nullptr) {
        *error = std::move(text);
    }
}

}  // namespace

std::optional<Level> parse_level(std::string_view text) noexcept {
    text = trim(text);
    struct Name {
        std::string_view text;
        Level level;
    };
    static constexpr std::array<Name, 9> kNames{{{.text = "trace", .level = Level::trace},
                                                 {.text = "debug", .level = Level::debug},
                                                 {.text = "info", .level = Level::info},
                                                 {.text = "warn", .level = Level::warn},
                                                 {.text = "warning", .level = Level::warn},
                                                 {.text = "error", .level = Level::error},
                                                 {.text = "fatal", .level = Level::fatal},
                                                 {.text = "critical", .level = Level::fatal},
                                                 {.text = "off", .level = Level::off}}};
    for (const auto& name : kNames) {
        if (equals_ignore_case(text, name.text)) {
            return name.level;
        }
    }
    return std::nullopt;
}

std::string_view to_string(Level level) noexcept {
    switch (level) {
        case Level::trace:
            return "TRACE";
        case Level::debug:
            return "DEBUG";
        case Level::info:
            return "INFO";
        case Level::warn:
            return "WARN";
        case Level::error:
            return "ERROR";
        case Level::fatal:
            return "FATAL";
        case Level::off:
            break;
    }
    return "OFF";
}

std::optional<LevelSpec> parse_level_spec(std::string_view text, std::string* error) {
    LevelSpec spec;
    std::size_t pos = 0;
    while (pos <= text.size()) {
        std::size_t comma = text.find(',', pos);
        if (comma == std::string_view::npos) {
            comma = text.size();
        }
        const std::string_view token = trim(text.substr(pos, comma - pos));
        pos = comma + 1;
        if (token.empty()) {
            continue;
        }
        const std::size_t eq = token.find('=');
        const std::string_view name = eq == std::string_view::npos ? std::string_view{"*"} : trim(token.substr(0, eq));
        const std::string_view level_text = eq == std::string_view::npos ? token : trim(token.substr(eq + 1));
        const auto lvl = parse_level(level_text);
        if (!lvl) {
            set_error(error,
                      std::format("unknown log level '{}' in level spec '{}' (expected trace, debug, info, warn, "
                                  "error, fatal or off)",
                                  level_text, text));
            return std::nullopt;
        }
        if (name == "*") {
            spec.default_level = lvl;
        } else if (!valid_module_name(name)) {
            set_error(error, std::format("invalid module name '{}' in level spec '{}' (letters, digits, '_', '-', '.')",
                                         name, text));
            return std::nullopt;
        } else {
            spec.modules.emplace_back(std::string{name}, *lvl);
        }
    }
    return spec;
}

// Info in release builds, debug otherwise.
Level build_default_level() noexcept {
#ifdef NDEBUG
    return Level::info;
#else
    return Level::debug;
#endif
}

bool set_levels(std::string_view spec, std::string* error) {
    const auto parsed = parse_level_spec(spec, error);
    if (!parsed) {
        return false;
    }
    auto& st = state();
    const std::scoped_lock lock{st.mutex};
    if (parsed->default_level) {
        st.default_level = *parsed->default_level;
    }
    for (const auto& [name, lvl] : parsed->modules) {
        auto it = std::ranges::find(st.overrides, name, &std::pair<std::string, Level>::first);
        if (it != st.overrides.end()) {
            it->second = lvl;
        } else {
            st.overrides.emplace_back(name, lvl);
        }
    }
    apply_levels_locked(st);
    return true;
}

Level level(std::string_view module_name) {
    auto& st = state();
    const std::scoped_lock lock{st.mutex};
    return effective_level(st, module_name);
}

Module& module(std::string_view name) {
    auto& st = state();
    const std::scoped_lock lock{st.mutex};
    for (auto& mod : st.modules) {
        if (mod.name() == name) {
            return mod;
        }
    }
    Module& mod = st.modules.emplace_back(std::string{name});
    apply_level_locked(st, mod);
    return mod;
}

bool init(const Config& config, std::string* error) {
    auto& st = state();
    std::string problems;
    auto add_problem = [&problems](const std::string& text) {
        if (!problems.empty()) {
            problems += "; ";
        }
        problems += text;
    };

    st.ring.reset(config.recent_capacity);
    {
        const std::scoped_lock lock{st.mutex};
        st.default_level = build_default_level();
        st.overrides.clear();
        st.recent_level = config.recent_level;
        st.small_on = false;
        st.small_modules = config.small_modules;
        apply_levels_locked(st);
    }
    std::string spec_error;
    if (!config.default_levels.empty() && !set_levels(config.default_levels, &spec_error)) {
        add_problem(spec_error);
    }
    if (config.read_env) {
        const std::string env = read_env("OPENMOO2_LOG");
        if (!env.empty() && !set_levels(env, &spec_error)) {
            add_problem("OPENMOO2_LOG: " + spec_error);
        }
    }
    if (!config.levels.empty() && !set_levels(config.levels, &spec_error)) {
        add_problem(spec_error);
    }

    std::vector<spdlog::sink_ptr> sinks;
    if (config.console) {
        auto console = std::make_shared<spdlog::sinks::stderr_color_sink_mt>();
        console->set_pattern("%^%v%$");
        console->set_level(to_spdlog(config.console_level));
        sinks.push_back(std::move(console));
    }
    std::vector<LogFile> files;
    // Opens one of the two files into its list of sinks.
    const auto open = [&](const std::filesystem::path& file, std::size_t max_bytes, std::size_t max_files,
                          std::vector<spdlog::sink_ptr>& into) {
        if (file.empty()) {
            return;
        }
        try {
            into.push_back(open_rotating(file, max_bytes, max_files));
            files.push_back({.path = file, .max_files = max_files});
        } catch (const std::exception& e) {
            add_problem(std::format("cannot open log file '{}': {}", path_str(file), e.what()));
        }
    };
    std::vector<spdlog::sink_ptr> small_sinks;
    // Two programs cannot share a rotating file: Windows renames no file the other holds open, and the library then
    // empties it. So the one that comes second writes beside the first.
    st.folder.reset();
    // Only the folder of the small log, which the program chooses itself: a file named by hand may lie beside the saves
    // or the settings, whose folder is locked while they are written.
    const std::filesystem::path& own = config.small_file;
    if (!own.empty() && own.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(own.parent_path(), ec);
        st.folder = std::make_unique<FolderLock>(own.parent_path(), std::chrono::milliseconds{0});
    }
    const bool second = st.folder && !st.folder->held();
    const auto mine = [second, &own](const std::filesystem::path& file) {
        if (file.empty() || !second || file.parent_path() != own.parent_path()) {
            return file;
        }
        std::filesystem::path other = file.parent_path() / file.stem();
        other += "-2";
        other += file.extension();
        return other;
    };
    open(mine(config.file), config.max_file_bytes, config.max_files, sinks);
    open(mine(config.small_file), config.small_max_bytes, config.small_max_files, small_sinks);
    const bool small_on = !small_sinks.empty();
    st.dist->set_sinks(std::move(sinks));
    st.small->set_sinks(std::move(small_sinks));
    {
        const std::scoped_lock lock{st.mutex};
        st.files = files;
        st.small_on = small_on;
        apply_levels_locked(st);
    }

    if (!problems.empty()) {
        OPENMOO2_LOG_ERROR("core", "logging init: {}", problems);
        set_error(error, problems);
        return false;
    }
    OPENMOO2_LOG_DEBUG("core",
                       "logging ready: levels '{}', file '{}', small file '{}', console {}, ring {} lines from {}",
                       config.levels, path_str(config.file), path_str(config.small_file), config.console,
                       config.recent_capacity, to_string(config.recent_level));
    return true;
}

void shutdown() noexcept {
    flush();
    state().dist->set_sinks({});
    state().small->set_sinks({});
    state().folder.reset();
    const std::scoped_lock lock{state().mutex};
    state().files.clear();
    state().small_on = false;
    apply_levels_locked(state());
    const std::scoped_lock hidden_lock{hidden().mutex};
    hidden().folders.clear();
}

void flush() noexcept {
    try {
        state().logger.flush();
        state().small_logger.flush();
    } catch (...) {  // NOLINT(bugprone-empty-catch): flushing is best effort; nothing left to log to
    }
}

std::vector<std::filesystem::path> log_files() {
    std::vector<LogFile> files;
    {
        const std::scoped_lock lock{state().mutex};
        files = state().files;
    }
    std::vector<std::filesystem::path> result;
    for (const LogFile& file : files) {
        const std::filesystem::path& path = file.path;
        result.push_back(path);
        // spdlog names rotated files "<stem>.<n><ext>".
        for (std::size_t i = 1; i <= file.max_files; ++i) {
            std::filesystem::path rotated = path.parent_path() / path.stem();
            rotated += "." + std::to_string(i);
            rotated += path.extension();
            std::error_code ec;
            if (std::filesystem::exists(rotated, ec)) {
                result.push_back(std::move(rotated));
            }
        }
    }
    return result;
}

std::vector<std::string> recent_lines() {
    return state().ring.lines();
}

std::string path_str(const std::filesystem::path& path) {
    std::filesystem::path native = path;
    native.make_preferred();
    return path_to_text(native);
}

std::string printable(std::string_view text, bool mark_lines) {
    std::string out{text};
    clean_signs(out, 0, mark_lines);
    return out;
}

std::string untrusted(std::string_view text, std::size_t max_bytes) {
    std::string out;
    out.reserve(std::min(text.size(), max_bytes) + 16);
    std::size_t i = 0;
    for (; i < text.size() && i < max_bytes; ++i) {
        const auto c = static_cast<unsigned char>(text[i]);
        if ((c < 0x20 && c != '\t') || c == 0x7f) {
            out += std::format("\\x{:02x}", c);
        } else {
            out += static_cast<char>(c);
        }
    }
    if (i < text.size()) {
        // Drop a multi-byte sequence the cut left incomplete.
        std::size_t lead = out.size();
        while (lead > 0 && (static_cast<unsigned char>(out[lead - 1]) & 0xC0U) == 0x80U) {
            --lead;
        }
        if (lead > 0 && static_cast<unsigned char>(out[lead - 1]) >= 0xC0U) {
            const auto b = static_cast<unsigned char>(out[lead - 1]);
            const std::size_t need = b >= 0xF0U ? 4 : (b >= 0xE0U ? 3 : 2);
            if (out.size() - (lead - 1) < need) {
                out.resize(lead - 1);
            }
        }
        out += std::format("...({} bytes)", text.size());
    }
    return out;
}

std::string names_only(std::string_view text) {
    std::string out{text};
    out.resize(internal::hide_home(out.data(), out.size()));
    out.resize(internal::only_names(out.data(), out.size(), false));
    return out;
}

void hide_folder(const std::filesystem::path& folder) noexcept {
    try {
        std::string text = path_str(folder);
        std::ranges::replace(text, '\\', '/');
        while (text.size() > 1 && text.ends_with('/')) {
            text.pop_back();
        }
        // A bare name is a word that lines hold anyway, and a root hides nothing.
        if (text.size() < 4 || text.find('/') == std::string::npos) {
            return;
        }
        // The home folder is hidden anyway. Taken out here, it or a folder above it would leave its last part: the
        // player's name.
        const std::string home = crash::home_folder();
        if (home.size() >= text.size() && std::equal(text.begin(), text.end(), home.begin(), same_in_path) &&
            (home.size() == text.size() || same_in_path(home[text.size()], '/'))) {
            return;
        }
        auto& h = hidden();
        const std::scoped_lock lock{h.mutex};
        if (std::ranges::find(h.folders, text) == h.folders.end()) {
            h.folders.push_back(std::move(text));
            std::ranges::sort(h.folders, std::greater{}, &std::string::size);
        }
    } catch (...) {  // NOLINT(bugprone-empty-catch): logging must never throw into the caller
    }
}

const char* Mark::swap(const char* text) noexcept {
    return std::exchange(g_mark, text);
}

Quiet::Quiet() noexcept {
    ++g_quiet;
}

Quiet::~Quiet() {
    --g_quiet;
}

std::uint64_t thread_id() noexcept {
    thread_local const std::uint64_t id = internal::os_thread_id();
    return id;
}

namespace detail {

void emit(Module& mod, Level lvl, const std::source_location& loc, std::string_view fmt,
          std::format_args args) noexcept {
    if (g_quiet > 0 && lvl < Level::warn) {
        return;
    }
    auto& st = state();
    try {
        thread_local std::string line;  // reused: no allocation per line after warm-up
        line.clear();
        // "2026-12-04 13:45:12.123Z INFO  [module] t1234 function (file:line): text"
        const auto now = std::chrono::floor<std::chrono::milliseconds>(std::chrono::system_clock::now());
        std::format_to(std::back_inserter(line), "{:%F %T}Z {:<5} [{}] t{} {} ({}:{}): ", now, to_string(lvl),
                       mod.name(), thread_id(), own_function_name(loc.function_name()),
                       source_file_name(loc.file_name()), loc.line());
        const std::size_t message = line.size();
        if (g_mark != nullptr) {
            line += g_mark;
        }
        try {
            std::vformat_to(std::back_inserter(line), fmt, args);
        } catch (const std::exception& e) {
            std::format_to(std::back_inserter(line), "<log format error: {}; format '{}'>", e.what(), fmt);
        }
        const std::size_t bytes = line.size() - message;
        const bool too_long = bytes > kLongestMessage + kAtTheCut;
        if (too_long) {  // first of all: looking for folders in a text without end takes long
            line.resize(message + kLongestMessage + kAtTheCut);
            line.shrink_to_fit();  // the next lines need no such room
        }
        clean_signs(line, message, true);
        if (line.find_first_of("/\\", message) != std::string::npos) {  // only a path can hold a folder
            strip_folders(line, message);
            line.resize(message + internal::hide_home(line.data() + message, line.size() - message));
        }
        if (too_long) {
            end_message(line, message, bytes);
        }
        st.ring.push(line);
        if (lvl >= ModuleAccess::small_level(mod)) {
            st.small_logger.log(to_spdlog(lvl), spdlog::string_view_t{line.data(), line.size()});
        }
        if (lvl >= ModuleAccess::sink_level(mod)) {
            st.logger.log(to_spdlog(lvl), spdlog::string_view_t{line.data(), line.size()});
            if (lvl == Level::fatal) {
                st.logger.flush();
            }
        }
    } catch (...) {  // NOLINT(bugprone-empty-catch): logging must never throw into the caller
    }
}

std::string_view short_function_name(std::string_view pretty) noexcept {
    // Find the parameter list: the first '(' outside template brackets, skipping compiler-specific tokens.
    constexpr std::string_view kAnonymous = "(anonymous namespace)";
    constexpr std::string_view kOperatorCall = "operator()";
    constexpr std::string_view kOperatorCallMsvc = "operator ()";
    int angle_depth = 0;
    std::size_t name_start = 0;
    std::size_t i = 0;
    while (i < pretty.size()) {
        const char c = pretty[i];
        if (pretty.substr(i).starts_with(kAnonymous)) {
            i += kAnonymous.size();
            continue;
        }
        if (pretty.substr(i).starts_with(kOperatorCall)) {
            i += kOperatorCall.size();
            continue;
        }
        if (pretty.substr(i).starts_with(kOperatorCallMsvc)) {
            i += kOperatorCallMsvc.size();
            continue;
        }
        if (c == '<') {
            ++angle_depth;
        } else if (c == '>' && angle_depth > 0) {
            --angle_depth;
        } else if (angle_depth == 0 && c == ' ') {
            name_start = i + 1;
        } else if (angle_depth == 0 && c == '(') {
            return name_start < i ? pretty.substr(name_start, i - name_start) : pretty;
        }
        ++i;
    }
    return pretty.substr(std::min(name_start, pretty.size()));
}

std::string_view own_function_name(std::string_view pretty) noexcept {
    std::string_view name = short_function_name(pretty);
    if (const auto lambda = name.find("::<lambda"); lambda != std::string_view::npos) {
        name = name.substr(0, lambda);
    }
    // What follows the last "::" outside template arguments; an operator keeps its whole name ("operator<<").
    std::size_t start = 0;
    int angle_depth = 0;
    for (std::size_t i = 0; i < name.size(); ++i) {
        const std::string_view rest = name.substr(i);
        if (i == start && rest.starts_with("operator")) {
            break;
        }
        if (name[i] == '<') {
            ++angle_depth;
        } else if (name[i] == '>' && angle_depth > 0) {
            --angle_depth;
        } else if (angle_depth == 0 && rest.starts_with("::")) {
            start = i + 2;
            ++i;
        }
    }
    name = name.substr(start);
    // An operator's angle brackets hide the start of its parameters from short_function_name: cut them here. The
    // parentheses of "operator()" are part of the name.
    if (name.starts_with("operator")) {
        const std::size_t call = name.find_first_not_of(' ', 8);
        const bool is_call = call != std::string_view::npos && name.substr(call).starts_with("()");
        return name.substr(0, name.find('(', is_call ? call + 2 : 8));
    }
    // Template arguments are left out: they repeat whole namespaces (MSVC) and may arrive cut.
    if (const auto args = name.find('<'); args != std::string_view::npos && args > 0) {
        name = name.substr(0, args);
    }
    return name;
}

std::string_view source_file_name(std::string_view path) noexcept {
    const std::size_t slash = path.find_last_of("/\\");
    return slash == std::string_view::npos ? path : path.substr(slash + 1);
}

std::string_view relative_source_path(std::string_view path) noexcept {
    constexpr std::string_view kRoot = OPENMOO2_SOURCE_ROOT;
    auto same = [](char a, char b) {
        if ((a == '\\' || a == '/') && (b == '\\' || b == '/')) {
            return true;
        }
#if defined(_WIN32)
        return lower_ascii(a) == lower_ascii(b);
#else
        return a == b;
#endif
    };
    if (kRoot.empty() || path.size() <= kRoot.size() || !std::equal(kRoot.begin(), kRoot.end(), path.begin(), same)) {
        // A compiler cache (ccache base_dir) compiles with paths relative to the build folder: drop the leading
        // "../" and "./" steps, leaving the path below the repository root.
        while (path.starts_with("../") || path.starts_with("..\\") || path.starts_with("./") ||
               path.starts_with(".\\")) {
            path.remove_prefix(path[1] == '.' ? 3 : 2);
        }
        return path;
    }
    path.remove_prefix(kRoot.size());
    while (!path.empty() && (path.front() == '/' || path.front() == '\\')) {
        path.remove_prefix(1);
    }
    return path;
}

}  // namespace detail

namespace internal {

std::string_view to_dec(std::uint64_t value, NumberBuffer& buffer) noexcept {
    std::size_t pos = buffer.size();
    do {
        buffer[--pos] = static_cast<char>('0' + (value % 10));
        value /= 10;
    } while (value != 0 && pos > 0);
    return {buffer.data() + pos, buffer.size() - pos};
}

std::string_view to_hex(std::uint64_t value, NumberBuffer& buffer) noexcept {
    constexpr std::string_view kDigits = "0123456789abcdef";
    std::size_t pos = buffer.size();
    do {
        buffer[--pos] = kDigits[value & 0xFU];
        value >>= 4U;
    } while (value != 0 && pos > 2);
    buffer[--pos] = 'x';
    buffer[--pos] = '0';
    return {buffer.data() + pos, buffer.size() - pos};
}

std::uint64_t os_thread_id() noexcept {
#if defined(_WIN32)
    return GetCurrentThreadId();
#elif defined(__APPLE__)
    std::uint64_t id = 0;
    pthread_threadid_np(nullptr, &id);
    return id;
#else
    return static_cast<std::uint64_t>(syscall(SYS_gettid));
#endif
}

std::size_t hide_home(char* text, std::size_t size) noexcept {
    static const std::string home = [] {
        try {
            return crash::home_folder();
        } catch (...) {
            return std::string{};
        }
    }();
    if (home.empty() || size < home.size()) {
        return size;
    }
    const auto same = [](char a, char b) {
#if defined(_WIN32)
        return lower_ascii(a == '/' ? '\\' : a) == lower_ascii(b == '/' ? '\\' : b);
#else
        return a == b;
#endif
    };
    // "/home/jane" must not match the start of "/home/janet".
    const auto goes_on = [](char c) {
        const auto u = static_cast<unsigned char>(c);
        return u >= 0x80U || (c >= '0' && c <= '9') || (lower_ascii(c) >= 'a' && lower_ascii(c) <= 'z') || c == '_' ||
               c == '-' || c == '.';
    };
    std::size_t out = 0;
    std::size_t in = 0;
    while (in < size) {
        const std::size_t end = in + home.size();
        if (end <= size && same(text[in], home[0]) && std::equal(home.begin(), home.end(), text + in, same) &&
            (end == size || !goes_on(text[end]))) {
            text[out++] = '~';
            in = end;
        } else {
            text[out++] = text[in++];
        }
    }
    return out;
}

std::size_t only_names(char* text, std::size_t size, bool cut) noexcept {
    const auto separator = [](char c) { return c == '/' || c == '\\'; };
    const auto in_word = [](char c) {
        return static_cast<unsigned char>(c) >= 0x80U || (c >= '0' && c <= '9') ||
               (lower_ascii(c) >= 'a' && lower_ascii(c) <= 'z');
    };
    const auto at = [&](std::size_t i) { return i < size ? text[i] : '\0'; };
    // "D:\", "\\server", "~/" and "/srv", but neither "1/2" nor "and/or" nor "./x".
    const auto starts = [&](std::size_t i, char before) {
        if (in_word(before)) {
            return false;
        }
        const char c = text[i];
        if (separator(at(i + 1)) && (c == '~' || c == '\\')) {
            return true;
        }
        if (in_word(c) && static_cast<unsigned char>(c) < 0x80U && at(i + 1) == ':' && separator(at(i + 2))) {
            return true;
        }
        const char next = at(i + 1);
        return c == '/' && next != '/' && next != ' ' && next != '\0' &&
               std::string_view{" \t\n'\"([{=<,;:|"}.find(before) != std::string_view::npos;
    };
    // Whether the quote at `i` ends the path. It does not in "O'Neil", nor before a blank when the path goes on behind
    // it
    // ('D:\Players' Games\x'): then a separator comes before the next quote of the line.
    const auto ends = [&](std::size_t i, char closing) {
        if (text[i] != closing || in_word(at(i + 1))) {
            return false;
        }
        bool goes_on = false;
        for (std::size_t j = i + 1; j < size && text[j] != '\n' && text[j] != '"'; ++j) {
            if (text[j] == closing || (closing == ']' && text[j] == '[')) {
                return !goes_on;
            }
            goes_on = goes_on || separator(text[j]);
        }
        return !(goes_on && cut);
    };
    std::size_t out = 0;
    char before = ' ';
    for (std::size_t in = 0; in < size;) {
        if (!starts(in, before)) {
            before = text[in++];
            text[out++] = before;
            continue;
        }
        const char closing = before == '\'' || before == '"' ? before : before == '[' ? ']' : '\0';
        std::size_t end = in + 1;
        for (; end < size && text[end] != '\n' && text[end] != '"'; ++end) {
            if (closing != '\0' ? ends(end, closing) : end > in + 1 && text[end] == ':' && at(end + 1) == ' ') {
                break;
            }
        }
        if (end == size && cut) {
            break;
        }
        std::size_t last = end;
        while (last > in + 1 && separator(text[last - 1])) {
            --last;
        }
        std::size_t first = last;
        while (first > in && !separator(text[first - 1])) {
            --first;
        }
        before = 'x';  // what follows begins no path
        while (first < last) {
            text[out++] = text[first++];
        }
        in = end;
        if (in < size) {
            before = text[in++];
            text[out++] = before;
        }
    }
    return out;
}

std::size_t write_recent_lines(const RawOut& out) noexcept {
    return state().ring.write_crash_safe(out);
}

}  // namespace internal

}  // namespace openmoo2::log
