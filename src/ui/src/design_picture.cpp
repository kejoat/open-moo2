// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/design_picture.hpp"

#include <algorithm>
#include <array>
#include <span>
#include <string_view>
#include <utility>

#include "book_look.hpp"
#include "book_room.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/palette.hpp"
#include "openmoo2/ui/colour_finder.hpp"
#include "openmoo2/ui/design_boxes.hpp"
#include "openmoo2/ui/design_frame.hpp"
#include "picture_fit.hpp"

namespace openmoo2::ui {
namespace {

using formats::Vga6;

// The lines of the room, from a faint edge to the middle.
constexpr std::array<Vga6, 3> kRoomColours{book_look::kRoomFaint, book_look::kRoomSoft, book_look::kRoomLine};

// Gives every wanted colour a place in the palette that no dot of the surface has now; without one left the nearest
// colour serves. Colour 0 stays black.
std::vector<std::uint8_t> place_colours(Surface& surface, std::span<const Vga6> wanted) {
    std::array<bool, formats::Palette::kColors> used{};
    used[0] = true;
    for (const std::uint8_t dot : std::as_const(surface).pixels().pixels()) {
        used[dot] = true;
    }
    std::vector<std::uint8_t> out;
    std::vector<std::size_t> without;
    std::size_t at = used.size();
    for (const Vga6& colour : wanted) {
        do {
            --at;
        } while (at > 0 && used[at]);
        if (at == 0) {
            at = 1;  // none left: the next step ends here again
            without.push_back(out.size());
            out.push_back(0);
            continue;
        }
        surface.apply({.start = static_cast<std::uint16_t>(at), .colours = {colour}});
        out.push_back(static_cast<std::uint8_t>(at));
    }
    if (!without.empty()) {
        const ColourFinder finder(surface.palette());
        for (const std::size_t k : without) {
            out[k] = finder.closest(wanted[k]);
        }
    }
    return out;
}

}  // namespace

std::optional<DesignPicture> load_design_picture(Assets& assets, int tech) {
    constexpr std::string_view kStill = "APP_PICS.LBX";
    DesignPicture out;
    if (auto turning = load_turning_picture(assets, tech); turning && (*turning)->turns) {
        out.turning = std::move(*turning);
    }
    const auto header = assets.picture(kStill, static_cast<std::size_t>(tech));
    const auto sprite = assets.sprite(kStill, static_cast<std::size_t>(tech));
    if (header && sprite && (*header)->palette) {
        out.still = to_pixels(**sprite);
        out.still_colours = *(*header)->palette;
    }
    if (!out.turning && out.still.empty()) {
        OPENMOO2_LOG_DEBUG("ui", "ship design: no picture of technology {}", tech);
        return std::nullopt;
    }
    return out;
}

render::Rect design_picture_place(render::Size canvas, const render::Rect& box, const render::Rect& list) noexcept {
    constexpr std::int32_t kGap = 6;      // to the box and to the edge of the picture
    constexpr std::int32_t kLeast = 144;  // smaller it shows too little
    constexpr std::int32_t kMost = 240;
    constexpr std::int32_t kOver = 168;  // over the list: a little higher than its ten lines
    constexpr std::int32_t kScroll = 4;  // and so far left of the scroll bar
    const std::int32_t right = box.x + box.w;
    if (const std::int32_t room = canvas.w - right - 2 * kGap; room >= kLeast) {
        const std::int32_t side = std::min(room, kMost);
        return {right + (canvas.w - right - side) / 2, (canvas.h - side) / 2, side, side};
    }
    const std::int32_t y = list.y + (list.h - kOver) / 2;
    return {list.x + list.w - kScroll - kOver, std::clamp(y, kGap, canvas.h - kGap - kOver), kOver, kOver};
}

DesignPictureWindow::DesignPictureWindow(DesignPicture picture, int tech, const render::Rect& place)
    : picture_(std::move(picture)), tech_(tech) {
    if (picture_.turning &&
        !picture_.still.empty()) {  // it begins with the view of the still picture, as the book does
        step_ = nearest_frame(*picture_.turning, picture_.still, picture_.still_colours);
    }
    fit_ = std::make_shared<PictureFit>(picture_.turning ? picture_.turning->palette : picture_.still_colours);
    move(place);
}

void DesignPictureWindow::move(const render::Rect& place) {
    place_ = place;
    const render::Rect room = design_window_inside(place.w);
    lines_ = room_lines({room.w, room.h});
    frame_ = {};
    fitted_.assign(picture_.turning ? picture_.turning->frames.size() : 1, {});
    if (!picture_.turning) {
        picture_.still = cropped(picture_.still, visible_part(picture_.still));
    }
    const PixelImage& first = picture_.turning ? picture_.turning->frames.front() : picture_.still;
    size_ = fitted(first.size, largest_in_room({room.w, room.h}));
}

void DesignPictureWindow::tick(bool moves) noexcept {
    if (moves && picture_.turning && pace_.tick()) {
        step_ = (step_ + 1) % picture_.turning->round();
    }
}

std::size_t DesignPictureWindow::frame() const noexcept {
    return picture_.turning ? picture_.turning->frame_at(step_) : 0;
}

const PixelImage& DesignPictureWindow::shown() {
    PixelImage& out = fitted_.at(frame());
    if (out.empty()) {
        out = fit_->resized(picture_.turning ? picture_.turning->frames.at(frame()) : picture_.still, size_);
    }
    return out;
}

void DesignPictureWindow::draw(Surface& surface, const DesignBoxArt& art) {
    if (frame_.empty() && art.weapon_top && art.weapon_mid && art.weapon_bottom) {
        frame_ = make_design_window(*art.weapon_top, *art.weapon_mid, *art.weapon_bottom, place_.w);
    }
    render::Framebuffer8& dots = surface.pixels();
    for (std::int32_t y = 0; y < frame_.size.h; ++y) {
        for (std::int32_t x = 0; x < frame_.size.w; ++x) {
            if (const std::int16_t v = frame_.at(x, y); v != PixelImage::kClear) {
                dots.put({place_.x + x, place_.y + y}, static_cast<std::uint8_t>(v));
            }
        }
    }
    const formats::PalettePart& own = picture_.turning ? picture_.turning->palette : picture_.still_colours;
    std::vector<Vga6> wanted(kRoomColours.begin(), kRoomColours.end());
    wanted.insert(wanted.end(), own.colours.begin(), own.colours.end());
    const std::vector<std::uint8_t> colours = place_colours(surface, wanted);

    const render::Rect inside = design_window_inside(place_.w);
    const render::Point corner{place_.x + inside.x, place_.y + inside.y};
    for (std::int32_t y = 0; y < inside.h; ++y) {
        for (std::int32_t x = 0; x < inside.w; ++x) {
            const std::uint8_t light = lines_.at(static_cast<std::size_t>(y * inside.w + x));
            if (light > 0) {
                dots.put({corner.x + x, corner.y + y}, colours.at(light - 1U));
            }
        }
    }
    const PixelImage& thing = shown();
    const render::Point at{corner.x + (inside.w - thing.size.w) / 2, corner.y + (inside.h - thing.size.h) / 2};
    for (std::int32_t y = 0; y < thing.size.h; ++y) {
        for (std::int32_t x = 0; x < thing.size.w; ++x) {
            const std::int32_t own_colour = thing.at(x, y) - own.start;
            if (thing.at(x, y) != PixelImage::kClear && own_colour >= 0 &&
                own_colour < static_cast<std::int32_t>(own.colours.size())) {
                dots.put({at.x + x, at.y + y}, colours.at(kRoomColours.size() + static_cast<std::size_t>(own_colour)));
            }
        }
    }
}

}  // namespace openmoo2::ui
