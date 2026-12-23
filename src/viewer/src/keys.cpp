// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The viewer's keys, from SDL key codes and from the names of scripted key lists.
#include "openmoo2/viewer/keys.hpp"

namespace openmoo2::viewer {
namespace {
// SDL_SCANCODE_TO_KEYCODE(sc) = sc | (1 << 30); the scancodes are fixed by the USB HID usage table.
constexpr std::uint32_t kScan = 1U << 30;
}  // namespace

// Named keys and printable ASCII (letters in lower case); anything else is no key.
KeyPress key_from_sdl(std::uint32_t k) noexcept {
    switch (k) {
        case 0x0D:
            return {Key::enter, 0};
        case 0x08:
            return {Key::backspace, 0};
        case 0x1B:
            return {Key::escape, 0};
        case 0x20:
            return {Key::space, 0};
        case 0x09:
            return {Key::tab, 0};
        case kScan | 0x3A:
            return {Key::f1, 0};
        case kScan | 0x44:
            return {Key::f11, 0};
        case kScan | 0x4A:
            return {Key::home, 0};
        case kScan | 0x4B:
            return {Key::page_up, 0};
        case kScan | 0x4D:
            return {Key::end, 0};
        case kScan | 0x4E:
            return {Key::page_down, 0};
        case kScan | 0x4F:
            return {Key::right, 0};
        case kScan | 0x50:
            return {Key::left, 0};
        case kScan | 0x51:
            return {Key::down, 0};
        case kScan | 0x52:
            return {Key::up, 0};
        case kScan | 0x57:
            return {Key::character, '='};  // keypad +
        case kScan | 0x56:
            return {Key::character, '-'};  // keypad -
        default:
            break;
    }
    if (k >= 0x21 && k <= 0x7E) {
        char c = static_cast<char>(k);
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
        return {Key::character, c};
    }
    return {};
}

// A name of the --keys list.
std::optional<KeyPress> parse_key_name(std::string_view n) noexcept {
    struct Named {
        std::string_view name;
        Key key;
    };
    static constexpr Named table[] = {
        {"up", Key::up},        {"down", Key::down},
        {"left", Key::left},    {"right", Key::right},
        {"pgup", Key::page_up}, {"pgdn", Key::page_down},
        {"home", Key::home},    {"end", Key::end},
        {"enter", Key::enter},  {"backspace", Key::backspace},
        {"esc", Key::escape},   {"space", Key::space},
        {"tab", Key::tab},      {"f1", Key::f1},
        {"f11", Key::f11},
    };
    for (const Named& e : table) {
        if (e.name == n) {
            return KeyPress{e.key, 0};
        }
    }
    if (n == "plus") {
        return KeyPress{Key::character, '='};
    }
    if (n == "minus") {
        return KeyPress{Key::character, '-'};
    }
    if (n.size() == 1 && n[0] >= '!' && n[0] <= '~') {
        const KeyPress p = key_from_sdl(static_cast<std::uint32_t>(n[0]));
        if (p.key == Key::character) {
            return p;
        }
    }
    return std::nullopt;
}

}  // namespace openmoo2::viewer
