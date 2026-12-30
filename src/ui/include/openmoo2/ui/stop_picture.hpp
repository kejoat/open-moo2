// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A TRIAL for the owner (#2499, Q155): stop shows the clear still picture of a technology in place of the held turning
// one, as large and at the same place, and the two change into each other within a quarter of a second. It is off
// unless the setting encyclopedia_stop_still is on. After his choice either this file goes, with the setting and what
// EncyclopediaScreen calls `trial`, or the setting does.
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "openmoo2/formats/picture.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/turning_picture.hpp"

namespace openmoo2::ui {

class StopPicture {
public:
    static constexpr int kFadeTicks = 15;  // of the screen clock: a quarter of a second

    // A picture in the size it is shown in, with its colours.
    struct Shown {
        PixelImage image{};
        formats::PalettePart palette{};
    };

    // `still`: the picture with its colours; `factor`: how many times its size the turning one is shown.
    StopPicture(std::shared_ptr<const TurningPicture> turning, const PixelImage& still,
                const formats::PalettePart& colours, std::int32_t factor);

    // The frame nearest to the view of the still picture, and whether it shows nearly the same: then the turning one
    // runs on to it before they change.
    [[nodiscard]] std::size_t nearest() const noexcept { return nearest_; }
    [[nodiscard]] bool similar() const noexcept { return similar_; }
    [[nodiscard]] std::int32_t factor() const noexcept { return factor_; }
    [[nodiscard]] const TurningPicture* turning() const noexcept { return turning_.get(); }

    [[nodiscard]] const Shown& still() const noexcept { return still_; }
    // The room behind the picture (#2632): how bright each of its dots is, in rows of `width`, with the colour of each
    // step, and where the picture lies in it. Without one the ground is black.
    struct Behind {
        std::span<const std::uint8_t> light{};
        std::int32_t width = 0;
        render::Point at{};
        std::array<formats::Vga6, 4> colours{};
    };
    // On the way from a frame to the still picture: `part` of kFadeTicks. Where only one of them has something it comes
    // out of what is behind it, or goes into it; a dot that looks like that is clear. Made once for the same values.
    [[nodiscard]] const Shown& fade(std::size_t frame, int part, const Behind& behind);
    [[nodiscard]] const Shown& fade(std::size_t frame, int part) { return fade(frame, part, Behind{}); }

private:
    void lay(const PixelImage& still, const formats::PalettePart& colours);  // in the size and place of the frame
    void join_colours();                                                     // both palettes in one

    std::shared_ptr<const TurningPicture> turning_;
    std::int32_t factor_;
    std::size_t nearest_ = 0;
    bool similar_ = false;
    Shown still_{};
    Shown fade_{};
    std::size_t faded_frame_ = 0;
    int faded_part_ = -1;
    render::Point faded_at_{};  // in a room of so many dots
    std::size_t faded_room_ = 0;
    std::vector<std::size_t>
        of_turning_{};  // a colour of the turning one, of the still one: its place in fade_.palette
    std::vector<std::size_t> of_still_{};
};

}  // namespace openmoo2::ui
