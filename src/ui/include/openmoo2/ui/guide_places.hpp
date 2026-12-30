// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Where the parts of a screen are that the guide of a campaign points at (docs/design/campaign.md section 20, #532):
// a screen answers where the part is, what has to be clicked there, how it is marked and whether it is done already.
// The guide (app/campaign_guide.hpp) marks that place, lets only it react and clicks it when the player skips the step.
#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/tutorial_marks.hpp"

namespace openmoo2::ui {

// What a guide can point at.
enum class GuidePart : std::uint8_t {
    none,       // nothing: the box only speaks
    button,     // a button of the screen
    star,       // a star of the map, also under the fleet box
    fleet,      // the icon of the fleet with these ships
    ships,      // the ships in the fleet box: the next one whose mark is wrong
    line,       // a line of a list: a technology, something to build, a colony
    planet,     // a planet in a list or in the box of a star
    empire,     // the portrait of an empire
    colonist,   // the last colonist with this job
    job,        // the row of a job, for colonists in hand
    ship,       // a ship on the battlefield
    near_ship,  // the free cell beside it, as near as the current ship gets
    current,    // the ship whose turn it is
    radar,      // a ship on the battle's radar: a click there shows its part of the field
    anywhere,   // the whole screen: it goes on with a click
};

// The buttons with a name; a screen knows only its own.
enum class GuideButton : std::uint8_t {
    none,
    research,
    colonies,
    planets,
    races,
    turn,         // the map
    back,         // RETURN, CLOSE or CANCEL of any screen
    accept,       // ACCEPT, OK
    change,       // the colony
    send_colony,  // the list of the planets
    audience,
    declare_war,  // the race relations
    leave,        // the audience
    yes,          // a question
    done,
    wait,
    auto_play,  // the battle
    invade,
    bombard,  // over a beaten colony
};

struct GuideAsk {
    GuidePart part = GuidePart::none;
    GuideButton button = GuideButton::none;
    int star = -1;
    int planet = -1;  // number of the planet
    int orbit = -1;   // its place at the star, 0..4
    int number = -1;  // technology, race or code of the item to build
    int empire = -1;
    int job = -1;                            // 0 farmers, 1 workers, 2 scientists
    std::span<const std::uint16_t> ships{};  // slots of the ship table
    render::Point ships_at{-1, -1};          // where the first of them is in the galaxy
    int ships_owner = -1;
    bool light = false;  // the mark is light instead of brackets (#2501)
};

// The place the letters of a text fill that begins at `at`: `draw` puts it on an empty picture of the size `room`,
// with any colour but 0. Empty when it draws nothing.
template <class Draw>
[[nodiscard]] render::Rect letters_place(render::Size room, render::Point at, const Draw& draw) {
    render::Framebuffer8 drawn(room);
    draw(drawn);
    std::int32_t x1 = room.w, y1 = room.h, x2 = -1, y2 = -1;
    for (std::int32_t y = 0; y < room.h; ++y) {
        for (std::int32_t x = 0; x < room.w; ++x) {
            if (drawn.at({x, y}) != 0) {
                x1 = std::min(x1, x);
                y1 = std::min(y1, y);
                x2 = std::max(x2, x);
                y2 = std::max(y2, y);
            }
        }
    }
    return x2 < 0 ? render::Rect{} : render::Rect{at.x + x1, at.y + y1, x2 - x1 + 1, y2 - y1 + 1};
}

// In the coordinates of Screen::handle().
struct GuideAnswer {
    std::optional<TutorialMark> mark{};    // none = not on this screen now
    render::Rect field{};                  // what reacts
    render::Point click{};                 // where a click does what the step wants
    bool done = false;                     // nothing left to do here: the next part of the step counts
    bool typing = false;                   // a field for a name stands there: its letters are the player's
    bool players_choice = false;           // the player has to decide something first: nothing is locked or clicked
    std::vector<render::Rect> keep{};      // what the box must leave free beside the mark
    std::vector<render::Rect> rather{};    // the same, as long as there is another place for it
    std::optional<render::Rect> inside{};  // where the box may stand; none = as the screen's frame says
};

}  // namespace openmoo2::ui
