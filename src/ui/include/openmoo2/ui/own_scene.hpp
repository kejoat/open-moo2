// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A painted scene of the original in a picture of the player's own (#1021, docs/design/own-pictures.md; Remake only):
// audience, news and the invaders' room. The middle of such a picture shows the same painting at the same place, its
// sides go on as the player likes. Over it lies only what moves in the original. The texts stay the screen's: draw()
// leaves the rest of the 640x480 picture open. Without such a picture nothing of this runs.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

#include "openmoo2/formats/palette.hpp"
#include "openmoo2/formats/picture.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/true_colour.hpp"
#include "openmoo2/ui/own_hall.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

// Pixels of the 640x480 picture: 1 = something moves there.
using MovingPixels = std::vector<std::uint8_t>;

// What the painter has to know of a painting of the original.
struct ScenePainting {
    render::Framebuffer8 still{kScreenSize};  // the painting at rest: what the player's picture shows in its middle
    formats::Palette colours{};
    MovingPixels moving{};  // whatever has another colour in some picture of the scene (add_moving)
    // How much of the painting is seen through what moves: 0 = nothing, 1 = it is only light on the painting. Rows from
    // `solid_from` on are never transparent.
    double shine = 0;
    std::int32_t solid_from = kScreenSize.h;
    std::array<std::uint8_t, 2> holes{};  // TrueScene::holes
    OwnSides sides = OwnSides::mirrored;  // beside the player's picture, in a window wider than it
};
// Notes in `moving` where a picture of the scene differs from the painting at rest so that it is seen.
void add_moving(MovingPixels& moving, const ScenePainting& painting, const render::Framebuffer8& other);
// The painting of an animation whose pictures are drawn over each other: `rest` = its picture at rest, `end` = one past
// its last; after that it goes on with `loop`.
[[nodiscard]] ScenePainting painting_of(const std::optional<formats::PalettePart>& palette,
                                        const std::vector<std::shared_ptr<const render::Sprite>>& frames,
                                        std::size_t rest, std::size_t end, std::size_t loop);
// The darkest and the lightest colour from 1 to `end` - 1.
[[nodiscard]] std::array<std::uint8_t, 2> hole_colours(const formats::Palette& colours, std::size_t end = 256);

// Where a picture lies so that its middle covers the painting: as high as the painting, its middle column on the
// painting's.
[[nodiscard]] HallPlace place_scene(render::Size picture, const SceneFrame& frame);

// Paints one scene for one window.
class ScenePainter {
public:
    ScenePainter(const formats::RgbImage& picture, const SceneFrame& frame, ScenePainting painting);

    // The scene with the original's picture `now`. `settled`: everything that ever moves is taken from the original,
    // so that no edge wanders while it moves; else only what is moved at this moment (a room that fills by and by).
    const render::Rgba32Image& paint(const render::Framebuffer8& now, bool settled);
    // Another number for every other picture, also of another painter.
    [[nodiscard]] std::uint64_t number() const noexcept { return number_; }

private:
    // Columns of the painted area (from place_.x on) in which something of a row is covered.
    struct Run {
        std::int32_t from = 0;
        std::int32_t to = 0;
    };
    void cover(const MovingPixels& moving);
    void widen(std::size_t row, const render::Framebuffer8& now);
    void lay(std::int32_t line);

    ScenePainting painting_;
    render::Rect place_{};     // of the 640x480 painting on the painted area
    render::Rgba32Image own_;  // the player's picture alone
    render::Rgba32Image picture_;
    render::Reaches columns_;  // of place_, in pixels of the painting
    render::Reaches lines_;
    std::vector<float> cover_;            // for each pixel of the painting: how much of it is the original's
    std::vector<std::vector<Run>> runs_;  // for each row of the painting
    // Each row of the painting, already as wide as place_: three colours to add, then the part of the player's picture
    // that stays. (0, 0, 0, 1) = nothing is covered.
    std::vector<float> wide_;
    std::vector<float> sums_;  // one row of the window, only the memory for it
    render::Framebuffer8 now_;
    MovingPixels moving_;  // what cover_ was made of
    std::uint64_t number_ = 0;
};

// The player's pictures of one painting, and the painter for the present window.
class OwnScene {
public:
    explicit OwnScene(std::string_view name) : name_(name) {}

    void set_pictures(std::shared_ptr<const OwnHalls> pictures) { pictures_ = std::move(pictures); }
    // Chooses the picture for the window; `about` is asked only when one is there. False = the original's painting.
    bool fit(const SceneFrame& frame, const std::function<ScenePainting()>& about);
    [[nodiscard]] bool shown() const noexcept { return painter_ != nullptr; }
    [[nodiscard]] TrueScene paint(const render::Framebuffer8& now, bool settled = true);
    void set_hole(std::uint8_t colour) noexcept { hole_ = colour; }
    [[nodiscard]] std::uint8_t hole() const noexcept { return hole_; }

private:
    std::string_view name_;  // for the log
    std::shared_ptr<const OwnHalls> pictures_{};
    std::optional<SceneFrame> frame_{};
    std::unique_ptr<ScenePainter> painter_{};
    std::array<std::uint8_t, 2> holes_{};
    std::uint8_t hole_ = 0;
};

}  // namespace openmoo2::ui
