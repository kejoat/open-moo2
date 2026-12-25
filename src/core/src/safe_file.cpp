// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Replacing files whole or not at all (safe_file.hpp).
#include "openmoo2/core/safe_file.hpp"

#include <array>
#include <format>
#include <fstream>
#include <system_error>

#include "openmoo2/core/log.hpp"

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
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()),  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
              static_cast<std::streamsize>(bytes.size()));
    out.close();
    if (!out || !flush_to_disk(temp)) {
        OPENMOO2_LOG_DEBUG("core", "'{}': {} bytes could not be written", log::path_str(temp), bytes.size());
        drop_beside(file);
        return FileProblem::write;
    }
    return std::nullopt;
}

std::optional<FileProblem> take_place(const std::filesystem::path& file) {
    std::error_code ec;
    std::filesystem::rename(beside(file), file, ec);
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

std::optional<std::string> read_whole_file(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    std::string out;
    std::array<char, 16384> part{};
    while (in.read(part.data(), static_cast<std::streamsize>(part.size())) || in.gcount() > 0) {
        out.append(part.data(), static_cast<std::size_t>(in.gcount()));
    }
    if (in.bad()) {
        OPENMOO2_LOG_DEBUG("core", "'{}' could not be read after {} bytes", log::path_str(file), out.size());
        return std::nullopt;
    }
    return out;
}

std::string file_problem_text(FileProblem problem, std::size_t bytes) {
    return problem == FileProblem::write ? std::format("cannot write {} bytes", bytes)
                                         : std::string{"cannot replace the file with the written copy"};
}

std::span<const std::uint8_t> bytes_of(std::string_view text) noexcept {
    return {reinterpret_cast<const std::uint8_t*>(text.data()),  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
            text.size()};
}

}  // namespace openmoo2
