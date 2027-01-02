// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Reading a whole file (#1061): what it is and how large it is are looked at first, so a file nobody expects costs
// neither time nor memory. Nothing here throws. Writing: safe_file.hpp.
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"

namespace openmoo2 {

// A limit for the small files the program keeps for itself.
inline constexpr std::uint64_t kSmallFile = 1024 * 1024;

struct ReadError {
    enum class Why : std::uint8_t {
        missing,     // there is none
        no_file,     // a folder, a device
        too_large,   // more than `most` bytes
        unreadable,  // it cannot be opened, or not be read to its end
    };
    Why why = Why::unreadable;
    std::uint64_t size = 0;
    std::uint64_t most = 0;
    [[nodiscard]] std::string text() const;     // for a message, behind the name of the file and a colon
    [[nodiscard]] std::string text_de() const;  // the same in German
};

// How long a file of the player is waited for that another program holds: a virus scanner or a backup lets go of it
// within moments (#1113, docs/design/held-files.md). Nobody waits for a file that can be read or is missing.
inline constexpr std::chrono::milliseconds kPatience{1000};

// One wait for all files of one look: it begins with the first file that is held, and when it is over nobody waits any
// more. After some seconds without a call the next look begins anew.
class Patience {
public:
    explicit Patience(std::chrono::milliseconds all = kPatience) : all_(all) {}
    // Waits a moment before a further try; false = it is over.
    [[nodiscard]] bool wait();

private:
    std::chrono::milliseconds all_;
    std::chrono::steady_clock::time_point until_{};
    std::chrono::steady_clock::time_point last_{};
};

// The whole file, at most `most` bytes. One that is there and cannot be read is tried again until `patience` is over.
[[nodiscard]] Expected<std::vector<std::uint8_t>, ReadError> read_file_bytes(const std::filesystem::path& file,
                                                                             std::uint64_t most,
                                                                             std::chrono::milliseconds patience = {});
[[nodiscard]] Expected<std::string, ReadError> read_file_text(const std::filesystem::path& file, std::uint64_t most,
                                                              std::chrono::milliseconds patience = {});

[[nodiscard]] Expected<std::vector<std::uint8_t>, ReadError> read_file_bytes(const std::filesystem::path& file,
                                                                             std::uint64_t most, Patience& patience);
[[nodiscard]] Expected<std::string, ReadError> read_file_text(const std::filesystem::path& file, std::uint64_t most,
                                                              Patience& patience);

// The first bytes of a file, at most `count`; fewer when it is shorter or cannot be read.
[[nodiscard]] std::vector<std::uint8_t> first_file_bytes(const std::filesystem::path& file, std::size_t count);

// For tests only: as long as one lives, `held` is asked before each reading of a file that is there, with its name;
// true = this one reading fails as if another program held the file. So a test holds a file between any two readings
// and needs no second thread (#2904).
class HeldAtReading {
public:
    explicit HeldAtReading(std::function<bool(const std::filesystem::path&)> held);
    ~HeldAtReading();
    HeldAtReading(const HeldAtReading&) = delete;
    HeldAtReading& operator=(const HeldAtReading&) = delete;
    HeldAtReading(HeldAtReading&&) = delete;
    HeldAtReading& operator=(HeldAtReading&&) = delete;

private:
    std::function<bool(const std::filesystem::path&)> held_;
};

}  // namespace openmoo2
