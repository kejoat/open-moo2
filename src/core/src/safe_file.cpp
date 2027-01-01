// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Replacing files whole or not at all (safe_file.hpp).
#include "openmoo2/core/safe_file.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <format>
#include <fstream>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include "openmoo2/core/log.hpp"
#include "openmoo2/core/read_file.hpp"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>

#include <cerrno>
#endif

namespace openmoo2 {
namespace {

// The room DiskFullAfter leaves; the largest number = nobody asks.
constexpr std::uint64_t kEnough = UINT64_MAX;
std::atomic<std::uint64_t> room{kEnough};
std::atomic<const std::filesystem::path*> room_only_for{nullptr};  // null = for every file

// What InsteadOfWaiting puts in the place of the wait; null = nobody.
std::atomic<const std::function<bool(InsteadOfWaiting::Until)>*> instead_of_waiting{nullptr};
// Who hears of every finished write (AfterEachWrite); null = nobody.
std::atomic<const std::function<void(const std::filesystem::path&)>*> after_each_write{nullptr};
// Whom a test asks instead of the disk (InsteadOfFlush); null = the disk.
std::atomic<const std::function<bool(const std::filesystem::path&)>*> instead_of_flush{nullptr};
void written(const std::filesystem::path& file) {
    if (const auto* const then = after_each_write.load(); then != nullptr) {
        (*then)(file);
    }
}

#if defined(_WIN32)
// Whether it can help to wait: not when a write-protected file or a folder has the name. When there is none yet, it is
// the file just written that somebody has open, usually a virus scanner.
bool may_be_let_go(const std::filesystem::path& file) {
    std::error_code ec;
    const auto there = std::filesystem::status(file, ec);
    return !std::filesystem::exists(there) ||
           (std::filesystem::is_regular_file(there) &&
            (there.permissions() & std::filesystem::perms::owner_write) != std::filesystem::perms::none);
}
#endif

// How many of the `wanted` bytes for `file` still fit.
std::size_t fitting(const std::filesystem::path& file, std::size_t wanted) {
    const std::uint64_t left = room.load();
    if (left == kEnough) {
        return wanted;
    }
    if (const std::filesystem::path* const only = room_only_for.load(); only != nullptr && file.filename() != *only) {
        return wanted;
    }
    const std::uint64_t fits = std::min<std::uint64_t>(left, wanted);
    room.store(left - fits);
    return static_cast<std::size_t>(fits);
}

std::filesystem::path beside(const std::filesystem::path& file) {
    std::filesystem::path out = file;
    out += ".tmp";
    return out;
}

// A name beside the file that no other program and no other call uses.
std::filesystem::path beside_of_our_own(const std::filesystem::path& file) {
    static std::atomic<unsigned> calls{0};
#if defined(_WIN32)
    const auto process = static_cast<std::uint64_t>(::GetCurrentProcessId());
#else
    const auto process = static_cast<std::uint64_t>(::getpid());
#endif
    std::filesystem::path out;
    std::error_code ec;
    do {  // a number of a process comes again after a restart, and another computer has its own
        out = file;
        out += std::format(".{}-{}.tmp", process, calls.fetch_add(1));
    } while (std::filesystem::exists(std::filesystem::symlink_status(out, ec)));
    return out;
}

// Writes the content for `file` into `temp`, whole and on the disk. False = nothing is left of it.
bool write_whole(const std::filesystem::path& temp, const std::filesystem::path& file,
                 std::span<const std::uint8_t> bytes) {
    // What stands there is never written into: it can be a second name of the file itself (take_free_name).
    std::error_code ec;
    std::filesystem::remove(temp, ec);
    if (std::filesystem::exists(std::filesystem::symlink_status(temp, ec))) {
        OPENMOO2_LOG_DEBUG("core", "'{}' stands in the way", log::path_str(temp));
        return false;
    }
    const std::size_t fits = fitting(file, bytes.size());
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()),  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
              static_cast<std::streamsize>(fits));
    out.close();
    if (!out || fits < bytes.size() || !flush_to_disk(temp)) {
        OPENMOO2_LOG_DEBUG("core", "'{}': {} bytes could not be written", log::path_str(temp), bytes.size());
        std::filesystem::remove(temp, ec);
        return false;
    }
    return true;
}

#if !defined(_WIN32)
// Waits for the disk; the errno of a fault, 0 = done or the file system cannot say.
int sync_path(const std::filesystem::path& path, int flags) {
    const int fd = ::open(path.c_str(), flags | O_CLOEXEC);  // NOLINT(cppcoreguidelines-pro-type-vararg)
    if (fd < 0) {
        return 0;
    }
    const int fault = ::fsync(fd) == 0 ? 0 : errno;
    ::close(fd);
    return fault == EIO || fault == ENOSPC || fault == EDQUOT ? fault : 0;
}
#endif

}  // namespace

bool wait_for_next_try(std::chrono::steady_clock::time_point until) {
    if (const auto* const next = instead_of_waiting.load(); next != nullptr) {
        return (*next)(until);
    }
    constexpr std::chrono::milliseconds kPause{50};
    if (std::chrono::steady_clock::now() >= until) {
        return false;
    }
    std::this_thread::sleep_for(kPause);
    return true;
}

bool flush_to_disk(const std::filesystem::path& file) {
    if (const auto* const answer = instead_of_flush.load(); answer != nullptr) {
        return (*answer)(file);
    }
#if defined(_WIN32)
    const HANDLE handle = ::CreateFileW(file.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {  // NOLINT(performance-no-int-to-ptr)
        OPENMOO2_LOG_DEBUG("core", "'{}' not flushed: error {}", log::path_str(file), ::GetLastError());
        return true;
    }
    const DWORD fault = ::FlushFileBuffers(handle) != 0 ? ERROR_SUCCESS : ::GetLastError();
    ::CloseHandle(handle);
    const bool lost = fault == ERROR_DISK_FULL || fault == ERROR_HANDLE_DISK_FULL || fault == ERROR_IO_DEVICE ||
                      fault == ERROR_WRITE_FAULT || fault == ERROR_CRC;
#else
    const int fault = sync_path(file, O_RDONLY);
    const bool lost = fault != 0;
#endif
    if (fault != 0) {
        OPENMOO2_LOG_DEBUG("core", "'{}' flushed with error {}", log::path_str(file), fault);
    }
    return !lost;
}

bool flush_folder(const std::filesystem::path& folder) {
    if (const auto* const answer = instead_of_flush.load(); answer != nullptr) {
        return (*answer)(folder);
    }
#if defined(_WIN32)
    return true;
#else
    const int fault = sync_path(folder.empty() ? std::filesystem::path{"."} : folder, O_RDONLY | O_DIRECTORY);
    if (fault != 0) {
        OPENMOO2_LOG_DEBUG("core", "folder '{}' flushed with error {}", log::path_str(folder), fault);
    }
    return fault == 0;
#endif
}

std::optional<FileProblem> write_beside(const std::filesystem::path& file, std::span<const std::uint8_t> bytes) {
    return write_whole(beside(file), file, bytes) ? std::nullopt : std::optional{FileProblem::write};
}

namespace {
// Puts the finished `temp` in the place of `file`; `ready`: replace_file_when. After a fault `temp` is gone.
std::optional<FileProblem> take_place_of(const std::filesystem::path& temp, const std::filesystem::path& file,
                                         [[maybe_unused]] std::chrono::milliseconds patience,
                                         const std::function<bool()>& ready = {}) {
    std::error_code ec, ignore;
    bool left_alone = false;
    const auto taken = [&] {
        left_alone = ready && !ready();
        if (!left_alone) {
            std::filesystem::rename(temp, file, ec);
        }
        return left_alone || !ec;
    };
    bool over = taken();
#if defined(_WIN32)
    // Windows refuses while somebody has one of the two open, if only to read it: he is through in a moment (#1060).
    if (!over && may_be_let_go(file)) {
        const auto until = std::chrono::steady_clock::now() + patience;
        while (!over && wait_for_next_try(until)) {
            over = taken();
        }
    }
#endif
    if (!over || left_alone) {
        OPENMOO2_LOG_DEBUG("core", "'{}' is not replaced: {}", log::path_str(file),
                           left_alone ? std::string{"it has changed"} : ec.message());
        std::filesystem::remove(temp, ignore);
        return left_alone ? FileProblem::held : FileProblem::replace;
    }
    (void)flush_folder(file.parent_path());
    written(file);
    return std::nullopt;
}
}  // namespace

std::optional<FileProblem> take_place(const std::filesystem::path& file, std::chrono::milliseconds patience) {
    return take_place_of(beside(file), file, patience);
}

std::optional<FileProblem> replace_file_when(const std::filesystem::path& file, std::span<const std::uint8_t> bytes,
                                             const std::function<bool()>& ready, std::chrono::milliseconds patience) {
    const std::filesystem::path temp = beside_of_our_own(file);
    return write_whole(temp, file, bytes) ? take_place_of(temp, file, patience, ready)
                                          : std::optional{FileProblem::write};
}

void drop_beside(const std::filesystem::path& file) noexcept {
    std::error_code ignore;
    std::filesystem::remove(beside(file), ignore);
}

std::optional<FileProblem> replace_file(const std::filesystem::path& file, std::span<const std::uint8_t> bytes,
                                        std::chrono::milliseconds patience) {
    if (const auto problem = write_beside(file, bytes)) {
        return problem;
    }
    return take_place(file, patience);
}

namespace {

// Gives the finished `temp` the name of `file` when nobody has it. False = not done; `ec` empty: the name is taken.
// Elsewhere than on Windows `temp` can be left as a second name of the file when the program is killed in between.
// Nobody writes into it: its name is of this call alone.
bool take_free_name(const std::filesystem::path& temp, const std::filesystem::path& file, std::error_code& ec) {
    ec.clear();
#if defined(_WIN32)
    if (::MoveFileExW(temp.c_str(), file.c_str(), MOVEFILE_WRITE_THROUGH) != 0) {
        return true;
    }
    const DWORD fault = ::GetLastError();
    std::error_code ignore;
    if (fault != ERROR_ALREADY_EXISTS && fault != ERROR_FILE_EXISTS && !std::filesystem::exists(file, ignore)) {
        ec = std::error_code(static_cast<int>(fault), std::system_category());
    }
    return false;
#else
    // A second name for the same file is refused when the name exists; a rename would take the place of the other file.
    if (::link(temp.c_str(), file.c_str()) == 0) {
        std::error_code ignore;
        std::filesystem::remove(temp, ignore);
        return true;
    }
    const int fault = errno;
    std::error_code there;
    if (fault == EEXIST || std::filesystem::exists(file, there)) {
        return false;
    }
    if (fault == EPERM || fault == EOPNOTSUPP || fault == ENOTSUP || fault == ENOSYS || fault == EMLINK) {
        std::filesystem::rename(temp, file, ec);  // a disk without second names (FAT)
        return !ec;
    }
    ec = std::error_code(fault, std::generic_category());
    return false;
#endif
}

}  // namespace

bool move_to_free_name(const std::filesystem::path& from, const std::filesystem::path& to, std::error_code& ec) {
    return take_free_name(from, to, ec);
}

std::optional<FileProblem> make_file(const std::filesystem::path& file, std::span<const std::uint8_t> bytes,
                                     [[maybe_unused]] std::chrono::milliseconds patience) {
    std::error_code ec;
    if (std::filesystem::exists(std::filesystem::symlink_status(file, ec))) {
        return FileProblem::held;
    }
    const std::filesystem::path temp = beside_of_our_own(file);
    if (!write_whole(temp, file, bytes)) {
        return FileProblem::write;
    }
    bool made = take_free_name(temp, file, ec);
#if defined(_WIN32)
    const auto until = std::chrono::steady_clock::now() + patience;
    while (!made && ec && wait_for_next_try(until)) {  // a virus scanner has the file just written open
        made = take_free_name(temp, file, ec);
    }
#endif
    if (made) {
        return std::nullopt;
    }
    std::error_code ignore;
    std::filesystem::remove(temp, ignore);
    if (!ec) {
        return FileProblem::held;
    }
    OPENMOO2_LOG_DEBUG("core", "'{}' could not be made: {}", log::path_str(file), ec.message());
    return FileProblem::replace;
}

std::optional<FileProblem> create_file(const std::filesystem::path& file, std::span<const std::uint8_t> bytes,
                                       std::chrono::milliseconds patience) {
    const auto problem = make_file(file, bytes, patience);
    return problem == FileProblem::held ? std::nullopt : problem;
}

namespace {
constexpr int kMostCopies = 99;
// "openmoo2-old.ini", then "openmoo2-old-2.ini".
std::filesystem::path old_name(const std::filesystem::path& file, int n) {
    std::filesystem::path name = file.parent_path() / file.stem();
    name += n == 1 ? "-old" : std::format("-old-{}", n);
    name += file.extension();
    return name;
}
}  // namespace

Expected<std::filesystem::path, std::string> set_aside(const std::filesystem::path& file) {
    for (int n = 1; n <= kMostCopies; ++n) {
        std::filesystem::path name = old_name(file, n);
        std::error_code ec;
        if (std::filesystem::symlink_status(name, ec).type() != std::filesystem::file_type::not_found) {
            continue;
        }
        std::filesystem::rename(file, name, ec);
        if (ec) {
            return Unexpected{std::format("it cannot be renamed: {}", ec.message())};
        }
        OPENMOO2_LOG_INFO("core", "'{}' is called '{}' now", log::path_str(file), log::path_str(name.filename()));
        return name;
    }
    return Unexpected<std::string>{"no free name for it"};
}

Expected<OldCopy, std::string> keep_old_copy(const std::filesystem::path& file, std::span<const std::uint8_t> bytes) {
    for (int n = 1; n <= kMostCopies; ++n) {
        std::filesystem::path name = old_name(file, n);
        const auto there = read_file_bytes(name, bytes.size());
        if (there && std::ranges::equal(*there, bytes)) {
            return OldCopy{.file = std::move(name)};
        }
        if (there || there.error().why != ReadError::Why::missing) {
            continue;  // another copy, or one that cannot be read
        }
        if (const auto problem = replace_file(name, bytes)) {
            return Unexpected{std::format("its copy: {}", file_problem_text(*problem, bytes.size()))};
        }
        const auto written = read_file_bytes(name, bytes.size());
        if (!written || !std::ranges::equal(*written, bytes)) {
            std::error_code ec;
            std::filesystem::remove(name, ec);
            return Unexpected<std::string>{"its copy is not complete"};
        }
        OPENMOO2_LOG_INFO("core", "'{}' as it was is kept as '{}'", log::path_str(file),
                          log::path_str(name.filename()));
        return OldCopy{.file = std::move(name), .made = true};
    }
    return Unexpected<std::string>{"no free name for a copy beside it"};
}

std::optional<FileProblem> replace_known_file(const std::filesystem::path& file,
                                              std::optional<std::span<const std::uint8_t>> known,
                                              std::span<const std::uint8_t> bytes, std::chrono::milliseconds patience) {
    constexpr std::uint64_t kMostBytes = 64ULL * 1024 * 1024;  // no file written this way is nearly as large
    const auto now = read_file_bytes(file, kMostBytes, patience);
    if (!now && now.error().why != ReadError::Why::missing) {
        return FileProblem::held;
    }
    if (now && !(known && std::ranges::equal(*known, *now))) {
        if (const auto kept = keep_old_copy(file, *now); !kept) {
            OPENMOO2_LOG_WARN("core", "'{}' is not replaced: {}", log::path_str(file), kept.error());
            return FileProblem::copy;
        }
    }
    return replace_file(file, bytes, patience);
}

std::string file_problem_text(FileProblem problem, std::size_t bytes) {
    switch (problem) {
        case FileProblem::write:
            return std::format("cannot write {} bytes", bytes);
        case FileProblem::held:
            return "the file there cannot be read, so nothing is written over it";
        case FileProblem::copy:
            return "no copy of the file of before could be kept, so nothing is written over it";
        case FileProblem::replace:
            break;
    }
    return "cannot replace the file with the written copy";
}

DiskFullAfter::DiskFullAfter(std::uint64_t bytes) noexcept {
    room.store(bytes);
}
DiskFullAfter::DiskFullAfter(std::uint64_t bytes, std::filesystem::path only) : only_(std::move(only)) {
    room_only_for.store(&only_);
    room.store(bytes);
}
DiskFullAfter::~DiskFullAfter() {
    room.store(kEnough);
    room_only_for.store(nullptr);
}

InsteadOfWaiting::InsteadOfWaiting(std::function<bool()> next)
    : InsteadOfWaiting([then = std::move(next)](Until) { return then(); }) {}
InsteadOfWaiting::InsteadOfWaiting(std::function<bool(Until)> next) : next_(std::move(next)) {
    instead_of_waiting.store(&next_);
}
InsteadOfWaiting::~InsteadOfWaiting() {
    instead_of_waiting.store(nullptr);
}

AfterEachWrite::AfterEachWrite(std::function<void(const std::filesystem::path&)> then) : then_(std::move(then)) {
    after_each_write.store(&then_);
}
AfterEachWrite::~AfterEachWrite() {
    after_each_write.store(nullptr);
}

InsteadOfFlush::InsteadOfFlush(std::function<bool(const std::filesystem::path&)> answer) : answer_(std::move(answer)) {
    instead_of_flush.store(&answer_);
}
InsteadOfFlush::~InsteadOfFlush() {
    instead_of_flush.store(nullptr);
}

std::span<const std::uint8_t> bytes_of(std::string_view text) noexcept {
    return {reinterpret_cast<const std::uint8_t*>(text.data()),  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
            text.size()};
}

}  // namespace openmoo2
