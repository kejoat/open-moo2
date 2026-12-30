// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Random events of 1.31 (docs/re/events.md, issue #129): the 36 event slots, the event_luck-race roll, the creation of
// an event once per turn, the picker routines, the domination tally and the effect of every kind per turn. Pure integer
// code in the original's arithmetic and order (`/` is C division), no I/O and no clock (ADR 0005). The state is the
// original's record layout as bytes (record_table.hpp), compared byte for byte with the model
// (original/tools/events.py). Routines of other subsystems are hooks (EventHooks) and everything that leaves the event
// code is an EventEffect. An event is its kind number 0..35; texts never appear.
#include <array>
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/event_rules.hpp"
#include "openmoo2/sim/record_table.hpp"
#include "openmoo2/sim/rng.hpp"  // size of the request of the damage routine

namespace openmoo2::sim {

inline constexpr int kEventNone16 = 0xFFFF;
inline constexpr int kDamageRequestSize = 0x49;

// Slot states: 0 free, 1 new, 2 running, 3 done, 4 running + announcement, 5 done + announcement, 6 new + announcement.
enum EventState : std::uint8_t {
    ev_free = 0,
    ev_new = 1,
    ev_running = 2,
    ev_done = 3,
    ev_run_news = 4,
    ev_done_news = 5,
    ev_new_news = 6
};

// opt.events.come_again (#1284): so many turns after an event is over its kind can come again. The slot counts in its
// timer, which nothing reads in a slot that is over: kWaitBase + the turns left. The timer of a running event is
// held at kWaitBase (only a plague gets there), so a slot closed by any other routine is seen as new and starts to
// wait.
inline constexpr int kComeAgainAfter = 20;
inline constexpr int kWaitBase = 100;

// Side effects of the event code that are not changes of the tables. `v` holds the values named below.
enum class EventEffectKind : std::uint8_t {
    tech_choices,       // victim, count, tech ids...
    max_pop,            // colony, victim, result
    fleet_pick,         // victim, count, a, b
    damage,             // the 0x49 request bytes
    recalc,             // colony
    gain_tech,          // empire, tech
    planet_changed,     // colony, code
    relation,           // amount, empire, other, 0
    leader_lost,        // leader
    ship_lost,          // ship
    research_complete,  // empire, field, 1
    spawn_monster,      // the monster's owner code, star, 1
    colony_dies,        // colony, -1
    ship_lost_of,       // empire
};
// The loot of the pirates (kind 15) from the slot's two values: the original has a signed word and nothing (-1) behind
// it; with fix.events.pirate_loot the second one is the high word.
[[nodiscard]] constexpr int loot_of(int low, int high) noexcept {
    return high < 0 ? static_cast<std::int16_t>(low) : (high << 16) | (low & 0xFFFF);
}

// What the supernova (kind 24) still needs, from the slot's two values: the original has a signed word and what it
// began with behind it, which nobody reads. In the Remake more than 32,767 stands in both: the second one is then 0x80
// above the third byte (#1791). A save with such a slot has the section WIDE (docs/design/remake-save.md).
inline constexpr int kSupernova = 24;
[[nodiscard]] constexpr bool long_work(int second) noexcept {
    return (second & 0xFF00) == 0x8000;
}
[[nodiscard]] constexpr int work_left(int first, int second) noexcept {
    return long_work(second) ? ((second & 0xFF) << 16) | (first & 0xFFFF) : static_cast<std::int16_t>(first);
}

// The weight of an empire in the draw of a victim, for events and invaders: the square of its lead over the one that is
// spared. The original keeps 16 bits of it, so a lead of 256 weighs nothing; `whole`: fix.events.large_empires (#1793).
// Who counts less than the spared one (a person on an easy level, for the invaders) weighs what the original gives him.
[[nodiscard]] int lead_weight(int lead, bool whole) noexcept;

struct EventEffect {
    EventEffectKind kind{};
    std::vector<std::int32_t> v{};
    friend bool operator==(const EventEffect&, const EventEffect&) = default;
};

// Routines outside the event code; an empty function gives the neutral answer (no techs, no fleet, 0, all zero bytes).
struct EventHooks {
    std::function<std::vector<int>(int)> tech_choices{};  // techs the empire may gain
    std::function<std::array<int, 3>(int)> fleet_pick{};  // {found (0 = none), a, b}
    std::function<int(int, int)> max_pop{};               // (colony, empire) -> maximum population
    std::function<std::vector<std::uint8_t>(const std::vector<std::uint8_t>&)> damage{};  // request -> 0x49 byte answer
    // Called with every effect right where the original calls the other subsystem (the turn loop applies it there, so
    // its draws come in the original's order); empty = the effects are only recorded.
    std::function<void(const EventEffect&)> apply{};
    // (empire, field, points collected) -> the points that stay when an event completes the field
    std::function<std::int32_t(int, int, std::int32_t)> kept_research{};
    // The tables and options the event code works on.
};

// The tables and hooks the event step works on.
struct EventWorld {
    RecordTable events{kEventRecord, kEventSlotCount};
    RecordTable players{kPlayerRecord, kPlayerSlotCount};
    RecordTable colonies{kColonyRecord, kColonySlotCount};
    RecordTable planets{kPlanetRecord, kPlanetSlotCount};
    RecordTable stars{kStarRecord, kStarSlotCount};
    RecordTable ships{kShipRecord, kShipSlotCount};
    RecordTable leaders{kLeaderRecord, kLeaderSlotCount};
    int num_players = 0;
    int num_colonies = 0;
    int num_ships = 0;
    int num_stars = 0;
    std::int64_t stardate = 35000;
    int difficulty = 0;
    int opt_events = 1;               // Random Events option
    int opt_invaders = 1;             // Race 13 attacks option
    int mode = 0;                     // 0 normal
    bool several_people = false;      // several humans at one computer (game mode 1)
    std::int64_t last_event = 35000;  // u32 stardate of the last random event
    int delay = 5;                    // u16: evaluations since the last event
    Rng rng{};
    EventHooks hooks{};
    std::vector<EventEffect> effects{};
};

// What a roaming monster did, for its event slot (0x2332C; type 10..14 = slot 19..23): it bombs the colony of planet
// `star`, or (`star` -1) it was beaten by `player`, or went away by itself (`player` -1).
// The event code over one world.
// `owner`: with fix.events.monster_news the empire whose colony is bombed (-1 for the other deeds), else kNoMonsterFix.
inline constexpr int kNoMonsterFix = -2;
// The last value of a monster's slot with fix.events.monster_news. kAttackToTell: the next news tell its attack.
// kAttackByBattle / kAttackNamedToTell: the same, written by the battles / seen by the event step, with the empire the
// story names in the low byte, so that the slot itself does not count as that empire's bad event.
inline constexpr int kAttackToTell = 1;
inline constexpr int kAttackByBattle = 0x100;
inline constexpr int kAttackNamedToTell = 0x200;
void monster_event(RecordTable& events, const EmpireLayout& lay, int type, int star, int player,
                   int owner = kNoMonsterFix);

// The random events over an EventWorld.
class Events {
public:
    // The counters of the lucky empires and their draw.
    Events(EventWorld& world, const EventRules& rules) : w_(world), r_(rules) {}

    // ---- event_luck races ----
    void event_luck_tick();
    [[nodiscard]] int event_luck_divisor() const;
    [[nodiscard]] int event_luck_roll();

    // ---- slot queries ----
    [[nodiscard]] bool player_has_bad_event(int player) const;
    [[nodiscard]] bool slot9_running() const;
    [[nodiscard]] int colony_event(int colony) const;
    [[nodiscard]] int star_event(int star) const;
    void clear_events_of_colony(int colony);

    // ---- pickers (reservoir sampling with rnd(count) == 1) ----
    [[nodiscard]] int pick_colony(int player, bool need_free);
    [[nodiscard]] int pick_colony_habitable(int player);
    [[nodiscard]] int pick_colony_not_barren(int player);
    // Weighted pick of an index; the weights are halved while their running sum reaches 0x200 (they are changed).
    [[nodiscard]] int pick_colony_rich(int player);
    [[nodiscard]] int pick_colony_poor(int player);
    [[nodiscard]] int pick_contact(int player);
    [[nodiscard]] int pick_star_owned(int player);
    [[nodiscard]] bool known_to_people(int player) const;
    // Chance, tally, slot set-up and the draw of a new event.
    [[nodiscard]] int pick_ship(int player);
    [[nodiscard]] int pick_leader(int player);
    [[nodiscard]] int pick_star_colonized();
    [[nodiscard]] int ships_in_orbit(int star) const;
    [[nodiscard]] int pirate_strength(int star) const;
    // Weighted pick of an index; the weights are halved while their running sum reaches 0x200 (they are changed).
    [[nodiscard]] int victim_weights_pick(PerEmpire<int>& weights, int n);
    [[nodiscard]] int pick_victim(int good);

    // ---- creation ----
    // The per-turn effects and the damage they ask for.
    [[nodiscard]] int trigger_chance();
    void domination_tally();
    void monster_event(int type, int star, int player);
    void monster_slot(int k);
    void set_message_event(int kind, int subject, bool has_target, int target);
    void reset_slots();
    void periodic_reset();
    void determine_event();

    // ---- per turn ----
    [[nodiscard]] std::vector<std::uint8_t> damage_request(int which, int colony);  // 0 impact, 1 accident, 2 quake
    void turn_effects();
    // fix.events.new_owner: the events of colonies go to their owners of now; without the switch nothing happens.
    void follow_owners();

private:
    // Starting an event, its effects and damage.
    void fill_slot(int kind, int victim, const std::vector<int>& techs, int col, int other, int ship,
                   const std::array<int, 3>& fleet);
    void effect_of(int k);
    void set_work_left(int k, int left, int second);
    void free_slot(int k);
    void count_waiting(const std::array<bool, kEventKinds>& told);
    [[nodiscard]] bool monster_about(int k) const;
    std::vector<std::uint8_t> apply_damage(int which, int colony);
    void quake_step(int k);
    void recalc(int colony) { push(EventEffectKind::recalc, {colony}); }
    void push(EventEffectKind k, std::vector<std::int32_t> v) {
        w_.effects.push_back({k, std::move(v)});
        if (w_.hooks.apply) {
            const EventEffect e = w_.effects.back();
            w_.hooks.apply(e);
        }
    }

    // Fields of event slot k.
    [[nodiscard]] int st(int k) const { return w_.events.u8(k, 1); }
    [[nodiscard]] int subj(int k) const { return w_.events.u8(k, 0); }
    [[nodiscard]] int timer(int k) const { return w_.events.i8(k, 2); }
    [[nodiscard]] int tgt(int k) const { return w_.events.i16(k, 3); }
    [[nodiscard]] int a(int k) const { return w_.events.i16(k, 5); }
    [[nodiscard]] int b(int k) const { return w_.events.i16(k, 7); }
    void set_st(int k, int v) { w_.events.w8(k, 1, v); }
    void cancel(int k) {
        set_st(k, ev_free);
        w_.events.w8(k, 0, 0xFF);
    }
    [[nodiscard]] bool active(int k) const {
        return st(k) == ev_running || st(k) == ev_run_news || st(k) == ev_new_news;
    }
    // Colony, star and random helpers.
    [[nodiscard]] int col_planet(int c) const { return w_.colonies.i16(c, 2); }
    [[nodiscard]] int col_star(int c) const { return w_.planets.u8(col_planet(c), 2); }
    [[nodiscard]] int star_orbit(int star, int k) const { return w_.stars.i16(star, 0x4A + 2 * k); }
    [[nodiscard]] bool star_mask_has(int star, int p) const { return w_.stars.mask_has(star, 0x38, p); }
    [[nodiscard]] int colony_research(int c) const { return w_.colonies.u16(c, 0xEB); }
    [[nodiscard]] int rnd(int n) { return static_cast<int>(w_.rng.rnd(static_cast<std::uint32_t>(n))); }
    [[nodiscard]] std::int32_t treasury(int p) const { return static_cast<std::int32_t>(w_.players.u32(p, 0x32)); }
    [[nodiscard]] int pick_colony_where(int player, bool free, const std::function<bool(int)>& pred);

    EventWorld& w_;
    const EventRules& r_;
};

}  // namespace openmoo2::sim
