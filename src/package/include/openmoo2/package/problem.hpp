// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What is wrong with a file of a stranger, as a sentence for the player in both languages, with file and line.
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"

namespace openmoo2::package {

// A sentence in both languages (UTF-8).
struct Said {
    std::string en{}, de{};
    [[nodiscard]] const std::string& in(Language language) const noexcept {
        return language == Language::german ? de : en;
    }
    friend bool operator==(const Said&, const Said&) = default;
};

struct Problem {
    bool warning = false;    // the file can be used all the same
    std::string file{};      // inside the package; empty = the package itself
    std::uint32_t line = 0;  // 0 = the whole file
    Said text{};
    bool held = false;  // the file or folder is there and cannot be read just now: nobody knows what is in it
    // "mod.json, line 12: ..."
    [[nodiscard]] std::string sentence(Language language) const;
    friend bool operator==(const Problem&, const Problem&) = default;
};

inline constexpr std::size_t kMostProblems = 50;  // so many mistakes and so many warnings are told

// Adds a problem while there is room for one of its kind: many warnings never hide a mistake.
void tell(std::vector<Problem>& problems, Problem problem);
// Whether one of them is a mistake and not only a warning.
[[nodiscard]] bool has_mistake(const std::vector<Problem>& problems) noexcept;

}  // namespace openmoo2::package
