// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The keys of the number pad as the keys they stand for (docs/design/key-bindings.md "The number pad"), and the keys
// "<" and ">".
#include <array>

#include "openmoo2/platform/window.hpp"

namespace openmoo2::platform {
namespace {

// 1 to 9 without Num Lock, as they are printed on the keys; 5 has no meaning.
constexpr std::array<std::uint32_t, 9> kMoves{keys::end,   keys::down, keys::page_down, keys::left,   0,
                                              keys::right, keys::home, keys::up,        keys::page_up};

}  // namespace

PadKey pad_key(std::uint32_t key, bool num_lock, bool shift) noexcept {
    if (key == keys::keypad_enter) {
        return {.key = keys::enter};
    }
    if (key == keys::keypad_divide) {
        return {.key = '/', .extra = true};
    }
    if (key == keys::keypad_multiply) {
        return {.key = '*'};
    }
    const bool numbers = num_lock != shift;
    if (key >= keys::keypad_1 && key < keys::keypad_1 + kMoves.size()) {
        const std::uint32_t k = key - keys::keypad_1;
        return numbers ? PadKey{.key = '1' + k} : PadKey{.key = kMoves[k], .extra = true};
    }
    if (key == keys::keypad_0) {
        return numbers ? PadKey{.key = '0'} : PadKey{.key = 0, .extra = true};
    }
    if (key == keys::keypad_point) {
        return numbers ? PadKey{.key = '.'} : PadKey{.key = keys::del, .extra = true};
    }
    return {.key = key};
}

std::uint32_t written_sign(std::uint32_t key, std::uint32_t written, bool shift) noexcept {
    if (written == 0 && key == '<') {  // the key of its own, as German keyboards have it
        return shift ? '>' : '<';
    }
    return written == '<' || written == '>' ? written : 0;
}

}  // namespace openmoo2::platform
