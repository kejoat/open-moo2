// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What is wrong in the writing of a JSON file, for somebody who writes one by hand and knows no programming (#1744):
// what to do, and in which line. English and German.
#include <cstdint>
#include <string>

#include "openmoo2/core/json.hpp"

namespace openmoo2 {

struct JsonWords {
    std::uint32_t line = 0;  // where the author has to look: a missing comma belongs to the line before
    std::string en{}, de{};
};
// Only for a result without a value. The sentences do not name `line`.
[[nodiscard]] JsonWords json_words(const JsonParseResult& refused);

}  // namespace openmoo2
