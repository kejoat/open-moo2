// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The window of the ship design screen with the turning picture of a weapon or special system (#2990, Remake): the
// picture before the room of the encyclopedia, in a frame like that of the boxes, and nothing else.
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "openmoo2/formats/picture.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/turning_picture.hpp"

namespace openmoo2::ui {

struct DesignBoxArt;
class PictureFit;

// What the window shows of a technology: the turning picture, and the still one, which says where the turn begins and
// stands there alone when nothing turns.
struct DesignPicture {
    std::shared_ptr<const TurningPicture> turning{};
    PixelImage still{};
    formats::PalettePart still_colours{};
};
// The pictures of technology `tech`; nothing when the data has none for it.
[[nodiscard]] std::optional<DesignPicture> load_design_picture(Assets& assets, int tech);

// Where the window stands on a canvas: in the room right of the box when that is wide enough, else over the right part
// of its list. `box`: the whole box, `list`: its lines, both on the canvas.
[[nodiscard]] render::Rect design_picture_place(render::Size canvas, const render::Rect& box,
                                                const render::Rect& list) noexcept;

// The open window.
class DesignPictureWindow {
public:
    DesignPictureWindow(DesignPicture picture, int tech, const render::Rect& place);
    [[nodiscard]] int tech() const noexcept { return tech_; }
    [[nodiscard]] const render::Rect& place() const noexcept { return place_; }
    void move(const render::Rect& place);
    // A step of the screen clock; the picture is held where it is while `moves` is false.
    void tick(bool moves) noexcept;
    [[nodiscard]] std::size_t frame() const noexcept;
    // Draws last: the colours of the picture take places of the palette that nothing else on the surface uses.
    void draw(Surface& surface, const DesignBoxArt& art);

private:
    [[nodiscard]] const PixelImage& shown();

    DesignPicture picture_;
    int tech_;
    render::Rect place_;
    std::shared_ptr<PictureFit> fit_;
    render::Size size_{};                // of the thing in the window
    std::vector<PixelImage> fitted_{};   // the frames in that size, each made when it is first shown
    std::vector<std::uint8_t> lines_{};  // of the room
    PixelImage frame_{};
    std::size_t step_ = 0;
    TurningPace pace_{};
};

}  // namespace openmoo2::ui
