// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The player's keys in the program's own texts (#892).
#include "openmoo2/core/key_texts.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>

namespace openmoo2 {
namespace {

// The next "{action}" of a text from `from` on; braces around anything else are plain text.
struct NamedAction {
    std::size_t at = 0;   // of the brace
    std::size_t end = 0;  // behind the closing one
    std::string_view id{};
};
std::optional<NamedAction> next_action(std::string_view text, std::size_t from) {
    for (std::size_t at = text.find('{', from); at != std::string_view::npos; at = text.find('{', at + 1)) {
        const std::size_t end = text.find('}', at);
        if (end == std::string_view::npos) {
            break;
        }
        const std::string_view id = text.substr(at + 1, end - at - 1);
        if (std::ranges::find(kKeyActions, id, &KeyAction::id) != kKeyActions.end()) {
            return NamedAction{at, end + 1, id};
        }
    }
    return std::nullopt;
}

}  // namespace

std::string shown_key(const KeyChord& chord, Language language, KeyForm form) {
    if (chord.none()) {
        return "-";
    }
    const bool de = language == Language::german;
    KeyChord plain = chord;
    plain.shift = false;
    std::string name = key_chord_name(plain);
    if (de && chord.kind == KeyChord::Kind::space) {
        name = "Leertaste";
    }
    if (!chord.shift) {
        return name;
    }
    if (form == KeyForm::brief) {
        return (de ? "Umsch.+" : "Shift+") + name;
    }
    return (de ? "Umschalt + " : "Shift + ") + name;
}

std::string key_of_action(std::string_view action, const KeyBindings& keys, Language language, KeyForm form) {
    const auto at = std::ranges::find(kKeyActions, action, &KeyAction::id);
    if (at == kKeyActions.end()) {
        return {};
    }
    const auto& own = keys.keys[static_cast<std::size_t>(at - kKeyActions.begin())];
    const auto key = std::ranges::find_if(own, [](const KeyChord& k) { return !k.none(); });
    return key == own.end() ? std::string{} : shown_key(*key, language, form);
}

std::string with_keys(std::string_view text, const KeyBindings& keys, Language language, KeyForm form) {
    std::string out;
    std::size_t from = 0;
    while (const auto named = next_action(text, from)) {
        out += text.substr(from, named->at - from);
        const std::string key = key_of_action(named->id, keys, language, form);
        out += !key.empty() ? key : language == Language::german ? "(keine Taste)" : "(no key)";
        from = named->end;
    }
    out += text.substr(from);
    return out;
}

std::vector<std::string_view> actions_in(std::string_view text) {
    std::vector<std::string_view> out;
    std::size_t from = 0;
    while (const auto named = next_action(text, from)) {
        if (std::ranges::find(out, named->id) == out.end()) {
            out.push_back(named->id);
        }
        from = named->end;
    }
    return out;
}

}  // namespace openmoo2
