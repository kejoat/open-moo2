// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Turns a record of the message queue into the parts of the summary text; names come from the save.
#include "openmoo2/sim/summary_messages.hpp"

#include <algorithm>
#include <utility>

#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim {
namespace {

using Kind = SummaryValue::Kind;

// R string numbers of the formats (docs/re/info-screen.md "Turn summary").
constexpr int kNatives = 70;
constexpr int kAlliance = 71;
constexpr int kWar = 72;
constexpr int kTreasury = 73;
constexpr int kShipOutOfRange = 74;
constexpr int kShipScrapped = 75;
constexpr int kShipScrappedInFlight = 76;
constexpr int kColonyWord = 77;  // + 1 = outpost
constexpr int kColonyLost = 79;
constexpr int kLeaderKilledThere = 80;
constexpr int kBuildingScrapped = 81;
constexpr int kBuildingDone = 82;
constexpr int kShipDone = 83;
constexpr int kRefitDone = 84;
constexpr int kSpyDone = 85;
constexpr int kAndroidDone = 86;  // + farmer, worker, scientist
constexpr int kFreightersDone = 89;
constexpr int kNextItem = 90;
constexpr int kNextAutomatic = 91;
constexpr int kAnnihilated = 92;
constexpr int kAssimilated = 93;
constexpr int kShortOfFood = 94;  // + 1 = production, + 2 = both
constexpr int kSettlers = 97;     // + 1 = several
constexpr int kSettlersBlockaded = 99;
constexpr int kSettlersOverLimit = 100;  // + 1 = several
constexpr int kEventGoesOn = 102;        // + plague, boom, comet
constexpr int kOwnRisingWon = 105;       // + 1 = lost
constexpr int kRisingWon = 107;          // + 1 = several
constexpr int kRisingLost = 109;         // + 1 = several
constexpr int kAndroidBlocked = 111;
constexpr int kAndroidReplaced = 112;
constexpr int kFlux = 113;
constexpr int kBeastLurks = 114;
constexpr int kBeastYourShip = 115;
constexpr int kBeastOtherShip = 116;
constexpr int kAgentLost = 117;
constexpr int kDefenderLost = 118;  // + 1 = several
constexpr int kMines = 120;
constexpr int kMinesOfficer = 121;
constexpr int kRetreatLoss = 122;  // + 1 = several
constexpr int kDefenderWord = 124;
constexpr int kAgentWord = 125;
constexpr int kSpyKilledByOfficer = 126;
constexpr int kSpyMurdered = 127;
constexpr int kAnomaly = 128;
constexpr int kTreatyChange = 129;  // + kind of the change
constexpr int kYoungMonster = 134;  // + 1 = gone
constexpr int kOldTechnology = 136;
constexpr int kJoke = 137;
constexpr int kOfficerDismissed = 138;
constexpr int kRetreatReason = 139;  // + reason
constexpr int kRetreatOfficers = 142;
constexpr int kOfficerFate = 143;  // + fate
constexpr int kLossReason = 146;   // + reason

// Production items (codes of the queue).
constexpr int kLastBuilding = 48;
constexpr int kFirstShip = -100;

// Record fields.
constexpr int kEmpireLeader = 0x01;
constexpr int kEmpireRace = 0x15;
constexpr int kEmpireNameLength = 15;
constexpr int kStarOrbits = 0x4A;
constexpr int kShipClass = 0x10;
constexpr int kShipCost = 0x5E;
constexpr int kShipOwner = 0x63;
constexpr int kNobody = 0xFF;  // no empire
constexpr int kShipStatus = 0x64;
constexpr int kStatusRefit = 4;

// A name field of a record as text, up to its zero byte.
std::string text_at(const RecordTable& table, int record, int offset, int length) {
    std::string out;
    if (record < 0 || record >= table.count()) {
        return out;
    }
    for (int k = 0; k < length; ++k) {
        const auto c = static_cast<char>(table.u8(record, offset + k));
        if (c == 0) {
            break;
        }
        out.push_back(c);
    }
    return out;
}

// The fields of a record and the values made from them.
class Reader {
public:
    // `records` (when given) gets the number of every record and every byte of the message that is read.
    Reader(const TurnState& state, const MessageRecord& record, SummaryRecords* records)
        : state_(&state), record_(&record), records_(records) {}

    [[nodiscard]] int u8(std::size_t at) const {
        if (records_ != nullptr) {
            records_->told[at] = (*record_)[at];
        }
        return (*record_)[at];
    }
    [[nodiscard]] int s8(std::size_t at) const { return static_cast<std::int8_t>(u8(at)); }
    [[nodiscard]] int s16(std::size_t at) const { return static_cast<std::int16_t>(u8(at) | (u8(at + 1) << 8)); }
    // A byte was read, but the sentence does not tell all of it: the message told has `value` there.
    void tell(std::size_t at, int value) const {
        if (records_ != nullptr) {
            records_->told[at] = static_cast<std::uint8_t>(value);
        }
    }

    // The kinds of values a format takes.
    static SummaryValue number(int n) { return {.kind = Kind::number, .value = n}; }
    static SummaryValue word(int r_string, std::string name = {}) {
        return {.kind = Kind::r_string, .value = r_string, .name = std::move(name)};
    }
    static SummaryValue name(std::string text) { return {.kind = Kind::name, .name = std::move(text)}; }

    // Whether a kind of people is an empire's race.
    [[nodiscard]] bool of_an_empire(int kind) const { return layout_of(state_->players).people_of_empire(kind); }
    [[nodiscard]] SummaryValue race(int empire) const {
        note(&SummaryRecords::empires, empire);
        return {.kind = Kind::race, .name = text_at(state_->players, empire, kEmpireRace, kEmpireNameLength)};
    }
    [[nodiscard]] SummaryValue race_or_natives(int empire) const {
        return empire < state_->num_players ? race(empire) : word(kNatives);
    }
    [[nodiscard]] std::string ruler(int empire) const {
        note(&SummaryRecords::empires, empire);
        return text_at(state_->players, empire, kEmpireLeader, kEmpireNameLength);
    }
    [[nodiscard]] SummaryValue star(int n) const {
        note(&SummaryRecords::stars, n);
        return name(text_at(state_->stars, n, 0, 15));
    }
    [[nodiscard]] SummaryValue officer(int n) const {
        note(&SummaryRecords::leaders, n);
        return name(text_at(state_->leaders, n, 0, 15));
    }
    [[nodiscard]] SummaryValue ship(int n) const {
        note(&SummaryRecords::ships, n);
        return name(text_at(state_->ships, n, 0, 16));
    }
    // Ship fields, 0 for a number outside the table.
    [[nodiscard]] int ship_field(int n, int offset) const {
        if (offset != kShipStatus) {  // the state only decides about the words, and the ship is the reader's
            note(offset == kShipOwner ? &SummaryRecords::ship_owners : &SummaryRecords::ship_classes, n);
        }
        return n >= 0 && n < state_->ships.count() ? state_->ships.u8(n, offset) : 0;
    }
    [[nodiscard]] int ship_cost(int n) const {
        note(&SummaryRecords::ship_prices, n);
        return n >= 0 && n < state_->ships.count() ? state_->ships.i16(n, kShipCost) : 0;
    }
    [[nodiscard]] SummaryValue ship_class(int n) const {
        return {.kind = Kind::ship_class, .value = ship_field(n, kShipClass)};
    }
    // The planet of a colony message (colony_message).
    [[nodiscard]] int colony_planet() const {
        return state_->planets.count() > kPlanetSlotCount ? colony_message_planet(u8(2), u8(kColonyExtra)) : u8(2);
    }
    // The star of a planet and the planet's place in its system.
    [[nodiscard]] SummaryValue planet(int n) const {
        SummaryValue v{.kind = Kind::planet};
        if (n < 0 || n >= state_->planets.count()) {
            return v;
        }
        note(&SummaryRecords::planets, n);
        const int at = state_->planets.u8(n, 2);
        v.name = text_at(state_->stars, at, 0, 15);
        for (int k = 0; k < 5 && at < state_->stars.count(); ++k) {  // the place counts the planets, not the orbits
            const int other = state_->stars.i16(at, kStarOrbits + 2 * k);
            v.value += other != -1 ? 1 : 0;
            if (other == n) {
                break;
            }
        }
        return v;
    }
    // A queue code as building, ship (with its name, or as a refit) or other item.
    [[nodiscard]] SummaryValue item(int code) const {
        if (code > 0 && code <= kLastBuilding) {
            return {.kind = Kind::building, .value = code};
        }
        if (code <= kFirstShip) {
            const int n = kFirstShip - code;
            if (ship_field(n, kShipStatus) != kStatusRefit) {
                return ship(n);
            }
            SummaryValue refit = ship(n);
            refit.kind = Kind::item;
            refit.value = code;
            return refit;
        }
        return {.kind = Kind::item, .value = code};
    }

private:
    void note(std::vector<int> SummaryRecords::* kind, int n) const {
        if (records_ != nullptr) {
            (records_->*kind).push_back(n);
        }
    }

    const TurnState* state_;
    const MessageRecord* record_;
    SummaryRecords* records_;
};

// "Production done" with the next item of the queue.
void production(const Reader& r, const SummaryValue& place, std::vector<SummaryPart>& out) {
    const int code = r.s16(4);
    if (code > 0 && code <= kLastBuilding) {
        out.push_back({kBuildingDone, {place, r.item(code)}});
    } else if (code <= kFirstShip) {
        out.push_back(
            {(r.u8(kColonyExtra) & kRefitMark) != 0 ? kRefitDone : kShipDone, {place, r.ship(kFirstShip - code)}});
    } else if (code <= -4 && code >= -6) {
        // The codes of the androids run the other way round: farmer -4, worker -5, scientist -6.
        out.push_back({kAndroidDone - 4 - code, {place}});
    } else if (code == -7) {
        out.push_back({kSpyDone, {place}});
    } else if (code == kQueueTradeGoods) {
        // A spy without room that was sold (fix.colony.spy_without_room); trade goods themselves are never done.
        out.push_back({kOwnSpyWithoutRoom, {place}});
    } else if (code == -15) {
        out.push_back({kFreightersDone, {place}});
    }
    if (r.s16(6) != -1) {
        out.push_back({r.u8(9) != 0 ? kNextAutomatic : kNextItem, {r.item(r.s16(6))}});
    }
}

// The end of a rising on a colony, worded for the viewer or for the others.
void rising(const Reader& r, const SummaryValue& place, int viewer, std::vector<SummaryPart>& out) {
    const int rebels = r.u8(5);
    const int lost = r.u8(6);
    const bool won = lost < rebels;
    const int several = rebels == 1 ? 0 : 1;
    if (r.u8(4) == viewer) {
        if (won) {
            out.push_back({kOwnRisingWon, {r.number(rebels), place, r.number(lost)}});
        } else {
            out.push_back({kOwnRisingWon + 1, {r.number(rebels), place}});
        }
    } else if (won) {
        out.push_back({kRisingWon + several, {r.number(rebels), r.race(r.u8(4)), place, r.number(lost)}});
    } else {
        out.push_back({kRisingLost + several, {r.number(rebels), r.race(r.u8(4)), place}});
    }
    if (!won) {
        r.tell(6, rebels);  // they died: the sentence has no other number
    }
}

// Messages about one colony, by subtype (+3).
void colony_message(const Reader& r, int viewer, std::vector<SummaryPart>& out) {
    const SummaryValue place = r.planet(r.colony_planet());
    const int subtype = r.u8(3);
    switch (subtype) {
        case 0:
            out.push_back({kBuildingScrapped, {r.item(r.s16(4)), place, r.number(r.s16(6))}});
            break;
        case 1:
            production(r, place, out);
            break;
        case 2:
            out.push_back({kAnnihilated, {r.race_or_natives(r.u8(4)), place}});
            break;
        case 3:
            out.push_back({kAssimilated, {r.race(r.u8(4)), place}});
            break;
        case 4:
            if (r.u8(4) != 0 && r.u8(5) != 0) {
                out.push_back({kShortOfFood + 2, {place, r.number(r.u8(4)), r.number(r.u8(5))}});
            } else if (r.u8(4) != 0) {
                out.push_back({kShortOfFood, {place, r.number(r.u8(4))}});
            } else {
                out.push_back({kShortOfFood + 1, {place, r.number(r.u8(5))}});
            }
            break;
        case 5:
            if (const int lost = r.u8(7); lost != 0 && r.u8(6) == 0) {  // fix.ui.settlers_lost
                out.push_back({lost == static_cast<int>(SettlersLost::star_closed) ? kOwnSettlersStarClosed
                                                                                   : kOwnSettlersColonyGone,
                               {r.number(r.u8(4)), place}});
                break;
            }
            out.push_back({r.u8(4) == 1 ? kSettlers : kSettlers + 1, {r.number(r.u8(4)), place}});
            if (r.u8(6) != 0) {
                out.push_back({kSettlersBlockaded, {}});
                r.tell(7, 0);
            } else if (r.u8(5) != 0) {
                out.push_back({r.u8(5) == 1 ? kSettlersOverLimit : kSettlersOverLimit + 1, {r.number(r.u8(5))}});
            }
            break;
        case 6:
        case 7:
        case 8:
            out.push_back({kEventGoesOn + subtype - 6, {place}});
            break;
        case 9:
            rising(r, place, viewer, out);
            break;
        case 10:
            out.push_back({kAndroidBlocked, {place}});
            break;
        case 11: {
            const int race = r.u8(4);
            out.push_back({kAndroidReplaced, {place, r.of_an_empire(race) ? r.race(race) : r.word(kNatives)}});
            break;
        }
        default:
            break;
    }
}

// The viewer's colony on the planet a colony message names: a click opens its screen.
int colony_of(const TurnState& state, int planet, int viewer) {
    if (planet < 0 || planet >= state.planets.count()) {
        return -1;
    }
    const int colony = state.planets.i16(planet, 0);
    return colony >= 0 && colony < state.colonies.count() && state.colonies.i8(colony, 0) == viewer ? colony : -1;
}

// One record; byte 0 is the message kind.
SummaryMessage read_message(const TurnState& state, int viewer, const MessageRecord& record, bool spy_word_first,
                            SummaryRecords* records) {
    SummaryMessage out;
    const Reader r{state, record, records};
    const auto add = [&](int r_string, std::vector<SummaryValue> values) {
        out.parts.push_back({r_string, std::move(values)});
    };
    const auto fate = [&](int officer, int what) { add(kOfficerFate + what, {r.officer(officer)}); };
    switch (record[0]) {
        case 0:
            colony_message(r, viewer, out.parts);
            out.colony = colony_of(state, r.colony_planet(), viewer);
            break;
        case 1:
            add(kAlliance, {r.race(r.s16(2)), r.race(r.s16(4))});
            break;
        case 2:
            add(kWar, {r.race(r.s16(2)), r.race(r.s16(4))});
            break;
        case 4:
            add(kTreasury, {r.number(r.s16(2)), r.number(r.s16(4))});
            break;
        case 5: {
            const int ship = r.s16(4);
            add(kShipOutOfRange, {r.ship_class(ship), r.ship(ship), r.number(r.ship_cost(ship)), r.star(r.s16(2))});
            if (r.s8(6) != -1) {
                fate(r.s8(6), r.s8(7));
            }
            break;
        }
        case 6: {
            const int ship = r.s16(6);
            if (r.s16(2) < state.num_stars) {
                add(kShipScrapped, {r.ship_class(ship), r.ship(ship), r.number(r.ship_cost(ship)), r.star(r.s16(2)),
                                    r.number(r.s16(4))});
            } else {
                add(kShipScrappedInFlight, {r.ship_class(ship), r.ship(ship), r.number(r.ship_cost(ship))});
            }
            break;
        }
        case 7:
            add(kColonyLost, {r.word(kColonyWord + r.u8(8)), r.planet(r.s16(2)), r.word(kLossReason + r.s16(4))});
            if (r.s16(6) != -1) {
                add(kLeaderKilledThere, {r.officer(r.s16(6))});
            }
            break;
        case 8:
            add(kFlux, {});
            break;
        case 9: {
            const int ship = r.s16(2);
            if (ship == -1) {
                add(kBeastLurks, {});
            } else if (r.u8(7) == 0) {
                add(kBeastOtherShip, {r.race(r.ship_field(ship, kShipOwner))});
            } else {
                add(kBeastYourShip, {r.ship(ship), r.star(r.u8(4))});
                if (r.s8(5) != -1) {
                    fate(r.s8(5), r.s8(6));
                }
            }
            break;
        }
        case 10:
            add(kAgentLost, {r.race(r.s16(2))});
            break;
        case 11:
            if (r.s16(2) == 1) {
                add(kDefenderLost, {});
            } else {
                add(kDefenderLost + 1, {r.number(r.s16(2))});
            }
            break;
        case 12:
            add(kMines, {r.star(r.u8(2))});
            break;
        case 13:
            add(kMinesOfficer, {r.star(r.u8(2))});
            fate(r.s8(3), r.s8(4));
            break;
        case 14:
            add(r.s16(4) == 1 ? kRetreatLoss : kRetreatLoss + 1,
                {r.number(static_cast<std::uint16_t>(r.s16(4))), r.star(r.u8(2))});
            out.parts.push_back({-1, {r.word(kRetreatReason + r.u8(3))}});
            if (r.u8(6) != 0) {
                add(kRetreatOfficers, {r.number(r.u8(6))});
            }
            break;
        case 15: {
            const SummaryValue spy = r.u8(2) == r.u8(3) ? r.word(kDefenderWord) : r.word(kAgentWord, r.ruler(r.u8(3)));
            if (r.u8(5) != viewer) {
                r.tell(5, kNobody);
                if (r.u8(2) == r.u8(3)) {
                    r.tell(3, kNobody);  // whose defender he was
                }
                r.tell(2, kNobody);  // where he was
                add(kSpyMurdered, {spy});
                break;
            }
            const SummaryValue owner = r.name(r.ruler(r.u8(2)));
            if (spy_word_first) {
                add(kSpyKilledByOfficer, {r.officer(r.u8(4)), spy, owner});
            } else {
                add(kSpyKilledByOfficer, {r.officer(r.u8(4)), owner, spy});
            }
            break;
        }
        case 16:
            add(kAnomaly, {r.star(r.u8(2))});
            break;
        case 17:
            add(kTreatyChange + std::min(r.u8(2), 4), {r.race(r.u8(3)), r.race(r.u8(4))});
            r.tell(2, std::min(r.u8(2), 4));
            break;
        case 18:
        case 19:
            add(kYoungMonster + record[0] - 18, {r.star(r.u8(2))});
            break;
        case 20:
            add(kOldTechnology, {{.kind = Kind::technologies, .value = r.u8(3), .other = r.u8(4)}, r.star(r.u8(2))});
            break;
        case 21:
            add(kJoke, {});
            break;
        case 22:
            add(kOfficerDismissed, {r.officer(r.u8(2))});
            break;
        case 23:  // the Remake's own (#2326)
            add(kOwnElectionWar, {r.race(r.u8(2))});
            break;
        default:
            break;  // kind 3 and unknown ones print nothing
    }
    return out;
}

}  // namespace

SummaryMessage summary_message(const TurnState& state, int viewer, const MessageRecord& record, bool spy_word_first) {
    return read_message(state, viewer, record, spy_word_first, nullptr);
}

SummaryRecords summary_records(const TurnState& state, int viewer, const MessageRecord& record) {
    SummaryRecords out;
    out.told[0] = record[0];
    (void)read_message(state, viewer, record, false, &out);
    return out;
}

}  // namespace openmoo2::sim
