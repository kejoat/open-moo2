// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Playing without a mouse (Remake, docs/design/play-without-mouse.md): the places of a window a mark can stand on, the
// way from one to the next, and the mark itself. The screen stack moves it and presses; a window only names its places.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/input.hpp"

namespace openmoo2::ui {

class Surface;

// The colour of the mark: that of the window's own lettering, metal for windows of grey buttons.
enum class MarkLight : std::uint8_t { metal, green, orange };

// The ways the mark can go.
enum class MarkStep : std::uint8_t { left, right, up, down, next, previous };

// A part of a place that lights up where not all of it shall.
struct LitPart {
    std::size_t place = 0;  // its number in MarkFields::places
    render::Rect area{};
    // A picture in the area that keeps its colours, for its colour is what the player chooses: the ground round it
    // lights up instead, twice as strong (times `strong`).
    std::shared_ptr<const render::Sprite> keeps{};
    render::Point keeps_at{};
    double strong = 1;                 // times the light: more for a small thing on black ground (a star)
    bool only = false;                 // the other way round: the picture alone lights up (a planet before the sky)
    std::optional<MarkLight> light{};  // another light than the window's: grey metal in a green window
    bool plate = false;  // a painted plate: lit evenly, or with 'only' the mask gives each dot's strength (1..3)
};

// A group of places of a window (the map: GAME, the stars, the numbers, the bar, TURN). Tab goes from one to the next,
// the arrows stay inside. A controller will have its shoulder buttons for Tab.
struct MarkArea {
    std::size_t begin = 0;  // its first place; it ends where the next area begins
    std::size_t first = 0;  // where the mark appears in it, a number of MarkFields::places
    // What the arrows up and down click here, without moving the mark (ZOOM); none = they move it.
    std::optional<render::Rect> up{};
    std::optional<render::Rect> down{};
};

// Where the mark can stand on a screen now, in the coordinates of Screen::handle(). A press clicks the middle of the
// place, so only what a click may do belongs here.
struct MarkFields {
    std::vector<render::Rect> places{};  // in the order of Tab
    std::size_t first = 0;               // where the mark appears
    // What Page Up and Page Down click; none = the window gets these keys itself.
    std::optional<render::Rect> page_up{};
    std::optional<render::Rect> page_down{};
    MarkLight light = MarkLight::metal;
    // The window lights the pointed place itself, a dark word becomes a bright one: more light would swallow the word.
    bool own_light = false;
    // The arrows had a meaning here before there was a mark: the first one counts at once, too.
    bool at_once = false;
    // Page Up, Page Down, Home and End are ways of the mark that the window goes itself (Screen::jump_mark); in a
    // `list` they turn that.
    bool jumps = false;
    // What each place stands for, for windows whose lines move: the mark stays with its name when the list is sorted or
    // scrolled. Empty = the number of the place counts.
    std::vector<std::int64_t> names{};
    // A list that can be longer than its window: the lines in sight lie in `list`; Screen::scroll_list moves them.
    std::optional<render::Rect> list{};
    std::int32_t lines = 0;  // so many lines are in sight, a page
    bool anywhere = false;   // no places, a click wherever it is goes on: Enter, Space and Escape do that

    // The lines of the window's lists, each from edge to edge of its list: a marked place in one lights all of it.
    std::vector<render::Rect> lit_rows{};
    std::vector<LitPart> parts{};  // of the places that do not light up as a whole
    // A window that takes the arrows itself has no places: what its keys stand on now, which lights up in the same way.
    std::optional<render::Rect> chosen{};

    // The areas of a window that has some, in the order of Tab; its places need names. Empty = Tab goes through all.
    std::vector<MarkArea> areas{};
    void begin_area() { areas.push_back({.begin = places.size(), .first = places.size()}); }
    [[nodiscard]] std::size_t area_of(std::size_t place) const noexcept;
    // The places of one area alone, numbered from 0; the list and its lines stay.
    [[nodiscard]] MarkFields inside(std::size_t area) const;

    // Places a player presses several times in a row (an arrow that turns pages, a value that goes round): the only
    // ones where a second press counts at once. After every other press the stack lets the keys rest.
    std::vector<render::Rect> steps{};

    // A place of the list, and a button with its position as the name (names of entries are never negative).
    void add(const render::Rect& place, std::int64_t name);
    void add_button(const render::Rect& place);
    [[nodiscard]] static std::int64_t button_name(const render::Rect& place) noexcept {
        return -1 - (std::int64_t{place.y} * 65536 + place.x);
    }
    // A line of a list. Where its letters do not stand in the middle of the field that takes the click, the light lies
    // `up` rows higher than the field and begins `left` columns before it (#2432).
    void add_line(const render::Rect& field, std::int64_t name, std::int32_t up = 0, std::int32_t left = 0);
    void add_step(const render::Rect& place);  // such a button that is one of `steps`
    [[nodiscard]] bool in_list(std::size_t place) const noexcept;
    // The line of `lit_rows` in which the place lies, else the place itself.
    [[nodiscard]] render::Rect row_of(const render::Rect& place) const noexcept;
    // The place with this name.
    [[nodiscard]] std::optional<std::size_t> named(std::int64_t name) const noexcept;
    // No line of the list in sight lies farther that way (Tab: in the order of the places).
    [[nodiscard]] bool last_line(std::size_t place, MarkStep step) const noexcept;
    // The place of the first (`down` false) or last line in sight in the column of `from`, and the one nearest to it.
    [[nodiscard]] std::size_t end_of_list(const render::Rect& from, bool down) const noexcept;
    [[nodiscard]] std::size_t nearest_in_list(const render::Rect& from) const noexcept;
};

// What a key means for the mark: arrows, Tab, Shift + Tab; none for every other key and with Ctrl or Alt.
[[nodiscard]] std::optional<MarkStep> mark_step(const InputEvent& event) noexcept;
// Enter or Space, without Ctrl or Alt.
[[nodiscard]] bool mark_presses(const InputEvent& event) noexcept;
// Shift + Enter: explains the marked place, as a right click does.
[[nodiscard]] bool mark_explains(const InputEvent& event) noexcept;

// The place the mark goes to from `from`: the nearest in that direction, all those in its row or column before others.
// With none there it goes round to the far end of the same row or column, and stays when there is none either.
[[nodiscard]] std::size_t next_place(std::span<const render::Rect> places, std::size_t from, MarkStep step) noexcept;

// Ticks of the screen clock: a window that has just come up does not take the Enter that was meant for the one before;
// every such press begins them anew.
inline constexpr std::int32_t kMarkRestTicks = 20;

// Whether a press can be meant for what stands there now. All times are ticks of one clock.
class PressRest {
public:
    // Something else has come up: no other key ends this rest early.
    constexpr void begin(std::int64_t now, bool same = false) noexcept {
        deaf_ = fresh_ = now + kMarkRestTicks;
        same_ = same;
    }
    // A press that must not count twice; an arrow ends this rest. `same`: what stands there is known to be the same, or
    // is only read (Screen::reads_on), so whoever goes on pressing gets a press per rest time.
    constexpr void pressed(std::int64_t now, bool same = false) noexcept {
        deaf_ = now + kMarkRestTicks;
        same_ = same;
    }
    // The player goes on with another key: only what has just come up still rests.
    constexpr void moved() noexcept { deaf_ = std::min(deaf_, fresh_); }
    // Asked at a press; one that comes too soon begins the rest anew.
    [[nodiscard]] constexpr bool too_soon(std::int64_t now) noexcept {
        const bool soon = now < deaf_;
        deaf_ = soon && !same_ ? now + kMarkRestTicks : deaf_;
        return soon;
    }

private:
    std::int64_t fresh_ = 0;
    std::int64_t deaf_ = 0;
    bool same_ = false;
};

// Draws the mark: the place as if its lamp were on, and nothing outside of it (S159). Every pixel gets brighter, as far
// as the palette goes, so it is seen on black ground and without telling colours apart.
void draw_field_mark(Surface& surface, const render::Rect& place, MarkLight light = MarkLight::metal);
// The same for a place of a window: in a list the whole line, and in it the place once more when it is only a part.
void draw_field_mark(Surface& surface, const MarkFields& fields, const render::Rect& place);

}  // namespace openmoo2::ui
