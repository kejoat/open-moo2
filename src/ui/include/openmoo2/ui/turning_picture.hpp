// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The turning picture of a technology (#2471): the one of the scene after a finished research field
// (docs/re/breakthrough-scene.md), cut to its size and in the colours a picture of the encyclopedia may use.
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/picture.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/native_look.hpp"

namespace openmoo2::ui {

struct TurningPicture {
    std::vector<PixelImage> frames{};  // as the data has them, all of one size, so that nothing jumps while it turns
    formats::PalettePart palette{};    // from colour kTurningColours on
    bool turns = true;                 // false: without the disturbance nothing moves in it
    bool whole = false;                // the frames are a whole turn: the first one follows the last one

    std::size_t disturbed = 0;  // so many frames at the beginning have the hologram's stripes and noise

    // A frame as a window shows it: a disturbed one is calmed (#2811, #3051). That takes some milliseconds, so ask for
    // it when the frame is first needed and keep what you make of it.
    [[nodiscard]] PixelImage shown(std::size_t frame) const;
    // One round goes once round, or through the frames and back, so that every step leads to a neighbour.
    [[nodiscard]] std::size_t round() const noexcept {
        return whole && !frames.empty() ? frames.size() : frames.size() < 2 ? 1 : 2 * frames.size() - 2;
    }
    [[nodiscard]] std::size_t frame_at(std::size_t step) const noexcept {
        const std::size_t at = step % round();
        return at < frames.size() ? at : round() - at;
    }
};
// The original's round is a whole turn of 30 frames, 12 degrees each. The first 9 are disturbed like a hologram, with
// stripes, noise and jumps of brightness. The encyclopedia takes that out of them (#2811, S190); the scene keeps it.
inline constexpr std::size_t kDisturbedFrames = 9;
inline constexpr std::uint16_t kTurningColours = 192;  // here the still pictures have theirs, too

// The picture of technology `app`; nothing of its archive stays in memory. The error names the archive.
[[nodiscard]] Expected<std::shared_ptr<const TurningPicture>, std::string> load_turning_picture(Assets& assets,
                                                                                                int app);
// Makes the pictures out of the frames of an archive: cuts them to what is seen in any of them and moves their colours.
// More frames than the disturbed ones are a whole turn. Five pictures also use colours outside their own part; `scene`
// has these as the original's scene shows them.
[[nodiscard]] Expected<std::shared_ptr<const TurningPicture>, std::string> make_turning_picture(
    std::span<const std::shared_ptr<const render::Sprite>> frames, const formats::PalettePart& palette,
    const formats::PalettePart& scene = {});

// The frame that shows its thing most nearly from the side from which the still picture of the same technology shows it
// (#2499). The two have other sizes, so their shapes are compared in one size; `colours`: those of the still one.
[[nodiscard]] std::size_t nearest_frame(const TurningPicture& turning, const PixelImage& still,
                                        const formats::PalettePart& colours);

// The pace in the encyclopedia: 12 pictures a second from a screen clock of 60, so a whole turn takes 2.5 seconds
// (#2811). The scene goes through its 18.2 a second.
class TurningPace {
public:
    static constexpr int kTicks = 5;
    bool tick() noexcept {  // true when the next picture is due
        time_ = (time_ + 1) % kTicks;
        return time_ == 0;
    }

private:
    int time_ = 0;
};

}  // namespace openmoo2::ui
