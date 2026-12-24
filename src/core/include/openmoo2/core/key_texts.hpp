// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Keys in the program's own texts (#892). A text never has a letter in it that the player can change: it names the
// action in braces, "{quick_save} saves the game at once", and with_keys() puts the player's key there. Only the keys
// that cannot be chosen (Esc, Enter, F10, F11, ...) and those of a single screen are written as they are.
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/core/key_bindings.hpp"

namespace openmoo2 {

// `full`: "Umschalt + T"; `brief`: "Umsch.+T", where the full one has no room.
enum class KeyForm : unsigned char { full, brief };

// A key as the player reads it; "-" for none.
[[nodiscard]] std::string shown_key(const KeyChord& chord, Language language, KeyForm form = KeyForm::full);
// The first key the player has for an action ("quick_save", kKeyActions); empty when there is none.
[[nodiscard]] std::string key_of_action(std::string_view action, const KeyBindings& keys, Language language,
                                        KeyForm form = KeyForm::full);
// The text with the player's keys in it; an action without a key reads "(no key)".
[[nodiscard]] std::string with_keys(std::string_view text, const KeyBindings& keys, Language language,
                                    KeyForm form = KeyForm::full);
// The actions a text names, each once, in their order there.
[[nodiscard]] std::vector<std::string_view> actions_in(std::string_view text);

}  // namespace openmoo2
