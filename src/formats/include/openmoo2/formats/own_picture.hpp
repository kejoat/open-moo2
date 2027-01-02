// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A PNG of a mod in place of a still picture of the player's data (#2945, docs/design/mods.md section 5, Remake only).
// It is made into an entry of the same kind: same size, flags and palette part, other dots. So whoever draws the
// picture draws it by the same rules. No files here: whoever asks gives the entry and its palettes.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/font.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/formats/picture.hpp"
#include "openmoo2/formats/png.hpp"

namespace openmoo2::formats {

// A still picture of the data, with everything that another one in its place must fit.
struct PictureSlot {
    std::vector<std::uint8_t> entry{};
    Picture picture{};
    // The palettes it is shown with, at least one, each with its own palette part in it. The first one gives the
    // colours an author sees.
    std::vector<Vga6Palette> ways{};
    std::array<bool, 256> without_colour{};             // numbers that have none on some screen
    std::array<BlendColour, kFontBlendCount> blends{};  // of the translucent numbers
};

// Why there is no such picture, or why a file cannot take its place.
struct PictureProblem {
    std::string en{}, de{};
    bool held = false;   // the player's data could not be read just now
    bool later = false;  // no mistake of the author: a later version may use it
    // The player's copy has this picture in another size or other colours, or not at all: the file may be right for
    // another copy.
    bool other_copy = false;
};

// The picture `entry` of `archive` ("BUFFER0.LBX") in the player's data.
using FindPicture = std::function<Expected<std::shared_ptr<const PictureSlot>, PictureProblem>(std::string_view archive,
                                                                                               std::size_t entry)>;

// The numbers of the palette that a dot of another picture may have, those of the picture itself first: every number
// that has the same colour on all screens with this picture. Without the translucent ones.
[[nodiscard]] std::vector<std::uint8_t> free_numbers(const PictureSlot& slot);

// The picture as an author gets it: clear where nothing is drawn, a translucent dot half clear.
[[nodiscard]] Expected<RgbaImage, std::string> picture_for_author(const PictureSlot& slot);

// Why a file of this size does not fit; nothing = it does. Asked before the file is unpacked.
[[nodiscard]] std::optional<PictureProblem> size_problem(const PictureSlot& slot, PngSize size);

// The entry with the dots of `image` in it. Each dot has one of the free colours, or is clear, or is exactly as a
// translucent one of the author's picture; where the colour is that of the data's dot, its number stays.
[[nodiscard]] Expected<std::vector<std::uint8_t>, PictureProblem> own_entry(const PictureSlot& slot,
                                                                            const RgbaImage& image);

}  // namespace openmoo2::formats
