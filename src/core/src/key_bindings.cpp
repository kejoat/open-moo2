// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The player's own keys: the text form of a key and the lines of the settings file.
#include "openmoo2/core/key_bindings.hpp"

#include <algorithm>
#include <cctype>

namespace openmoo2 {
namespace {

// The punctuation keys that may be bound.
constexpr std::string_view kPunctuation = "+-,./";

std::string_view trimmed(std::string_view s) noexcept {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) {
        s.remove_prefix(1);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) {
        s.remove_suffix(1);
    }
    return s;
}

std::string lower(std::string_view s) {
    std::string out{s};
    std::ranges::transform(out, out.begin(),
                           [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
    return out;
}

}  // namespace

std::string key_chord_name(const KeyChord& chord) {
    const std::string shift = chord.shift ? "Shift+" : "";
    switch (chord.kind) {
        case KeyChord::Kind::character:
            return shift + std::string(1, static_cast<char>(std::toupper(static_cast<unsigned char>(chord.code))));
        case KeyChord::Kind::function:
            return shift + "F" + std::to_string(static_cast<int>(chord.code));
        case KeyChord::Kind::tab:
            return shift + "Tab";
        case KeyChord::Kind::space:
            return shift + "Space";
        case KeyChord::Kind::none:
            break;
    }
    return "none";
}

std::optional<KeyChord> parse_key_chord(std::string_view text) {
    std::string s = lower(trimmed(text));
    if (s == "none") {
        return KeyChord{};
    }
    KeyChord out;
    if (s.starts_with("shift+")) {
        out.shift = true;
        s.erase(0, 6);
    }
    if (s == "tab") {
        out.kind = KeyChord::Kind::tab;
    } else if (s == "space") {
        out.kind = KeyChord::Kind::space;
    } else if (s.size() == 1 && (std::isalnum(static_cast<unsigned char>(s[0])) != 0 ||
                                 kPunctuation.find(s[0]) != std::string_view::npos)) {
        out.kind = KeyChord::Kind::character;
        out.code = s[0];
    } else if (s.size() >= 2 && s[0] == 'f' && std::ranges::all_of(s.substr(1), [](char c) {
                   return std::isdigit(static_cast<unsigned char>(c)) != 0;
               })) {
        const int number = s.size() > 3 ? 0 : std::stoi(s.substr(1));
        if (number < 1 || number > 9) {  // F10 is the settings, F11 full screen, F12 a picture
            return std::nullopt;
        }
        out.kind = KeyChord::Kind::function;
        out.code = static_cast<char>(number);
    } else {
        return std::nullopt;
    }
    return out;
}

bool parse_key_line(std::string_view name, std::string_view value, KeyBindings& into, std::string& error,
                    std::string* beyond) {
    if (!name.starts_with("key_")) {
        return false;
    }
    const auto it = std::ranges::find(kKeyActions, name.substr(4), &KeyAction::id);
    if (it == kKeyActions.end()) {
        return false;
    }
    std::array<KeyChord, 2> keys{};
    std::string_view rest = trimmed(value);
    for (std::size_t slot = 0; slot < keys.size() && !rest.empty(); ++slot) {
        // ", " or "," separates; a comma as a key of its own is written first or after the separator.
        const std::size_t key_at = lower(rest).starts_with("shift+") ? 6 : 0;
        const std::size_t comma = rest.find(',', key_at + 1);
        const std::string_view one = trimmed(rest.substr(0, comma));
        const auto chord = parse_key_chord(one);
        if (!chord) {
            error = "not a key: " + std::string{one};
            return true;
        }
        keys[slot] = *chord;
        rest = comma == std::string_view::npos ? std::string_view{} : trimmed(rest.substr(comma + 1));
    }
    if (beyond != nullptr) {  // the first two count; the caller says that there is more
        *beyond = rest;
    }
    into.keys[static_cast<std::size_t>(it - kKeyActions.begin())] = keys;
    return true;
}

std::string format_key_lines(const KeyBindings& bindings) {
    std::string out;
    for (std::size_t i = 0; i < kKeyActions.size(); ++i) {
        const auto& keys = bindings.keys[i];
        if (keys != kKeyActions[i].keys) {
            out += "key_" + std::string{kKeyActions[i].id} + " = " + key_chord_name(keys[0]) + ", " +
                   key_chord_name(keys[1]) + "\n";
        }
    }
    return out;
}

}  // namespace openmoo2
