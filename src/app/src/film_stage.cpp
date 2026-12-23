// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "film_stage.hpp"

#include <cstddef>

#include "openmoo2/core/log.hpp"
#include "openmoo2/render/film.hpp"

namespace openmoo2::app {

// Colours and enlarges the frame unless the last call has done it already.
FilmStage::Shown FilmStage::compose(const ui::FilmFrame& film, render::Size window) {
    const std::size_t count = film.size.w > 0 && film.size.h > 0
                                  ? static_cast<std::size_t>(film.size.w) * static_cast<std::size_t>(film.size.h)
                                  : 0;
    if (count == 0 || film.palette == nullptr || film.pixels.size() != count) {
        factor_ = 0;
        return {};
    }
    const render::Rect place = render::film_place(film.size, window);
    const std::int32_t factor = render::film_factor(film.size, place);
    const bool fresh = factor != factor_ || film.number != number_ || film.size != size_;
    if (fresh) {
        if (factor != factor_ || film.size != size_) {
            OPENMOO2_LOG_INFO("app", "film {}x{} at {},{} {}x{} in a window of {}x{}, enlarged {} times first",
                              film.size.w, film.size.h, place.x, place.y, place.w, place.h, window.w, window.h, factor);
        }
        render::to_rgba32(film.pixels, film.size, *film.palette, frame_);
        render::enlarge_smooth(frame_, factor, enlarged_);
        number_ = film.number;
        size_ = film.size;
        factor_ = factor;
    }
    return {.picture = &enlarged_, .place = place, .fresh = fresh};
}

}  // namespace openmoo2::app
