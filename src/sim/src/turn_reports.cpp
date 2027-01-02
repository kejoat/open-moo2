// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The reports of a turn (turn_reports.hpp): the arguments of the news stories, the news items, the messages of the turn
// summary with their record form and the warning of an invader wave.
#include "openmoo2/sim/turn_reports.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/council.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::sim {

namespace {
// Offsets in an event record.
constexpr int kSlotSubject = 0, kSlotState = 1, kSlotTimer = 2, kSlotTarget = 3, kSlotA = 5, kSlotB = 7;
}  // namespace

// What a story's text shows, by event kind: the meaning of the record's target and two values changes with it.
StoryArgs story_args(int kind, int state, int subject, int timer, int target, int a, int b,
                     const RecordTable& planets) {
    StoryArgs r;
    r.subject = subject;
    target = static_cast<std::int16_t>(target);  // the original reads every field as a signed 16-bit number
    const bool planet_ok = target >= 0 && target < planets.count();
    const auto planet_star = [&]() -> std::optional<int> {
        return planet_ok ? std::optional<int>{planets.u8(target, 2)} : std::nullopt;
    };
    switch (kind) {
        case 0:
            r.tech1 = target;
            r.tech2 = a;
            break;
        case 1:
            if (planet_ok) {
                r.colony = planets.u16(target, 0);
            }
            break;
        case 2:
            r.colony = target;
            r.n1 = timer;
            if (b != 0) {
                r.n2 = (b - a) * 100 / b;  // the original divides unguarded
            }
            break;
        case 3:
            r.field = a;
            r.n1 = target;
            break;
        case 4:
        case 5:
            r.second = target;
            break;
        case 6:
            r.n1 = target;
            break;
        case 7:
            r.colony = target;
            r.n2 = b;
            r.n1 = a < 1 ? b : a;
            break;
        case 8:
            if (a != -1) {
                r.leader_record = a;
            }
            break;
        case 10:
            r.star = planet_star();
            break;
        case 11:
        case 12:
            r.star = planet_star();
            if (planet_ok) {
                r.n1 = planets.u8(target, 10);
            }
            break;
        case 14:
            r.star = target;
            break;
        case 15:
            r.star = target;
            r.n1 = loot_of(a, b);
            break;
        case 16:
            r.colony = target;
            r.n1 = a;
            break;
        case 17:
            r.colony = target;
            break;
        case 18:
            r.field = target;
            break;
        case 19:
        case 20:
        case 21:
        case 22:
        case 23:
            if (state == ev_run_news) {
                r.star = planet_star();
            }
            break;
        case 24:
            r.star = target;
            r.n2 = a;
            r.n1 = timer;
            break;
        case 25:
            r.star = target;
            break;
        case 28:
            r.n1 = target;
            r.star = a;
            break;
        case 30:
            r.n1 = target;
            break;
        case 34:
            r.second = target;
            break;
        case 35:
            r.leader_empire = target;
            break;
        default:
            break;
    }
    return r;
}

// The events with news, in slot order; the draws pick the story variant and the broadcast's intro.
std::vector<NewsItem> collect_news(RecordTable& events, const RecordTable& planets, Rng& rng, bool broadcast,
                                   bool every_end, bool whole_numbers) {
    std::vector<NewsItem> items;
    for (int k = 0; k < events.count(); ++k) {
        const int state = events.u8(k, kSlotState);
        if (state != ev_run_news && state != ev_done_news && state != ev_new_news) {
            continue;
        }
        NewsItem it;
        it.slot = k;
        it.kind = k;
        it.state = state;
        it.subject = events.i8(k, kSlotSubject);
        it.timer = events.i8(k, kSlotTimer);
        it.target = events.u16(k, kSlotTarget);
        it.a = events.i16(k, kSlotA);
        it.b = events.i16(k, kSlotB);
        if (k == kSupernova && whole_numbers) {
            it.a = work_left(it.a, it.b);
        }
        if (k >= 19 && k <= 23 && state == ev_run_news && it.target == 0xFFFF) {
            continue;  // a running monster that has no star to attack says nothing
        }
        it.variant = news_variant(k, state, it.a, [&rng] { return static_cast<int>(rng.rnd(4)) - 1; }, every_end);
        if (it.variant < 0) {
            continue;
        }
        // fix.events.monster_news: the empire an attack names stands beside the last value, not in the subject.
        const bool named =
            k >= 19 && k <= 23 && it.variant == 3 && it.b > 0 && (it.b & (kAttackByBattle | kAttackNamedToTell)) != 0;
        if (named) {
            it.subject = static_cast<std::int8_t>(it.b & 0xFF);
        }
        it.args = story_args(k, state, it.subject, it.timer, it.target, it.a, it.b, planets);
        // The builder clears the monster's star target when it tells the story (kind 19 only when it appears, the
        // others also when it attacks a star).
        if (k >= 19 && k <= 23 && (it.variant == 0 || (it.variant == 3 && k != 19))) {
            events.w16(k, kSlotTarget, 0xFFFF);
        }
        if (k >= 19 && k <= 23 && it.variant == 3 && (it.b == kAttackToTell || named)) {
            events.w16(k, kSlotB, 0);  // fix.events.monster_news: told
        }
        it.story_entry = news_story_entry(k, it.variant);
        if (broadcast) {
            const int pick = static_cast<int>(rng.rnd(4)) - 1;
            it.intro_entry = (items.empty() ? 0 : 4) + pick;
        }
        OPENMOO2_LOG_DEBUG("sim", "news: event {} (state {}, variant {}, target {})", k, state, it.variant, it.target);
        items.push_back(it);
    }
    return items;
}

// See the header.
std::vector<EmpireEnd> empires_ended(const TurnState& state) {
    std::vector<EmpireEnd> out;
    for (const TurnEffect& e : state.effects) {
        const std::string_view source = e.source;
        if (source == "battles" && e.v.size() == 2 && e.v[0] == kBattleEffectBeaten) {
            out.push_back({.empire = static_cast<int>(e.v[1])});
        } else if (source == "council" && e.step == kStepAbsorbPass && e.v.size() == 3 && e.v[1] != e.v[2] &&
                   e.v[0] == static_cast<std::int64_t>(CouncilEffectKind::absorb)) {
            out.push_back({.empire = static_cast<int>(e.v[1]), .master = static_cast<int>(e.v[2])});
        }
    }
    return out;
}

// See the header.
std::vector<GoneColony> colonies_gone(const TurnState& state) {
    std::vector<GoneColony> out;
    for (const TurnEffect& e : state.effects) {
        if (std::string_view{e.source} == kColonyGone && e.v.size() == 2) {
            out.push_back({.colony = static_cast<int>(e.v[0]), .planet = static_cast<int>(e.v[1])});
        }
    }
    return out;
}

// See the header.
std::optional<int> gone_planet(const NewsItem& item, std::span<const GoneColony> gone, const RecordTable& planets) {
    constexpr int kClimate = 1, kNoColony = 0xFFFF;
    if (!item.args.colony) {
        return std::nullopt;
    }
    // This story counts by planets; the others by colonies, and somebody may have settled anew in the free record.
    if (item.kind == kClimate) {
        return *item.args.colony == kNoColony && item.target < planets.count() ? std::optional{item.target}
                                                                               : std::nullopt;
    }
    const auto it = std::ranges::find(gone, *item.args.colony, &GoneColony::colony);
    return it != gone.end() && it->planet >= 0 && it->planet < planets.count() ? std::optional{it->planet}
                                                                               : std::nullopt;
}

// See the header.
void add_empire_ends(std::vector<NewsItem>& items, std::span<const EmpireEnd> ended, bool broadcast) {
    constexpr int kBeaten = 29, kGaveUp = 34, kWordings = 4;
    for (const int kind : {kBeaten, kGaveUp}) {
        // Behind the slot's own story; without one, where it would stand.
        const auto at = std::ranges::find_if(items, [kind](const NewsItem& it) { return it.kind >= kind; });
        const bool told = at != items.end() && at->kind == kind;
        const NewsItem first = told ? *at : NewsItem{};
        std::ptrdiff_t index = (at - items.begin()) + (told ? 1 : 0);
        int wording = first.variant;
        for (const EmpireEnd& end : ended) {
            if ((end.master >= 0) != (kind == kGaveUp) || (told && end.empire == first.subject)) {
                continue;
            }
            wording = (wording + 1) % kWordings;
            NewsItem it;
            it.slot = kind;
            it.kind = kind;
            it.state = ev_done_news;
            it.variant = wording;
            it.subject = end.empire;
            it.args.subject = end.empire;
            it.args.second = end.master;
            it.story_entry = news_story_entry(kind, wording);
            if (broadcast) {
                it.intro_entry = (index == 0 ? 0 : kWordings) + wording;
            }
            OPENMOO2_LOG_DEBUG("sim", "news: empire {} left the game in this turn too (master {})", end.empire,
                               end.master);
            items.insert(items.begin() + index, it);
            ++index;
        }
    }
}

// The empires of the news' ranking, see the header.
std::vector<int> news_ranking(const TurnState& state, const EconomyRules& economy, int by) {
    constexpr int kEliminated = 0x24, kPopulation = 0xA6, kKnownCost = 0x224;
    constexpr int kShipSize = 0x10, kShipOwner = 0x63, kShipMode = 0x64;
    if (by < 0 || by > 3) {
        return {};
    }
    const PerEmpire<std::uint32_t> worth = by == 0 ? building_worth(state, economy) : PerEmpire<std::uint32_t>{};
    const auto value = [&](int empire) -> std::int32_t {
        switch (by) {
            case 0:
                return static_cast<std::int32_t>(empire_entry(worth, empire));
            case 1:
                return state.players.i16(empire, kPopulation);
            case 2:
                return static_cast<std::int32_t>(state.players.u32(empire, kKnownCost));
            default: {
                std::int32_t sum = 0;
                for (int s = 0; s < state.num_ships; ++s) {
                    if (state.ships.i8(s, kShipOwner) == empire && state.ships.i8(s, kShipMode) < 2) {
                        sum += state.ships.u8(s, kShipSize) + 1;
                    }
                }
                return sum;
            }
        }
    };
    std::vector<std::pair<std::int32_t, int>> order;
    for (int p = 0; p < std::min(state.num_players, layout_of(state.players).slots); ++p) {
        if (state.players.u8(p, kEliminated) == 0) {
            order.emplace_back(value(p), p);
        }
    }
    std::stable_sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<int> best;
    for (std::size_t i = 0; i < std::min(order.size(), kRankedEmpires); ++i) {
        best.push_back(order[i].second);
    }
    OPENMOO2_LOG_TRACE("sim", "news: ranking by {}: {} of {} empires", by, best.size(), order.size());
    return best;
}

// Message records of the turn summary.
Message rising_message(int colony_planet, int rebel_empire, int rebels, int rebels_lost) {
    return colony_message(ColonyNote::rising, colony_planet).b(4, rebel_empire).b(5, rebels).b(6, rebels_lost);
}

Message settlers_message(int planet, int arrived, int killed, bool blockade, SettlersLost lost) {
    return colony_message(ColonyNote::settlers, planet)
        .b(4, arrived)
        .b(5, killed)
        .b(6, blockade ? 1 : 0)
        .b(7, static_cast<int>(lost));
}

Message beast_message(int ship, int star, int leader, int fate, bool victim) {
    return make_message(MessageKind::warp_beast).w(2, ship).b(4, star).b(5, leader).b(6, fate).b(7, victim ? 1 : 0);
}

// Whether a message alone brings up the summary; the quiet switch of the options hides the minor ones.
bool message_opens_summary(const Message& m, int viewer, bool quiet_switch, bool sales_serious) {
    switch (static_cast<MessageKind>(m.kind)) {
        case MessageKind::colony: {
            const auto note = static_cast<ColonyNote>(m.u8(3));
            if (note == ColonyNote::starvation || note == ColonyNote::rising ||
                (sales_serious && note == ColonyNote::scrapped)) {
                return true;
            }
            return !(note == ColonyNote::plague || note == ColonyNote::boom || note == ColonyNote::comet) &&
                   !quiet_switch;
        }
        case MessageKind::treasury:
        case MessageKind::colony_lost:
        case MessageKind::election_war:  // nothing else tells of it in that turn
            return true;
        case MessageKind::ship_scrapped:
        case MessageKind::leader_dismissed:
            return sales_serious || !quiet_switch;
        case MessageKind::flux:
        case MessageKind::anomaly:
            return false;
        case MessageKind::warp_beast:
            return m.i16(2) != -1 && m.u8(7) != 0;
        case MessageKind::treaty:
            return m.u8(3) != viewer && !quiet_switch;
        default:
            return !quiet_switch;
    }
}

// The record form of a message and back.
MessageRecord message_bytes(const Message& m) {
    MessageRecord b{};
    b[0] = static_cast<std::uint8_t>(m.kind);
    b[1] = static_cast<std::uint8_t>(m.priority);
    for (std::size_t i = 0; i < m.f.size(); ++i) {
        b[2 + i] = static_cast<std::uint8_t>(m.f[i]);
    }
    return b;
}

Message message_from_bytes(const MessageRecord& b) {
    Message m;
    m.kind = b[0];
    m.priority = b[1];
    for (std::size_t i = 0; i < m.f.size(); ++i) {
        m.f[i] = b[2 + i];
    }
    return m;
}

// The turn after a wave started: a warning when it heads for a colony of the viewer (six chances in ten).
std::optional<InvaderNotice> invader_notice(const EmpireLayout& layout, const RecordTable& ships, int num_ships,
                                            const RecordTable& stars, std::int64_t stardate, std::int64_t last_wave,
                                            int viewer, Rng& rng) {
    const int invaders = layout.code(SpecialOwner::invaders);
    constexpr int kTravelling = 1, kStarBase = 500;
    constexpr std::int64_t kFirstStardate = 35000;
    if (stardate - 1 != last_wave) {
        return std::nullopt;
    }
    // The ship with the longest way to go tells where the wave heads.
    int star = -1, longest = 0;
    for (int s = num_ships; s-- > 0;) {
        if (ships.u8(s, 0x63) == invaders && ships.u8(s, 0x64) == kTravelling && ships.u8(s, 0x6D) > longest) {
            star = ships.i16(s, 0x65) - kStarBase;
            longest = ships.u8(s, 0x6D);
        }
    }
    const bool mine = star >= 0 && star < stars.count() && stars.mask_has(star, 0x38, viewer);
    if (!mine || rng.rnd(10) > 4) {
        return InvaderNotice{};
    }
    const int block = last_wave < kFirstStardate ? 0 : 4;
    return InvaderNotice{.room = true, .line = block + static_cast<int>(rng.rnd(4)) - 1};
}

// A message travels through the turn as an effect and is read back by message_of.
void push_message(TurnState& state, int empire, const Message& m) {
    OPENMOO2_LOG_TRACE("sim", "message of kind {} for empire {}", m.kind, empire);
    Message sent = m;
    // During some steps the tables are lent to the economy.
    const int planet_slots = std::max(state.planets.count(), state.economy_shell.planets.count());
    if (m.kind == static_cast<int>(MessageKind::colony) && planet_slots <= kPlanetSlotCount) {
        sent.b(kColonyExtra, sent.u8(kColonyExtra) & kRefitMark);  // the original's record
    }
    std::vector<std::int64_t> v{empire, sent.kind, sent.priority};
    v.insert(v.end(), sent.f.begin(), sent.f.end());
    state.effects.push_back({state.step, "message", std::move(v)});
}

std::optional<std::pair<int, Message>> message_of(const TurnEffect& effect) {
    if (effect.source != "message" || effect.v.size() != 3 + static_cast<std::size_t>(kMessageFields)) {
        return std::nullopt;
    }
    Message m;
    m.kind = static_cast<int>(effect.v[1]);
    m.priority = static_cast<int>(effect.v[2]);
    for (std::size_t i = 0; i < m.f.size(); ++i) {
        m.f[i] = static_cast<int>(effect.v[3 + i]);
    }
    return std::pair{static_cast<int>(effect.v[0]), m};
}

}  // namespace openmoo2::sim
