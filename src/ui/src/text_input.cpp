// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/text_input.hpp"

#include <cstdint>

namespace openmoo2::ui {
namespace {

// The letter without its accent for the Latin-1 letters U+00C0 .. U+00FF, always in lower case; 0 = none.
char lower_base(std::uint32_t cp) noexcept {
    using namespace std::string_view_literals;  // the zeros are part of the table
    constexpr std::string_view kBases = "aaaaaaaceeeeiiiidnooooo\0ouuuuy\0\0aaaaaaaceeeeiiiidnooooo\0ouuuuy\0y"sv;
    return cp >= 0xC0 && cp <= 0xFF && cp - 0xC0 < kBases.size() ? kBases[cp - 0xC0] : '\0';
}

// Appends one Latin-1 character as UTF-8.
void append_utf8(std::string& out, std::uint32_t cp) {
    if (cp < 0x80) {
        out += static_cast<char>(cp);
    } else {
        out += static_cast<char>(0xC0U | (cp >> 6U));
        out += static_cast<char>(0x80U | (cp & 0x3FU));
    }
}

}  // namespace

char base_letter(std::uint32_t cp) noexcept {
    const char lower = lower_base(cp);
    return lower != '\0' && cp < 0xE0 ? static_cast<char>(lower - 'a' + 'A') : lower;
}

// Text lower case without accents; umlauts optionally as two letters.
std::string fold_for_search(std::string_view utf8, bool two_letters) {
    std::string out;
    for (std::size_t i = 0; i < utf8.size(); ++i) {
        const auto b = static_cast<std::uint8_t>(utf8[i]);
        if (b < 0x80) {
            out += b >= 'A' && b <= 'Z' ? static_cast<char>(b - 'A' + 'a') : static_cast<char>(b);
            continue;
        }
        if ((b != 0xC2 && b != 0xC3) || i + 1 >= utf8.size()) {
            out += static_cast<char>(b);  // beyond Latin-1: compared as it is
            continue;
        }
        const std::uint32_t cp = ((b & 0x1FU) << 6U) | (static_cast<std::uint8_t>(utf8[++i]) & 0x3FU);
        const char base = lower_base(cp);
        if (cp == 0xDF) {
            out += "ss";
        } else if (base == '\0') {
            append_utf8(out, cp);
        } else {
            out += base;
            const std::uint32_t lower = cp | 0x20U;
            if (two_letters && (lower == 0xE4 || lower == 0xF6 || lower == 0xFC)) {
                out += 'e';
            }
        }
    }
    return out;
}

// Search that finds umlauts written either way.
bool text_matches(std::string_view text, std::string_view needle) {
    return fold_for_search(text, false).find(fold_for_search(needle, false)) != std::string::npos ||
           fold_for_search(text, true).find(fold_for_search(needle, true)) != std::string::npos;
}

bool text_starts_with(std::string_view text, std::string_view needle) {
    return fold_for_search(text, false).starts_with(fold_for_search(needle, false)) ||
           fold_for_search(text, true).starts_with(fold_for_search(needle, true));
}

}  // namespace openmoo2::ui
