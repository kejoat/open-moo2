// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The state of "run turns" (#294, docs/design/message-log.md): turns that follow each other until something wants the
// player. Only the program's memory: it is never saved and changes nothing of the game.
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace openmoo2::app {

// Why a run may stop after a turn. `question`, `notice` and `game_end` always stop it (the player has to answer or
// read); the others are the switches of the settings (stop_arrivals ... stop_summary).
enum class StopCause : std::uint8_t {
    none,      // tells something, never stops a run
    question,  // research to choose, a colony that builds nothing, a colonise question, an offer or request, conquered
               // people
    notice,    // a notice of the program itself (a failed auto-save)
    game_end,
    arrival,
    fleet,
    battle,
    diplomacy,
    leader,
    spy,
    event,
    summary,
};

// One reason for a run of turns to stop.
struct PendingStop {
    StopCause cause = StopCause::question;
    std::string text{};                // what it is about, in the language of the program's own windows (UTF-8)
    std::vector<std::string> typed{};  // names in it that no mod changes (TurnEvent::typed)
};

// The state of "run turns" (#294).
struct RunState {
    bool active = false;
    int limit = 0;      // turns the run may take at most
    int done = 0;       // turns the run has ended
    bool test = false;  // of the campaign editor: only a question or the end stops it, whatever the settings say
    // What wants the player after the turn that just ended, in the order the windows come (set by record_turn_events).
    std::vector<PendingStop> pending{};
    // The stars own ships reached in the turn that just ended (set by note_arrivals, only while a run is active).
    std::vector<std::uint16_t> arrived{};
    // The last turn was quiet: its call was held back, and is due when the run ends without another turn (#2832).
    bool call_owed = false;
    // Why the last run ended, in both languages, until the map is in front and has shown it once.
    std::string note_english{};
    std::string note_german{};

    // Ends the run and keeps why.
    void stop(std::string english, std::string german) {
        active = false;
        note_english = std::move(english);
        note_german = std::move(german);
    }
};

}  // namespace openmoo2::app
