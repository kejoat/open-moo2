// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The keys of the campaign editor for the list behind F1 (#2446; Remake only): the keys of the map do nothing there, so
// every page of the editor has a list of its own.
#include <cstddef>
#include <cstdint>
#include <span>

#include "openmoo2/ui/comfort_keys.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

enum class EditorKeys : std::uint8_t {
    guide,    // the five pages
    console,  // everything at once
    chart,    // the story as a picture
    rules,    // goals and events
    check,    // mistakes and gaps
    texts,    // all texts in two languages
};
inline constexpr std::size_t kEditorKeyLists = 6;
[[nodiscard]] std::span<const KeyHelp> editor_key_help(EditorKeys page) noexcept;
// The list of the page that is open; empty = the screen is none of the editor.
[[nodiscard]] std::span<const KeyHelp> editor_keys_of(const Screen& screen) noexcept;

}  // namespace openmoo2::ui
