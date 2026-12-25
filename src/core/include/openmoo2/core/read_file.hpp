// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Reading a whole file (#1061): what it is and how large it is are looked at first, so a file nobody expects costs
// neither time nor memory. Nothing here throws. Writing: safe_file.hpp.
#include <cstddef>
#include <cstdint>
#include <filesystem>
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
    [[nodiscard]] std::string text() const;  // for a message, behind the name of the file and a colon
};

// The whole file, at most `most` bytes.
[[nodiscard]] Expected<std::vector<std::uint8_t>, ReadError> read_file_bytes(const std::filesystem::path& file,
                                                                             std::uint64_t most);
[[nodiscard]] Expected<std::string, ReadError> read_file_text(const std::filesystem::path& file, std::uint64_t most);

// The first bytes of a file, at most `count`; fewer when it is shorter or cannot be read.
[[nodiscard]] std::vector<std::uint8_t> first_file_bytes(const std::filesystem::path& file, std::size_t count);

}  // namespace openmoo2
