// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "auto_turn.hpp"

#include <algorithm>
#include <cstdint>
#include <memory>

#include "game_inputs.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/fleets.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/empire_fields.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/turn_note.hpp"
#include "shown_names.hpp"

namespace openmoo2::app {
namespace {

// The star of a ship's place word: in orbit the star, 500 + star or 1000 + star under way.
int star_of_place(int word) {
    if (word >= 1000) {
        return word - 1000;
    }
    return word >= 500 ? word - 500 : word;
}

// The note "next turn" over the map.
ui::Transition show_note(Session& session, ui::GalaxyMapScreen& map) {
    if (!session.save || !session.assets || session.viewer >= session.save->players.size()) {
        return ui::Transition::stay();
    }
    const save::Player& me = session.save->players[session.viewer];
    auto art = ui::load_turn_note_art(*session.assets, shown_race(session, me), me.raw[save::kPlayerColourOffset],
                                      map.view().stardate_x10 + static_cast<std::uint32_t>(date_shift(session)));
    if (!art) {
        return cannot_open(session, art.error());
    }
    OPENMOO2_LOG_DEBUG("app", "quiet turn: the next-turn note");
    session.clock.show();  // the turn starts by itself: the pointer is the clock from the note on (#2477)
    return ui::Transition::push(std::make_unique<ui::TurnNoteScreen>(std::move(*art), [&session, &map](bool go_on) {
        OPENMOO2_LOG_DEBUG("app", "next-turn note closed, go on={}", go_on);
        if (go_on) {
            // The turn replaces the map, so it starts from the map's own tick once the note is gone.
            map.set_start_prompt([](ui::GalaxyMapScreen& self) { return self.press_turn(); });
        } else {
            session.clock.hide();
        }
    }));
}

}  // namespace

// True when nothing on the map asks for the player.
bool quiet_turn(const Session& session, const sim::GalaxyView& map) {
    const auto turn = save::to_turn_state(*session.save, session.save_name);
    if (!turn || session.viewer >= turn->interesting.size() || turn->interesting[session.viewer] != 0) {
        return false;
    }
    constexpr std::size_t kStarColoniesByte = 0x38;  // bit per empire with a colony or outpost there
    return std::ranges::none_of(map.fleets, [&](const sim::FleetSight& fleet) {
        const auto slot = save::slot_of_fleet(*session.save, fleet);
        if (fleet.owner == session.viewer || !slot || fleet.goal_hidden) {
            return false;
        }
        const int star = star_of_place(session.save->ships[*slot].star_or_trip);
        return star >= 0 && star < static_cast<int>(session.save->stars.size()) &&
               sim::empire_mask_has(session.save->stars[static_cast<std::size_t>(star)].raw, kStarColoniesByte,
                                    session.viewer);
    });
}

// With "turn wait" off, a quiet turn goes on by itself; not one that has just stopped a run, whose note says why.
void arm_next_turn(Session& session, ui::Screen& map) {
    auto* galaxy = dynamic_cast<ui::GalaxyMapScreen*>(&map);
    if (session.options.turn_wait || !session.run.note_english.empty() || session.game_end ||
        campaign_map_ended(session) || !session.save || galaxy == nullptr || galaxy->has_start_prompt() ||
        !quiet_turn(session, galaxy->view())) {
        session.clock.hide();
        return;
    }
    galaxy->set_start_prompt([&session](ui::GalaxyMapScreen& self) { return show_note(session, self); });
}

}  // namespace openmoo2::app
