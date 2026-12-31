// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// One program at a time in a folder (#1122, docs/design/kept-games.md "Two programs at once"): whoever looks at a save
// and then writes over it holds the folder meanwhile, so no other OpenMOO2 can put a game there in between.
#include <chrono>
#include <cstdint>
#include <filesystem>

namespace openmoo2 {

// Waits until no other program or thread holds the folder, at most `patience`. No file is made for it, and the system
// takes it back when a program ends in any way. Never an error: where the system cannot give it, or after the patience,
// held() is false and the work goes on as without it. Not twice in one thread for the same folder.
class FolderLock {
public:
    static constexpr std::chrono::milliseconds kWait{3000};
    // Whose programs keep away: those of this login, which is enough for the saves of one person, or those of everybody
    // who works at this computer at the same time. Only Windows tells them apart; elsewhere it is always everybody.
    enum class Reach : std::uint8_t { login, computer };

    explicit FolderLock(const std::filesystem::path& folder, std::chrono::milliseconds patience = kWait,
                        Reach reach = Reach::login);
    ~FolderLock();
    FolderLock(const FolderLock&) = delete;
    FolderLock& operator=(const FolderLock&) = delete;
    FolderLock(FolderLock&&) = delete;
    FolderLock& operator=(FolderLock&&) = delete;

    [[nodiscard]] bool held() const noexcept { return held_; }
    // Not held because another still had the folder after the patience: whoever would write over what it has read
    // there writes nothing. False where the system cannot give a lock at all.
    [[nodiscard]] bool busy() const noexcept { return busy_; }

private:
#if defined(_WIN32)
    void* handle_ = nullptr;
#else
    int handle_ = -1;
#endif
    bool held_ = false;
    bool busy_ = false;
};

}  // namespace openmoo2
