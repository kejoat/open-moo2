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

// How many of `wanted` bytes still fit.
std::size_t fitting(std::size_t wanted) noexcept {
    const std::uint64_t left = room.load();
    if (left == kEnough) {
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

bool flush_to_disk(const std::filesystem::path& file) {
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

std::optional<FileProblem> write_beside(const std::filesystem::path& file, std::span<const std::uint8_t> bytes) {
    const std::filesystem::path temp = beside(file);
    const std::size_t fits = fitting(bytes.size());
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()),  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
              static_cast<std::streamsize>(fits));
    out.close();
    if (!out || fits < bytes.size() || !flush_to_disk(temp)) {
        OPENMOO2_LOG_DEBUG("core", "'{}': {} bytes could not be written", log::path_str(temp), bytes.size());
        drop_beside(file);
        return FileProblem::write;
    }
    return std::nullopt;
}

std::optional<FileProblem> take_place(const std::filesystem::path& file) {
    std::error_code ec;
    std::filesystem::rename(beside(file), file, ec);
#if defined(_WIN32)
    // Windows refuses while somebody has the file open, if only to read it: he is through in a moment (#1060).
    constexpr int kTries = 10;
    for (int n = 0; ec && n < kTries; ++n) {
        std::this_thread::sleep_for(std::chrono::milliseconds{10});
        std::filesystem::rename(beside(file), file, ec);
    }
#endif
    if (ec) {
        OPENMOO2_LOG_DEBUG("core", "'{}' could not be replaced: {}", log::path_str(file), ec.message());
        drop_beside(file);
        return FileProblem::replace;
    }
#if !defined(_WIN32)
    // The new name stands in the folder; Windows keeps that order by itself.
    (void)sync_path(file.has_parent_path() ? file.parent_path() : std::filesystem::path{"."}, O_RDONLY | O_DIRECTORY);
#endif
    return std::nullopt;
}

void drop_beside(const std::filesystem::path& file) noexcept {
    std::error_code ignore;
    std::filesystem::remove(beside(file), ignore);
}

std::optional<FileProblem> replace_file(const std::filesystem::path& file, std::span<const std::uint8_t> bytes) {
    if (const auto problem = write_beside(file, bytes)) {
        return problem;
    }
    return take_place(file);
}

Expected<OldCopy, std::string> keep_old_copy(const std::filesystem::path& file, std::span<const std::uint8_t> bytes) {
    constexpr int kMostCopies = 99;
    for (int n = 1; n <= kMostCopies; ++n) {
        std::filesystem::path name = file.parent_path() / file.stem();
        name += n == 1 ? "-old" : std::format("-old-{}", n);
        name += file.extension();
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
    return replace_file(file, bytes);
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
DiskFullAfter::~DiskFullAfter() {
    room.store(kEnough);
}

std::span<const std::uint8_t> bytes_of(std::string_view text) noexcept {
    return {reinterpret_cast<const std::uint8_t*>(text.data()),  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
            text.size()};
}

}  // namespace openmoo2
