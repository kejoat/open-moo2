// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Breaking a text into lines of at most a given width.
#include "openmoo2/viewer/wrap.hpp"

#include <algorithm>

namespace openmoo2::viewer {

std::vector<std::string> wrap_words(std::string_view text, std::size_t max_width, const MeasureFn& measure) {
    std::vector<std::string> lines;
    std::string line;
    const auto flush = [&] {
        if (!line.empty()) {
            lines.push_back(std::move(line));
            line.clear();
        }
    };
    std::size_t pos = 0;
    while (pos < text.size()) {
        while (pos < text.size() && text[pos] == ' ') {
            ++pos;
        }
        const std::size_t end = std::min(text.find(' ', pos), text.size());
        std::string_view word = text.substr(pos, end - pos);
        pos = end;
        if (word.empty()) {
            continue;
        }
        if (!line.empty() && measure(line + " " + std::string(word)) <= max_width) {
            line += ' ';
            line += word;
            continue;
        }
        flush();
        while (!word.empty() && measure(word) > max_width) {  // a word wider than a line: cut it
            std::size_t n = 1;
            while (n < word.size() && measure(word.substr(0, n + 1)) <= max_width) {
                ++n;
            }
            lines.emplace_back(word.substr(0, n));
            word.remove_prefix(n);
        }
        line = std::string(word);
    }
    flush();
    return lines;
}

std::vector<std::string> wrap_chars(std::string_view text, std::size_t max_chars) {
    return wrap_words(text, max_chars, [](std::string_view s) { return s.size(); });
}

}  // namespace openmoo2::viewer
