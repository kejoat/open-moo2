// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The messages of a network game as bytes (net_messages.hpp). Each `..._fields` describes one part once: with a
// WireWriter it writes, with a WireReader it reads and checks. The limits are far above what a game has and far below
// what would hurt.
#include "openmoo2/app/net_messages.hpp"

#include <algorithm>
#include <format>
#include <limits>
#include <string_view>
#include <type_traits>
#include <utility>

#include "battle_questions.hpp"
#include "openmoo2/app/replay_record.hpp"
#include "openmoo2/core/rule_changes.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/colony_view.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/info_view.hpp"

namespace openmoo2::app {
namespace {

using net::Ref;
using net::Signs;
using net::WireReader;
using net::WireWriter;

constexpr std::string_view kMagic = "OpenMOO2";
constexpr std::int64_t kMostTech = 999;      // technologies and research fields; the texts have fewer
constexpr std::int64_t kMostWord = 0xFFFF;   // numbers of texts
constexpr std::int64_t kMostSide = 63;       // empires, monsters and the other sides of a battle
constexpr std::int64_t kMostEntry = 0x3FFF;  // entries of a text archive
constexpr std::int64_t kNone = -1;
constexpr std::int64_t kMostColony = sim::kMostColonySlots - 1;
constexpr std::int64_t kMostPlanet = 5 * std::int64_t{save::kMaxGameStarSlots} - 1;
constexpr std::int64_t kMostStar = 0xFFFF;  // a colony that no star has is told with this number
constexpr std::int64_t kMostEmpire = sim::kMostEmpires - 1;
constexpr std::size_t kMostName = 64;       // of an empire, star, leader
constexpr std::size_t kMostSentence = 512;  // of a refusal, a box of the turn
constexpr std::size_t kMostId = 80, kMostVersion = 32, kHash = 64;
constexpr std::size_t kMostMods = 200, kMostSwitches = 512;  // as many mods as the window lists
constexpr std::size_t kMostRaceChanges = 200;                // the tables of the races have fewer numbers
constexpr std::size_t kMostTechs = 1000, kMostOffers = 512;
constexpr std::size_t kMostPlayed = kMostPlayedTurns;
constexpr std::size_t kMostOwnLines = 8192;  // of each kind, as HostTable takes them

constexpr std::int64_t kIntMin = std::numeric_limits<std::int32_t>::min();
constexpr std::int64_t kIntMax = std::numeric_limits<std::int32_t>::max();

// ---- small parts ----

template <class Wire>
void any_int(Wire& w, Ref<Wire, int> n, std::string_view what) {
    w.whole(n, kIntMin, kIntMax, what);
}
// A number of a record, or -1.
template <class Wire>
void link(Wire& w, Ref<Wire, int> n, std::int64_t most, std::string_view what) {
    w.whole(n, kNone, most, what);
}
template <class Wire>
void maybe_number(Wire& w, Ref<Wire, std::optional<int>> n, std::int64_t least, std::int64_t most,
                  std::string_view what) {
    w.maybe(n, what, [least, most, what](Wire& in, Ref<Wire, int> v) { in.whole(v, least, most, what); });
}
template <class Wire>
void maybe_name(Wire& w, Ref<Wire, std::optional<std::string>> name, std::string_view what) {
    w.maybe(name, what, [what](Wire& in, Ref<Wire, std::string> v) { in.words(v, kMostName, what); });
}
template <class Wire>
void techs(Wire& w, Ref<Wire, std::vector<std::uint16_t>> list, std::size_t most, std::string_view what) {
    w.list(list, most, what, [what](Wire& in, Ref<Wire, std::uint16_t> t) { in.whole(t, 0, kMostTech, what); });
}
template <class Wire>
void tech_ints(Wire& w, Ref<Wire, std::vector<int>> list, std::string_view what) {
    w.list(list, kMostTechs, what, [what](Wire& in, Ref<Wire, int> t) { in.whole(t, 0, kMostTech, what); });
}
using TechPairs = std::vector<std::pair<std::uint16_t, std::uint16_t>>;
template <class Wire>
void tech_pairs(Wire& w, Ref<Wire, TechPairs> list, std::string_view what) {
    w.list(list, kMostOffers, what, [what](Wire& in, Ref<Wire, std::pair<std::uint16_t, std::uint16_t>> p) {
        in.whole(p.first, 0, kMostTech, what);
        in.whole(p.second, 0, kMostTech, what);
    });
}

// ---- hello, list, seat, reply, turn ----

// "" or 64 hexadecimal digits.
bool is_number_of_file(std::string_view text) {
    return text.empty() || (text.size() == kHash && std::ranges::all_of(text, [](char c) {
                                return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
                            }));
}
// Ids, versions and numbers stand in sentences for the player: nothing that could look like something else.
bool is_plain(std::string_view text) {
    return std::ranges::all_of(text, [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '.' || c == '-' ||
               c == '_' || c == '+';
    });
}
template <class Wire>
void plain(Wire& w, Ref<Wire, std::string> text, std::size_t most, std::string_view what) {
    w.exact(text, most, Signs::printed, what);
    if (w.ok() && !is_plain(text)) {
        w.fail(std::format("{} has a sign that no such name has", what));
    }
}
template <class Wire>
void hello_fields(Wire& w, Ref<Wire, Hello> hello) {
    w.whole(hello.form, "form");
    plain(w, hello.version, kMostVersion, "version");
    plain(w, hello.build, kMostVersion, "build");
}

template <class Wire>
void file_number(Wire& w, Ref<Wire, std::string> text, std::string_view what) {
    w.exact(text, kHash, Signs::printed, what);
    if (w.ok() && !is_number_of_file(text)) {
        w.fail(std::format("{} is no such number", what));
    }
}
template <class Wire>
void part_fields(Wire& w, Ref<Wire, ListedPart> part) {
    plain(w, part.id, kMostId, "id");
    plain(w, part.version, kMostVersion, "version of a part");
    file_number(w, part.sha256, "number of a part");
}
template <class Wire>
void list_fields(Wire& w, Ref<Wire, GameList> list) {
    plain(w, list.version, kMostVersion, "version");
    plain(w, list.build, kMostVersion, "build");
    plain(w, list.ruleset, kMostId, "rule set");
    file_number(w, list.rules_hash, "number of the rules");
    w.list(list.mods, kMostMods, "mods", [](Wire& in, Ref<Wire, ListedPart> part) { part_fields(in, part); });
    w.maybe(list.campaign, "campaign", [](Wire& in, Ref<Wire, ListedPart> part) { part_fields(in, part); });
    file_number(w, list.data_number, "number of the data");
    w.list(list.options, kMostSwitches, "switches",
           [](Wire& in, Ref<Wire, std::string> id) { plain(in, id, kMostId, "switch"); });
    file_number(w, list.game_rules_hash, "number of the game's rules");
}

template <class Wire>
void turn_fields(Wire& w, Ref<Wire, TurnWord> turn) {
    const auto one = [](Wire& in, Ref<Wire, std::uint8_t> empire) { in.whole(empire, 0, kMostEmpire, "empire"); };
    w.whole(turn.game, "game");
    w.whole(turn.stardate, "date");
    w.flag(turn.running, "running");
    w.list(turn.missing, sim::kMostEmpires, "missing", one);
    w.maybe(turn.playing, "playing", one);
    w.maybe(turn.asked, "asked", one);
    w.list(turn.gone, sim::kMostEmpires, "gone", one);
    w.list(turn.stand_in, sim::kMostEmpires, "played for", one);
    w.list(turn.fallen, sim::kMostEmpires, "fallen", one);
    w.maybe(turn.seconds, "seconds", [](Wire& in, Ref<Wire, std::uint32_t> s) { in.whole(s, "seconds"); });
    w.flag(turn.over, "over");
    w.flag(turn.gathers, "gathers");
    w.whole(turn.heard, "question with his answer");
}

template <class Wire>
void seat_fields(Wire& w, Ref<Wire, SeatWord> seat) {
    w.maybe(seat.empire, "empire",
            [](Wire& in, Ref<Wire, sim::PlayerId> empire) { in.whole(empire, 0, kMostEmpire, "empire"); });
    w.block(seat.secret, "secret");
    w.list(seat.played, kMostPlayed, "turns played for him",
           [](Wire& in, Ref<Wire, std::uint32_t> date) { in.whole(date, "date"); });
    w.maybe(seat.turn, "turn", [](Wire& in, Ref<Wire, TurnWord> turn) { turn_fields(in, turn); });
}

template <class Wire>
void reply_fields(Wire& w, Ref<Wire, NetReply> reply) {
    w.whole(reply.number, "number");
    any_int(w, reply.answer.first, "answer");
    any_int(w, reply.answer.second, "second answer");
}

// ---- the room ----

template <class Wire>
void letters_field(Wire& w, Ref<Wire, DataLanguage> letters) {
    w.choice(letters, DataLanguage::italian, "letters");
}
template <class Wire>
void room_seat_fields(Wire& w, Ref<Wire, RoomWord::Seat> seat) {
    w.whole(seat.number, 0, kMostEmpire, "seat");
    w.choice(seat.who, RoomWord::Who::gone, "who sits there");
    w.flag(seat.chosen, "chosen");
    w.words(seat.name, kMostName, "name");
    w.words(seat.race, kMostName, "race");
    w.whole(seat.race_picture, 0, sim::kRaceCount - 1, "picture of the race");
    w.whole(seat.banner, 0, kMostEmpire, "banner");
}
template <class Wire>
void new_game_fields(Wire& w, Ref<Wire, RoomWord::Game> game) {
    w.whole(game.settings.difficulty, 0, sim::kDifficultyCount - 1, "difficulty");
    w.whole(game.settings.galaxy_size, 0, sim::kGalaxySizeCount - 1, "size of the galaxy");
    w.whole(game.settings.galaxy_age, 0, sim::kGalaxyAgeCount - 1, "age of the galaxy");
    w.whole(game.settings.players, sim::kMinPlayers, sim::kMostPlayers, "empires");
    w.whole(game.settings.tech_level, 0, sim::kTechLevelCount - 1, "technology");
    w.flag(game.settings.random_events, "events");
    w.flag(game.settings.antarans, "invaders");
    w.flag(game.settings.random_players, "random number of empires");
    w.list(game.race_changes, kMostRaceChanges, "numbers of the races", [](Wire& in, Ref<Wire, std::string> line) {
        in.exact(line, kMostId, Signs::printed, "number of the races");
    });
}
template <class Wire>
void room_fields(Wire& w, Ref<Wire, RoomWord> room) {
    w.list(room.seats, sim::kMostEmpires, "seats",
           [](Wire& in, Ref<Wire, RoomWord::Seat> seat) { room_seat_fields(in, seat); });
    w.whole(room.you, 0, kMostEmpire, "his seat");
    w.whole(room.computers, 0, sim::kMostEmpires, "computer players");
    w.maybe(room.game, "new game", [](Wire& in, Ref<Wire, RoomWord::Game> game) { new_game_fields(in, game); });
    letters_field(w, room.letters);
    w.whole(room.heard, "his choice");
    w.choice(room.verdict, GameToBe::Verdict::no_seat, "what came of it");
}

template <class Wire>
void choice_word_fields(Wire& w, Ref<Wire, ChoiceWord> choice) {
    w.whole(choice.number, "number");
    w.whole(choice.chosen.race, "race");
    w.whole(choice.chosen.banner, "banner");
    w.exact(choice.chosen.ruler_name, kMostName, Signs::printed, "name");
    w.exact(choice.chosen.custom_name, kMostName, Signs::printed, "name of the race");
    w.maybe(choice.chosen.custom_picks, "picks", [](Wire& in, Ref<Wire, sim::PickBlock> picks) {
        for (auto& pick : picks) {
            in.whole(pick, "pick");
        }
    });
    letters_field(w, choice.letters);
}

// ---- requests ----

enum class Asks : std::uint8_t { sit, order, preview, talk, mark, back, keep, done };

template <class Wire>
void own_line_fields(Wire& w, Ref<Wire, OwnLines> own) {
    const auto lines = [&w](Ref<Wire, std::vector<std::string>> list, std::string_view what) {
        w.list(list, kMostOwnLines, what, [what](Wire& in, Ref<Wire, std::string> line) {
            in.exact(line, save::kRemakeMaxLine, Signs::line, what);
        });
    };
    lines(own.log, "log");
    lines(own.notes, "notes");
    lines(own.waits, "waiting items");
    lines(own.scouts, "exploring ships");
}

// A text the computer that decides checks: one that no order or name can be goes as an empty one, which it refuses as
// well.
void asked_text(WireWriter& w, const std::string& text, std::size_t most, std::string_view what) {
    const bool possible = text.size() <= most && net::signs_allowed(text, Signs::printed);
    w.exact(possible ? text : std::string{}, most, Signs::printed, what);
}
void asked_text(WireReader& r, std::string& text, std::size_t most, std::string_view what) {
    r.exact(text, most, Signs::printed, what);
}

template <class Wire>
void mark_fields(Wire& w, Ref<Wire, ScreenMark> mark) {
    w.choice(mark.kind, ScreenMark::Kind::home_star, "mark");
    w.whole(mark.number, "number of the mark");
    w.whole(mark.value, "value of the mark");
    asked_text(w, mark.name, kMostName, "name");
}

// What of the request follows its kind.
template <class Wire, class What>
void what_fields(Wire& w, What& what) {
    using T = std::remove_const_t<What>;
    if constexpr (std::is_same_v<T, Request::Order> || std::is_same_v<T, Request::Preview>) {
        asked_text(w, what.text, sim::kMostOrderText, "order");
    } else if constexpr (std::is_same_v<T, Request::Talk>) {
        w.whole(what.other, "empire");
    } else if constexpr (std::is_same_v<T, Request::Mark>) {
        mark_fields(w, what.mark);
    } else if constexpr (std::is_same_v<T, Request::Back>) {
        w.whole(what.to, "back to");
    } else if constexpr (std::is_same_v<T, Request::Keep> || std::is_same_v<T, Request::Done>) {
        own_line_fields(w, what.own);
    } else {
        static_assert(std::is_same_v<T, Request::Sit>);
        w.whole(what.game, "game");
        w.whole(what.stardate, "date");
    }
}

// The oldest messages of the log go until the lines fit into their message.
void fit(OwnLines& own) {
    constexpr std::size_t kLine = 4;  // the length of each stands before it
    const auto size = [](const std::vector<std::string>& lines) {
        std::size_t sum = 0;
        for (const std::string& line : lines) {
            sum += line.size() + kLine;
        }
        return sum;
    };
    const std::size_t room = largest_message(NetKind::own_lines) - 64;
    const std::size_t others = size(own.notes) + size(own.waits) + size(own.scouts);
    std::size_t log = size(own.log);
    std::size_t gone = 0;
    while (gone < own.log.size() && (others + log > room || own.log.size() - gone > kMostOwnLines)) {
        log -= own.log[gone].size() + kLine;
        ++gone;
    }
    own.log.erase(own.log.begin(), own.log.begin() + static_cast<std::ptrdiff_t>(gone));
}

// ---- answers ----

template <class Wire>
void result_fields(Wire& w, Ref<Wire, sim::CommandResult> r) {
    using sim::CommandRefusal;
    w.choice(r.refusal, CommandRefusal::no_free_colony, "refusal");
    w.words(r.message, kMostSentence, "sentence");
    any_int(w, r.bc, "BC");
    w.choice(r.rest, CommandRefusal::no_free_colony, "refusal of the rest");
    any_int(w, r.production, "production");
    any_int(w, r.answer, "answer");
    w.whole(r.reply, 0, kMostWord, "reply");
    w.whole(r.offer_kind, 0, 15, "kind of the offer");
    any_int(w, r.offer_bc, "BC of the offer");
    w.whole(r.offer_tech, kNone, kMostWord, "technology of the offer");
    w.whole(r.offer_star, kNone, kMostWord, "star of the offer");
    any_int(w, r.offer_tribute, "tribute of the offer");
    w.list(r.technologies, kMostTechs, "learned", [](Wire& in, Ref<Wire, sim::CommandResult::Learned> l) {
        in.whole(l.ship, "ship");
        in.whole(l.app, 0, kMostTech, "technology");
    });
    w.whole(r.offer_heading, 0, 1, "heading of the offer");
    w.whole(r.reply_wording, "wording");
    w.whole(r.offer_wording, "wording of the offer");
    w.maybe(r.farewell_wording, "wording of the goodbye",
            [](Wire& in, Ref<Wire, std::uint32_t> n) { in.whole(n, "wording of the goodbye"); });
    w.maybe(r.exchange_lines, "exchange", [](Wire& in, Ref<Wire, TechPairs> p) { tech_pairs(in, p, "exchange"); });
    techs(w, r.exchange_lines_gone, kMostOffers, "lines of the exchange");
    w.flag(r.treaty_kept, "treaty kept");
}

template <class Wire>
void talk_fields(Wire& w, Ref<Wire, TalkOffer> t) {
    const auto flags = [&w](auto& list, std::string_view what) {
        for (auto& on : list) {
            w.flag(on, what);
        }
    };
    const auto stars = [&w](Ref<Wire, std::vector<std::uint8_t>> list, std::string_view what) {
        w.list(list, save::kMaxGameStarSlots, what, [what](Wire& in, Ref<Wire, std::uint8_t> s) { in.whole(s, what); });
    };
    w.flag(t.talks, "talks");
    w.flag(t.dislikes, "dislikes");
    w.whole(t.refusal_message, "refusal");
    std::uint8_t entries = static_cast<std::uint8_t>(std::min(t.entry_count, sim::kAudienceEntries));
    w.whole(entries, 0, sim::kAudienceEntries, "entries");
    if constexpr (!Wire::kWrites) {
        t.entry_count = entries;
    }
    w.block(t.messages, "messages");
    flags(t.enabled, "entry");
    flags(t.treaty_enabled, "treaty");
    flags(t.break_enabled, "break");
    auto& o = t.offers;
    flags(o.demand, "demand");
    for (auto& empires : o.demand_empires) {
        w.list(empires, sim::kMostEmpires, "empires",
               [](Wire& in, Ref<Wire, std::uint8_t> e) { in.whole(e, 0, kMostEmpire, "empire"); });
    }
    techs(w, o.demand_techs, kMostOffers, "technologies to demand");
    flags(o.gift, "gift");
    techs(w, o.gift_techs, kMostOffers, "technologies to give");
    w.list(o.gift_money, kMostOffers, "money", [](Wire& in, Ref<Wire, std::int32_t> m) { any_int(in, m, "money"); });
    stars(o.demand_systems, "systems to demand");
    stars(o.gift_systems, "systems to give");
    tech_pairs(w, o.exchange, "exchange");
    techs(w, t.request_techs, kMostOffers, "technologies to choose");
}

template <class Wire>
void story_fields(Wire& w, Ref<Wire, sim::StoryArgs> a) {
    link(w, a.subject, kMostSide, "subject");
    link(w, a.second, kMostSide, "second");
    maybe_number(w, a.colony, kNone, kMostColony, "colony");
    maybe_number(w, a.n1, kIntMin, kIntMax, "number");
    maybe_number(w, a.n2, kIntMin, kIntMax, "second number");
    maybe_number(w, a.field, kNone, kMostTech, "field");
    maybe_number(w, a.leader_empire, kNone, kMostSide, "empire of the leader");
    maybe_number(w, a.leader_record, kNone, 255, "leader");
    maybe_number(w, a.star, kNone, kMostStar, "star");
    maybe_number(w, a.tech1, kNone, kMostTech, "technology");
    maybe_number(w, a.tech2, kNone, kMostTech, "second technology");
}

// Only what the news of a person at another computer have (only_what_is_told()): the rest of an item stays 0.
template <class Wire>
void told_fields(Wire& w, Ref<Wire, NewsTold> told) {
    auto& i = told.item;
    w.whole(i.slot, 0, 255, "slot");
    w.whole(i.kind, 0, 255, "kind");
    w.whole(i.intro_entry, 0, kMostEntry, "entry of the headline");
    w.whole(i.story_entry, 0, kMostEntry, "entry of the story");
    story_fields(w, i.args);
    auto& n = told.names;
    maybe_name(w, n.subject_race, "race");
    maybe_name(w, n.second_race, "second race");
    maybe_name(w, n.leader_of_empire, "ruler");
    maybe_name(w, n.leader_record, "leader");
    maybe_name(w, n.star, "star");
    maybe_name(w, n.colony_star, "star of the colony");
    w.whole(n.colony_place, 0, 255, "place of the planet");
    w.list(told.ranking, sim::kMostEmpires, "ranking",
           [](Wire& in, Ref<Wire, std::string> race) { in.words(race, kMostName, "race"); });
}

template <class Wire>
void news_fields(Wire& w, Ref<Wire, SeatNews> news) {
    constexpr std::size_t kMostNews = 256, kMostReports = 256, kMostBox = 2 * kMostName + 8;
    w.flag(news.first_look, "first look");
    w.flag(news.reports_open, "reports");
    w.maybe(news.news.invaders, "invaders", [](Wire& in, Ref<Wire, sim::InvaderNotice> notice) {
        in.flag(notice.room, "room");
        in.whole(notice.line, 0, kMostEntry, "line");
    });
    w.list(news.news.items, kMostNews, "news", [](Wire& in, Ref<Wire, NewsTold> told) { told_fields(in, told); });
    w.list(news.reports, kMostReports, "boxes", [](Wire& in, Ref<Wire, std::string> text) {
        in.words(text, kMostBox, "box", kLostPlanetMark);
        if (in.ok() && !is_lost_planet_box(text)) {
            in.fail("a box that is none");
        }
    });
    auto& ships = news.new_ships;
    w.whole(ships.command_points, "command points");
    w.whole(ships.command_used, "command points in use");
    w.whole(ships.income, "income");
    w.list(ships.leaving, static_cast<std::size_t>(sim::kMostShipSlots), "ships",
           [](Wire& in, Ref<Wire, Session::NewShipsCount::Leaving> l) {
               in.whole(l.ship, 0, sim::kMostShipSlots - 1, "ship");
               in.whole(l.star, "star");
               in.whole(l.order, "order");
           });
}

// ---- the copy ----

using Check = std::array<std::uint8_t, 8>;  // not an empire
Check check_of(std::span<const std::uint8_t> bytes) {
    Sha256 sha;
    sha.update(bytes);
    const Sha256Digest whole = sha.finish();
    Check out{};
    std::copy_n(whole.begin(), out.size(), out.begin());
    return out;
}
// The pairs of a patch take a little more than the bytes in it.
constexpr std::size_t kMostPatch = kMostCopy + (std::size_t{1} << 20U);

void copy_fields(WireWriter& w, const std::vector<std::uint8_t>& copy, CopyMemory& memory) {
    w.flag(!copy.empty(), "copy");
    if (copy.empty()) {
        return;
    }
    if (copy.size() > kMostCopy) {
        w.fail(std::format("a copy of {} bytes, at most {}", copy.size(), kMostCopy));
        return;
    }
    std::vector<std::uint8_t> before = memory.last;
    before.resize(copy.size(), 0);
    ReplayBytes patch = replay_patch(before, copy);
    ReplayBytes whole = replay_patch(std::vector<std::uint8_t>(copy.size(), 0), copy);
    const bool from_last = patch.size() < whole.size();
    w.whole(static_cast<std::uint32_t>(copy.size()), "bytes of the copy");
    w.flag(from_last, "from the last copy");
    w.block(check_of(copy), "check of the copy");
    w.bytes(from_last ? patch : whole, kMostPatch, "changes");
}
void copy_fields(WireReader& r, std::vector<std::uint8_t>& copy, CopyMemory& memory) {
    bool there = false;
    r.flag(there, "copy");
    if (!there) {
        return;
    }
    std::uint32_t size = 0;
    bool from_last = false;
    Check check{};
    net::Bytes patch;
    r.whole(size, 1, kMostCopy, "bytes of the copy");
    r.flag(from_last, "from the last copy");
    r.block(check, "check of the copy");
    r.bytes(patch, kMostPatch, "changes");
    if (!r.ok()) {
        return;
    }
    std::vector<std::uint8_t> game = from_last ? memory.last : std::vector<std::uint8_t>{};
    game.resize(size, 0);  // at most kMostCopy, whatever the message says
    if (!apply_replay_patch(game, patch) || check_of(game) != check) {
        r.fail("the changes do not give the copy that was announced");
        return;
    }
    copy = std::move(game);
}

// Both ends remember the copy once its message is whole.
void remember(CopyMemory& memory, const std::vector<std::uint8_t>& copy) {
    if (!copy.empty()) {
        memory.last = copy;
    }
}

template <class Wire>
void answer_fields(Wire& w, Ref<Wire, Answer> a, CopyMemory& memory) {
    w.whole(a.number, "number");
    w.choice(a.code, Answer::Code::out_of_step, "code");
    result_fields(w, a.result);
    w.flag(a.drew, "drew");
    w.flag(a.all_done, "all done");
    w.flag(a.first_time, "first time");
    w.maybe(a.news, "news", [](Wire& in, Ref<Wire, SeatNews> news) { news_fields(in, news); });
    w.maybe(a.talk, "talk", [](Wire& in, Ref<Wire, TalkOffer> talk) { talk_fields(in, talk); });
    copy_fields(w, a.copy, memory);
}

// ---- questions ----

template <class Wire>
void choice_fields(Wire& w, Ref<Wire, sim::ColonyChoice> c) {
    link(w, c.colony, kMostColony, "colony");
    link(w, c.attacker, kMostSide, "attacker");
    w.whole(c.stage, 0, 9, "stage");
    any_int(w, c.bombs, "bombs");
    any_int(w, c.troops, "troops");
    w.flag(c.converter, "converter");
    for (auto& n : c.attackers) {
        any_int(w, n, "troops of the attacker");
    }
    for (auto& n : c.defenders) {
        any_int(w, n, "troops of the defender");
    }
    w.choice(c.mind_control, sim::MindControlRefusal::owner_immune, "mind control");
}

template <class Wire>
void colony_told_fields(Wire& w, Ref<Wire, ColonyTold> t) {
    w.whole(t.buildings, 0, 255, "number of buildings");
    w.whole(t.shield, kNone, 255, "shield");
    w.whole(t.job, 0, 3, "work");
    w.flag(t.better_tanks, "better tanks");
    w.flag(t.better_infantry, "better infantry");
}

template <class Wire>
void ground_told_fields(Wire& w, Ref<Wire, GroundTold> t) {
    w.words(t.officer, kMostName, "officer");
    w.flag(t.ship_officer, "officer of a ship");
    w.whole(t.level, 0, 255, "level of the officer");
    w.flag(t.better_tanks, "better tanks");
    w.flag(t.better_infantry, "better infantry");
}

// The weights and sums of the council are numbers of 16 bits.
template <class Wire>
void council_fields(Wire& w, Ref<Wire, CouncilTold> c) {
    constexpr std::int64_t kMostVotes = 0x7FFF;
    for (std::size_t n = 0; n < c.candidate.size(); ++n) {
        w.whole(c.candidate[n], 0, kMostEmpire, "candidate");
        w.whole(c.candidate_votes[n], 0, kMostVotes, "votes of the candidate");
        w.whole(c.tally[n], 0, kMostVotes, "votes counted");
    }
    w.whole(c.total, 0, kMostVotes, "votes");
    w.whole(c.weight, 0, kMostVotes, "own votes");
    w.whole(c.stardate, 0, kIntMax, "date");
    w.list(c.voters, sim::kMostEmpires, "voters", [](Wire& in, Ref<Wire, CouncilTold::Voter> v) {
        in.whole(v.empire, 0, kMostEmpire, "voter");
        in.whole(v.votes, 0, kMostVotes, "votes of the voter");
        in.whole(v.vote, 0, 2, "vote");
    });
}

template <class Wire>
void summary_fields(Wire& w, Ref<Wire, sim::CombatSummary> s) {
    link(w, s.attacker, kMostSide, "attacker");
    link(w, s.defender, kMostSide, "defender");
    link(w, s.star, kMostStar, "star");
    link(w, s.colony, kMostColony, "colony");
    link(w, s.planet, kMostPlanet, "planet");
    any_int(w, s.result, "result");
    const auto counts = [&w](auto& list) {
        for (auto& n : list) {
            w.whole(n, 0, kMostWord, "ships");
        }
    };
    counts(s.attacker_start);
    counts(s.attacker_killed);
    counts(s.defender_start);
    counts(s.defender_killed);
    w.whole(s.extra_class, kNone, 255, "class");
    w.flag(s.extra_alive, "base stands");
    w.whole(s.flags_start, 0, 255, "defences");
    w.whole(s.flags_end, 0, 255, "defences at the end");
}

// Field by field for each kind of window, as door_host.cpp puts it together: what is new in a question stays at home
// until somebody adds it at both places.
template <class Wire>
void question_fields(Wire& w, Ref<Wire, BattleQuestion> q) {
    using Kind = BattleQuestion::Kind;
    w.choice(q.kind, Kind::council, "kind of the question");
    w.flag(q.told, "told");
    switch (q.kind) {
        case Kind::target:
        case Kind::monster:
            link(w, q.star, kMostStar, "star");
            link(w, q.human, kMostEmpire, "human");
            break;
        case Kind::noncombat:
            link(w, q.human, kMostEmpire, "human");
            break;
        case Kind::choice:
        case Kind::bombing:
            choice_fields(w, q.choice);
            w.maybe(q.colony_told, "colony", [](Wire& in, Ref<Wire, ColonyTold> t) { colony_told_fields(in, t); });
            break;
        case Kind::invasion:
            link(w, q.colony, kMostColony, "colony");
            link(w, q.attacker, kMostSide, "attacker");
            w.flag(q.won, "won");
            w.block(q.replay.attacker, "troops of the attacker");
            w.block(q.replay.defender, "troops of the defender");
            link(w, q.replay.planet, kMostPlanet, "planet");
            w.maybe(q.ground_told, "sides", [](Wire& in, Ref<Wire, std::array<GroundTold, 2>> sides) {
                for (auto& side : sides) {
                    ground_told_fields(in, side);
                }
            });
            break;
        case Kind::attacked:
            link(w, q.star, kMostStar, "star");
            link(w, q.colony, kMostColony, "colony");
            link(w, q.attacker, kMostSide, "attacker");
            link(w, q.defender, kMostSide, "defender");
            break;
        case Kind::report:
            link(w, q.star, kMostStar, "star");
            link(w, q.colony, kMostColony, "colony");
            w.flag(q.after_notice, "after the notice");
            summary_fields(w, q.summary);
            break;
        case Kind::film:
            w.choice(q.film.kind, sim::BattleFilm::Kind::invaders_home, "film");
            link(w, q.film.empire, kMostEmpire, "empire");
            w.flag(q.film.officer, "officer");
            tech_ints(w, q.film.techs, "technologies");
            break;
        case Kind::bombed:
            link(w, q.colony, kMostColony, "colony");
            link(w, q.attacker, kMostSide, "attacker");
            w.block(q.record, "record");
            break;
        case Kind::speech:
            link(w, q.attacker, kMostSide, "attacker");
            link(w, q.defender, kMostSide, "defender");
            w.whole(q.message, 0, kMostWord, "message");
            break;
        case Kind::captured:
            link(w, q.colony, kMostColony, "colony");
            link(w, q.attacker, kMostSide, "attacker");
            tech_ints(w, q.techs, "technologies");
            break;
        case Kind::council:
            link(w, q.human, kMostEmpire, "human");
            council_fields(w, q.council);
            break;
    }
}

// ---- both directions ----

NetBytes written(WireWriter& w, NetKind kind) {
    if (!w.ok()) {
        return Unexpected<std::string>{w.fault()};
    }
    net::Bytes out = w.take();
    if (out.size() > largest_message(kind)) {
        return Unexpected<std::string>{std::format("a message of kind {} has {} bytes, at most {}",
                                                   static_cast<int>(kind), out.size(), largest_message(kind))};
    }
    return out;
}
template <class T>
NetRead<T> taken(WireReader& r, T value) {
    r.end();
    if (!r.ok()) {
        return Unexpected<std::string>{r.fault()};
    }
    return value;
}

// A message whose fields need nothing else.
template <class T, class Fields>
NetBytes write_plain(const T& value, NetKind kind, Fields fields) {
    WireWriter w;
    fields(w, value);
    return written(w, kind);
}
template <class T, class Fields>
NetRead<T> read_plain(std::span<const std::uint8_t> bytes, Fields fields) {
    WireReader r(bytes);
    T value{};
    fields(r, value);
    return taken(r, std::move(value));
}

}  // namespace

std::size_t largest_message(NetKind kind) noexcept {
    constexpr std::size_t kKilo = 1024;
    switch (kind) {
        case NetKind::hello:
        case NetKind::seat:
        case NetKind::reply:
        case NetKind::turn:
        case NetKind::choice:
            return kKilo;
        case NetKind::list:
        case NetKind::room:
            return 64 * kKilo;
        case NetKind::request:
            return sim::kMostOrderText + kKilo;
        case NetKind::own_lines:
            return 2 * kKilo * kKilo;
        case NetKind::answer:
        case NetKind::question:
            return kMostPatch + kKilo * kKilo;
    }
    return 0;
}

Hello own_hello(const GameList& list) {
    return {.version = list.version, .build = list.build};
}

// The magic, then the fields. What a later version writes behind them is passed over: its number says enough.
NetBytes write_hello(const Hello& hello) {
    WireWriter w;
    for (const char c : kMagic) {
        w.whole(static_cast<std::uint8_t>(c), "magic");
    }
    hello_fields(w, hello);
    return written(w, NetKind::hello);
}
NetRead<Hello> read_hello(std::span<const std::uint8_t> bytes) {
    WireReader r(bytes);
    for (const char c : kMagic) {
        std::uint8_t sign = 0;
        r.whole(sign, "magic");
        if (r.ok() && sign != static_cast<std::uint8_t>(c)) {
            r.fail("this is no OpenMOO2");
        }
    }
    Hello hello;
    hello_fields(r, hello);
    if (r.ok() && hello.form != kNetForm) {
        return hello;
    }
    return taken(r, std::move(hello));
}

NetBytes write_list(const GameList& list) {
    return write_plain(list, NetKind::list, [](WireWriter& w, const GameList& l) { list_fields(w, l); });
}
NetRead<GameList> read_list(std::span<const std::uint8_t> bytes) {
    return read_plain<GameList>(bytes, [](WireReader& r, GameList& l) { list_fields(r, l); });
}
NetBytes write_seat(const SeatWord& seat) {
    return write_plain(seat, NetKind::seat, [](WireWriter& w, const SeatWord& s) { seat_fields(w, s); });
}
NetRead<SeatWord> read_seat(std::span<const std::uint8_t> bytes) {
    return read_plain<SeatWord>(bytes, [](WireReader& r, SeatWord& s) { seat_fields(r, s); });
}
NetBytes write_reply(const NetReply& reply) {
    return write_plain(reply, NetKind::reply, [](WireWriter& w, const NetReply& v) { reply_fields(w, v); });
}
NetRead<NetReply> read_reply(std::span<const std::uint8_t> bytes) {
    return read_plain<NetReply>(bytes, [](WireReader& r, NetReply& v) { reply_fields(r, v); });
}
std::optional<std::uint8_t> next_in_row(const TurnWord& turn) {
    if (turn.gathers || turn.running || turn.playing || turn.missing.empty()) {
        return std::nullopt;
    }
    const auto there = std::ranges::find_if(
        turn.missing, [&turn](std::uint8_t empire) { return std::ranges::find(turn.gone, empire) == turn.gone.end(); });
    return there != turn.missing.end() ? *there : turn.missing.front();
}

NetBytes write_news(const SeatNews& news) {
    SeatNews boxes = news;
    std::erase_if(boxes.reports, [](const std::string& report) { return !is_lost_planet_box(report); });
    return write_plain(boxes, NetKind::answer, [](WireWriter& w, const SeatNews& n) { news_fields(w, n); });
}
NetRead<SeatNews> read_news(std::span<const std::uint8_t> bytes) {
    return read_plain<SeatNews>(bytes, [](WireReader& r, SeatNews& n) { news_fields(r, n); });
}
NetBytes write_turn(const TurnWord& turn) {
    return write_plain(turn, NetKind::turn, [](WireWriter& w, const TurnWord& t) { turn_fields(w, t); });
}
NetRead<TurnWord> read_turn(std::span<const std::uint8_t> bytes) {
    return read_plain<TurnWord>(bytes, [](WireReader& r, TurnWord& t) { turn_fields(r, t); });
}

NetBytes write_room(const RoomWord& room) {
    return write_plain(room, NetKind::room, [](WireWriter& w, const RoomWord& r) { room_fields(w, r); });
}
NetRead<RoomWord> read_room(std::span<const std::uint8_t> bytes) {
    auto room = read_plain<RoomWord>(bytes, [](WireReader& r, RoomWord& word) { room_fields(r, word); });
    if (!room) {
        return room;
    }
    if (std::ranges::find(room->seats, room->you, &RoomWord::Seat::number) == room->seats.end()) {
        return Unexpected<std::string>{"a room without a seat for him"};
    }
    if (room->game) {
        for (const std::string& line : room->game->race_changes) {
            if (!line.starts_with(kRaceTables)) {
                return Unexpected<std::string>{"a number of another table among those of the races"};
            }
        }
        if (const std::string fault = rule_changes_fault(room->game->race_changes); !fault.empty()) {
            return Unexpected<std::string>{fault};
        }
    }
    return room;
}
NetBytes write_choice(const ChoiceWord& choice) {
    return write_plain(choice, NetKind::choice, [](WireWriter& w, const ChoiceWord& c) { choice_word_fields(w, c); });
}
NetRead<ChoiceWord> read_choice(std::span<const std::uint8_t> bytes) {
    return read_plain<ChoiceWord>(bytes, [](WireReader& r, ChoiceWord& c) { choice_word_fields(r, c); });
}

NetKind kind_of(const Request& request) noexcept {
    return std::holds_alternative<Request::Keep>(request.what) || std::holds_alternative<Request::Done>(request.what)
               ? NetKind::own_lines
               : NetKind::request;
}

NetBytes write_request(const Request& request) {
    static_assert(std::variant_size_v<decltype(Request::what)> == static_cast<std::size_t>(Asks::done) + 1);
    WireWriter w;
    w.whole(request.number, "number");
    w.whole(static_cast<std::uint8_t>(request.what.index()), 0, static_cast<std::uint8_t>(Asks::done), "request");
    std::visit(
        [&w](const auto& what) {
            using T = std::decay_t<decltype(what)>;
            if constexpr (std::is_same_v<T, Request::Keep> || std::is_same_v<T, Request::Done>) {
                T fitting = what;
                fit(fitting.own);
                what_fields(w, std::as_const(fitting));
            } else {
                what_fields(w, what);
            }
        },
        request.what);
    return written(w, kind_of(request));
}

NetRead<Request> read_request(std::span<const std::uint8_t> bytes, NetKind kind) {
    WireReader r(bytes);
    Request out;
    Asks asks = Asks::sit;
    r.whole(out.number, "number");
    r.choice(asks, Asks::done, "request");
    const auto take = [&](auto what) {
        what_fields(r, what);
        out.what = std::move(what);
    };
    switch (asks) {
        case Asks::sit:
            take(Request::Sit{});
            break;
        case Asks::order:
            take(Request::Order{});
            break;
        case Asks::preview:
            take(Request::Preview{});
            break;
        case Asks::talk:
            take(Request::Talk{});
            break;
        case Asks::mark:
            take(Request::Mark{});
            break;
        case Asks::back:
            take(Request::Back{});
            break;
        case Asks::keep:
            take(Request::Keep{});
            break;
        case Asks::done:
            take(Request::Done{});
            break;
    }
    if (r.ok() && kind_of(out) != kind) {
        r.fail("a request in a message of another kind");
    }
    return taken(r, std::move(out));
}

NetBytes write_answer(const Answer& answer, CopyMemory& memory) {
    WireWriter w;
    answer_fields(w, answer, memory);
    NetBytes out = written(w, NetKind::answer);
    if (out) {
        remember(memory, answer.copy);
    }
    return out;
}
NetRead<Answer> read_answer(std::span<const std::uint8_t> bytes, CopyMemory& memory) {
    WireReader r(bytes);
    Answer answer;
    answer_fields(r, answer, memory);
    NetRead<Answer> out = taken(r, std::move(answer));
    if (out) {
        remember(memory, out->copy);
    }
    return out;
}

NetBytes write_question(const NetQuestion& question, CopyMemory& memory) {
    if (!question.asked.question) {
        return Unexpected<std::string>{"a question without a question"};
    }
    WireWriter w;
    w.whole(question.number, "number");
    question_fields(w, *question.asked.question);
    copy_fields(w, question.asked.copy, memory);
    NetBytes out = written(w, NetKind::question);
    if (out) {
        remember(memory, question.asked.copy);
    }
    return out;
}
NetRead<NetQuestion> read_question(std::span<const std::uint8_t> bytes, CopyMemory& memory) {
    WireReader r(bytes);
    NetQuestion question;
    auto q = std::make_shared<BattleQuestion>();
    r.whole(question.number, "number");
    question_fields(r, *q);
    copy_fields(r, question.asked.copy, memory);
    question.asked.question = std::move(q);
    NetRead<NetQuestion> out = taken(r, std::move(question));
    if (out) {
        remember(memory, out->asked.copy);
    }
    return out;
}

}  // namespace openmoo2::app
