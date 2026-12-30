// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A council hall painted from a picture of the player's own (#904, docs/design/own-pictures.md; Remake only): the
// picture in true colours as large as the window, the voters' heads in its windows, the candidates before it. The texts
// and menus stay the screen's: draw() leaves the rest of the 640x480 picture open. Without such a picture nothing of
// this runs.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/formats/palette.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/picture_windows.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// The pictures the player has of one scene, one for each shape. Only their sizes and windows (a hall's alone) are known
// until one is needed.
struct OwnHalls {
    struct Hall {
        std::string name{};  // for the log
        render::Size size{};
        std::vector<render::PictureWindow> windows{};  // in the order of the seats
        std::int32_t apart = 0;                        // how much further apart the candidates stand
    };
    std::vector<Hall> halls{};
    // Reads the picture of a hall; null = it cannot be used (the reader has logged why).
    std::function<std::shared_ptr<const formats::RgbImage>(std::size_t)> open{};
};

// A window may be this much wider than a picture (percent): the picture then loses a little above and below.
inline constexpr std::int32_t kHallWider = 5;
// Fewer windows that are seen in the player's window: the picture is not used.
inline constexpr std::size_t kFewestHallSeats = render::kFewestHallSeats;

// The picture for a window of this shape: the narrowest one that covers it, else the widest. None without pictures.
// `not_these` = pictures that turned out to be of no use when read: the next best one is chosen.
[[nodiscard]] std::optional<std::size_t> choose_hall(const OwnHalls& halls, render::Size window,
                                                     std::span<const std::size_t> not_these = {});

// Where the pixel (0, 0) of a hall's picture lies on the painted area, and how large its pixels are there.
struct HallPlace {
    double left = 0;
    double top = 0;
    double scale = 1;
    friend bool operator==(const HallPlace&, const HallPlace&) = default;
};
// Covers the area with the picture's own proportions, cut evenly. An area much wider than the picture keeps its whole
// height; the sides are then left (HallPainter fills them with its mirror image, which gets dark).
[[nodiscard]] HallPlace place_hall(render::Size picture, render::Size area);

// What an area wider than the picture shows at its sides: the picture's mirror image, which gets dark, or black, into
// which the picture's own edge fades (the audience, whose slanted pillars would stand there as a V, #2618).
enum class OwnSides : std::uint8_t { mirrored, fading };

// Paints the picture alone, and its sides where the area is wider.
void paint_own_picture(const formats::RgbImage& picture, const HallPlace& place, const SceneFrame& frame,
                       render::Rgba32Image& out, OwnSides sides = OwnSides::mirrored);

// The windows that are seen there, in the order of the seats. The edge of the area may cut off a little: a window
// counts while at least four fifths of it are seen (the outermost ones of a 16:9 picture on a 16:10 screen).
[[nodiscard]] std::vector<render::PictureWindow> seen_windows(const std::vector<render::PictureWindow>& windows,
                                                              const HallPlace& place, render::Size area);

// What stands in the hall at one moment.
struct HallShow {
    struct Head {
        const render::Sprite* picture = nullptr;
        std::size_t seat = 0;
        friend bool operator==(const Head&, const Head&) = default;
    };
    struct Figure {
        const render::Sprite* picture = nullptr;
        render::Point at{};      // its place on the original's screen, over the old hall
        std::int32_t moved = 0;  // columns it stands further right here
        friend bool operator==(const Figure&, const Figure&) = default;
    };
    std::vector<Head> heads{};
    std::vector<Figure> figures{};
    friend bool operator==(const HallShow&, const HallShow&) = default;
};

// Paints one hall for one window. The sprites it is given must live as long as it.
class HallPainter {
public:
    // `old_hall` = the original's empty hall, over which its figures are painted; `colours` = its colours.
    HallPainter(std::shared_ptr<const formats::RgbImage> picture, std::vector<render::PictureWindow> seats,
                const HallPlace& place, const SceneFrame& frame, const render::Framebuffer8& old_hall,
                const formats::Palette& colours);

    [[nodiscard]] std::size_t seats() const noexcept { return seats_.size(); }
    // True when the seat's window is in the left half: its head looks to the right.
    [[nodiscard]] bool left_side(std::size_t seat) const noexcept;
    // The painted area; it is painted again only when something else stands in it.
    const render::Rgba32Image& paint(const HallShow& show);
    // Another number for every other picture.
    [[nodiscard]] std::uint64_t number() const noexcept { return number_; }

private:
    // A head or figure as large as the window shows it, and where it stands.
    struct Layer {
        render::Rgba32Image picture{};
        render::Point at{};
    };
    [[nodiscard]] Layer make_head(const render::Sprite& head, const render::PictureWindow& window) const;
    [[nodiscard]] Layer make_figure(const HallShow::Figure& figure) const;
    void put(const render::Sprite* sprite, std::int32_t place, const std::function<Layer()>& make);

    std::vector<render::PictureWindow> seats_;  // on the area
    SceneFrame frame_;
    render::Framebuffer8 old_hall_;
    formats::Palette colours_;
    render::Rgba32Image backdrop_;
    render::Rgba32Image picture_;
    std::optional<HallShow> shown_{};
    std::uint64_t number_ = 0;
    // The layers made so far, by sprite and place (a seat, or -1 for a figure).
    std::map<std::pair<const render::Sprite*, std::int32_t>, Layer> layers_{};
    std::size_t layer_bytes_ = 0;
};

}  // namespace openmoo2::ui
