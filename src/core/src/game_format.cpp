// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Fills the %s and %d of a text of the game's data; printf is never handed that text.
#include "openmoo2/core/game_format.hpp"

#include <cstdio>

namespace openmoo2 {

std::string format_game_text(std::string_view format, std::span<const FormatArg> args) {
    std::string out;
    std::size_t text = 0;    // from here on the texts of `args` are still to be used
    std::size_t number = 0;  // and from here on the numbers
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
            break;  // a sign at the very end prints nothing, as in the original (the Italian colonies list, #1613)
        }
        const char conv = format[j];
        if (conv == '%') {
            out.push_back('%');
        } else if (conv == 's') {
            while (text < args.size() && !std::holds_alternative<std::string_view>(args[text])) {
                ++text;
            }
            if (text < args.size()) {
                out.append(std::get<std::string_view>(args[text++]));
            }
        } else if (conv == 'd') {
            while (number < args.size() && !std::holds_alternative<std::int32_t>(args[number])) {
                ++number;
            }
            if (number < args.size()) {
                char buffer[16];
                const int len = std::snprintf(buffer, sizeof buffer, plus ? "%+d" : "%d",
                                              static_cast<int>(std::get<std::int32_t>(args[number++])));
                std::string digits(buffer, static_cast<std::size_t>(len > 0 ? len : 0));
                while (static_cast<int>(digits.size()) < width) {
                    digits.insert(digits.begin() + ((plus || digits[0] == '-') ? 1 : 0), zero ? '0' : ' ');
                }
                out.append(digits);
            }
        } else {
            out.append(format.substr(i, j - i + 1));  // unknown conversion: kept as written
        }
        i = j;
    }
    return out;
}

std::size_t game_format_places(std::string_view format, char conversion) {
    std::size_t places = 0;
    for (std::size_t i = format.find('%'); i != std::string_view::npos; i = format.find('%', i + 1)) {
        i = format.find_first_not_of("+0123456789", i + 1);
        if (i == std::string_view::npos) {
            break;
        }
        places += format[i] == conversion ? std::size_t{1} : std::size_t{0};
    }
    return places;
}

}  // namespace openmoo2
