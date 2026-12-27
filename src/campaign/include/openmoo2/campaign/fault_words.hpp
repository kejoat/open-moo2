// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The sentences for the numbered mistakes (fault.hpp), English and German, in words for somebody who knows no
// programming. One table for all (#1744): the game and openmoo2-tool add in brackets what to write in the file, the
// editor of campaigns leaves that out, for its author never sees a file.
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/campaign/fault.hpp"

namespace openmoo2::campaign {

// A sentence in both languages (UTF-8).
struct Said {
    std::string en{}, de{};
};

// `station` = where it is. `shown_id` makes an id fit to be read ("my_gate" -> "my gate"); null = for whoever writes
// the file: ids as they stand there, and the words in brackets.
[[nodiscard]] Said fault_words(Fault fault, const std::vector<std::string>& values, std::string_view station,
                               std::string (*shown_id)(std::string_view) = nullptr);

}  // namespace openmoo2::campaign
