// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The object `package` that every package has in its main file (docs/design/campaign-next.md section 6.0): what it is
// called, who made it, what it needs. What it does with the game stands beside it and is its reader's.
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/package/fields.hpp"
#include "openmoo2/package/names.hpp"

namespace openmoo2::package {

struct Author {
    std::string name{}, role{};
};
// Another package this one needs: at least this version of the same first number, or exactly this file.
struct Need {
    std::string id{};
    PackageVersion version{};
    std::string sha256{};  // empty = any file of the version
    std::uint32_t line = 0;
};
struct Head {
    std::string id{};
    PackageVersion version{};
    std::string title{}, summary{};  // names of texts; summary may be empty
    std::string licence{};
    std::vector<Author> authors{};
    std::vector<std::string> based_on{};
    std::vector<std::string> languages{};
    std::string default_language{};
    std::optional<PackageVersion> needs_game{};
    std::vector<Need> needs_mods{};
};

// Reads `package` out of the main file. What is wrong is told; the head is then not complete.
[[nodiscard]] Head read_head(const JsonValue& file, const Fields& fields);

}  // namespace openmoo2::package
