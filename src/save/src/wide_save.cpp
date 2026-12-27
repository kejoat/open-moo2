// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Saves for more than 8 empires: from the original's records to the wide ones and back (wide_save.hpp).
#include "openmoo2/save/wide_save.hpp"

#include <algorithm>
#include <array>
#include <format>

#include "codec.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/sim/turn_message.hpp"
#include "tail_values.hpp"

namespace openmoo2::save {
namespace {

namespace wide = sim::wide;
using sim::kLayout13;  // not an empire's: the two layouts themselves
using sim::kLayout8;   // not an empire's

constexpr std::size_t kPeopleWords = 0x0C, kPeople = 42;           // colony: 42 people words of 4 bytes
constexpr std::size_t kStarSpecial = 0x28, kStarPromise = 0x67;    // star: a find not told yet, promised to
constexpr std::size_t kStarLeader = 0x42, kStarShipTarget = 0x54;  // star: 0xFF and 0xFFFF = none, the promise too
constexpr std::size_t kShipBuilder = 0x5D, kShipOwner = 0x63;

// One direction of the conversion: the layout the codes come from and the one they go to.
struct Way {
    const sim::EmpireLayout& from;
    const sim::EmpireLayout& to;
    [[nodiscard]] bool widens() const noexcept { return to.slots > from.slots; }
};

// An owner of a ship: only the codes that are no empire change.
std::uint8_t owner_code(std::uint8_t owner, const Way& w) {
    return w.from.special(owner) && w.from.side_index(owner) >= 0
               ? static_cast<std::uint8_t>(w.to.code(w.from.special_kind(owner)))
               : owner;
}

// The kind of a people word: androids and natives have the numbers behind the empires.
int people_kind(int kind, const Way& w) {
    return kind == w.from.android() ? w.to.android() : kind == w.from.native() ? w.to.native() : kind;
}

// The record's bytes in the other size; the bytes both have stay.
Bytes resized(Bytes b, std::size_t original, std::size_t extended, const Way& w) {
    b.resize(w.widens() ? extended : original, std::uint8_t{0});
    return b;
}

void convert(Colony& c, const Way& w) {
    const Bytes old = detail::encode_record(c);
    Bytes b = resized(old, kColonySize, wide::kColony, w);
    for (std::size_t k = 0; k < kPeople; ++k) {
        std::uint8_t& low = b[kPeopleWords + 4 * k];
        const int kind = people_kind(sim::EmpireLayout::kind_of(low), w);
        low = static_cast<std::uint8_t>((low & 0xF0U) | static_cast<unsigned>(kind));
    }
    // The growth of androids and natives: behind the eight empires in the original, behind 13 in the extension.
    for (const wide::Array& a : wide::kColonyArrays) {
        if (a.kept == wide::kOld) {
            continue;
        }
        const auto place = [&a](const sim::EmpireLayout& l, int kind) {
            return static_cast<std::size_t>(l.slots > wide::kOld
                                                ? wide::entry_offset(wide::kColony, a.offset, a.size, kind)
                                                : a.offset + kind * a.size);
        };
        for (const int kind : {w.from.android(), w.from.native()}) {
            for (std::size_t n = 0; n < static_cast<std::size_t>(a.size); ++n) {
                const std::size_t from = place(w.from, kind) + n;
                if (w.widens()) {
                    b[from] = 0;
                }
                b[place(w.to, people_kind(kind, w)) + n] = old[from];
            }
        }
    }
    detail::decode_record(b, c);
}

void convert(Star& s, const Way& w) {
    Bytes b = resized(detail::encode_record(s), kStarSize, wide::kStar, w);
    if (const int special = b[kStarSpecial]; sim::EmpireLayout::is_find(special)) {
        const int who = w.from.finder(special);
        if (w.from.empire(who)) {
            const int mark = sim::EmpireLayout::kFirstFind + 10 * w.from.find_kind(special);  // as in the rule table
            b[kStarSpecial] = static_cast<std::uint8_t>(w.to.find_mark(mark, who));
        }
    }
    for (std::size_t e = 0; e < kPlayerSlots; ++e) {
        const int mark = b[kStarPromise + e];
        if (w.from.is_handed_over(mark) && mark < w.from.handed_over(w.from.slots)) {
            b[kStarPromise + e] = static_cast<std::uint8_t>(w.to.handed_over(mark - w.from.promise_base));
        }
    }
    if (w.widens()) {
        for (int e = wide::kOld; e < wide::kSlots; ++e) {
            const auto leader = wide::entry_offset(wide::kStar, static_cast<int>(kStarLeader), 1, e);
            const auto target = wide::entry_offset(wide::kStar, static_cast<int>(kStarShipTarget), 2, e);
            const auto promise = wide::entry_offset(wide::kStar, static_cast<int>(kStarPromise), 1, e);
            b[static_cast<std::size_t>(leader)] = b[static_cast<std::size_t>(promise)] = 0xFF;
            b[static_cast<std::size_t>(target)] = b[static_cast<std::size_t>(target) + 1] = 0xFF;
        }
    }
    detail::decode_record(b, s);
}

void convert(Player& p, const Way& w) {
    detail::decode_record(resized(detail::encode_record(p), kPlayerSize, wide::kPlayer, w), p);
}

void convert(Ship& s, const Way& w) {
    s.owner = owner_code(s.owner, w);
    s.raw[kShipOwner] = s.owner;
    s.raw[kShipBuilder] = owner_code(s.raw[kShipBuilder], w);
}

// All tables of the save the other way.
SaveFile converted(const SaveFile& save, const Way& w) {
    SaveFile out = save;
    const auto all = [&w](auto& records) {
        for (auto& r : records) {
            convert(r, w);
        }
    };
    all(out.colonies);
    all(out.stars);
    all(out.ships);
    out.players.resize(static_cast<std::size_t>(w.to.slots));
    all(out.players);
    out.wide_tail.assign(w.widens() ? detail::kWideTailSize : 0, std::uint8_t{0});
    return out;
}

}  // namespace

Expected<SaveFile, SaveError> widen_save(const SaveFile& save, std::string_view name) {
    if (auto whole = serialize_save(save, name); !whole) {  // the tables have the sizes the conversion relies on
        return Unexpected{whole.error()};
    }
    if (is_wide(save)) {
        return save;
    }
    OPENMOO2_LOG_DEBUG("save", "{}: {} empires moved into records for {}", log::untrusted(name), save.player_count,
                       kWidePlayerSlots);
    return converted(save, {kLayout8, kLayout13});  // not an empire
}

Expected<SaveFile, SaveError> narrow_save(const SaveFile& save, std::string_view name) {
    if (auto whole = serialize_save(save, name); !whole) {
        return Unexpected{whole.error()};
    }
    if (!is_wide(save)) {
        return save;
    }
    if (save.player_count > kPlayerSlots) {
        return Unexpected{SaveError{.code = SaveErrorCode::count_out_of_range,
                                    .file = std::string{name},
                                    .offset = 0,
                                    .message = std::format("{}: {} empires do not fit the {} player slots", name,
                                                           save.player_count, kPlayerSlots)}};
    }
    return converted(save, {kLayout13, kLayout8});  // not an empire
}

SaveLayout with_room_for_planets(SaveLayout layout, std::size_t planets) noexcept {
    constexpr std::size_t kOrbits = 5;
    if (planets > kPlanetsInAByte && layout.original_galaxy()) {
        layout.star_slots = kStarSlots + 1;
        layout.planet_slots = kPlanetSlots + kOrbits;
    }
    return layout;
}

bool give_planets_room(SaveFile& save) {
    const SaveLayout before = SaveLayout::of(save);
    const SaveLayout after = with_room_for_planets(before, save.planet_count);
    if (after.planet_slots == before.planet_slots) {
        return false;
    }
    // Records nobody uses, as a new game has them: a star without a find promised to anybody, planets without a colony.
    constexpr std::size_t kStarMarks = 0x64;
    Bytes star(after.star_size(), std::uint8_t{0});
    star[kStarMarks] = star[kStarMarks + 1] = 0xFF;
    Bytes planet(kPlanetSize, std::uint8_t{0});
    planet[0] = planet[1] = 0xFF;
    while (save.stars.size() < after.star_slots) {
        detail::decode_record(star, save.stars.emplace_back());
    }
    while (save.planets.size() < after.planet_slots) {
        detail::decode_record(planet, save.planets.emplace_back());
    }
    // The places of the high bits, which nobody read until now.
    constexpr std::size_t kUnderWay = 0x40, kMostUnderWay = 25, kHighByte = 3;
    constexpr std::uint8_t kHighBits = 0x1C;  // bits 26 to 28 of the word
    for (Player& p : save.players) {
        for (std::size_t k = 0; k < kMostUnderWay; ++k) {
            std::uint8_t& high = p.raw[kUnderWay + 2 + 4 * k + kHighByte];
            high = static_cast<std::uint8_t>(high & ~kHighBits);
        }
    }
    const std::size_t more = save.wide_tail.empty() ? 0 : 1;
    for (std::size_t m = 0; m < kMessageSlots + more * detail::kMoreMessages; ++m) {
        if (detail::list_byte(save, detail::kMessageList, m, 0) == static_cast<int>(sim::MessageKind::colony)) {
            const std::uint8_t extra = detail::list_byte(save, detail::kMessageList, m, sim::kColonyExtra);
            detail::put_list_byte(save, detail::kMessageList, m, sim::kColonyExtra,
                                  static_cast<std::uint8_t>(extra & sim::kRefitMark));
        }
    }
    for (std::size_t r = 0; r < sim::kSpyReportSlots + more * detail::kMoreSpyReports; ++r) {
        detail::put_list_byte(save, detail::kSpyReportList, r, sim::kSpyPlanetHigh, 0);
    }
    // And those of the stars from 72 on without a colonise question left.
    for (std::size_t k = kColoniseDoneBytes; k < detail::colonise_done_bytes(save); ++k) {
        detail::put_at(save.tail, detail::colonise_done_place(k) - kTailOffset, 0);
    }
    OPENMOO2_LOG_INFO("save",
                      "{} planets: the game gets {} star and {} planet records, so that settlers reach them all",
                      save.planet_count, after.star_slots, after.planet_slots);
    return true;
}

}  // namespace openmoo2::save
