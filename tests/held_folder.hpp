// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A folder that does not say what is in it, for the tests of everything that lists a folder of the player.
#include <filesystem>
#include <system_error>
#include <utility>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#undef far  // words of our own code
#undef near
#endif

namespace openmoo2::test {

// Nobody can list the folder until the end of this. On Windows somebody else has it for himself, and a file in it can
// still be opened by its name; elsewhere the right to read it is taken away.
class HeldFolder {
public:
    explicit HeldFolder(std::filesystem::path folder) : folder_(std::move(folder)) {
#if defined(_WIN32)
        held_ = ::CreateFileW(folder_.c_str(), FILE_LIST_DIRECTORY, 0, nullptr, OPEN_EXISTING,
                              FILE_FLAG_BACKUP_SEMANTICS, nullptr);
#else
        std::filesystem::permissions(folder_, std::filesystem::perms::none);
#endif
    }
    ~HeldFolder() {
#if defined(_WIN32)
        if (held_ != INVALID_HANDLE_VALUE) {
            ::CloseHandle(held_);
        }
#else
        std::error_code ec;
        std::filesystem::permissions(folder_, std::filesystem::perms::owner_all, ec);
#endif
    }
    HeldFolder(const HeldFolder&) = delete;
    HeldFolder& operator=(const HeldFolder&) = delete;
    HeldFolder(HeldFolder&&) = delete;
    HeldFolder& operator=(HeldFolder&&) = delete;

    // False for an administrator on Linux, who may read everything.
    [[nodiscard]] bool holds() const {
        std::error_code ec;
        const std::filesystem::directory_iterator look(folder_, ec);
        return static_cast<bool>(ec);
    }

private:
    std::filesystem::path folder_;
#if defined(_WIN32)
    HANDLE held_ = INVALID_HANDLE_VALUE;
#endif
};

}  // namespace openmoo2::test
