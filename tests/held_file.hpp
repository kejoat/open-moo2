// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A file that another program keeps for itself (a backup, a virus scanner, a synchronised folder), for the tests of
// everything that reads or writes a player's file.
#include <catch2/catch_test_macros.hpp>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <utility>

#if defined(_WIN32)
#include <share.h>
#endif

namespace openmoo2::test {

// Nobody else can open the file until release() or the end of this. On Windows it cannot be moved or replaced either;
// elsewhere only reading is refused.
class HeldFile {
public:
    explicit HeldFile(std::filesystem::path file) : file_(std::move(file)) {
#if defined(_WIN32)
        held_ = _wfsopen(file_.c_str(), L"rb", _SH_DENYRW);
        REQUIRE(held_ != nullptr);
#else
        std::filesystem::permissions(file_, std::filesystem::perms::none);
#endif
    }
    ~HeldFile() { release(); }
    HeldFile(const HeldFile&) = delete;
    HeldFile& operator=(const HeldFile&) = delete;
    HeldFile(HeldFile&&) = delete;
    HeldFile& operator=(HeldFile&&) = delete;

    // The other program lets go of it.
    void release() {
        if (std::exchange(released_, true)) {
            return;
        }
#if defined(_WIN32)
        std::fclose(held_);
#else
        std::error_code ec;
        std::filesystem::permissions(file_, std::filesystem::perms::owner_all, ec);
#endif
    }
    // False for an administrator on Linux, who may read everything.
    [[nodiscard]] bool holds() const { return !std::ifstream(file_, std::ios::binary).is_open(); }

private:
    std::filesystem::path file_;
    bool released_ = false;
#if defined(_WIN32)
    std::FILE* held_ = nullptr;
#endif
};

}  // namespace openmoo2::test
