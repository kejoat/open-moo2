// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What happened in a turn, as a list: for the message log (#293) and the stops of a run of turns (#294). Reads the
// game only; the windows' reads are played through on a copy.
#include "openmoo2/app/turn_events.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <initializer_list>
#include <span>
#include <string_view>
#include <vector>

#include "battle_questions.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/run_turns.hpp"
#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/before_orders.hpp"
#include "openmoo2/save/fleets.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/leaders_screen.hpp"
#include "openmoo2/save/message_queue.hpp"
#include "openmoo2/save/planets_list.hpp"
#include "openmoo2/save/races_screen.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/empire_fields.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/picks_again.hpp"
#include "openmoo2/sim/sees_all.hpp"
#include "openmoo2/sim/summary_messages.hpp"
#include "openmoo2/sim/turn_reports.hpp"
#include "openmoo2/sim/turn_windows.hpp"
#include "openmoo2/ui/info_screen.hpp"
#include "shown_names.hpp"
#include "turn_windows.hpp"

namespace openmoo2::app {
namespace {

constexpr std::int64_t kFirstStardate = 35000;  // the original shows nothing at the start of a game
constexpr std::size_t kFirstFieldStateByte = 0xC4, kTargetFieldByte = 0x321;
constexpr std::uint8_t kFieldKnown = 3;
constexpr std::size_t kStarColoniesByte = 0x38;  // bit per empire with a colony or outpost there
constexpr std::size_t kFirstApplicationName = 83, kFirstBuildingName = 295;
// The texts of the player's data the windows use (the same numbers as turn_windows.cpp).
constexpr std::size_t kEStringArrival = 456, kEStringLeaderLevel = 1;
constexpr std::size_t kRStringOwnTheft = 169, kRStringOwnSabotage = 170, kRStringFramed = 171, kRStringTheft = 172,
                      kRStringSabotage = 173, kRStringColonise = 175, kRStringOutpost = 176;

// German or English for the program's own texts.
bool de(const Session& s) {
    return s.language == Language::german;
}
std::string tr(const Session& s, std::string_view english, std::string_view german) {
    return std::string{de(s) ? german : english};
}
// A format of the program's own texts (runtime strings, so vformat).
template <class... A>
std::string fmt(std::string_view format, const A&... args) {
    return std::vformat(format, std::make_format_args(args...));
}

// Names from the save and the player's data; empty when unknown.
std::string star_name(const Session& s, int star) {
    return s.save && star >= 0 && static_cast<std::size_t>(star) < s.save->stars.size()
               ? data_name(s, s.save->stars[static_cast<std::size_t>(star)].name)
               : std::string{};
}
std::string race_name(const Session& s, int empire) {
    if (empire >= 0 && static_cast<std::size_t>(empire) < s.save->players.size()) {
        return data_name(s, s.save->players[static_cast<std::size_t>(empire)].race);
    }
    // Beside the empires: the invaders, or a monster (#1768).
    const sim::EmpireLayout& layout = sim::layout_for_slots(s.save->players.size());
    return layout.is(sim::SpecialOwner::invaders, empire) ? tr(s, "Invaders", "Invasoren")
                                                          : tr(s, "Monster", "Monster");
}

// A format of the player's own E or R strings with its names; empty when the data has none. Everything here goes into
// the log of the save, so all names are those of the data.
std::string e_text(const Session& s, std::size_t n, std::span<const FormatArg> args) {
    if (!s.assets) {
        return {};
    }
    auto table = s.assets->data_e_strings();
    auto format = table ? (*table)->at(n) : decltype((*table)->at(n)){Unexpected{formats::TextError{}}};
    return format ? data_name(s, format_game_text(std::string{*format}, args)) : std::string{};
}
std::string r_text(const Session& s, std::size_t n, std::span<const FormatArg> args) {
    if (!s.assets) {
        return {};
    }
    auto table = s.assets->data_r_strings();
    auto format = table ? (*table)->at(n) : decltype((*table)->at(n)){Unexpected{formats::TextError{}}};
    return format ? data_name(s, format_game_text(std::string{*format}, args)) : std::string{};
}
std::string tech_name(const Session& s, std::size_t n) {
    if (!s.assets) {
        return {};
    }
    auto names = s.assets->tech_names();
    return names && n < (*names)->size() ? data_name(s, (**names)[n]) : std::string{};
}

// The collected events with the turn they belong to.
struct Sink {
    Session& session;
    CollectedTurn out{};
    int turn = 0;
    // `typed`: names in the text that are no name of a thing, in the codes of the data.
    void add(EventKind kind, EventPlace place, int number, std::string text, StopCause cause, bool logged = true,
             const std::vector<std::string>& typed = {}) {
        text.erase(0, std::min(text.find_first_not_of(' '), text.size()));  // some texts of the data begin with one
        TurnEvent event{kind, turn, place, number, std::move(text)};
        for (const std::string& name : typed) {
            // Only one that a mod could change is kept with the line.
            if (session.assets && session.assets->names_something(name)) {
                event.typed.push_back(data_name(session, name));
            }
        }
        out.events.push_back({std::move(event), cause, logged});
    }
    // A reason to stop that is no message.
    void ask(std::string why) {
        add(EventKind::event, EventPlace::none, 0, std::move(why), StopCause::question, false);
    }
};

// The names of ships, officers, rulers and stars in a message of the summary. A race has a name of the data.
std::vector<std::string> given_names(const sim::SummaryMessage& message) {
    using Kind = sim::SummaryValue::Kind;
    std::vector<std::string> out;
    for (const sim::SummaryPart& part : message.parts) {
        for (const sim::SummaryValue& value : part.values) {
            if (!value.name.empty() && value.kind != Kind::race) {
                out.push_back(value.name);
            }
        }
    }
    return out;
}

// The planet's name as the game prints it, of a colony slot of `ts`.
std::string colony_planet(Session& s, const sim::TurnState& ts, int colony) {
    const int planet = ts.colonies.i16(colony, 2);
    if (planet < 0 || planet >= ts.planets.count()) {
        return {};
    }
    return data_name(s, printed_planet_name(s, static_cast<std::uint16_t>(ts.planets.u8(planet, 2)),
                                            static_cast<std::uint16_t>(planet)));
}

// Which kind of event a summary record is.
EventKind record_kind(const sim::Message& m) {
    using K = sim::MessageKind;
    switch (static_cast<K>(m.kind)) {
        case K::colony:
            return m.u8(3) == static_cast<int>(sim::ColonyNote::annihilated) ? EventKind::fleet : EventKind::colony;
        case K::treasury:
            return EventKind::colony;
        case K::ship_scrapped:
        case K::colony_lost:
        case K::retreat_losses:
            return EventKind::fleet;
        case K::spy_lost:
        case K::defending_spies_lost:
        case K::spy_caught:
            return EventKind::spy;
        case K::treaty:
            return EventKind::diplomacy;
        case K::artifacts:
            return EventKind::research;
        case K::leader_dismissed:
            return EventKind::leader;
        default:
            return EventKind::event;
    }
}

// One foreign fleet at a star where the viewer has a colony, as far as the viewer sees it (one per owner and star).
struct FleetAt {
    std::uint8_t owner = 0;
    std::uint16_t star = 0;
    std::uint16_t first_ship = 0;
    bool under_way = false;  // it flies there, or is ordered to

    // How the log remembers it: a fleet that arrives is another one than the fleet on its way.
    [[nodiscard]] std::pair<std::uint8_t, std::uint16_t> key() const {
        constexpr std::uint16_t kUnderWay = 0x8000;
        return {owner, static_cast<std::uint16_t>(under_way ? star | kUnderWay : star)};
    }
};

// The star a ship is at or flies to, from its star word (1000 and more: ordered to, 500 and more: under way).
int star_of_word(int word) noexcept {
    return word >= 1000 ? word - 1000 : (word >= 500 ? word - 500 : word);
}

// The star of a fleet as the view shows it, -1 = the viewer must not know it (#1265). In orbit the view's own: a ship
// of another human here may have orders already (#1185).
int shown_star(const save::SaveFile& game, const sim::FleetSight& fleet, std::size_t ship) {
    if (fleet.goal_hidden) {
        return -1;
    }
    return fleet.spot == sim::FleetSpot::in_transit ? star_of_word(save::shown_ship(game, ship).star_or_trip)
                                                    : static_cast<int>(fleet.star);
}

// Where ships of others stand at a star with an own colony or outpost, or are on their way to it.
std::vector<FleetAt> fleets_at_colonies(Session& session) {
    std::vector<FleetAt> out;
    const auto view = session_galaxy_view(session);
    if (!view || !session.save || session.viewer >= session.save->players.size()) {
        return out;
    }
    const auto viewer = static_cast<sim::PlayerId>(session.viewer);
    for (const sim::FleetSight& fleet : view->fleets) {
        const auto slot = save::slot_of_fleet(*session.save, fleet);
        if (fleet.owner == viewer || !slot) {
            continue;
        }
        const bool under_way = fleet.spot == sim::FleetSpot::in_transit;
        const int star = shown_star(*session.save, fleet, *slot);
        if (star < 0 || star >= static_cast<int>(session.save->stars.size()) ||
            !sim::empire_mask_has(session.save->stars[static_cast<std::size_t>(star)].raw, kStarColoniesByte, viewer)) {
            continue;
        }
        const FleetAt found{static_cast<std::uint8_t>(fleet.owner), static_cast<std::uint16_t>(star), *slot, under_way};
        if (std::ranges::none_of(out, [&](const FleetAt& f) { return f.key() == found.key(); })) {
            out.push_back(found);
        }
    }
    return out;
}

// The own ships that reached a star in a run of turns: a reason to stop, no message. A first arrival has its report.
void add_own_arrivals(Session& session, Sink& sink) {
    for (const std::uint16_t star : session.run.arrived) {
        const bool told = std::ranges::any_of(sink.out.events, [star](const CollectedEvent& e) {
            return e.cause == StopCause::arrival && e.event.number == star;
        });
        if (!told) {
            sink.add(EventKind::fleet, EventPlace::star, star,
                     fmt(tr(session, "Ships have arrived at {}.", "Schiffe sind bei {} angekommen."),
                         star_name(session, star)),
                     StopCause::arrival, false);
        }
    }
}

// Fleets of others at a star with a colony of the viewer, as far as the viewer sees them; new ones become an event.
void add_foreign_fleets(Session& session, Sink& sink) {
    for (const FleetAt& fleet : fleets_at_colonies(session)) {
        const auto key = fleet.key();
        sink.out.fleets_now.push_back(key);
        if (std::ranges::find(session.log.seen_fleets, key) == session.log.seen_fleets.end()) {
            sink.add(
                EventKind::fleet, EventPlace::fleet, fleet.first_ship,
                fmt(fleet.under_way ? tr(session, "{}: a fleet is on its way to {}.", "{}: Eine Flotte fliegt zu {}.")
                                    : tr(session, "{}: a fleet is at {}.", "{}: Eine Flotte steht bei {}."),
                    race_name(session, fleet.owner), star_name(session, fleet.star)),
                StopCause::fleet);
        }
    }
}

}  // namespace

// As `empire` sees them, whoever's map the session shows.
std::vector<std::pair<std::uint8_t, std::uint16_t>> known_fleets(Session& session, std::uint16_t empire) {
    const std::uint16_t viewer = std::exchange(session.viewer, empire);
    std::vector<std::pair<std::uint8_t, std::uint16_t>> out;
    for (const FleetAt& f : fleets_at_colonies(session)) {
        out.push_back(f.key());
    }
    session.viewer = viewer;
    return out;
}

// The fleets known now are not news later.
void note_known_fleets(Session& session) {
    session.log.seen_fleets = known_fleets(session, session.viewer);
}

// A news story as a log entry with the place a click on it shows.
TurnEvent news_event(const Session& session, const sim::TurnState& state, const sim::StoryArgs& args,
                     std::string_view text) {
    TurnEvent event{.kind = EventKind::event, .text = data_name(session, text)};
    event.turn = static_cast<int>(state.stardate - kFirstStardate);
    const int viewer = session.viewer;
    const auto planet_star = [&](int colony) {
        const int planet = state.colonies.i16(colony, 2);
        return planet >= 0 && planet < state.planets.count() ? state.planets.u8(planet, 2) : -1;
    };
    if (args.colony && *args.colony >= 0 && *args.colony < state.colonies.count() &&
        state.colonies.i8(*args.colony, 0) == viewer) {
        event.place = EventPlace::colony;
        event.number = *args.colony;
    } else if (const int star = args.star ? *args.star : (args.colony ? planet_star(*args.colony) : -1);
               star >= 0 && star < state.stars.count()) {
        event.place = EventPlace::star;
        event.number = star;
    } else if (const int other = args.subject != viewer && args.subject >= 0 ? args.subject : args.second;
               other >= 0 && other != viewer && other < state.num_players) {
        event.place = EventPlace::empire;
        event.number = other;
    }
    return event;
}

// What a summary record stops a run as. The events that go on for several turns stop it by their news only.
StopCause record_cause(const sim::Message& record) noexcept {
    using K = sim::MessageKind;
    switch (static_cast<K>(record.kind)) {
        case K::colony: {
            const auto note = static_cast<sim::ColonyNote>(record.u8(3));  // a rising may cost the colony
            return note == sim::ColonyNote::annihilated || note == sim::ColonyNote::rising ? StopCause::battle
                                                                                           : StopCause::none;
        }
        case K::colony_lost:
        case K::retreat_losses:
        case K::ship_scrapped:
            return StopCause::battle;
        case K::spy_lost:
        case K::defending_spies_lost:
        case K::spy_caught:
            return StopCause::spy;
        case K::treaty:
            return StopCause::diplomacy;
        case K::leader_dismissed:
            return StopCause::leader;
        case K::monster_born:
        case K::monster_left:
            return StopCause::event;
        case K::warp_beast:  // byte 7: the ship it took was the reader's; without one it is told every turn
            return record.i16(2) != -1 && record.u8(7) != 0 ? StopCause::battle : StopCause::none;
        default:
            return StopCause::none;
    }
}

// Own ships that were on their way before the turn and are in orbit after it.
void note_arrivals(Session& session, const save::SaveFile& before) {
    std::vector<std::uint16_t>& arrived = session.run.arrived;
    arrived.clear();
    if (!session.run.active || !session.save) {
        return;
    }
    constexpr std::uint8_t kInOrbit = 0, kUnderWay = 1, kOrdered = 2;
    const std::size_t slots = std::min(before.ships.size(), session.save->ships.size());
    for (std::size_t n = 0; n < slots; ++n) {
        const save::Ship& was = before.ships[n];
        const save::Ship& now = session.save->ships[n];
        const bool same = was.owner == session.viewer && now.owner == was.owner && now.name == was.name;
        if (same && (was.mode == kUnderWay || was.mode == kOrdered) && now.mode == kInOrbit &&
            now.star_or_trip < session.save->stars.size() &&
            std::ranges::find(arrived, now.star_or_trip) == arrived.end()) {
            arrived.push_back(now.star_or_trip);
        }
    }
    OPENMOO2_LOG_DEBUG("app", "run of turns: own ships arrived at {} stars", arrived.size());
}

// Does the player's setting stop a run of turns for this cause?
bool stop_wanted(StopCause cause, const ComfortFeatures& c) noexcept {
    switch (cause) {
        case StopCause::arrival:
            return c.stop_arrivals;
        case StopCause::fleet:
            return c.stop_fleets;
        case StopCause::battle:
            return c.stop_battles;
        case StopCause::diplomacy:
            return c.stop_diplomacy;
        case StopCause::leader:
            return c.stop_leaders;
        case StopCause::spy:
            return c.stop_spies;
        case StopCause::event:
            return c.stop_events;
        case StopCause::summary:
            return c.stop_summary;
        case StopCause::none:
            return false;
        case StopCause::question:
        case StopCause::notice:
        case StopCause::game_end:
            return true;
    }
    return true;
}

// May the viewer be shown the place of an event?
bool event_place_known(const Session& session, const sim::GalaxyView& view, const TurnEvent& event) {
    const auto n = static_cast<std::size_t>(event.number);
    switch (event.place) {
        case EventPlace::star:
            return event.number >= 0 && n < view.stars.size() &&
                   (view.stars[n].explored || view.stars[n].name_tone != sim::NameTone::hidden);
        case EventPlace::colony:
            return session.save && event.number >= 0 && n < session.save->colonies.size() &&
                   session.save->colonies[n].owner == session.viewer;
        case EventPlace::empire: {
            // Only an empire the race screen lists: met, gone, or any one for a viewer who sees all (#462).
            if (!session.save || event.number < 0 || n >= session.save->players.size() ||
                session.viewer >= session.save->players.size()) {
                return false;
            }
            const auto& me = session.save->players[session.viewer].raw;
            return sim::empire_u8(me, save::kPlayerContactOffset, n) != 0 || sim::empire_sees_all(me) ||
                   session.save->players[n].raw[save::kPlayerEliminatedOffset] != 0;
        }
        default:
            return true;
    }
}

// Notes what stays of a colony's or a fleet's place.
void anchor_place(const Session& session, const sim::GalaxyView* view, TurnEvent& event) {
    const auto n = static_cast<std::size_t>(event.number);
    event.anchor = -1;
    event.owner = -1;
    if (!session.save || event.number < 0) {
        return;
    }
    if (event.place == EventPlace::colony && n < session.save->colonies.size()) {
        event.anchor = session.save->colonies[n].planet;
    } else if (event.place == EventPlace::fleet && n < session.save->ships.size()) {
        const auto at =
            view != nullptr ? save::fleet_of_slot(*session.save, *view, static_cast<std::uint16_t>(n)) : std::nullopt;
        if (at) {  // as the viewer sees it
            event.anchor = shown_star(*session.save, view->fleets[*at], n);
            event.owner = session.save->ships[n].owner;
        }
    }
}

// One message: the view is built only for a fleet, which needs it.
void anchor_place(const Session& session, TurnEvent& event) {
    const auto view = event.place == EventPlace::fleet ? session_galaxy_view(session) : std::nullopt;
    anchor_place(session, view ? &*view : nullptr, event);
}

// Where a message leads now: the number of its colony or ship may belong to another one since.
TurnEvent place_now(const Session& session, const sim::GalaxyView& view, TurnEvent event) {
    if (!session.save || event.anchor < 0) {
        return event;
    }
    const save::SaveFile& game = *session.save;
    const auto anchor = static_cast<std::size_t>(event.anchor);
    int star = event.anchor;  // of a fleet
    if (event.place == EventPlace::colony) {
        if (anchor >= game.planets.size()) {
            return event;  // a damaged line: as one without an anchor
        }
        const std::size_t colony = game.planets[anchor].colony;
        if (colony < game.colonies.size() && game.colonies[colony].owner == session.viewer &&
            game.colonies[colony].planet == anchor) {
            event.number = static_cast<std::int32_t>(colony);
            return event;
        }
        star = game.planets[anchor].star;
    } else if (event.place == EventPlace::fleet) {
        const auto slot = static_cast<std::size_t>(event.number);
        if (event.number >= 0 && slot < game.ships.size() && game.ships[slot].owner == event.owner) {
            const auto at = save::fleet_of_slot(game, view, static_cast<std::uint16_t>(slot));
            if (at && shown_star(game, view.fleets[*at], slot) == event.anchor) {
                return event;
            }
        }
    } else {
        return event;
    }
    OPENMOO2_LOG_DEBUG("app", "message log: place kind {} number {} is gone, star {} instead",
                       static_cast<int>(event.place), event.number, star);
    event.place = EventPlace::star;
    event.number = star;
    event.anchor = -1;
    event.owner = -1;
    return event;
}

// The place as the log shows it: none when a click would lead nowhere.
TurnEvent reachable_place(const Session& session, const sim::GalaxyView& view, const TurnEvent& event) {
    TurnEvent now = place_now(session, view, event);
    bool there = event_place_known(session, view, now);
    if (there && now.place == EventPlace::fleet) {
        const auto slot = static_cast<std::size_t>(now.number);
        // The log tells of fleets of others only: a line of an older save whose number is his own ship is not about it.
        there = session.save && now.number >= 0 && slot < session.save->ships.size() &&
                session.save->ships[slot].owner != session.viewer &&
                save::fleet_of_slot(*session.save, view, static_cast<std::uint16_t>(slot)).has_value();
    }
    if (!there) {
        now.place = EventPlace::none;
        now.number = 0;
        now.anchor = -1;
        now.owner = -1;
    }
    return now;
}

// How many messages the log keeps: as many as the player chose; with the log switched off nothing that is there goes.
std::size_t message_limit(const Session& session, std::size_t has) noexcept {
    const auto chosen = static_cast<std::size_t>(session.comforts.log_keep);
    return session.comforts.message_log ? chosen : std::max(chosen, has);
}

std::vector<TurnEvent> logged_messages(const Session& session) {
    std::vector<TurnEvent> out = session.log.newest_first(kAllEventKinds);
    out.resize(std::min(out.size(), message_limit(session, out.size())));
    return out;
}

// Every event of the turn just ended: the program's own, the summary records, then the windows that would open.
CollectedTurn collect_turn_events(Session& session) {
    Sink sink{session};
    if (!session.save || session.viewer >= session.save->players.size()) {
        return {};
    }
    const auto viewer = static_cast<sim::PlayerId>(session.viewer);
    sink.turn = static_cast<int>(static_cast<std::int64_t>(save::full_stardate(*session.save)) - kFirstStardate);
    // What the program itself tells.
    if (session.pending_invaders) {
        sink.add(EventKind::event, EventPlace::none, 0,
                 tr(session, "A wave of invaders is coming.", "Eine Invasionswelle naht."), StopCause::event);
    }
    for (const TurnEvent& news : session.news_events) {
        sink.add(news.kind, news.place, news.number, news.text, StopCause::event);
    }
    for (const std::string& report : session.pending_reports) {
        sink.add(EventKind::event, EventPlace::none, 0, data_name(session, report), StopCause::notice, true,
                 ships_named_in(session, report));
    }
    if (question_waits(session)) {
        sink.add(EventKind::event, EventPlace::none, 0,
                 tr(session, "Somebody waits for your answer.", "Jemand wartet auf deine Antwort."),
                 StopCause::question);
    } else if (somebody_speaks(session)) {
        sink.add(EventKind::event, EventPlace::none, 0,
                 tr(session, "Somebody speaks to you.", "Jemand spricht zu dir."), StopCause::notice);
    }
    if (session.game_end) {
        sink.add(EventKind::event, EventPlace::none, 0, tr(session, "The game is over.", "Das Spiel ist zu Ende."),
                 StopCause::game_end);
    }
    if (campaign_map_ended(session)) {
        sink.add(EventKind::event, EventPlace::none, 0,
                 tr(session, "The map of the campaign has ended.", "Die Karte der Kampagne ist zu Ende."),
                 StopCause::game_end);
    }
    auto state = save::to_turn_state(*session.save, session.save_name);
    if (!state) {
        OPENMOO2_LOG_WARN("app", "events of the turn: {}", state.error().message);
        sink.ask(tr(session, "The game cannot be read.", "Das Spiel ist nicht lesbar."));
        return std::move(sink.out);
    }
    // The records of the turn summary: the log keeps all of them, the summary window only the ones the player's
    // switches open it for.
    if (session.assets) {
        const bool spy_word_first = session.assets->language() == 4;
        std::vector<sim::MessageRecord> records = save::queued_messages(*session.save, viewer);
        std::vector<sim::SummaryMessage> messages;
        messages.reserve(records.size());
        for (const sim::MessageRecord& record : records) {
            messages.push_back(sim::summary_message(*state, viewer, record, spy_word_first));
        }
        auto texts = ui::summary_texts(*session.assets, messages, true);
        if (texts && texts->size() == messages.size()) {
            for (std::size_t i = 0; i < messages.size(); ++i) {
                if ((*texts)[i].empty()) {
                    continue;
                }
                const sim::Message m = sim::message_from_bytes(records[i]);
                const bool colony = messages[i].colony >= 0;
                sink.add(record_kind(m), colony ? EventPlace::colony : EventPlace::none,
                         colony ? messages[i].colony : 0, data_name(session, (*texts)[i]), record_cause(m), true,
                         given_names(messages[i]));
            }
        } else {
            OPENMOO2_LOG_WARN("app", "events of the turn: summary texts: {}", texts ? "wrong count" : texts.error());
        }
        if (session.pending_summary) {
            sink.add(EventKind::event, EventPlace::none, 0, {}, StopCause::summary, false);
        }
    }
    // The windows that look at the game (they open only while the reports of the turn are not through).
    if (!session.rules || state->stardate == kFirstStardate || ((state->reports_done >> viewer) & 1) != 0) {
        add_own_arrivals(session, sink);  // they are no window: a turn without any can bring them too
        add_foreign_fleets(session, sink);
        return std::move(sink.out);
    }
    const auto rules = play_rules(session);
    // The choices that need the player.
    if (const auto finished = sim::next_breakthrough(*state, play_rules(session)->research, viewer)) {
        const std::string field = tech_name(session, finished->field);
        // With opt.research.repeat_each_tech the field is not finished yet: the new technology is the news (#1692).
        const std::string tech =
            finished->one_by_one ? tech_name(session, kFirstApplicationName + finished->apps.front()) : std::string{};
        sink.add(EventKind::research, EventPlace::none, 0,
                 !tech.empty() ? fmt("{}: {} ({})", tr(session, "New technology", "Neue Technologie"), tech, field)
                 : field.empty()
                     ? tr(session, "A research field is finished.", "Ein Forschungsgebiet ist abgeschlossen.")
                     : fmt("{}: {}", tr(session, "Research finished", "Forschung abgeschlossen"), field),
                 StopCause::question);
    }
    const auto player_byte = [&](std::size_t at) { return session.save->players[session.viewer].raw[at]; };
    if (viewer < static_cast<int>(session.save->players.size()) && player_byte(kTargetFieldByte) == 0 &&
        player_byte(kFirstFieldStateByte) == kFieldKnown) {
        sink.ask(tr(session, "A research field has to be chosen.", "Ein Forschungsgebiet muss gewählt werden."));
    }
    if (sim::pending_picks_again(*state, play_rules(session)->picks_again, viewer)) {
        sink.ask(
            tr(session, "You can choose your race picks again.", "Du kannst deine Volkseigenschaften neu wählen."));
    }
    if (auto offer = save::to_leader_offer_view(*session.save, viewer, play_rules(session)->economy,
                                                play_rules(session)->leaders, session.save_name);
        offer && *offer && !(*offer)->row.no_place) {
        sink.add(
            EventKind::leader, EventPlace::none, 0,
            tr(session, "A leader offers to join your empire.", "Ein Anführer bietet an, dein Reich zu verstärken."),
            StopCause::question);
    }
    if (const auto q = sim::next_colonise_question(*state, viewer, rules->small.fix_settlers_together)) {
        const std::string star = star_name(session, q->star);
        const std::string planet = q->planet != sim::kNoColonisePlanet && q->planet < session.save->planets.size()
                                       ? printed_planet_name(session, q->star, q->planet)
                                       : std::string{};
        std::string text = planet.empty() ? std::string{}
                                          : r_text(session, q->outpost ? kRStringOutpost : kRStringColonise,
                                                   std::array<FormatArg, 1>{std::string_view{planet}});
        if (text.empty()) {
            text = fmt(tr(session, "A ship at {} waits for your order to settle.",
                          "Ein Schiff bei {} wartet auf den Befehl zur Besiedlung."),
                       star);
        }
        sink.add(EventKind::fleet, EventPlace::star, q->star, text, StopCause::question);
    }
    // The windows that only tell: read on a copy, as a player who clicks every one away would.
    // Each loop ends at the length of its table: a guard against a read that does nothing.
    const log::Mark mark{"[read for the message log, on a copy] "};
    sim::TurnState ts = *state;
    ts.movement_shell.nebulae_asked = true;  // nobody reads the trips of this copy
    const auto read = [&](sim::ReadReport::Kind kind, int number, std::uint8_t wordings = 0) {
        return sim::apply_command(ts, *rules,
                                  sim::Command{.player = session.viewer,
                                               .order = sim::ReadReport{.kind = kind,
                                                                        .number = static_cast<std::uint8_t>(number),
                                                                        .wordings = wordings}})
            .ok();
    };
    for (int n = 0; n < ts.num_stars; ++n) {
        const auto report = sim::next_arrival_report(ts, viewer);
        if (!report) {
            break;
        }
        const std::string star = star_name(session, report->star);
        std::string text = e_text(session, kEStringArrival, std::array<FormatArg, 1>{std::string_view{star}});
        if (text.empty()) {
            text = fmt(tr(session, "Ships have arrived at {}.", "Schiffe sind bei {} angekommen."), star);
        }
        sink.add(EventKind::fleet, EventPlace::star, report->star, text, StopCause::arrival);
        if (report->leader >= 0) {
            sink.add(EventKind::leader, EventPlace::star, report->star,
                     fmt(tr(session, "A leader waits at {}.", "Bei {} wartet ein Anführer."), star), StopCause::leader);
        }
        if (!read(sim::ReadReport::Kind::arrival, report->star)) {
            break;
        }
    }
    for (int n = 0; n < ts.leaders.count(); ++n) {
        const auto leader = sim::next_leader_level(ts, viewer);
        if (!leader) {
            break;
        }
        const std::string name = data_name(session, leader_name(ts.leaders, *leader));
        // The window's own sentence (his rank and name); a stripped blank at the front would stand out in the list.
        std::string text = data_name(session, leader_level_sentence(session, static_cast<std::uint8_t>(*leader)));
        text.erase(0, text.find_first_not_of(' ') == std::string::npos ? text.size() : text.find_first_not_of(' '));
        if (text.empty()) {
            text = e_text(session, kEStringLeaderLevel, std::array<FormatArg, 1>{std::string_view{name}});
            text.erase(0, text.find_first_not_of(' ') == std::string::npos ? text.size() : text.find_first_not_of(' '));
        }
        if (text.empty()) {
            text = fmt(tr(session, "{} has reached a new level.", "{} hat eine neue Stufe erreicht."), name);
        }
        sink.add(EventKind::leader, EventPlace::none, 0, text, StopCause::leader);
        if (!read(sim::ReadReport::Kind::leader, *leader)) {
            break;
        }
    }
    for (int n = 0; n < static_cast<int>(ts.spy_reports.size()); ++n) {
        const auto deed = sim::next_spy_deed(ts, viewer);
        if (!deed) {
            break;
        }
        const std::string culprit = race_name(session, deed->other);
        const std::string tech = tech_name(session, kFirstApplicationName + deed->tech);
        const std::string building = tech_name(session, kFirstBuildingName + deed->building);
        const std::uint16_t star =
            deed->planet < session.save->planets.size() ? session.save->planets[deed->planet].star : 0;
        const std::string planet = printed_planet_name(session, star, deed->planet);
        const auto args = [&](std::initializer_list<std::string_view> words) {
            return std::vector<FormatArg>(words.begin(), words.end());
        };
        std::string text;
        if (deed->own) {
            text = deed->sabotage ? r_text(session, kRStringOwnSabotage, args({culprit, building, planet}))
                                  : r_text(session, kRStringOwnTheft, args({tech, culprit}));
            if (deed->framed >= 0) {
                text += r_text(session, kRStringFramed, args({race_name(session, deed->framed)}));
            }
        } else {
            text = deed->sabotage ? r_text(session, kRStringSabotage, args({culprit, building, planet}))
                                  : r_text(session, kRStringTheft, args({culprit, tech}));
        }
        if (text.empty()) {
            text = deed->sabotage
                       ? tr(session, "A spy sabotaged a building.", "Ein Spion hat ein Gebäude sabotiert.")
                       : tr(session, "A spy stole a technology.", "Ein Spion hat eine Technologie gestohlen.");
        }
        const int colony = deed->sabotage && deed->planet < session.save->planets.size()
                               ? static_cast<std::int16_t>(session.save->planets[deed->planet].colony)
                               : -1;
        sink.add(EventKind::spy, colony >= 0 ? EventPlace::colony : EventPlace::none, std::max(colony, 0), text,
                 StopCause::spy);
        if (!read(sim::ReadReport::Kind::spies, deed->record)) {
            break;
        }
    }
    for (int n = 0; n < ts.num_players; ++n) {
        const auto message = sim::next_empire_message(ts, viewer);
        if (!message) {
            break;
        }
        const std::string race = race_name(session, message->empire);
        const bool question = sim::is_proposal_message(message->message);
        sink.add(EventKind::diplomacy, EventPlace::empire, message->empire,
                 fmt(question ? tr(session, "{}: a question for you.", "{}: eine Frage an dich.")
                              : tr(session, "{}: a message for you.", "{}: eine Nachricht für dich."),
                     race),
                 question ? StopCause::question : StopCause::diplomacy);
        const bool done = question
                              ? sim::apply_command(ts, *rules,
                                                   sim::Command{.player = session.viewer,
                                                                .order = sim::AnswerEmpire{.empire = message->empire}})
                                    .ok()
                              : read(sim::ReadReport::Kind::message, message->empire);
        if (!done) {
            break;
        }
    }
    for (int n = 0; n < ts.num_colonies; ++n) {
        const auto colony = sim::next_idle_colony(ts, viewer);
        if (!colony) {
            break;
        }
        const std::string planet = colony_planet(session, ts, *colony);
        sink.add(EventKind::colony, EventPlace::colony, *colony,
                 fmt(tr(session, "{} builds nothing.", "{} baut nichts."), planet), StopCause::question);
        sim::SetBuildQueue trade{.colony = *colony};
        trade.items[0] = sim::kQueueTradeGoods;
        trade.autobuild = ts.colonies.u8(*colony, 0x129) != 0;
        if (!sim::apply_command(ts, *rules, sim::Command{.player = session.viewer, .order = trade}).ok()) {
            break;
        }
    }
    for (int n = 0; n < ts.num_colonies; ++n) {
        const auto colony = sim::next_conquered_colony(ts, viewer);
        if (!colony) {
            break;
        }
        sink.add(EventKind::colony, EventPlace::colony, *colony,
                 tr(session, "Decide about the people of a conquered colony.",
                    "Entscheide über die Bewohner einer eroberten Kolonie."),
                 StopCause::question);
        if (!sim::apply_command(ts, *rules,
                                sim::Command{.player = session.viewer, .order = sim::TreatConquered{.colony = *colony}})
                 .ok()) {
            break;
        }
    }
    add_own_arrivals(session, sink);
    add_foreign_fleets(session, sink);
    return std::move(sink.out);
}

// Takes an event out of the lines the log had before; false when it is not among them. Compared as a save holds it.
bool take_known_line(std::vector<std::string>& known, const TurnEvent& event) {
    const auto words = [](TurnEvent e) {
        e.place = EventPlace::none;  // a place may be gone since
        e.number = 0;
        return event_to_line(e);
    };
    // A log of a version before holds a long message as one line, cut.
    if (const auto whole = std::ranges::find(known, words(event)); whole != known.end()) {
        known.erase(whole);
        return true;
    }
    // A long message stands in the log in parts: it is known when all of them are.
    std::vector<std::string> left = known;
    for (std::string& text : message_parts(event.text)) {
        TurnEvent part = event;
        part.text = std::move(text);
        const auto at = std::ranges::find(left, words(part));
        if (at == left.end()) {
            return false;
        }
        left.erase(at);
    }
    known = std::move(left);
    return true;
}

namespace {
// Puts the collected events into the log of the session (the one empire at the computer).
void record_collected(Session& session) {
    CollectedTurn turn = collect_turn_events(session);
    session.news_events.clear();
    // What the player may not know never enters: a message about a place he does not know has no place.
    const auto view = session_galaxy_view(session);  // one for all messages: a view costs some milliseconds (#2096)
    if (view) {
        for (CollectedEvent& e : turn.events) {
            if (e.event.place != EventPlace::none && !event_place_known(session, *view, e.event)) {
                e.event.place = EventPlace::none;
                e.event.number = 0;
            }
        }
    }
    for (CollectedEvent& e : turn.events) {
        anchor_place(session, view ? &*view : nullptr, e.event);
    }
    session.log.seen_fleets = std::move(turn.fleets_now);
    OPENMOO2_LOG_DEBUG("app", "events of the turn: {} collected, {} fleets at own colonies", turn.events.size(),
                       session.log.seen_fleets.size());
    session.log.set_limit(message_limit(session, session.log.size()));
    // Who sat down, saved and sits down again after loading has the lines of this turn already.
    std::vector<std::string> known;
    for (TurnEvent e : session.log.events()) {
        e.place = EventPlace::none;
        e.number = 0;
        known.push_back(event_to_line(e));
    }
    for (CollectedEvent& e : turn.events) {
        if (e.logged && session.comforts.message_log && !take_known_line(known, e.event)) {
            session.log.add(e.event);
        }
        session.run.pending.push_back({e.cause, std::move(e.event.text), std::move(e.event.typed)});
    }
}

// A turn nobody records. The Remake still takes the fleets that stand there now (#2224): else a later run of turns,
// or the log switched on again, tells them as new.
void forget_turn(Session& session) {
    session.news_events.clear();
    if (session.program_is_remake()) {
        note_known_fleets(session);
    }
}
}  // namespace

// The automatic save at the start of a turn went to the second place (kClosedSaveName): nothing is lost, so one line in
// the message list is enough.
void tell_second_place(Session& session) {
    if (!session.comforts.message_log || !session.save || human_empires(session) != 1) {
        return;
    }
    session.log.add({.turn = static_cast<std::int32_t>(save::full_stardate(*session.save) + 1 - kFirstStardate),
                     .text = tr(session,
                                "The automatic save is in the file CLOSED: slot 10 was not free. CONTINUE in the main "
                                "menu finds it.",
                                "Der automatische Spielstand liegt in der Datei CLOSED: Platz 10 war nicht frei. "
                                "FORTSETZEN im Hauptmenü findet ihn.")});
}

// The recording is too large for a save from now on. It is lost with the running program only, and the game itself with
// nothing: one line in the message list, too, under the turn that has just ended.
void tell_replay_too_large(Session& session) {
    // Switched off, nobody can watch it and no new one begins (#989). Asked last: it says yes only once.
    if (!session.comforts.message_log || !session.comforts.replays || !session.save || human_empires(session) != 1 ||
        !session.replay.outgrown()) {
        return;
    }
    session.log.add(
        {.turn = static_cast<std::int32_t>(save::full_stardate(*session.save) - kFirstStardate),
         .text = tr(session,
                    "The recording of this game has become too large to be saved with it. You can watch it "
                    "until you leave the program; after the next load a new one begins. The game itself is "
                    "saved as always.",
                    "Die Aufzeichnung dieses Spiels ist zu groß geworden, um mit ihm gespeichert zu werden. "
                    "Du kannst sie ansehen, bis du das Programm verlässt; nach dem nächsten Laden beginnt "
                    "eine neue. Das Spiel selbst wird wie immer gespeichert.")});
}

// Fills the log and the run's stop list; skipped with several humans or when nobody asks.
void record_turn_events(Session& session) {
    session.run.pending.clear();
    // Several humans: the turn's end is for all of them, so each one's log is filled when he sits down. The game still
    // is one for several when the turn has left one of them: the session's log is that of whoever ended the turn
    // (#598).
    if (hotseat_game(session) || human_empires(session) > 1) {
        session.news_events.clear();
        return;  // each one's own log hears of it when they sit down
    }
    if (!session.comforts.message_log && !session.run.active) {
        forget_turn(session);
        return;  // nobody asks for it
    }
    record_collected(session);
}

// The same for one human of a hot seat when they sit down.
void record_seat_events(Session& session) {
    session.run.pending.clear();
    if (!session.comforts.message_log) {
        forget_turn(session);
        return;
    }
    record_collected(session);
    session.run.pending.clear();  // running turns is off with several humans
}

}  // namespace openmoo2::app
