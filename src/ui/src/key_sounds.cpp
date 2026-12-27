// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/key_sounds.hpp"

#include <algorithm>
#include <array>

namespace openmoo2::ui {

namespace {

constexpr char kEscape = '\x1b';

// The keys of a screen's fields by their sound, read from the running original (English 1.31, 2026-12-27).
struct KeySounds {
    std::string_view screen;
    std::string_view buttons;
    std::string_view fields;
};

constexpr std::array kKeySounds{
    KeySounds{"main-menu", "", "lnmhq"},
    KeySounds{"custom-race", "ac\x1b", ""},
    KeySounds{"banner-select", "", "\x1b"},
    KeySounds{"galaxy-map", "tcpflri+-", "g"},
    KeySounds{"star-system-popup", "tcpflri+-\x1b", "g"},  // the map goes on beside a box
    KeySounds{"fleet-panel", "tcpflri+-\x1b", "g"},
    KeySounds{"tax-box", "\x1b", "012345"},
    KeySounds{"research-box", "\x1b", ""},
    KeySounds{"colonies-list", "+-", "npfisrb"},  // Escape is silent
    KeySounds{"planets-list", "+-\x1b", "12345c"},
    KeySounds{"fleets", ",.al\x1b", "ruc"},
    KeySounds{"leaders", ",.\x1b", "scpd"},
    KeySounds{"races", "ardi\x1b", ""},
    KeySounds{"info", "\x1b", ""},
    KeySounds{"colony", "lb<", "a\x1b"},
    KeySounds{"game-menu", "slnqo\x1b", ""},
    KeySounds{"game-menu-list", "slc", "\x1b"},
    KeySounds{"confirm-box", "", "yn"},
};

}  // namespace

ClickSound original_key_sound(std::string_view screen, const InputEvent& event) noexcept {
    const bool escape = event.key == Key::escape;
    if (!escape && (event.key != Key::character || event.ctrl || event.alt)) {
        return ClickSound::none;
    }
    const auto* row = std::ranges::find(kKeySounds, screen, &KeySounds::screen);
    if (row == kKeySounds.end()) {
        return ClickSound::none;
    }
    const char typed = event.character;
    const char letter = typed >= 'A' && typed <= 'Z' ? static_cast<char>(typed - 'A' + 'a') : typed;
    const auto has = [sign = escape ? kEscape : letter](std::string_view keys) {
        return keys.find(sign) != std::string_view::npos;
    };
    return has(row->buttons) ? ClickSound::button : has(row->fields) ? ClickSound::field : ClickSound::none;
}

ClickSound Screen::key_sound(const InputEvent& event) const {
    return original_key_sound(name(), event);
}

}  // namespace openmoo2::ui
