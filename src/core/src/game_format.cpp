// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Fills the %s and %d of a text of the game's data; printf is never handed that text.
#include "openmoo2/core/game_format.hpp"

#include <cstdio>

namespace openmoo2 {

std::string format_game_text(std::string_view format, std::span<const FormatArg> args) {
    std::string out;
    std::size_t next = 0;
    for (std::size_t i = 0; i < format.size(); ++i) {
        const char c = format[i];
        if (c != '%') {
            out.push_back(c);
            continue;
        }
        // Sign, zero flag, width, then the conversion.
        std::size_t j = i + 1;
        bool plus = false;
        bool zero = false;
        int width = 0;
        if (j < format.size() && format[j] == '+') {
            plus = true;
            ++j;
        }
        if (j < format.size() && format[j] == '0') {
            zero = true;
            ++j;
        }
        while (j < format.size() && format[j] >= '0' && format[j] <= '9') {
            width = width * 10 + (format[j] - '0');
            ++j;
        }
        if (j >= format.size()) {
            out.append(format.substr(i));
            break;
        }
        const char conv = format[j];
        if (conv == '%') {
            out.push_back('%');
        } else if (conv == 's' || conv == 'd') {
            const FormatArg* arg = next < args.size() ? &args[next] : nullptr;
            ++next;
            if (conv == 's') {
                if (arg != nullptr) {
                    if (const auto* s = std::get_if<std::string_view>(arg)) {
                        out.append(*s);
                    }
                }
            } else if (arg != nullptr) {
                if (const auto* n = std::get_if<std::int32_t>(arg)) {
                    char buffer[16];
                    const int len = std::snprintf(buffer, sizeof buffer, plus ? "%+d" : "%d", static_cast<int>(*n));
                    std::string digits(buffer, static_cast<std::size_t>(len > 0 ? len : 0));
                    while (static_cast<int>(digits.size()) < width) {
                        digits.insert(digits.begin() + ((plus || digits[0] == '-') ? 1 : 0), zero ? '0' : ' ');
                    }
                    out.append(digits);
                }
            }
        } else {
            out.append(format.substr(i, j - i + 1));  // unknown conversion: kept as written
        }
        i = j;
    }
    return out;
}

}  // namespace openmoo2
