// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A small file only the account of the person at this computer can open (#2766: the secrets of the seats of network
// games). The rights are there from the moment the file is made, never set afterwards, and the file is replaced whole
// or not at all, as in safe_file.hpp.
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>

#include "openmoo2/core/safe_file.hpp"

namespace openmoo2 {

// FileProblem::write also when the disk knows no rights (a memory stick): nothing is written there then.
[[nodiscard]] std::optional<FileProblem> replace_private_file(const std::filesystem::path& file,
                                                              std::span<const std::uint8_t> bytes);

// Whether nobody but this account may open the file, as far as its rights say. Only then its content counts.
[[nodiscard]] bool only_ours(const std::filesystem::path& file);

}  // namespace openmoo2
