// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The player's own keys at work (#299): a pressed key is turned into the key the program knows the action by, before
// any screen or comfort sees it. So no screen needs to know about the choice.
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/core/key_bindings.hpp"
#include "openmoo2/core/key_texts.hpp"
#include "openmoo2/ui/input.hpp"

namespace openmoo2::ui {

// The screen of the keys themselves; no key is translated or taken there.
inline constexpr std::string_view kKeyPageName = "key-page";
// The campaign editor has keys with Ctrl of its own (undo, redo, zoom); no window of the original has any.
inline constexpr std::string_view kEditorName = "campaign-editor";

// Whether a key of the scope works on the named screen.
[[nodiscard]] bool in_key_scope(KeyScope scope, std::string_view screen) noexcept;
// The key of a press; none for keys that cannot be chosen.
[[nodiscard]] KeyChord chord_of(const InputEvent& event) noexcept;
// Whether the key is one of a window that an own key closes (notes, message log, build lists, replay): it keeps its
// meaning there and goes before the player's key for closing (#2560). A new letter of such a window gets its place
// there.
[[nodiscard]] bool letter_of_window(std::string_view screen, const KeyChord& key) noexcept;
// The event the program is to see: the same, one with the action's own key, or nothing when the pressed key was moved
// away from its action. A letter, digit or sign with Ctrl or Alt held becomes a key without a name.
[[nodiscard]] std::optional<InputEvent> apply_key_bindings(std::string_view screen, const InputEvent& event,
                                                           const KeyBindings& bindings);
// A press that writes "<" or ">" as that key: on the screens that know it, and with `original` (Classic) everywhere.
// Elsewhere the Remake keeps the key itself, so that a comma with Shift is still a comma.
[[nodiscard]] InputEvent with_sign(std::string_view screen, InputEvent event, bool original) noexcept;
// The other actions that use the key in (action, slot) on some screen where this one works.
[[nodiscard]] std::vector<std::size_t> key_conflicts(const KeyBindings& bindings, std::size_t action, std::size_t slot);
// The screens where the key in (action, slot) works and hides a letter of the screen itself (#1298), in words.
[[nodiscard]] std::vector<std::string_view> hidden_letters(const KeyBindings& bindings, std::size_t action,
                                                           std::size_t slot, Language language);
// The key column of a line of the list of keys (comfort_keys' KeyHelp) with the player's own keys in it.
// `action_id` is the line's KeyHelp::action.
[[nodiscard]] std::string bound_help_keys(std::string_view keys, const KeyBindings& bindings, Language language,
                                          std::string_view action_id = {});

}  // namespace openmoo2::ui
