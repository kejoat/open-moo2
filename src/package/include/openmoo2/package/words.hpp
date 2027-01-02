// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The words of an author: text/en.json, a flat list of name and text for each language.
#include <cstddef>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/package/problem.hpp"

namespace openmoo2::package {

inline constexpr std::size_t kMostWords = 5000;     // of one language
inline constexpr std::size_t kLongestWords = 4000;  // characters of one text

class Words {
public:
    // Adds the file of a language; a file with a mistake adds nothing.
    void read(std::string_view language, std::string_view json, std::string_view file, std::vector<Problem>& problems);
    // The text in the language, else in the default language, else its name.
    [[nodiscard]] std::string find(std::string_view name, std::string_view language,
                                   std::string_view default_language) const;
    [[nodiscard]] bool has(std::string_view name, std::string_view language) const;
    // Shows every text of a language with its name; what a reader does with signs of its own may change the text.
    void each(std::string_view language, const std::function<void(const std::string&, std::string&)>& look);

private:
    using List = std::map<std::string, std::string, std::less<>>;
    std::map<std::string, List, std::less<>> languages_{};
};

}  // namespace openmoo2::package
