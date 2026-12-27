// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Whether the sound server answers (#1579). SDL waits without an end for one that hangs, and with it the whole game. So
// a second process tries it first: this program with `--sound-check KIND`. If it hangs, only that process is ended.
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace openmoo2::platform {

inline constexpr std::string_view kSoundCheckOption = "--sound-check";

enum class SoundAnswer : std::uint8_t { waiting, yes, no };

// Asks without waiting: call look() again and again.
class SoundTrial {
public:
    // This program asks the kind of server that is in use, and has three seconds.
    SoundTrial();
    SoundTrial(std::vector<std::string> command, std::chrono::milliseconds limit);
    ~SoundTrial();  // ends a trial that still runs
    SoundTrial(const SoundTrial&) = delete;
    SoundTrial& operator=(const SoundTrial&) = delete;

    // The first call, and the first one after an answer, begins a trial.
    [[nodiscard]] SoundAnswer look();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// What the second process does: opens a device of this kind of server ("" = any) and ends. Exit code 0 = it plays.
[[nodiscard]] int sound_check(const std::string& kind);

}  // namespace openmoo2::platform
