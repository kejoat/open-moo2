// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The still pictures of the player's data with the palettes they are shown with, for whoever puts another one in their
// place (#2945: the mods of the game and the tool for their authors). Reads only.
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/own_picture.hpp"

namespace openmoo2::content {

// The font archive of the data's language, else FONTS.LBX: it holds the base palettes, too.
[[nodiscard]] std::string font_archive_name(const DataFiles& files);

class PictureBook {
public:
    explicit PictureBook(DataFiles& files) : files_(&files) {}
    // Lets go of the archives that only it has opened.
    ~PictureBook();
    PictureBook(const PictureBook&) = delete;
    PictureBook& operator=(const PictureBook&) = delete;

    // The picture with its palettes, or why there is none a mod can replace now.
    [[nodiscard]] Expected<std::shared_ptr<const formats::PictureSlot>, formats::PictureProblem> find(
        std::string_view archive, std::size_t entry);

private:
    using Bytes = Expected<std::span<const std::uint8_t>, std::string>;
    [[nodiscard]] Bytes entry(const std::string& archive, std::size_t number);
    [[nodiscard]] const formats::PaletteEntry* base(std::size_t number);
    [[nodiscard]] const formats::PalettePart* part(std::string_view archive, std::size_t number);
    [[nodiscard]] bool add_ways(formats::PictureSlot& slot, std::string_view archive, std::size_t entry);

    DataFiles* files_;
    std::set<std::string> opened_{};
    std::map<std::size_t, std::optional<formats::PaletteEntry>> bases_{};
    std::map<std::pair<std::string, std::size_t>, std::optional<formats::PalettePart>> parts_{};
    std::optional<std::array<formats::BlendColour, formats::kFontBlendCount>> blends_{};
};

}  // namespace openmoo2::content
