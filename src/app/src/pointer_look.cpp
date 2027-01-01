// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "pointer_look.hpp"

#include <algorithm>
#include <memory>
#include <utility>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/save/save.hpp"

namespace openmoo2::app {
namespace {

constexpr auto kNormal = static_cast<std::size_t>(ui::PointerShape::normal);
constexpr auto kWaiting = static_cast<std::size_t>(ui::PointerShape::waiting);

}  // namespace

std::optional<std::size_t> played_race(const Session& session) {
    constexpr std::size_t kRaceByte = 0x25;  // of a player's record: the race of its picture
    if (!session.in_game || !session.save) {
        return std::nullopt;
    }
    // Of several people the one the open window is for; `viewer` is who ended the turn last.
    const std::size_t who = human_at_computer(session).value_or(session.viewer);
    if (who >= session.save->players.size()) {
        return std::nullopt;
    }
    const auto& raw = session.save->players[who].raw;
    return raw.size() > kRaceByte ? std::optional<std::size_t>{raw[kRaceByte]} : std::nullopt;
}

void PointerLook::press(ui::MouseButton button) noexcept {
    // The finger presses with both buttons; everything else is an order of the left one.
    if (shown_ && shape_ &&
        (button == ui::MouseButton::left || (button == ui::MouseButton::right && *shape_ == kNormal))) {
        pressed_ = shape_;
    }
}

std::optional<PointerLook::News> PointerLook::follow(const Wanted& wanted, Ms now) {
    // The one place that says how large a pointer is, of whatever kind.
    const auto sized = [&wanted](render::PointerFilmPtr film) {
        const std::int32_t side =
            film ? render::pointer_side(film->dots, wanted.rows, wanted.rows_shown, wanted.percent) : 0;
        return Part{std::move(film), side};
    };
    const std::optional<ui::PointerUse> use = ui::pointer_use(wanted.number, wanted.battle);
    std::optional<std::size_t> shape;
    Part then;
    if (use && wanted.looks->shapes[use->shape].idle) {
        const ui::PointerLooks& looks = wanted.looks->shapes[use->shape];
        shape = use->shape;
        then = sized(!wanted.moves ? still(looks.idle) : use->over_ship && looks.over ? looks.over : looks.idle);
    } else {
        then = sized(original(wanted));
        // The questions are words: never smaller than the game's other small letters, a dot of the picture for each
        // dot.
        if (!use && then.film && !then.film->pictures.empty()) {
            then.side = std::max(then.side, render::pointer_side(then.film->pictures.front().size.w, wanted.rows,
                                                                 wanted.rows_shown, 100));
        }
    }
    // The film of a click goes on to its end when the same kind stays, or the wait begins that the click has asked for:
    // the pointer of a battle is the clock from the next picture on. Every other kind says something new at once.
    if (once_.film && now - since_ >= once_.film->length()) {
        since_ += once_.film->length();
        once_ = {};
        clicked_.reset();
    }
    const auto goes_on = [&](const std::optional<std::size_t>& from) {
        return from && shape && (*shape == *from || *shape == kWaiting);
    };
    Part once = wanted.moves && goes_on(clicked_) ? sized(once_.film) : Part{};
    bool begins = false;
    if (const auto pressed = std::exchange(pressed_, std::nullopt); goes_on(pressed) && wanted.moves) {
        if (const auto& film = wanted.looks->shapes[*pressed].click) {
            once = sized(film);
            clicked_ = pressed;
            begins = true;
        }
    }
    if (!once.film) {
        clicked_.reset();
    }
    if (shown_ && !begins && once == once_ && then == then_) {
        return std::nullopt;
    }
    // A film goes on where it is when only its size has changed, or when what comes after it has.
    if (begins || (once.film ? once.film != once_.film : once_.film != nullptr || then.film != then_.film)) {
        since_ = now;
    }
    shown_ = true;
    shape_ = shape;
    once_ = std::move(once);
    then_ = std::move(then);
    return News{once_, then_, now - since_};
}

bool PointerLook::leave() noexcept {
    const bool was = std::exchange(shown_, false);
    once_ = {};
    then_ = {};
    shape_.reset();
    pressed_.reset();
    clicked_.reset();
    return was;
}

std::int32_t PointerLook::rows_below(std::int32_t rows, std::int32_t rows_shown) const noexcept {
    if (!shown_ || !then_.film || then_.film->pictures.empty()) {
        return 0;
    }
    const std::int32_t from = then_.film->pictures.front().size.w;
    const std::int32_t below = then_.side - render::pointer_hot_in_size(then_.film->hot, from, then_.side).y;
    const std::int64_t shown = std::max(rows_shown, 1);
    return static_cast<std::int32_t>((std::int64_t{below} * rows + shown - 1) / shown);
}

PointerLook::Seen PointerLook::seen(std::int32_t shown, std::int32_t of, Ms now) const {
    if (!shown_ || !then_.film || then_.film->pictures.empty()) {
        return {};
    }
    const render::PointerPicture shows = render::pointer_picture(once_.film.get(), *then_.film, now - since_);
    const std::int32_t in_window = shows.film == then_.film.get() ? then_.side : once_.side;
    const std::int32_t side = std::max(in_window * std::max(of, 1) / std::max(shown, 1), 1);
    const render::Rgba32Image& dots = shows.film->pictures[shows.at];
    return {render::pointer_in_size(dots, side), render::pointer_hot_in_size(shows.film->hot, dots.size.w, side)};
}

void PointerLook::lay_over(render::Rgba32Image& picture, render::Point at, std::int32_t shown, std::int32_t of,
                           Ms now) const {
    const Seen pointer = seen(shown, of, now);
    render::lay_pointer_over(picture, pointer.picture, {at.x - pointer.hot.x, at.y - pointer.hot.y});
}

render::PointerFilmPtr PointerLook::still(const render::PointerFilmPtr& film) {
    if (film->pictures.size() == 1) {
        return film;
    }
    if (still_of_ != film) {
        auto made = std::make_shared<render::PointerFilm>(
            render::PointerFilm{{film->pictures.front()}, film->each, film->hot, film->dots});
        still_of_ = film;
        still_ = std::move(made);
    }
    return still_;
}

render::PointerFilmPtr PointerLook::original(const Wanted& wanted) {
    if (wanted.surface == nullptr || wanted.surface->pointer_images() == nullptr) {
        return nullptr;
    }
    // A battle's clock changes its four pictures 18 times a second: they are one film, which the window plays.
    constexpr int kClock = 15, kClockPictures = 4;
    constexpr Ms kClockPicture{55};
    const bool clock = wanted.battle && wanted.number >= kClock && wanted.number < kClock + kClockPictures;
    Made of{wanted.surface->pointer_images(), wanted.surface->rgb_palette(), clock ? kClock : wanted.number, wanted.hot,
            clock};
    if (!(of == made_of_)) {
        made_ = ui::original_pointer_film(*of.images, of.palette, of.number, of.hot);
        if (clock && made_) {
            auto all = std::make_shared<render::PointerFilm>(*made_);
            all->each = kClockPicture;
            for (int number = kClock + 1; number < kClock + kClockPictures; ++number) {
                if (const auto next = ui::original_pointer_film(*of.images, of.palette, number, of.hot)) {
                    all->pictures.push_back(next->pictures.front());
                }
            }
            made_ = std::move(all);
        }
        made_of_ = std::move(of);
    }
    return made_ && !wanted.moves ? still(made_) : made_;
}

}  // namespace openmoo2::app
