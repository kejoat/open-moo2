// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The guide of a map (docs/design/campaign.md section 20, #532): steps that say what to do next, mark the place in the
// game's own look and, when the author wants it, let nothing else react. The tutorial is made of it; every campaign may
// have one. This is only the model: ids as the author wrote them, checked by the reader. What a step asks of a screen
// is found by the layers above (ui/guide_places.hpp, app/campaign_guide.hpp).
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "openmoo2/campaign/condition.hpp"

namespace openmoo2::campaign {

inline constexpr std::size_t kMaxGuideSteps = 100, kMaxGuideWay = 24, kMaxGuidePages = 6, kMaxGuideButtons = 4;

// What is marked on a screen.
enum class GuideMark : std::uint8_t {
    none,
    button,     // `buttons`: one, or several of which the player takes one
    star,       // `place`
    fleet,      // `group`: its icon on the map
    ships,      // `group`: exactly these are chosen in the fleet box
    line,       // `number` (technology, race, item to build) or `place` (a colony)
    planet,     // `place` and `orbit`
    empire,     // `who`
    colonist,   // `job`
    job,        // `job`: its row
    ship,       // `group`, in a battle
    near_ship,  // `group`, in a battle
    current,    // the ship whose turn it is
    radar,      // `group`, in a battle: its dot on the radar, until the ship itself is in sight
    anywhere,   // a click takes the screen on
};
enum class GuideButton : std::uint8_t {
    none,
    research,
    colonies,
    planets,
    races,
    turn,
    back,
    accept,
    change,
    send_colony,
    audience,
    declare_war,
    leave,
    yes,
    done,
    wait,
    auto_play,
    invade,
    bombard,
};

// One thing to do on one screen. Of several for the same screen the first that is not done yet counts.
struct GuidePlace {
    std::string screen{};
    GuideMark mark = GuideMark::none;
    std::vector<GuideButton> buttons{};
    std::string place{}, group{}, who{};
    int number = -1;
    int orbit = -1;
    int job = -1;
    std::string text{};  // text key: said here instead of the step's last page
    std::uint32_t line = 0;
};

// When a step is over.
enum class GuideEnd : std::uint8_t {
    read,          // the player has read it (the button NEXT)
    condition,     // `when` is true in the game as it is now, also between two turns
    screen,        // `screen` shows
    chosen,        // one of several marked buttons was clicked
    left,          // `screen` was open during the step and is closed again
    sent,          // the ships of `group` have a course to `place`, or are there
    researching,   // `number` is the project
    building,      // `number` is the first thing the colony at `place` builds
    works,         // at least `count` colonists at `place` have `job`
    war_declared,  // the player has declared war on `who` (it begins when the turn ends), or it is there
    beaten,        // no ship of `group` is left, already during a battle
    moved,         // the ship whose turn it is in a battle has moved
};

struct GuideStep {
    std::string id{};
    std::vector<std::string> pages{};  // text keys
    std::vector<GuidePlace> way{};
    std::string look_at{};  // the map first shows where this place is: it comes closer, the star blinks
    GuideEnd end = GuideEnd::read;
    std::string screen{}, group{}, place{}, who{};
    std::string instead{};  // GuideEnd::left: the window a setting of the player opens in the place of `screen`
    int number = -1, job = -1, count = 1;
    std::vector<Condition> when{};  // one for GuideEnd::condition
    std::uint32_t line = 0;
};

struct Guide {
    bool only_marked = true;  // nothing but the marked place reacts, beside what is always allowed
    std::vector<GuideStep> steps{};
    [[nodiscard]] bool empty() const noexcept { return steps.empty(); }
};

}  // namespace openmoo2::campaign
