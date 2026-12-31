// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Crash handler and support bundles (ADR 0003).
//
//   openmoo2::crash::install({.report_dir = "logs", .app_info = [] { return AppInfo{{"edition", "German CD"}}; }});
//
// On an unhandled C++ exception (std::terminate), a Windows SEH exception or a POSIX signal (SIGSEGV, SIGABRT,
// SIGFPE, SIGILL, SIGBUS) a report crash-<UTC time>.txt is written to report_dir: version, reason, the active
// OPENMOO2_LOG_SCOPE chains of all threads, the stack trace, the last log lines and the app info. On Windows a minidump
// (.dmp, same name) is written next to it.
//
// Private things: of every path in the reason, the scopes, the stack trace and the app info only the last part is
// written; the log lines are cleaned when they are made (log::hide_folder).
//
// Limits (best effort): the report is written from inside the crashing process. The safe sections (header, scopes,
// raw stack addresses, log lines) use no heap and no blocking locks and are written first, unbuffered, so they
// survive if a later step fails; symbol resolution (cpptrace) and the app info callback allocate and may fail after
// heap corruption. Stack overflows are only caught on the thread that called install() and on those with a
// ThreadCover (the room for the report is per thread). Under AddressSanitizer, ASan reports memory faults itself before
// this handler runs.

#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace openmoo2::crash {

using AppInfo = std::vector<std::pair<std::string, std::string>>;  // key/value lines, e.g. {"cash", "1234500"}
using AppInfoProvider = std::function<AppInfo()>;

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct Options {
    std::filesystem::path report_dir{};  // created by install()
    std::filesystem::path spare_dir{};   // optional; takes the reports when report_dir cannot be made or written to
    AppInfoProvider app_info{};          // optional; called while writing a report (may run in a signal handler)
    bool minidump = true;                // Windows only
};
// NOLINTEND(readability-redundant-member-init)

// Installs the handlers (once per process) or replaces the options of an earlier install(). Returns false and
// logs an ERROR if neither the report directory nor the spare one can be created.
bool install(const Options& options, std::string* error = nullptr);

// Keeps room for a report about an overflow of the calling thread's stack, for as long as it lives there.
class ThreadCover {
public:
    ThreadCover();
    ThreadCover(const ThreadCover&) = delete;
    ThreadCover& operator=(const ThreadCover&) = delete;
    ThreadCover(ThreadCover&&) = delete;
    ThreadCover& operator=(ThreadCover&&) = delete;
    ~ThreadCover();

private:
    struct Room;
    std::unique_ptr<Room> room_;  // the handler's own stack; Windows keeps a part of the thread's
};

// For the hidden test option --test-crash-in: the thread that comes by the place of this name crashes there, by an
// error that nobody catches or by a call that never ends. Said before the threads begin; one place at a time.
void plan_test_crash(std::string place, bool overflow);
// A place that can be planned: "errand", "turn", "edition", "stack" (run_on_stack). Does nothing else.
void test_crash_here(std::string_view place) noexcept;

// At the end of the program: while another thread writes a report about its crash, waits for it, at most `most`. The
// crash then ends the program; without the wait the report would be cut off.
void let_report_end(std::chrono::milliseconds most) noexcept;

// Writes a report now without terminating (e.g. after a FATAL error). Returns the report path, empty on failure. No
// minidump: the error was caught, so the stack it would show is gone, and it holds the player's folders.
std::filesystem::path write_report(std::string_view reason);

// While one lives, a minidump holds the stacks of the threads and nothing of the memory they point to: something is in
// the program that must never be passed on with a report (the secrets of the seats of a network game).
class StacksOnly {
public:
    StacksOnly() noexcept;
    ~StacksOnly();
    StacksOnly(const StacksOnly&) = delete;
    StacksOnly& operator=(const StacksOnly&) = delete;
    StacksOnly(StacksOnly&&) = delete;
    StacksOnly& operator=(StacksOnly&&) = delete;
    [[nodiscard]] static bool now() noexcept;
};

// Folder of the reports (the spare one after a report had to go there), empty before install().
[[nodiscard]] std::filesystem::path report_dir();

// Copies the log files (openmoo2::log::log_files()), the crash reports and minidumps of report_dir() and the given
// extra files into a new folder <out_dir>/openmoo2-support-<UTC time>/ with a manifest.txt. Zipping comes later.
// Missing files are listed in the manifest, not treated as errors. `extra_info` lines follow the provider's in the
// manifest's [app info] (e.g. the CLI's list of installed mods, which has no game). Returns the folder, empty on
// failure. Personal data: in the text files (logs, reports, manifest) the user's home folder, which holds the user
// name, is written as "~" (hide_home_folder); the logs also name a mod index address the player set; minidumps (.dmp)
// are copied as they are and hold parts of the game's memory.
//
// The home folder (USERPROFILE on Windows, HOME elsewhere) as UTF-8, empty if unknown or too short to be personal.
[[nodiscard]] std::string home_folder();
// `text` with every spelling of `home` (as is, with '/' or '\' separators, with doubled backslashes as in JSON;
// ASCII case ignored on Windows) replaced by "~". An empty `home` leaves the text as it is.
[[nodiscard]] std::string hide_home_folder(std::string_view text, std::string_view home);
std::filesystem::path write_support_bundle(const std::filesystem::path& out_dir,
                                           std::span<const std::filesystem::path> extra_files = {},
                                           std::string* error = nullptr, const AppInfo& extra_info = {});

}  // namespace openmoo2::crash
