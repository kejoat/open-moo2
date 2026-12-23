// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/text_input.hpp"

#include <cstdint>

namespace openmoo2::ui {
namespace {

// The letter without its accent for the Latin-1 letters U+00C0 .. U+00FF; 0 = none.
char base_letter(std::uint32_t cp) noexcept {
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

// Edits a typed text with a key event; true when the key was the field's.
bool type_into(std::string& text, const InputEvent& event, std::size_t max) {
    if (event.type != InputEvent::Type::key_down || event.ctrl || event.alt) {
        return false;
    }
    std::uint32_t cp = 0;
    switch (event.key) {
        case Key::backspace:
            while (!text.empty()) {  // whole characters
                const auto last = static_cast<unsigned char>(text.back());
                text.pop_back();
                if ((last & 0xC0U) != 0x80U) {
                    break;
                }
            }
            return true;
        case Key::space:
            cp = ' ';
            break;
        case Key::character:
            cp = static_cast<unsigned char>(event.character);
            if (event.shift && cp >= 'a' && cp <= 'z') {
                cp -= 'a' - 'A';
            }
            break;
        case Key::other:
            cp = static_cast<unsigned char>(event.character);
            if (cp != 0xDF && cp != 0xE4 && cp != 0xF6 && cp != 0xFC) {
                return false;
            }
            if (event.shift && cp != 0xDF) {
                cp -= 0x20;
            }
            break;
        default:
            return false;
    }
    std::string next;
    append_utf8(next, cp);
    if (text.size() + next.size() <= max) {
        text += next;
    }
    return true;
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
        const char base = base_letter(cp);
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
