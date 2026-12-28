// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/key_sounds.hpp"

#include <array>

namespace openmoo2::ui {

namespace {

// The keys of a screen's fields by their sound, read from the running original (English 1.31, 2026-12-27 and 28). A
// screen whose fields come and go says itself whether one is there (Screen::key_sound).
struct KeySounds {
    std::string_view screen;
    std::string_view buttons;
    std::string_view fields;
};

constexpr std::array kKeySounds{
    KeySounds{"main-menu", "", "clnmhq"},
    KeySounds{"custom-race", "ac\x1b", ""},
    KeySounds{"banner-select", "", "\x1b"},
    KeySounds{"galaxy-map", "tcpflri+-", "g"},
    KeySounds{"star-system-popup", "tcpflri+-\x1b", "g"},  // the map goes on beside a box
    KeySounds{"fleet-panel", "tcpflri+-\x1b", "g"},
    KeySounds{"tax-box", "\x1b", "012345"},
    KeySounds{"freighter-box", "+-\x1b", ""},
    KeySounds{"research-box", "\x1b", ""},
    KeySounds{"colonies-list", "+-", "npfisrb"},  // Escape is silent
    KeySounds{"planets-list", "+-\x1b", "12345co"},
    KeySounds{"fleets", ",.+-als\x1b", "ruc"},
    KeySounds{"leaders", ",.+-hx\x1b", "scpd"},
    KeySounds{"races", "ardi\x1b", ""},
    KeySounds{"report", "\x1b", ""},
    KeySounds{"info", "\x1b", ""},
    KeySounds{"colony", "lb<", "a\x1b"},
    KeySounds{"build", "red", ""},  // Escape, < and > and B are silent
    KeySounds{"leader-offer", "rhny", ""},
    KeySounds{"game-menu", "slnqo\x1b", ""},
    KeySounds{"game-menu-list", "slc", "\x1b"},
    KeySounds{"game-menu-settings", "a", "\x1b"},
    KeySounds{"ship-design", "lb\x1b", ""},
    KeySounds{"ship-design-box", "\x1b", ""},
    KeySounds{"ship-design-weapon", "a\x1b", "bmos"},
    KeySounds{"tactical", "asbrwdotz", "c"},
    KeySounds{"tactical-options", "o\x1b", "c"},
    KeySounds{"confirm-box", "", "yn"},
    // One field over the whole screen: its key has the sound of the click.
    KeySounds{"help-box", "", "\x1b"},
    KeySounds{"titled-box", "", "\x1b"},
    KeySounds{"notice-box", "", "\x1b"},
    KeySounds{"warning-box", "", "\x1b"},
    KeySounds{"summary-box", "", "\x1b"},
    KeySounds{"battle-attacked", "", "\x1b"},
    KeySounds{"combat-report", "", "\x1b"},
};

}  // namespace

char field_key(const InputEvent& event) noexcept {
    if (event.key == Key::escape) {
        return kEscapeKey;
    }
    if (event.key != Key::character || event.ctrl || event.alt) {
        return '\0';
    }
    const char typed = event.character;
    return typed >= 'A' && typed <= 'Z' ? static_cast<char>(typed - 'A' + 'a') : typed;
}

ClickSound original_key_sound(std::string_view screen, const InputEvent& event) noexcept {
    const char sign = field_key(event);
    if (sign == '\0') {
        return ClickSound::none;
    }
    const auto has = [sign](std::string_view keys) { return keys.find(sign) != std::string_view::npos; };
    for (const KeySounds& row : kKeySounds) {
        if (row.screen == screen) {
            return has(row.buttons) ? ClickSound::button : has(row.fields) ? ClickSound::field : ClickSound::none;
        }
    }
    return ClickSound::none;
}

ClickSound Screen::key_sound(const InputEvent& event) const {
    return original_key_sound(name(), event);
}

}  // namespace openmoo2::ui
