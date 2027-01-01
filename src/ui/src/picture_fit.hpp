// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Pictures of the encyclopedia in the size their room asks for (#2810), and the disturbed frames of a turning picture
// made calm (#2811). Everything stays in the colours of the picture's own palette part.
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "openmoo2/formats/picture.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/turning_picture.hpp"

namespace openmoo2::ui {

// The part of a picture that shows something; an empty picture = nothing.
[[nodiscard]] render::Rect visible_part(const PixelImage& image);

// The largest size of a thing inside `most` with its own proportions, enlarged at most `kMostTimes`.
inline constexpr std::int32_t kMostTimes = 3;
[[nodiscard]] render::Size fitted(render::Size thing, render::Size most) noexcept;

// What a picture may cover of its room in the encyclopedia and on the ship design screen: it stands in it with a clear
// margin, a tower higher than a flat thing.
[[nodiscard]] constexpr render::Size largest_in_room(render::Size room) noexcept {
    return {room.w * 2 / 3, room.h * 3 / 4};
}

// Mixes the colours of one picture; it remembers what it has looked up, so use one for all frames of a picture.
class PictureFit {
public:
    explicit PictureFit(const formats::PalettePart& colours);

    // The picture in another size: every dot is the mean of what it covers.
    [[nodiscard]] PixelImage resized(const PixelImage& image, render::Size to);
    // The first `disturbed` frames without their stripes and noise: each dot is mixed with those round it inside the
    // thing, and light and colours go evenly from the last clear frame to the first one. The outline stays.
    void calm(std::vector<PixelImage>& frames, std::size_t disturbed);

private:
    struct Colour {
        double r = 0, g = 0, b = 0;
    };
    // Mean colour of a frame and how far its light spreads round it.
    struct Light {
        Colour mean{};
        double spread = 0;
    };
    [[nodiscard]] const formats::Vga6* colour_of(std::int16_t value) const noexcept;
    [[nodiscard]] std::int16_t nearest(const Colour& wanted);
    [[nodiscard]] Light light_of(const PixelImage& image) const;
    [[nodiscard]] PixelImage calmed(const PixelImage& image, const Light& wanted);

    formats::PalettePart colours_;
    std::vector<std::int16_t> known_;  // the nearest colour, by 5 bits of each part
};

// A turning picture with all its frames in another size.
[[nodiscard]] std::shared_ptr<const TurningPicture> resized(const TurningPicture& turning, render::Size to);

}  // namespace openmoo2::ui
