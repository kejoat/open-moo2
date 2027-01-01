// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "home_star.hpp"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <span>
#include <utility>

#include "door_seat.hpp"
#include "job_memory.hpp"
#include "mod_scripts.hpp"
#include "openmoo2/app/open_windows.hpp"
#include "openmoo2/app/turn_reports.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/leaders_screen.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/ui/new_game_screens.hpp"

namespace openmoo2::app {
namespace {

constexpr std::size_t kStarNameMax = 14;  // the name field holds 15 bytes with the terminator

// The session only holds a const save, so the new name goes into a copy.
void rename_star(Session& session, std::size_t star, const std::string& name) {
    if (!session.save || star >= session.save->stars.size()) {
        return;
    }
    if (session.save->stars[star].name == name.substr(0, kStarNameMax)) {
        return;  // asked after every load on the first turn: the same name is no playing (#1684)
    }
    if (session.door) {
        session.door->mark(session, {.kind = ScreenMark::Kind::home_star, .name = name});
        return;
    }
    auto next = std::make_shared<save::SaveFile>(*session.save);
    next->stars[star].name = name.substr(0, kStarNameMax);
    const auto before_mark = session.save;
    session.save = std::move(next);
    keep_jobs(session, before_mark);
}

// A 16-bit number in a save record.
std::int32_t s16_at(std::span<const std::uint8_t> raw, std::size_t at) {
    return static_cast<std::int16_t>(static_cast<std::uint16_t>(raw[at] | (raw[at + 1] << 8)));
}

}  // namespace

// The prompt that names the home star, shown once the map is up.
void ask_home_star_name(Session& session, ui::GalaxyMapScreen& map, std::size_t star, std::string name) {
    OPENMOO2_LOG_DEBUG("app", "home star prompt for star {}", star);
    auto art = ui::load_home_prompt_art(*session.assets);
    if (!art) {
        OPENMOO2_LOG_WARN("app", "home star prompt: {}", art.error());
        return;
    }
    map.set_start_prompt([art = std::move(*art), name = std::move(name), &session, star](ui::GalaxyMapScreen& self) {
        self.set_turn_picture(false);
        auto box = std::make_unique<ui::HomeStarPromptScreen>(
            art, name, [&self, &session, star](const std::string& chosen) -> ui::Transition {
                OPENMOO2_LOG_DEBUG("app", "home star {} named", star);
                self.rename_star(star, chosen);
                rename_star(session, star, chosen);
                return ui::Transition::pop();
            });
        box->set_original_field(session.program_is_classic());
        return ui::Transition::push(std::move(box));
    });
}

// The star of the viewer's capital.
std::optional<std::size_t> capital_star(const Session& session) {
    if (!session.save || session.viewer >= session.save->players.size()) {
        return std::nullopt;
    }
    const std::int32_t planet = s16_at(session.save->players[session.viewer].raw, save::kPlayerCapitalOffset);
    if (planet < 0 || static_cast<std::size_t>(planet) >= session.save->planets.size()) {
        return std::nullopt;
    }
    const std::size_t star = session.save->planets[static_cast<std::size_t>(planet)].star;
    return star < session.save->stars.size() ? std::optional{star} : std::nullopt;
}

// For a person at another computer: only at the start of a game, as the prompt. The characters are those that an order
// may have in a name; everybody else gets this one on his map.
bool name_home_star(Session& session, const std::string& name) {
    constexpr std::uint32_t kFirstStardate = 35000;
    const auto star = capital_star(session);
    const bool text = !name.empty() && name.size() <= kStarNameMax &&
                      std::ranges::all_of(name, [](unsigned char c) { return c >= ' ' && c != 0x7F; });
    if (!star || !text || save::full_stardate(*session.save) != kFirstStardate) {
        return false;
    }
    rename_star(session, *star, name);
    return true;
}

// The same prompt for a loaded game.
void ask_behind_reports(Session& session, ui::GalaxyMapScreen& map, std::function<void(ui::GalaxyMapScreen&)> then) {
    // Whether a script asks is known only when the player has said whether the scripts of a loaded game may run.
    if (session.pending_reports.empty() && !mod_asks(session) && !mod_question_waits(session)) {
        then(map);
        return;
    }
    map.set_start_prompt([&session, then = std::move(then)](ui::GalaxyMapScreen& self) {
        session.open_window.reset();                            // the one before is closed: read
        const bool question = session.pending_reports.empty();  // of a mod, behind the messages as after every turn
        if (question && !mod_asks(session)) {
            then(self);  // he has said no: nobody asks
            return ui::Transition::stay();
        }
        self.set_turn_picture(false);
        OpenWindow before = before_window(session);
        ui::Transition report = question ? mod_question_box(session) : next_turn_report(session);
        if (!question) {  // the question waits in the lines of its script until it is answered
            window_opened(session, std::move(before));
        }
        const auto again = [&session, then](ui::GalaxyMapScreen& map_again) {
            session.open_window.reset();
            ask_behind_reports(session, map_again, then);
            return ui::Transition::stay();
        };
        self.set_start_prompt(again);
        return report;
    });
}

void ask_loaded_home_star_name(Session& session, ui::GalaxyMapScreen& map) {
    const auto star = capital_star(session);
    if (star && session.assets) {
        ask_home_star_name(session, map, *star, session.save->stars[*star].name);
    }
}

}  // namespace openmoo2::app
