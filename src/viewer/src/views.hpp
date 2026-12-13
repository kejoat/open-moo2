#pragma once
// Built-in entry views of the viewer (pictures, palettes, fonts, hex dump); internal to the viewer module.
#include <vector>

#include "openmoo2/viewer/model.hpp"

namespace openmoo2::viewer {

// In the order they are asked: picture, palette, font; the hex dump accepts everything.
[[nodiscard]] std::vector<EntryViewProvider> builtin_providers();
[[nodiscard]] EntryViewProvider hex_provider();

// Draws a text line with the UI colours helper functions shared by the views and the model.
void fill_canvas(ViewCanvas& t, std::uint8_t index);

}  // namespace openmoo2::viewer
