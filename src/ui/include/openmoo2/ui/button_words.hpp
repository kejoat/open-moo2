// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Another word on a button of the original (#1053, Remake): RUN on the map's button for the end of a turn, FILL on the
// build screen's button for the designs, DEFAULT on CLEAR of the ship design screen (#2991). The word is put together
// at run time from letters of the player's own picture of that button, so it looks like the painted ones and no picture
// of the game is in this repository.
#include <memory>
#include <span>

#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"

namespace openmoo2::ui {

// A piece of a letter: where it stands on the picture, and where it goes.
struct LetterPiece {
    render::Rect from{};
    render::Point to{};
    bool second = false;  // it comes from the second picture
};
// A new word: the place of the old one on the picture, and the pieces of the new one.
struct ButtonWord {
    render::Rect letters{};
    std::span<const LetterPiece> pieces{};
    render::Point corner{};   // where the button begins on a picture that shows more than it
    bool from_above = false;  // the old word tints the row below it: the metal comes from the row above alone
    render::Rect second{};    // a word with more letters: the place of the word on another button, which lends some
    render::Rect room{};      // where the new word stands when it is longer than the old one
};

// Which button and word.
enum class ButtonWordKind : unsigned char {
    map_run,              // the map's button, 65 x 26
    map_run_held,         // the same, held down
    build_fill,           // the button for the designs on the build screen, 61 x 19
    build_fill_held,      // the same, held down
    design_default,       // CLEAR of the ship design screen, 68 x 23, with letters of BUILD
    design_default_held,  // the same, held down
};
[[nodiscard]] ButtonWord button_word(ButtonWordKind kind) noexcept;

// The button with another word. `over`: a picture drawn over it first (a pressed button may leave parts of the normal
// one open); null = none. `palette`: the colours it is shown with; the metal under the old word then goes evenly from
// the row above to the row below (#2431), without it both rows are repeated. Null when the picture is not there or too
// small for the word.
[[nodiscard]] std::shared_ptr<const render::Sprite> respelled(const std::shared_ptr<const render::Sprite>& button,
                                                              const std::shared_ptr<const render::Sprite>& over,
                                                              const ButtonWord& word,
                                                              const formats::Vga6Palette* palette = nullptr);
// The same for a part of a picture, with letters of a part of a second one. Null when one of them is too small.
struct ButtonPart {
    const render::Sprite* picture = nullptr;
    render::Rect part{};
};
[[nodiscard]] std::shared_ptr<const render::Sprite> respelled_part(const ButtonPart& button, const ButtonPart& second,
                                                                   const ButtonWord& word);

}  // namespace openmoo2::ui
