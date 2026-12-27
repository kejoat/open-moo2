// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Writes the value trees of json.hpp as text (#1498). There is one layout for everybody: two spaces, a list or an
// object in one line when it fits, the outermost one never. So writing, reading and writing again gives the same bytes,
// and reading what was written the same values, numbers with a fraction to the last digit.
#include <cstddef>
#include <string>
#include <string_view>

#include "openmoo2/core/json.hpp"

namespace openmoo2 {

inline constexpr std::size_t kJsonColumns = 120;  // letters a line may have; a longer text goes on in its line

// The text of a file, with a line break at the end. Letters stand as they are, signs nobody can see as \u....
[[nodiscard]] std::string write_json(const JsonValue& value);

// The same values with each one beginning in a line of its own: the value in line n is the n-th of the tree, counted
// from the outside to the inside and from the first to the last. For finding the value a line number means.
[[nodiscard]] std::string write_json_lines(const JsonValue& value);

// A string with its quotes, as write_json has it.
[[nodiscard]] std::string json_string(std::string_view text);

// Whether two trees hold the same, in the same order; the lines do not count.
[[nodiscard]] bool same_json(const JsonValue& a, const JsonValue& b);

}  // namespace openmoo2
