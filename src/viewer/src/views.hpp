// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Built-in entry views of the viewer (pictures, palettes, fonts, hex dump); internal to the viewer module.
#include <string>
#include <vector>

#include "openmoo2/viewer/model.hpp"

namespace openmoo2::viewer {

// In the order they are asked: picture, palette, font; the hex dump accepts everything.
[[nodiscard]] std::vector<EntryViewProvider> builtin_providers();
[[nodiscard]] EntryViewProvider hex_provider();
[[nodiscard]] EntryViewProvider text_provider();        // text_view.cpp
[[nodiscard]] EntryViewProvider sound_list_provider();  // sound_view.cpp
[[nodiscard]] EntryViewProvider sound_provider();       // sound_view.cpp

// Draws a text line with the UI colours helper functions shared by the views and the model.
void fill_canvas(ViewCanvas& t, std::uint8_t index);

}  // namespace openmoo2::viewer
