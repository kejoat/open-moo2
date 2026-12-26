// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Logging for all OpenMOO2 modules (ADR 0003). Thin layer over spdlog; no other module includes spdlog.
//
//   OPENMOO2_LOG_INFO("sim", "cash {} -> {}", old_cash, new_cash);
//   OPENMOO2_LOG_SCOPE("LoadMap", "file={} slot={}", file, slot);   // breadcrumb for crash reports
//
// Every line carries UTC time, level, module, OS thread id, function and file:line. Module names must be string
// literals (each call site caches its module handle). Levels are per module and changeable at runtime with a spec
// string such as "info,sim=trace,render=warn" (set_levels(), Config::levels, env var OPENMOO2_LOG).
//
// Three places take lines: the ring in memory (for crash reports), the detailed log file and the console by the module
// levels, and the small log file (#317), which holds only starts, exits and errors whatever the levels are. Which level
// for what: docs/coding-style.md. The user's home folder is written as "~" in every line.

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <optional>
#include <source_location>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace openmoo2::log {

enum class Level : std::uint8_t { trace, debug, info, warn, error, fatal, off };

// "trace", "debug", "info", "warn" ("warning"), "error", "fatal" ("critical"), "off"; case-insensitive.
[[nodiscard]] std::optional<Level> parse_level(std::string_view text) noexcept;
// Upper-case name used in log lines ("TRACE" ... "FATAL", "OFF").
[[nodiscard]] std::string_view to_string(Level level) noexcept;

// Parsed form of "info,sim=trace,render=warn": an optional default level plus per-module overrides.
// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct LevelSpec {
    std::optional<Level> default_level{};
    std::vector<std::pair<std::string, Level>> modules{};
};
// NOLINTEND(readability-redundant-member-init)
// Returns nullopt on a syntax error and, if `error` is given, a message naming the bad token and the whole spec.
[[nodiscard]] std::optional<LevelSpec> parse_level_spec(std::string_view text, std::string* error = nullptr);

// Default level of this build: INFO for release builds (NDEBUG), DEBUG otherwise.
[[nodiscard]] Level build_default_level() noexcept;

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct Config {
    std::string default_levels{};  // applied before OPENMOO2_LOG, which overrides it (a tool's own default)
    std::string levels{};          // level spec, applied after OPENMOO2_LOG (so it wins)
    std::filesystem::path file{};  // the detailed log file, rotating; empty = none
    std::size_t max_file_bytes = std::size_t{5} * 1024 * 1024;
    std::size_t max_files = 3;  // rotated files kept besides the current one
    bool console = false;       // colored output on stderr
    Level console_level =
        Level::trace;  // the console shows this level and above, besides the module levels (file unaffected)
    std::size_t recent_capacity = 256;  // in-memory ring of the last N lines (for crash reports)
    Level recent_level = Level::debug;  // ring records from this level, regardless of module levels
    // Other ring levels: one turn of the simulation would push everything the player did out of the ring, and would
    // cost time while no log is wanted. Its breadcrumbs (turn, step) are in the crash report anyway.
    std::vector<std::pair<std::string, Level>> recent_modules{{"sim", Level::info}};
    bool read_env = true;  // apply the OPENMOO2_LOG environment variable
    // The small log, rotating like the other: ERROR and FATAL of every module, and INFO and above of `small_modules`.
    std::filesystem::path small_file{};
    std::size_t small_max_bytes = std::size_t{1024} * 1024;
    std::size_t small_max_files = 2;
    std::vector<std::string> small_modules{};
};
// NOLINTEND(readability-redundant-member-init)

// (Re)initialises sinks, levels and the ring buffer. Logging before init() goes to the ring buffer only. Returns
// false (and logs an ERROR with the reason) if the log file cannot be opened or a level spec is invalid; the other
// sinks are still set up.
bool init(const Config& config, std::string* error = nullptr);
// Flushes and removes all sinks (the ring buffer keeps working).
void shutdown() noexcept;
void flush() noexcept;

// Merges a spec into the current levels: a bare level sets the default, "module=level" a module override. Invalid
// specs change nothing and return false.
bool set_levels(std::string_view spec, std::string* error = nullptr);
// Effective sink level of a module (override or default).
[[nodiscard]] Level level(std::string_view module);

// The current log files (detailed, small) and their rotated siblings, for support bundles; empty without any.
[[nodiscard]] std::vector<std::filesystem::path> log_files();
// The last lines of the ring buffer, oldest first.
[[nodiscard]] std::vector<std::string> recent_lines();

// Per-module logger handle. Obtain with module(); handles live until program exit.
class Module {
public:
    explicit Module(std::string name) : name_(std::move(name)) {}
    Module(const Module&) = delete;
    Module& operator=(const Module&) = delete;
    Module(Module&&) = delete;
    Module& operator=(Module&&) = delete;
    ~Module() = default;

    [[nodiscard]] std::string_view name() const noexcept { return name_; }
    // Cheap pre-check before any formatting happens.
    [[nodiscard]] bool enabled(Level lvl) const noexcept { return lvl >= gate_.load(std::memory_order_relaxed); }

private:
    friend struct ModuleAccess;
    std::string name_;
    std::atomic<Level> level_{Level::info};  // sink level
    std::atomic<Level> gate_{Level::trace};  // the lowest level that any place wants
    std::atomic<Level> small_{Level::off};   // the small log takes this level and above
};

// Returns the handle for a module name, creating it on first use (thread-safe).
[[nodiscard]] Module& module(std::string_view name);

// One active OPENMOO2_LOG_SCOPE as reported by current_scopes().
// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct ScopeInfo {
    std::string name{};
    std::string function{};
    std::string file{};
    std::uint32_t line = 0;
    std::string values{};
};
// NOLINTEND(readability-redundant-member-init)
// Active scopes of the calling thread, outermost first.
[[nodiscard]] std::vector<ScopeInfo> current_scopes();

// OS thread id as shown in log lines ("t1234").
[[nodiscard]] std::uint64_t thread_id() noexcept;

// UTF-8 text of a path for log messages (std::format cannot format paths in C++20), with the separators of the system
// only (on Windows never / and \ mixed).
[[nodiscard]] std::string path_str(const std::filesystem::path& path);

// Text from an untrusted source (mod scripts, mod files, foreign saves) made safe for one log line: control
// characters (except tab) as \xNN, so it cannot forge further lines or terminal escapes; cut after `max_bytes` (at a
// UTF-8 boundary) with "...(<n> bytes)".
[[nodiscard]] std::string untrusted(std::string_view text, std::size_t max_bytes = 1024);

// A text for a console or a log, whatever it was made of (#1063): control signs but tab and the end of a line as \xNN,
// so a value out of a foreign file cannot steer a terminal. Every line of the log goes through it by itself.
// `mark_lines`: a further line begins with "    | ", so it does not read like a message of its own.
[[nodiscard]] std::string printable(std::string_view text, bool mark_lines = true);

// A text with only the last part of every full path in it: for the words of an exception, which name any folder.
[[nodiscard]] std::string names_only(std::string_view text);

// Leaves a folder of the player out of every later line of every place: "<folder>/x" reads "x", and the folder alone
// reads as its last part. For the program's, the data and the save folders (the home folder is hidden anyway). A path
// given without any separator is not a folder to hide. shutdown() forgets them; call it before init() to cover every
// line.
void hide_folder(const std::filesystem::path& folder) noexcept;

// While one is alive, every line this thread writes starts with `text` (a string literal): for work whose lines would
// otherwise read like real events, such as a turn that is calculated and thrown away.
class Mark {
public:
    template <std::size_t N>
    explicit Mark(const char (&text)[N]) noexcept  // NOLINT(*-avoid-c-arrays)
        : before_(swap(text)) {}
    Mark(const Mark&) = delete;
    Mark& operator=(const Mark&) = delete;
    Mark(Mark&&) = delete;
    Mark& operator=(Mark&&) = delete;
    ~Mark() { swap(before_); }

private:
    static const char* swap(const char* text) noexcept;
    const char* before_;
};

// While one is alive, this thread's lines below WARN are left out: for reading files only to list them.
class Quiet {
public:
    Quiet() noexcept;
    Quiet(const Quiet&) = delete;
    Quiet& operator=(const Quiet&) = delete;
    Quiet(Quiet&&) = delete;
    Quiet& operator=(Quiet&&) = delete;
    ~Quiet();
};

namespace detail {

void emit(Module& mod, Level lvl, const std::source_location& loc, std::string_view fmt,
          std::format_args args) noexcept;

template <class... Args>
void write(Module& mod, Level lvl, const std::source_location& loc, std::format_string<Args...> fmt,
           Args&&... args) noexcept {
    emit(mod, lvl, loc, fmt.get(), std::make_format_args(args...));
}

// "void openmoo2::ns::Foo::bar(int) const" -> "openmoo2::ns::Foo::bar" (no allocation).
[[nodiscard]] std::string_view short_function_name(std::string_view pretty) noexcept;
// The function's own name for a log line: "void openmoo2::ns::Foo::bar(int)" -> "bar"; a lambda goes by the function
// it is written in.
[[nodiscard]] std::string_view own_function_name(std::string_view pretty) noexcept;
// "C:\\src\\a\\file.cpp" -> "file.cpp".
[[nodiscard]] std::string_view source_file_name(std::string_view path) noexcept;
// Source path relative to the repository root when it lies inside it (no allocation).
[[nodiscard]] std::string_view relative_source_path(std::string_view path) noexcept;

inline constexpr std::size_t kScopeValueChars = 192;
inline constexpr std::size_t kMaxScopeDepth = 32;

// Fixed-size scope slot: values are formatted into the inline buffer, so crash reports need no heap.
struct ScopeEntry {
    const char* name = nullptr;
    const char* function = nullptr;
    const char* file = nullptr;
    std::uint32_t line = 0;
    std::array<char, kScopeValueChars> values{};
};

ScopeEntry* push_scope(const char* name, const std::source_location& loc) noexcept;  // nullptr if stack is full
void pop_scope() noexcept;
void set_scope_values(ScopeEntry& entry, std::string_view fmt, std::format_args args) noexcept;

}  // namespace detail

// RAII breadcrumb; use through OPENMOO2_LOG_SCOPE only (must be a local variable, destroyed in LIFO order).
class Scope {
public:
    // Names are char arrays (string literals): the stack keeps only the pointer.
    template <std::size_t N>
    Scope(const std::source_location& loc, const char (&name)[N]) noexcept  // NOLINT(*-avoid-c-arrays)
        : entry_(detail::push_scope(name, loc)) {}
    template <std::size_t N, class... Args>
    Scope(const std::source_location& loc, const char (&name)[N],  // NOLINT(*-avoid-c-arrays)
          std::format_string<Args...> fmt, Args&&... args) noexcept
        : entry_(detail::push_scope(name, loc)) {
        if (entry_ != nullptr) {
            detail::set_scope_values(*entry_, fmt.get(), std::make_format_args(args...));
        }
    }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
    Scope(Scope&&) = delete;
    Scope& operator=(Scope&&) = delete;
    ~Scope() { detail::pop_scope(); }

private:
    detail::ScopeEntry* entry_;
};

}  // namespace openmoo2::log

#define OPENMOO2_LOG_CONCAT_INNER(a, b) a##b
#define OPENMOO2_LOG_CONCAT(a, b) OPENMOO2_LOG_CONCAT_INNER(a, b)

// OPENMOO2_LOG(level, "module", "format {}", args...). The "" prefix rejects non-literal module names at compile time.
#define OPENMOO2_LOG(lvl, module_name, ...)                                                                          \
    do {                                                                                                             \
        static ::openmoo2::log::Module& openmoo2_log_module_ = ::openmoo2::log::module("" module_name);              \
        if (openmoo2_log_module_.enabled(lvl)) {                                                                     \
            ::openmoo2::log::detail::write(openmoo2_log_module_, lvl, std::source_location::current(), __VA_ARGS__); \
        }                                                                                                            \
    } while (false)

// OPENMOO2_LOG_TO(level, handle, "format {}", args...) for module names known only at run time (e.g. "mods.<id>", one
// per mod): `handle` is a Module& obtained once with openmoo2::log::module().
#define OPENMOO2_LOG_TO(lvl, module_handle, ...)                                                                     \
    do {                                                                                                             \
        ::openmoo2::log::Module& openmoo2_log_target_ = (module_handle);                                             \
        if (openmoo2_log_target_.enabled(lvl)) {                                                                     \
            ::openmoo2::log::detail::write(openmoo2_log_target_, lvl, std::source_location::current(), __VA_ARGS__); \
        }                                                                                                            \
    } while (false)

#define OPENMOO2_LOG_TRACE(module_name, ...) OPENMOO2_LOG(::openmoo2::log::Level::trace, module_name, __VA_ARGS__)
#define OPENMOO2_LOG_DEBUG(module_name, ...) OPENMOO2_LOG(::openmoo2::log::Level::debug, module_name, __VA_ARGS__)
#define OPENMOO2_LOG_INFO(module_name, ...) OPENMOO2_LOG(::openmoo2::log::Level::info, module_name, __VA_ARGS__)
#define OPENMOO2_LOG_WARN(module_name, ...) OPENMOO2_LOG(::openmoo2::log::Level::warn, module_name, __VA_ARGS__)
#define OPENMOO2_LOG_ERROR(module_name, ...) OPENMOO2_LOG(::openmoo2::log::Level::error, module_name, __VA_ARGS__)
// FATAL logs and flushes; it does not terminate (the caller decides, e.g. openmoo2::crash::write_report + exit).
#define OPENMOO2_LOG_FATAL(module_name, ...) OPENMOO2_LOG(::openmoo2::log::Level::fatal, module_name, __VA_ARGS__)

// OPENMOO2_LOG_SCOPE("Name") or OPENMOO2_LOG_SCOPE("Name", "key={} other={}", a, b). Name must be a string literal.
#define OPENMOO2_LOG_SCOPE(...)                                                       \
    const ::openmoo2::log::Scope OPENMOO2_LOG_CONCAT(openmoo2_log_scope_, __LINE__) { \
        std::source_location::current(), __VA_ARGS__                                  \
    }
