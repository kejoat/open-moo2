// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/core/font_letters.hpp"

#include <algorithm>
#include <array>
#include <cstdint>

namespace openmoo2 {
namespace {

struct Sign {
    char32_t code;
    std::string_view shown;
};
constexpr std::array kSigns{
    Sign{0xC4, "\xC4"},  Sign{0xD6, "\xD6"}, Sign{0xDC, "\xDC"}, Sign{0xE4, "\xE4"}, Sign{0xF6, "\xF6"},
    Sign{0xFC, "\xFC"},  Sign{0xDF, "\xDF"}, Sign{0xA0, " "},    Sign{0x202F, " "},  // blanks at which no line ends
    Sign{0x2010, "-"},   Sign{0x2011, "-"},  Sign{0x2013, "-"},  Sign{0x2014, "-"},  Sign{0x2212, "-"},
    Sign{0x2018, "'"},   Sign{0x2019, "'"},  Sign{0x201A, "'"},  Sign{0x2039, "'"},  Sign{0x203A, "'"},
    Sign{0x201C, "\""},  Sign{0x201D, "\""}, Sign{0x201E, "\""}, Sign{0xAB, "\""},   Sign{0xBB, "\""},
    Sign{0x2026, "..."},
};

// The ASCII signs, one after the other, so that each can be given as a text.
constexpr std::array<char, 0x80> kAscii = [] {
    std::array<char, 0x80> out{};
    for (std::size_t i = 0; i < out.size(); ++i) {
        out[i] = static_cast<char>(i);
    }
    return out;
}();

}  // namespace

std::optional<std::string_view> font_sign(char32_t code) noexcept {
    if (code < kAscii.size()) {
        return std::string_view{&kAscii[code], 1};
    }
    const auto found = std::ranges::find(kSigns, code, &Sign::code);
    return found == kSigns.end() ? std::nullopt : std::optional{found->shown};
}

std::size_t utf8_sign(std::string_view text) noexcept {
    if (text.empty()) {
        return 0;
    }
    const auto b = static_cast<std::uint8_t>(text.front());
    const std::size_t length = b >= 0xF0 ? 4 : b >= 0xE0 ? 3 : b >= 0xC0 ? 2 : 1;
    return std::min(length, text.size());
}

char32_t code_point(std::string_view text, std::size_t length) noexcept {
    constexpr char32_t kNone = 0xFFFD;
    if (text.empty() || length == 0 || length > text.size()) {
        return kNone;
    }
    const auto b = static_cast<std::uint8_t>(text.front());
    if (b < 0x80) {
        return b;
    }
    const std::size_t whole = b >= 0xF0 ? 4 : b >= 0xE0 ? 3 : b >= 0xC0 ? 2 : 1;
    if (whole == 1 || whole != length) {
        return kNone;
    }
    char32_t out = b & (whole == 4 ? 0x07U : whole == 3 ? 0x0FU : 0x1FU);
    for (std::size_t k = 1; k < whole; ++k) {
        out = (out << 6U) | (static_cast<std::uint8_t>(text[k]) & 0x3FU);
    }
    return out;
}

bool in_game_fonts(std::string_view sign) noexcept {
    return font_sign(code_point(sign, sign.size())).has_value();
}

void add_unshown_signs(std::string_view text, std::string& missing, std::string& turned) {
    constexpr std::size_t kMost = 40;
    const auto add = [](std::string& list, std::string_view sign) {
        if (list.find(sign) == std::string::npos && list.size() < kMost) {
            list += (list.empty() ? "" : " ") + std::string{sign};
        }
    };
    for (std::size_t i = 0; i < text.size();) {
        const std::size_t length = utf8_sign(text.substr(i));
        const std::string_view sign = text.substr(i, length);
        if (sign != "\n" && !in_game_fonts(sign)) {
            add(missing, sign);
        } else if (umlaut_in_german_fonts(sign)) {
            add(turned, sign);
        }
        i += length;
    }
}

bool umlaut_in_german_fonts(std::string_view sign) noexcept {
    return sign.size() == 1 && std::string_view{"][{}$#|"}.find(sign.front()) != std::string_view::npos;
}

}  // namespace openmoo2
