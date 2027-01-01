// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "battle_log.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <numeric>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/door.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/ground.hpp"
#include "openmoo2/ui/assets.hpp"
#include "shown_names.hpp"

namespace openmoo2::app {
namespace {

using Kind = BattleQuestion::Kind;

constexpr int kColonyPlanet = 0x02;
constexpr int kPlanetStar = 0x02;
constexpr int kFirstStardate = 35000;
constexpr std::size_t kBombHit = 0x41;        // bombing record: at least one hit has fallen on the colony
constexpr std::size_t kBombDestroyed = 0x42;  // bombing record: the colony is gone after it

// What a name is in a German sentence: only the guardian and the monsters look different by it.
enum class Case : std::uint8_t { subject, object, after_von };

// The owner of the colony in the tables of the battle step, -1 = none.
int owner_now(const BattleQuestion& q, int colony) {
    return colony >= 0 && colony < q.tables->colonies.count() ? q.tables->colonies.i8(colony, 0) : -1;
}

// The empire that held the colony before the invasion.
int invaded_empire(const Session& session, const BattleQuestion& q) {
    if (!q.won) {
        return owner_now(q, q.colony);
    }
    if (q.replay.attacker != sim::ground::Block{}) {
        return sim::ground::word(q.replay.defender, 0);
    }
    const auto c = static_cast<std::size_t>(q.colony);
    return q.colony >= 0 && c < session.save->colonies.size() ? session.save->colonies[c].owner : -1;
}

// The sides whose humans are told.
std::array<int, 2> told_sides(const Session& session, const BattleQuestion& q) {
    switch (q.kind) {
        case Kind::attacked:
            return {q.defender, -1};
        case Kind::report:
            return {q.summary.attacker, q.attacker_only ? -1 : q.summary.defender};
        case Kind::bombed:
            return {q.attacker, owner_now(q, q.colony)};
        case Kind::invasion:
            return {q.attacker, invaded_empire(session, q)};
        case Kind::captured:
            return {q.attacker, -1};
        case Kind::noncombat:
            return {q.human, -1};
        case Kind::film:
            return {q.film.empire, -1};
        default:
            return {-1, -1};
    }
}

// The names of the technologies taken with a colony or from a guardian; how many they are when the data has no names.
std::string captured_names(const Session& session, const std::vector<int>& techs) {
    constexpr std::size_t kFirstApplication = 83;  // the name list starts with the research fields
    const auto names = session.assets ? session.assets->tech_names()
                                      : decltype(session.assets->tech_names()){Unexpected<std::string>{"no data"}};
    std::string out;
    for (const int tech : techs) {
        const std::size_t at = kFirstApplication + static_cast<std::size_t>(tech);
        if (!names || at >= (*names)->size()) {
            return std::to_string(techs.size());
        }
        out += (out.empty() ? "" : ", ") + data_name(session, (**names)[at]);
    }
    return out;
}

// The line as `reader` gets it.
std::string sentence(const Session& session, const BattleQuestion& q, const save::SaveFile& game,
                     const std::string& place, int reader) {
    const bool german = session.language == Language::german;
    const auto tr = [&](std::string_view en, std::string_view de) { return std::string{german ? de : en}; };
    if (q.kind == Kind::noncombat) {  // the turn does not say at which star
        return tr("Your ships without weapons were lost to an attacker.",
                  "Deine unbewaffneten Schiffe gingen an einen Angreifer verloren.");
    }
    if (q.kind == Kind::film) {
        std::string text = tr("The guardian of the star is beaten.", "Der Wächter des Sterns ist besiegt.");
        if (!q.film.techs.empty()) {
            text += tr(" New technologies: ", " Neue Technologien: ") + captured_names(session, q.film.techs) + ".";
        }
        return q.film.officer ? text + tr(" An officer joins you.", " Ein Offizier schließt sich dir an.") : text;
    }
    const sim::EmpireLayout& layout = sim::layout_for_slots(game.players.size());
    const auto side = [&](int p, Case is) {  // German: "der ... gegen den ...", "von Monstern", "gegen Monster"
        if (layout.empire(p)) {
            const auto k = static_cast<std::size_t>(p);
            return k < game.players.size() ? data_name(session, game.players[k].race) : std::string{};
        }
        if (layout.is(sim::SpecialOwner::guardian, p)) {
            return tr("the guardian", is == Case::subject  ? "der Wächter"  // it attacks who stays at its star
                                      : is == Case::object ? "den Wächter"
                                                           : "dem Wächter");
        }
        return layout.is(sim::SpecialOwner::invaders, p)
                   ? tr("invaders", "Invasoren")
                   : tr("monsters", is == Case::after_von ? "Monstern" : "Monster");
    };
    const bool report = q.kind == Kind::report;
    const std::string attacker = side(report ? q.summary.attacker : q.attacker,
                                      report                     ? Case::subject
                                      : q.kind == Kind::invasion ? Case::object  // "durch den ..."
                                                                 : Case::after_von);
    if (q.kind == Kind::attacked) {
        return german ? std::format("Du wirst bei {} von {} angegriffen.", place, attacker)
                      : std::format("You are attacked at {} by {}.", place, attacker);
    }
    if (q.kind == Kind::bombed) {
        return german ? std::format("{} wurde von {} bombardiert.", place, attacker)
                      : std::format("{} was bombed by {}.", place, attacker);
    }
    if (q.kind == Kind::invasion) {
        const bool mine = q.attacker == reader;
        const std::string how = q.won ? (mine ? tr("the colony is taken", "die Kolonie ist erobert")
                                              : tr("the colony is lost", "die Kolonie ist verloren"))
                                      : (mine ? tr("the invasion failed", "die Invasion scheiterte")
                                              : tr("the colony holds", "die Kolonie hält stand"));
        return german ? std::format("Invasion von {} durch {}: {}.", place, attacker, how)
                      : std::format("Invasion of {} by {}: {}.", place, attacker, how);
    }
    if (q.kind == Kind::captured) {
        const std::string techs = captured_names(session, q.techs);
        return german ? std::format("Mit {} erbeutete Technologien: {}.", place, techs)
                      : std::format("Technologies captured with {}: {}.", place, techs);
    }
    const auto sum = [](const auto& a) { return std::accumulate(a.begin(), a.end(), 0); };
    const std::string result = q.summary.result > 0   ? tr("the attacker won", "der Angreifer siegte")
                               : q.summary.result < 0 ? tr("the defender won", "der Verteidiger siegte")
                                                      : tr("nobody won", "keiner siegte");
    const std::string defender = side(q.summary.defender, Case::object);
    // The defender has not seen what the mines took before the battle: only the owner of those ships reads of them.
    const int unseen = reader == q.summary.defender ? q.unseen_attackers : 0;
    const int lost_a = std::max(sum(q.summary.attacker_killed) - unseen, 0);
    const int lost_d = sum(q.summary.defender_killed);
    return battle_report_start(session) + (german ? std::format("{}: {} gegen {}; {}. Verlorene Schiffe: {} und {}.",
                                                                place, attacker, defender, result, lost_a, lost_d)
                                                  : std::format("{}: {} against {}; {}. Ships lost: {} and {}.", place,
                                                                attacker, defender, result, lost_a, lost_d));
}

// The place a click goes to for the reader: his colony, as long as it is his, else the star. Whether he knows the star
// is asked when he looks at the log (reachable_place): the session still holds the game before the turn, in which a
// star his ships have just come to is unexplored.
void set_place(const BattleQuestion& q, int reader, TurnEvent& event) {
    const BattlePlace at = battle_place_of(q);
    // An attack may still cost him the colony, so its line leads to the star; a colony the bombs destroyed is gone.
    const bool gone = q.kind == Kind::bombed && q.record[kBombDestroyed] != 0;
    if (q.kind != Kind::attacked && !gone && owner_now(q, at.colony) == reader) {
        event.place = EventPlace::colony;
        event.number = at.colony;
        event.anchor = q.tables->colonies.i16(at.colony, kColonyPlanet);  // stays when the number does not (#1144)
        return;
    }
    if (at.star >= 0) {
        event.place = EventPlace::star;
        event.number = at.star;
    }
}

// The star a line of this turn is about, wherever its click leads; -1 = none.
int star_of_line(const BattleQuestion& q, const TurnEvent& event) {
    if (event.place == EventPlace::colony) {
        return event.anchor >= 0 && event.anchor < q.tables->planets.count()
                   ? q.tables->planets.u8(event.anchor, kPlanetStar)
                   : -1;
    }
    return event.place == EventPlace::star ? event.number : -1;
}

// The log of one human of a hot seat: the session's while he sits at the computer, else the one in his drawer.
MessageLog& log_of(Session& session, int empire) {
    SeatMemory& seats = *session.seats;
    return seats.at_computer && *seats.at_computer == empire ? session.log
                                                             : seats.views[static_cast<std::size_t>(empire)].log;
}

}  // namespace

// How the report of a battle begins; tests that count the reports ask here, too (#2797).
std::string battle_report_start(const Session& session) {
    return session.language == Language::german ? "Kampf bei " : "Battle at ";
}

// Which battle questions leave a line in the message log.
bool leaves_log_line(const BattleQuestion& q) noexcept {
    return q.kind == Kind::attacked || q.kind == Kind::report || q.kind == Kind::bombed || q.kind == Kind::invasion ||
           q.kind == Kind::captured || q.kind == Kind::noncombat ||
           (q.kind == Kind::film && q.film.kind == sim::BattleFilm::Kind::guardian_beaten);
}

// The colony and star a question is about.
BattlePlace battle_place_of(const BattleQuestion& q) {
    BattlePlace at{.colony = q.colony, .star = q.star};
    if (q.kind == Kind::report) {
        at = {.colony = q.summary.colony, .star = q.summary.star};
    }
    // The colonies and planets are lent to the battle step: the turn's own tables are empty meanwhile.
    if (at.star < 0 && at.colony >= 0 && at.colony < q.tables->colonies.count()) {
        const int planet = q.tables->colonies.i16(at.colony, kColonyPlanet);
        at.star = planet >= 0 && planet < q.tables->planets.count() ? q.tables->planets.u8(planet, kPlanetStar) : -1;
    }
    return at;
}

// Writes the line into the log of every human concerned.
void log_battle(Session& session, const BattleQuestion& q, const save::SaveFile& game, const std::string& place,
                bool once) {
    if (!leaves_log_line(q)) {
        return;
    }
    const auto add = [&](MessageLog& log, int reader) {
        const auto report = q.kind == Kind::report && session.guests
                                ? session.guests->take_report_number(static_cast<sim::PlayerId>(reader))
                                : q.report;
        if (!session.comforts.message_log && !(session.guests && report)) {
            return;  // the host's switch does not turn off a guest's copy
        }
        TurnEvent event{.kind = EventKind::fleet,
                        // The battle step runs before the date goes on: the line gets the date of the map the
                        // player reads it on, as every other line of this turn end.
                        .turn = static_cast<int>(save::full_stardate(game)) + 1 - kFirstStardate,
                        .place = EventPlace::none,
                        .number = 0,
                        .text = sentence(session, q, game, data_name(session, place), reader)};
        std::ranges::replace_if(event.text, [](char c) { return static_cast<unsigned char>(c) < 0x20; }, ' ');
        set_place(q, reader, event);
        event.report = report;
        // A colony bombed again in the same turn is told once. Two stars may have one name, so the words alone do not
        // say that it is the same colony (#2190); at one star they do.
        const auto told = [&q, &event, star = star_of_line(q, event),
                           first = message_parts(event.text).front()](const TurnEvent& e) {
            return e.turn == event.turn && e.text == first && star_of_line(q, e) == star;
        };
        if ((once || q.kind == Kind::bombed) && std::ranges::any_of(log.events(), told)) {
            return;
        }
        keep_given_names(event, given_names(session));
        log.set_limit(message_limit(session, log.size()));
        log.add(std::move(event));
        OPENMOO2_LOG_DEBUG("app", "message log: battle line, kind {} for player {}", static_cast<int>(q.kind), reader);
    };
    if (!played_by_seats(session) || !session.seats) {
        if (q.attacker_only && session.viewer != q.summary.attacker) {
            return;
        }
        add(session.log, session.viewer);
        return;
    }
    const std::array<int, 2> sides = told_sides(session, q);
    for (const save::Seat& seat : save::living_seats(*session.save)) {
        if (std::ranges::find(sides, static_cast<int>(seat.empire)) != sides.end()) {
            add(log_of(session, seat.empire), seat.empire);
        }
    }
}

// They carry the date after the turn, which no other line can have before its end.
void forget_battle_lines(Session& session) {
    if (!session.save) {
        return;
    }
    const auto later = [today = static_cast<int>(save::full_stardate(*session.save)) -
                                kFirstStardate](const TurnEvent& e) { return e.turn > today; };
    const auto forget = [&later](MessageLog& log) {
        if (std::ranges::none_of(log.events(), later)) {
            return;
        }
        MessageLog kept{log.limit()};
        kept.seen_fleets = log.seen_fleets;
        for (const TurnEvent& e : log.events()) {
            if (!later(e)) {
                kept.add(e);
            }
        }
        OPENMOO2_LOG_DEBUG("app", "message log: {} lines of a turn that does not count go", log.size() - kept.size());
        log = std::move(kept);
    };
    forget(session.log);
    if (session.seats) {
        for (SeatView& view : session.seats->views) {
            forget(view.log);
        }
    }
}

// A bombing a human ordered, as a line like the computer's. Left before the first hit, nobody was bombed (#2189).
void log_human_bombing(Session& session, const BattleQuestion& q, const save::SaveFile& game,
                       const std::string& place) {
    if (q.bombing.record == nullptr || q.bombing.record->at(kBombHit) == 0) {
        return;
    }
    BattleQuestion bombed = q;
    bombed.kind = Kind::bombed;
    bombed.colony = q.choice.colony;
    bombed.attacker = q.choice.attacker;
    bombed.record = *q.bombing.record;
    log_battle(session, bombed, game, place);
}

}  // namespace openmoo2::app
