// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// One program at a time in a folder (folder_lock.hpp): a named mutex on Windows, a lock on the folder itself elsewhere.
#include "openmoo2/core/folder_lock.hpp"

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

#include <algorithm>
#include <string>

#include "openmoo2/core/sha256.hpp"
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

#include <cerrno>
#include <thread>
#endif

namespace openmoo2 {

#if defined(_WIN32)

namespace {

// A name for the folder, the same for every way to write its path; no backslash may be in it.
std::wstring lock_name(const std::filesystem::path& folder) {
    std::error_code ec;
    std::filesystem::path whole = std::filesystem::weakly_canonical(folder, ec);
    std::wstring text = (ec ? folder : whole).wstring();
    ::CharUpperBuffW(text.data(), static_cast<DWORD>(text.size()));
    Sha256 sha;
    std::string bytes;
    for (const wchar_t c : text) {
        bytes += static_cast<char>(c & 0xFF);
        bytes += static_cast<char>((c >> 8) & 0xFF);
    }
    sha.update(bytes);
    const std::string hash = to_hex(sha.finish());
    return L"Local\\OpenMOO2-saves-" + std::wstring(hash.begin(), hash.end());
}

}  // namespace

FolderLock::FolderLock(const std::filesystem::path& folder, std::chrono::milliseconds patience)
    : handle_(::CreateMutexW(nullptr, FALSE, lock_name(folder).c_str())) {
    if (handle_ == nullptr) {
        OPENMOO2_LOG_DEBUG("core", "no lock for the folder '{}': error {}", log::path_str(folder), ::GetLastError());
        return;
    }
    const DWORD answer = ::WaitForSingleObject(handle_, static_cast<DWORD>(patience.count()));
    held_ = answer == WAIT_OBJECT_0 || answer == WAIT_ABANDONED;  // abandoned: a program ended while it held it
    busy_ = answer == WAIT_TIMEOUT;
    if (!held_) {
        OPENMOO2_LOG_INFO("core", "another program is still busy in '{}' after {} ms", log::path_str(folder),
                          patience.count());
    }
}

FolderLock::~FolderLock() {
    if (held_) {
        ::ReleaseMutex(handle_);
    }
    if (handle_ != nullptr) {
        ::CloseHandle(handle_);
    }
}

#else

FolderLock::FolderLock(const std::filesystem::path& folder, std::chrono::milliseconds patience)
    : handle_(::open(folder.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC)) {  // NOLINT(*-pro-type-vararg)
    if (handle_ < 0) {
        OPENMOO2_LOG_DEBUG("core", "no lock for the folder '{}': it cannot be opened", log::path_str(folder));
        return;
    }
    constexpr std::chrono::milliseconds kPause{10};
    const auto until = std::chrono::steady_clock::now() + patience;
    held_ = ::flock(handle_, LOCK_EX | LOCK_NB) == 0;
    while (!held_ && std::chrono::steady_clock::now() < until) {
        std::this_thread::sleep_for(kPause);
        held_ = ::flock(handle_, LOCK_EX | LOCK_NB) == 0;
    }
    busy_ = !held_ && errno == EWOULDBLOCK;
    if (!held_) {
        OPENMOO2_LOG_INFO("core", "another program is still busy in '{}' after {} ms", log::path_str(folder),
                          patience.count());
    }
}

FolderLock::~FolderLock() {
    if (handle_ >= 0) {
        ::close(handle_);  // the lock goes with it
    }
}

#endif

}  // namespace openmoo2
