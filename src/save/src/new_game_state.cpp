// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The game state of a new game (issue #182, docs/re/new-game-state.md). The tables are built in the byte layout of a
// save (sim::EconomyState holds them as record tables), the sim ports that the original also runs at game start (the
// research set-up, the design refresh, the AI job planner, the colony calculation) work on them, and the result is
// written into the flat file and parsed again, so every named field of the SaveFile is in line with its raw bytes.
#include "openmoo2/save/new_game_state.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <optional>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/message_queue.hpp"
#include "openmoo2/save/wide_save.hpp"
#include "openmoo2/sim/advanced_start.hpp"
#include "openmoo2/sim/ai.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/diplomacy.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/leaders.hpp"
#include "openmoo2/sim/movement.hpp"
#include "openmoo2/sim/research.hpp"
#include "openmoo2/sim/rng.hpp"
#include "openmoo2/sim/ship_design.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/sim/turn_small.hpp"

namespace openmoo2::save {
namespace {

#include "new_game_state_data.inc"

// Player record offsets (docs/re/formats/save.md).
constexpr int kPName = 1, kPRaceName = 0x15, kPEliminated = 0x24, kPRace = 0x25, kPColour = 0x26, kPPersonality = 0x27,
              kPControl = 0x28, kPHome = 0x29, kPTreasury = 0x32, kPStamp = 0x229, kPMix = 0x205, kPTheme = 0x206,
              kPNoPending = 0x59E, kPPendingOffer = 0x5A1, kPPicks = 0x89F, kPPicksCopy = 0x8BE, kPDesigns = 0x326,
              kPCommandPoints = 0x3A, kPTech = 0x117, kPArea = 0xC4, kPTarget = 0x321, kPCitizens = 0x5A2,
              kPCitizensAll = 0x5C4, kPAllSeeing = 0x8BA;
constexpr int kDesignSize = static_cast<int>(sim::kDesignBytes);  // bytes of one design slot
constexpr int kNameField = 20;  // text fields of the player record: 20 bytes, at most 19 characters
constexpr int kRaceNameField = kPEliminated - kPRaceName;  // the name of the race: at most 14 characters
constexpr std::int32_t kStartTreasury = 50;
constexpr std::int64_t kColonyShipCost = 500;

// Colony record offsets.
constexpr int kCOwner = 0, kCReserved = 1, kCPlanet = 2, kCMarker = 4, kCPop = 0xA, kCQueue = 0x115, kCLast = 0x123,
              kCIntegration = 0x12F;

// Planet record offsets.
constexpr int kPlColony = 0, kPlStar = 2, kPlOrbit = 3, kPlKind = 4, kPlSize = 5, kPlGravity = 6, kPlZone = 7,
              kPlClimate = 8, kPlPicture = 9, kPlMinerals = 0xA, kPlFood = 0xB, kPlFarms = 0xD, kPlSpecial = 0xF;

// Star record offsets.
constexpr int kStName = 0, kStX = 0xF, kStY = 0x11, kStSize = 0x13, kStOwner = 0x14, kStPicture = 0x15, kStClass = 0x16,
              kStLanes = 0x1F, kStSpecial = 0x28, kStWormhole = 0x29, kStVisited = 0x33, kStController = 0x37,
              kStColonised = 0x38, kStLeaders = 0x42, kStOrbit = 0x4A, kStWords = 0x54, kStMarks = 0x64,
              kStPromised = 0x67, kStNebula = 0x6F, kStArtifacts = 0x70;
constexpr int kSpecialArtifacts = 10, kSpecialGuarded = 11;
constexpr int kStNameBytes = 15;

// Ship record offsets.
constexpr int kShBuilder = 0x5D, kShOwner = 0x63, kShMode = 0x64, kShStar = 0x65, kShX = 0x67, kShY = 0x69;

// Leader record offsets (docs/re/formats/save.md "Leaders").
constexpr int kLKind = 0x23, kLCommon = 0x26, kLSpecial = 0x2A, kLTrait = 0x2E, kLRating = 0x32, kLAssigned = 0x35,
              kLStatus = 0x39, kLEmployer = 0x3A;
constexpr int kLOffered = 4, kLStranded = 5;  // leader states

// The technologies of the post-warp start (opt.newgame.post_warp_start, numeric ids): the first five only with
// Tactical Combat on. Then the states of four research fields (3 done, 2 can be researched).
constexpr std::array<int, 5> kPostWarpTactical{56, 20, 192, 25, 82};
constexpr std::array<int, 23> kPostWarp{13,  13,  22, 132, 26, 179, 71, 72, 51,  191, 163, 46,
                                        122, 155, 61, 87,  70, 73,  33, 57, 104, 180, 181};
constexpr std::array<std::pair<int, int>, 4> kPostWarpFields{{{3, 3}, {4, 3}, {20, 2}, {21, 3}}};

// Points of the 54 leader skills for the hire value (docs/re/leaders.md section 9; entries 2 and 3 depend on the kind).
constexpr std::array<int, 54> kSkillPoints{2, 4, 3, 6, 1, 2, 3, 6, 2, 4, 2, 4, 3, 6, 3, 6, 3, 6,
                                           2, 4, 4, 8, 1, 2, 3, 6, 2, 4, 1, 2, 1, 2, 2, 4, 3, 6,
                                           2, 4, 3, 6, 1, 2, 4, 8, 3, 6, 2, 4, 2, 4, 2, 4, 3, 6};

// Every refusal of the builder.
SaveError fail(SaveErrorCode code, std::string_view name, std::uint64_t offset, const std::string& detail) {
    OPENMOO2_LOG_DEBUG("save", "{}: new game state refused ({}): {}", log::untrusted(name), to_string(code), detail);
    return {.code = code,
            .file = std::string{name},
            .offset = offset,
            .message = std::format("{}: new game state: at offset 0x{:X}: {}", name, offset, detail)};
}

// Clears a text field and writes the text, cut to leave the end mark.
void put_text(sim::RecordTable& t, int record, int offset, std::string_view text, int field) {
    for (int i = 0; i < field; ++i) {
        t.w8(record, offset + i, 0);
    }
    const std::size_t n = std::min<std::size_t>(text.size(), static_cast<std::size_t>(field - 1));
    for (std::size_t i = 0; i < n; ++i) {
        t.w8(record, offset + static_cast<int>(i), static_cast<unsigned char>(text[i]));
    }
}

// A star is renamed by copying the new name with its end mark: what stood behind it in the field stays.
void rename_star(sim::RecordTable& stars, int star, std::string_view name) {
    const std::size_t n = std::min<std::size_t>(name.size(), kStNameBytes - 1);
    for (std::size_t i = 0; i < n; ++i) {
        stars.w8(star, kStName + static_cast<int>(i), static_cast<unsigned char>(name[i]));
    }
    stars.w8(star, kStName + static_cast<int>(n), 0);
}

// The flat file while it is written. Offsets are the 1.31 file's; with a larger Remake galaxy (#163) they are moved
// into the layout of its larger star and planet tables (SaveLayout).
class Flat {
public:
    explicit Flat(SaveLayout layout) : l_(layout), b_(layout.at(kStandardSize) + layout.wide_tail_size(), 0) {}
    void w8(std::size_t off, std::uint32_t v) { b_[l_.at(off)] = static_cast<std::uint8_t>(v); }
    void w16(std::size_t off, std::uint32_t v) {
        w8(off, v);
        w8(off + 1, v >> 8);
    }
    void w32(std::size_t off, std::uint32_t v) {
        w16(off, v);
        w16(off + 2, v >> 16);
    }
    void text(std::size_t off, std::string_view s, std::size_t field) {
        for (std::size_t i = 0; i + 1 < field && i < s.size(); ++i) {
            b_[off + i] = static_cast<std::uint8_t>(s[i]);
        }
    }
    void bytes(std::size_t off, const std::vector<std::uint8_t>& v) {
        std::copy(v.begin(), v.end(), b_.begin() + static_cast<std::ptrdiff_t>(l_.at(off)));
    }
    [[nodiscard]] Bytes& data() { return b_; }
    [[nodiscard]] const SaveLayout& layout() const { return l_; }

private:
    SaveLayout l_;
    Bytes b_;
};

// Builds the tables of a new game in the original's order of steps and random draws.
class Builder {
public:
    Builder(const NewGameStateInput& in, std::string_view name) : in_(in), name_(name) {}

    // The generator behind the last draw of the set-up.
    [[nodiscard]] std::uint32_t generator() const { return rng_.seed(); }

    Expected<SaveFile, SaveError> run() {
        // The table sizes of the galaxy (the original's, or more slots for a larger Remake galaxy, #163).
        const sim::GalaxyDimensions& d = in_.galaxy.dimensions;
        if (d.star_slots > static_cast<int>(kStarSlots)) {
            layout_.star_slots = static_cast<std::size_t>(d.star_slots);
        }
        if (d.planet_slots > static_cast<int>(kPlanetSlots)) {
            layout_.planet_slots = static_cast<std::size_t>(d.planet_slots);
        }
        if (in_.room_for_planets) {
            layout_ = with_room_for_planets(layout_, in_.galaxy.planets.size());
        }
        layout_.wide = in_.settings.players > kPlayerSlots;  // more than 8 empires: record layout 2
        if (in_.room_for_ships && !layout_.original()) {
            layout_.colony_slots = layout_.planet_slots;  // one for every planet
            layout_.ship_slots = static_cast<std::size_t>(sim::kMostShipSlots);
        }
        if (auto err = check()) {
            return Unexpected{*err};
        }
        es_.stars = sim::RecordTable(static_cast<int>(layout_.star_size()), static_cast<int>(layout_.star_slots));
        if (layout_.wide) {
            es_.players =
                sim::RecordTable(static_cast<int>(layout_.player_size()), static_cast<int>(layout_.player_slots()));
        }
        es_.colonies =
            sim::RecordTable(static_cast<int>(layout_.colony_size()), static_cast<int>(layout_.colony_slots));
        es_.ships = sim::RecordTable(sim::kShipRecord, static_cast<int>(layout_.ship_slots));
        es_.planets = sim::RecordTable(sim::kPlanetRecord, static_cast<int>(layout_.planet_slots));
        es_.num_players = in_.settings.players;
        es_.difficulty = in_.settings.difficulty;
        players_identity();
        pair_relations();
        if (auto err = empires()) {
            return Unexpected{*err};
        }
        galaxy_tables();
        colonies();
        leaders();
        rng_.set_seed(in_.galaxy.rng_after);  // an advanced start's fleet designs go on where the generator ended
        start_positions();
        if (in_.post_warp_start && in_.settings.tech_level == 1) {
            post_warp();
            for (int p = 0; p < players(); ++p) {
                designs_of(p);
            }
            economy();
        }
        OPENMOO2_LOG_DEBUG("save",
                           "new game state: {} empires, {} stars, {} planets, {} colonies, {} ships, start level {}, "
                           "{} star, {} colony and {} ship slots",
                           players(), in_.galaxy.stars.size(), in_.galaxy.planets.size(), es_.num_colonies,
                           es_.num_ships, in_.settings.tech_level, layout_.star_slots, layout_.colony_slots,
                           layout_.ship_slots);
        return flatten();
    }

private:
    [[nodiscard]] bool advanced() const { return in_.settings.tech_level == 2; }

    // The technologies and designs of the empires, one empire after the other. Their draws follow the personalities
    // of the computer players, before the galaxy is made (docs/re/new-game-state.md "What is built, in this order").
    std::optional<SaveError> empires() {
        rng_.set_seed(in_.start.rng_after);
        for (int p = 0; p < players(); ++p) {
            if (!start_technologies(p)) {
                return fail(SaveErrorCode::value_out_of_range, name_, kPlayerOffset,
                            std::format("no technology could be chosen for empire {}", p));
            }
            designs_of(p);
        }
        OPENMOO2_LOG_TRACE("save", "start technologies and designs of {} empires", players());
        return std::nullopt;
    }

    // Everything after the galaxy, in the original's order: ships, reserved colony slots, contacts, first jobs, what an
    // advanced start adds, the marks and the reserved ship slots.
    void start_positions() {
        clear_ships();
        if (!advanced()) {
            start_fleets();  // made with the home colonies; none in a pre-warp start
        }
        monsters();
        reserve_colony_slots();
        sim::MovementState shell = movement_shell();
        sim::contact_recalc(shell, sim::Movement(shell, *in_.movement, *in_.leaders));
        es_.players = shell.players;
        for (int c = es_.num_colonies - 1; c >= 0; --c) {
            sim::set_first_jobs(es_, *in_.economy, c);
        }
        shell = movement_shell();
        sim::Movement movement(shell, *in_.movement, *in_.leaders);
        movement.update_empires();
        es_.players = shell.players;
        economy();  // the command points of every empire: the lowest is the budget of an advanced start's fleets
        if (advanced()) {
            for (int p = players() - 1; p >= 0; --p) {
                sim::explore_start_range(shell, movement, p);
                sim::set_start_freighters(es_.players, *in_.new_game, p);
            }
            shell.give_back_stars(es_.stars);
            start_fleets();
            economy();
        }
        marks();
    }

    [[nodiscard]] sim::ResearchState research_shell() const {
        sim::ResearchState rs;
        rs.players = es_.players;
        rs.num_players = players();
        rs.options.tactical_combat_off = in_.settings.tactical_combat ? 0 : 1;
        rs.options.invader_attacks = in_.settings.antarans ? 1 : 0;
        rs.options.civilization_level = in_.settings.tech_level;
        rs.options.difficulty = in_.settings.difficulty;
        rs.options.stardate_x10 = in_.new_game->start_stardate_x10;
        rs.rng = rng_;
        return rs;
    }

    bool start_technologies(int p) {
        sim::ResearchState rs = research_shell();
        const int fields = in_.new_game->start_field_counts[in_.settings.tech_level];
        const bool ok = sim::start_technologies(rs, *in_.research, *in_.new_game, p, fields, in_.no_repair_offer);
        es_.players = rs.players;
        rng_ = rs.rng;
        return ok;
    }

    [[nodiscard]] sim::MovementState movement_shell() const {
        sim::MovementState ms;
        ms.players = es_.players;
        ms.ships = es_.ships;
        ms.take_stars(es_.stars, true);
        ms.colonies = es_.colonies;
        ms.planets = es_.planets;
        ms.num_ships = es_.num_ships;
        ms.num_stars = static_cast<int>(in_.galaxy.stars.size());
        ms.num_players = players();
        ms.num_colonies = es_.num_colonies;
        return ms;
    }

    // The tables of a turn step on the new game (the slot reservations are steps of every turn as well).
    [[nodiscard]] sim::TurnState turn_shell() const {
        sim::TurnState ts;
        ts.players = es_.players;
        ts.colonies = es_.colonies;
        ts.planets = es_.planets;
        ts.stars = es_.stars;
        ts.ships = es_.ships;
        ts.num_players = players();
        ts.num_colonies = es_.num_colonies;
        ts.num_ships = es_.num_ships;
        ts.num_stars = static_cast<int>(in_.galaxy.stars.size());
        ts.stardate = in_.new_game->start_stardate_x10;
        return ts;
    }

    // The free colony slots kept for the empires: one per free planet at a star an empire holds alone with a colony
    // ship, so only an average start has them.
    void reserve_colony_slots() {
        sim::TurnState ts = turn_shell();
        sim::star_controller_pass(ts, in_.economy->base_refund());
        es_.colonies = ts.colonies;
        es_.stars = ts.stars;
    }

    // Star masks, owner marks, the home stars' controllers, the citizen counters and the reserved free ship slots.
    void marks() {
        sim::Ai ai(es_, *in_.economy, *in_.ai);
        for (std::size_t s = 0; s < in_.galaxy.stars.size(); ++s) {
            ai.star_masks(static_cast<int>(s));
        }
        for (int p = 0; p < players(); ++p) {
            es_.stars.w8(es_.planets.u8(es_.players.u16(p, kPHome), kPlStar), kStController, p);
            int citizens = 0;
            for (int c = 0; c < es_.num_colonies; ++c) {
                citizens += es_.colonies.u8(c, kCOwner) == p ? es_.colonies.u8(c, kCPop) : 0;
            }
            es_.players.w16(p, kPCitizens, citizens);
            es_.players.w16(p, kPCitizensAll, citizens);
        }
        for (int c = 0; c < es_.num_colonies; ++c) {
            const int star = es_.planets.u8(es_.colonies.u16(c, kCPlanet), kPlStar);
            // The marks are written before the contacts: the human's own stars, with the all-seeing pick everybody's.
            const int owner = es_.colonies.u8(c, kCOwner);
            if (owner == 0 || es_.players.u8(0, kPAllSeeing) != 0) {
                es_.stars.w8(star, kStOwner, owner);
            }
            if (es_.stars.u8(star, kStSpecial) == kSpecialArtifacts) {
                es_.stars.w8(star, kStArtifacts, 1);  // the artifacts of a settled star are used up
            }
        }
        sim::TurnState ts = turn_shell();
        sim::ship_slots_reserve(ts, *in_.turn_small, 0);
        es_.ships = ts.ships;
        OPENMOO2_LOG_TRACE("save", "start marks set for {} stars and {} colonies", in_.galaxy.stars.size(),
                           es_.num_colonies);
    }

    // Everything the steps index into must be there.
    [[nodiscard]] std::optional<SaveError> check() const {
        if (in_.new_game == nullptr || in_.research == nullptr || in_.design == nullptr || in_.economy == nullptr ||
            in_.leaders == nullptr || in_.ai == nullptr || in_.movement == nullptr || in_.turn_small == nullptr ||
            in_.diplomacy == nullptr) {
            return fail(SaveErrorCode::value_out_of_range, name_, 0, "a rule table pointer is not set");
        }
        const std::size_t players = in_.settings.players;
        if (players < 1 || players > kWidePlayerSlots || in_.start.players.size() != players) {
            return fail(SaveErrorCode::count_out_of_range, name_, kPlayerCountOffset,
                        std::format("{} players in the settings, {} in the set-up", players, in_.start.players.size()));
        }
        if (in_.galaxy.stars.size() > layout_.star_slots || in_.galaxy.planets.size() > layout_.planet_slots ||
            layout_.star_slots > kMaxGameStarSlots || layout_.planet_slots > 5 * kMaxGameStarSlots) {
            return fail(SaveErrorCode::count_out_of_range, name_, kStarCountOffset,
                        std::format("{} stars and {} planets exceed the tables {} and {} (at most {} star slots)",
                                    in_.galaxy.stars.size(), in_.galaxy.planets.size(), layout_.star_slots,
                                    layout_.planet_slots, kMaxGameStarSlots));
        }
        if (in_.galaxy.home_planets.size() < players) {
            return fail(SaveErrorCode::count_out_of_range, name_, kPlayerOffset,
                        std::format("{} home planets for {} players", in_.galaxy.home_planets.size(), players));
        }
        for (std::size_t p = 0; p < players; ++p) {
            if (in_.galaxy.home_planets[p] < 0 ||
                static_cast<std::size_t>(in_.galaxy.home_planets[p]) >= in_.galaxy.planets.size()) {
                return fail(SaveErrorCode::count_out_of_range, name_, kPlayerOffset,
                            std::format("player {} has no home planet (planet {})", p, in_.galaxy.home_planets[p]));
            }
        }
        for (const auto& [owner, planet] : in_.galaxy.colonies) {
            if (owner < 0 || static_cast<std::size_t>(owner) >= players || planet < 0 ||
                static_cast<std::size_t>(planet) >= in_.galaxy.planets.size()) {
                return fail(SaveErrorCode::count_out_of_range, name_, kColonyOffset,
                            std::format("a colony of empire {} on planet {}: there are {} empires and {} planets",
                                        owner, planet, players, in_.galaxy.planets.size()));
            }
        }
        if (in_.leader_pool.size() != kPoolLeaders) {
            return fail(
                SaveErrorCode::count_out_of_range, name_, 0x19A9B,
                std::format("the leader file has {} records, {} are needed", in_.leader_pool.size(), kPoolLeaders));
        }
        return std::nullopt;
    }

    [[nodiscard]] int players() const { return in_.settings.players; }

    // ---- players ------------------------------------------------------------------------------------------------
    // Names, race, picks, treasury and marks of every player record.
    void players_identity() {
        auto& pl = es_.players;
        for (int p = 0; p < players(); ++p) {
            const sim::PlayerSetup& s = in_.start.players[static_cast<std::size_t>(p)];
            put_text(pl, p, kPName, p == 0 ? in_.human_ruler : ruler_name(s, p), kNameField);
            put_text(pl, p, kPRaceName, race_name(p), kRaceNameField);
            pl.w8(p, kPEliminated, 0);
            pl.w8(p, kPRace, s.race);
            pl.w8(p, kPColour, s.banner);
            pl.w8(p, kPPersonality, s.personality);
            pl.w8(p, kPControl, s.objective);
            pl.w8(p, kPMix, s.class_mix);
            pl.w8(p, kPTheme, s.theme);
            pl.w16(p, kPHome, in_.galaxy.home_planets[static_cast<std::size_t>(p)]);
            pl.w32(p, kPTreasury, treasury(s));
            for (std::size_t k = 0; k < sim::kPickCount; ++k) {
                pl.w8(p, kPPicks + static_cast<int>(k), static_cast<std::uint8_t>(s.picks[k]));
                pl.w8(p, kPPicksCopy + static_cast<int>(k), static_cast<std::uint8_t>(s.picks_copy[k]));
            }
            // One date per empire; nothing reads them, so the wide record has no more places than the original's.
            for (int k = 0; k < std::min(players(), static_cast<int>(kPlayerSlots)); ++k) {
                pl.w32(p, kPStamp + 4 * k, static_cast<std::uint32_t>(in_.new_game->start_stardate_x10));
            }
            pl.w8(p, kPNoPending, 0xFF);
            pl.w8(p, kPPendingOffer, 0xFF);
            pl.w8(p, 0xE72, 0xFF);     // surrender choice: none
            pl.w8_of(p, 0x584, p, 1);  // an empire knows itself: no new contact
            pl.w8_of(p, 0x595, p, 1);
            pl.w8(p, 0xE5F, 0x4F);
        }
    }

    // The start attitude of every empire to every other by their races, the counters and marks of every pair.
    void pair_relations() {
        sim::DiplomacyState ds;
        ds.core.players = es_.players;
        ds.core.num_players = players();
        sim::Diplomacy(ds, *in_.diplomacy, *in_.research).init_pair_state();
        es_.players = ds.core.players;
    }

    [[nodiscard]] bool human(int p) const {
        return p == 0 || in_.start.players[static_cast<std::size_t>(p)].objective == 100;
    }
    [[nodiscard]] std::string ruler_name(const sim::PlayerSetup& s, int p) const {
        if (human(p)) {
            const auto more = static_cast<std::size_t>(p) - 1;
            return more < in_.more_rulers.size() ? in_.more_rulers[more] : std::string{};
        }
        // A campaign may name the rulers of its empires (the computer players follow the humans).
        const std::size_t computer = static_cast<std::size_t>(p) - 1 - in_.more_rulers.size();
        if (computer < in_.settings.given.size() && !in_.settings.given[computer].ruler.empty()) {
            return in_.settings.given[computer].ruler;
        }
        // The race's group of names; the rule says only among how many of it the draw is (#1992).
        const std::size_t index = static_cast<std::size_t>(s.race) * static_cast<std::size_t>(sim::kRulerNameGroup) +
                                  static_cast<std::size_t>(std::max<int>(s.name_index, 0));
        return index < in_.ruler_names.size() ? in_.ruler_names[index] : std::string{};
    }
    // The name of an empire's race: a human's custom race has the name typed for it, an empty one too, as in the
    // original (docs/re/new-game.md).
    [[nodiscard]] std::string race_name(int p) const {
        const auto k = static_cast<std::size_t>(p);
        if (human(p) && k < in_.custom_race_names.size() && in_.custom_race_names[k]) {
            return *in_.custom_race_names[k];
        }
        const std::uint8_t race = in_.start.players[k].race;
        return race < in_.race_names.size() ? in_.race_names[race] : std::string{};
    }
    [[nodiscard]] std::int32_t treasury(const sim::PlayerSetup& s) const {
        if (advanced()) {
            return sim::advanced_treasury(*in_.new_game, s.picks[5]);
        }
        return kStartTreasury;
    }

    // ---- stars, planets -----------------------------------------------------------------------------------------
    // Star and planet records from the generated galaxy.
    void galaxy_tables() {
        const sim::GeneratedGalaxy& g = in_.galaxy;
        auto& st = es_.stars;
        auto& pl = es_.planets;
        for (int s = 0; s < st.count(); ++s) {
            st.w8(s, kStMarks, 0xFF);  // every slot, used or not
            st.w8(s, kStMarks + 1, 0xFF);
        }
        for (std::size_t i = 0; i < g.stars.size(); ++i) {
            const int s = static_cast<int>(i);
            const sim::GeneratedStar& gs = g.stars[i];
            std::string text;
            if (gs.name_index >= 0 && static_cast<std::size_t>(gs.name_index) < in_.star_names.size()) {
                text = in_.star_names[static_cast<std::size_t>(gs.name_index)];
            }
            put_text(st, s, kStName, text, kStNameBytes);
            st.w16(s, kStX, static_cast<std::uint16_t>(gs.x));
            st.w16(s, kStY, static_cast<std::uint16_t>(gs.y));
            st.w8(s, kStSize, gs.size);
            st.w8(s, kStOwner, static_cast<std::uint8_t>(gs.owner));
            st.w8(s, kStPicture, gs.picture);
            st.w8(s, kStClass, static_cast<std::uint8_t>(gs.spectral));
            for (int k = 0; k < 9; ++k) {
                st.w8(s, kStLanes + k, gs.blocked_lanes[static_cast<std::size_t>(k)]);
            }
            st.w8(s, kStSpecial, gs.special);
            st.w8(s, kStWormhole, static_cast<std::uint8_t>(gs.wormhole));
            // 0xFF = a black hole, which every empire counts as visited.
            const sim::EmpireLayout& lay = sim::layout_of(es_.players);
            st.set_mask(s, kStVisited, gs.visited == 0xFF ? static_cast<int>(lay.all_empires()) : gs.visited);
            st.w8(s, kStController, 0xFF);
            for (int k = 0; k < lay.slots; ++k) {
                st.w8_of(s, kStLeaders, k, 0xFF);
                st.w16_of(s, kStWords, k, 0xFFFF);
            }
            for (int o = 0; o < 5; ++o) {
                st.w16(s, kStOrbit + 2 * o, static_cast<std::uint16_t>(gs.orbits[static_cast<std::size_t>(o)]));
            }
            // One mark per empire, -1 at the start; the original leaves the places without an empire at 0.
            for (int e = 0; e < (layout_.wide ? lay.slots : players()); ++e) {
                st.w8_of(s, kStPromised, e, 0xFF);
            }
            st.w8(s, kStNebula, gs.in_nebula);
        }
        const std::size_t used = g.planets.size();
        const std::size_t records = std::min<std::size_t>(used + g.planet_leftovers.size(), layout_.planet_slots);
        for (std::size_t i = 0; i < records; ++i) {
            const int p = static_cast<int>(i);
            const sim::GeneratedPlanet& gp = i < used ? g.planets[i] : g.planet_leftovers[i - used];
            pl.w16(p, kPlColony, 0xFFFF);
            pl.w8(p, kPlStar, gp.star);
            pl.w8(p, kPlOrbit, gp.orbit);
            pl.w8(p, kPlKind, gp.kind);
            pl.w8(p, kPlSize, gp.size);
            pl.w8(p, kPlGravity, gp.gravity);
            pl.w8(p, kPlZone, gp.zone);
            pl.w8(p, kPlClimate, gp.climate);
            pl.w8(p, kPlPicture, gp.picture);
            pl.w8(p, kPlMinerals, gp.minerals);
            pl.w8(p, kPlFood, gp.food);
            pl.w8(p, kPlFarms, gp.farms);
            pl.w8(p, kPlSpecial, gp.special);
        }
        // The guarded star has its own name, the home stars carry the home name of their race.
        if (!g.stars.empty() && g.stars[0].special == kSpecialGuarded && !in_.guarded_star_name.empty()) {
            rename_star(st, 0, in_.guarded_star_name);
        }
        // Two empires with the same race picture: only the first one's star gets the name, the other keeps the drawn
        // one.
        std::array<bool, 256> named{};
        for (int p = 0; p < players(); ++p) {
            const int planet = in_.galaxy.home_planets[static_cast<std::size_t>(p)];
            const int star = pl.u8(planet, kPlStar);
            const std::uint8_t race = in_.start.players[static_cast<std::size_t>(p)].race;
            if (race < in_.home_star_names.size() && !std::exchange(named.at(race), true)) {
                rename_star(st, star, in_.home_star_names[race]);
            }
        }
    }

    // ---- research -----------------------------------------------------------------------------------------------
    // opt.newgame.post_warp_start: what 1.40b23 does at the end of a new game with its extra start level, an average
    // start whose empires also know every technology up to 250 research points (docs/re/fixes-140b23.md).
    void post_warp() {
        sim::ResearchState rs = research_shell();
        sim::Research research(rs, *in_.research);
        const auto learn = [&](const auto& techs) {
            for (int p = 0; p < players(); ++p) {
                for (const int app : techs) {
                    (void)research.gain_app(p, app);  // false only for a field chain that loops (no shipped table)
                }
            }
        };
        if (in_.settings.tactical_combat) {
            learn(kPostWarpTactical);
        }
        learn(kPostWarp);
        for (int p = 0; p < players(); ++p) {
            for (const auto& [field, state] : kPostWarpFields) {
                rs.players.w8(p, kPArea + field, static_cast<std::uint32_t>(state));
            }
            for (int b = 0; b < 3; ++b) {
                rs.players.w8(p, kPTarget + b, 0);  // no research target, no gain flag at the start
            }
        }
        es_.players = rs.players;
        rng_ = rs.rng;
    }

    // ---- designs ------------------------------------------------------------------------------------------------
    [[nodiscard]] sim::DesignState design_state(int p) const {
        sim::DesignState ds;
        ds.current = in_.design->fix_own_prices ? p : 0;  // whose prices count: the original's first human, or `p`
        ds.ship_names = &in_.ship_names;
        ds.scout_name = in_.scout_name;
        ds.players = es_.players;
        ds.ships = es_.ships;
        ds.num_players = players();
        ds.stardate = static_cast<int>(in_.new_game->start_stardate_x10);
        ds.tactical_off = in_.settings.tactical_combat ? 0 : 1;
        ds.rng = rng_;
        return ds;
    }

    // Before every ship of an advanced start fleet the original refreshes the designs of its empire: a step of every
    // picture with Tactical Combat off, new designs of a computer player with it on.
    void refresh_designs(int p) {
        sim::DesignState ds = design_state(p);
        sim::ShipDesign sd(*in_.design, ds);
        sd.update_player_ship_designs(p, in_.hull_names, !human(p), in_.settings.difficulty, 0);
        es_.players = ds.players;
        rng_ = ds.rng;
    }

    void designs_of(int p) {
        sim::DesignState ds = design_state(p);
        sim::ShipDesign sd(*in_.design, ds);
        sd.init_player_ship_designs(p, in_.hull_names, advanced(), in_.settings.difficulty);
        if (in_.settings.tech_level == 1) {
            colony_ship_design(ds, sd, p);
        }
        // The supply range (parsecs of the best known fuel cell) and the AI choices made at the start.
        ds.players.w16(p, 0x324,
                       static_cast<std::uint32_t>(in_.design->fuel[static_cast<std::size_t>(sd.best_fuel(p))][1]));
        ds.players.w8(p, 0x59F, 1);
        ds.players.w8(p, 0x5A0, ds.players.u8(p, kPPicks + 29) == 1 ? 4 : 2);  // ship speed (fast ships pick)
        es_.players = ds.players;
        rng_ = ds.rng;
    }

    // The sixth design of an empire of an average start is the colony ship (verified on 17 empires of three recorded
    // games: the same record for every race; its cost shows the government discount).
    void colony_ship_design(sim::DesignState& ds, const sim::ShipDesign& sd, int p) const {
        const int base = kPDesigns + 5 * kDesignSize;
        for (int b = 0; b < kDesignSize; ++b) {
            ds.players.w8(p, base + b, 0);
        }
        put_text(ds.players, p, base, in_.colony_ship_name, 16);
        ds.players.w8(p, base + 0x11, 1);  // ship kind 1: colony ship
        ds.players.w8(p, base + 0x13, 1);  // the first drive
        ds.players.w8(p, base + 0x14, 2);  // parsecs a turn; +0x12 = 0: no shield
        ds.players.w8(p, base + 0x16, 1);  // the first armour
        ds.players.w8(p, base + 0x18, 0x08);
        ds.players.w8(p, base + 0x5C, 0x2D);
        ds.players.w16(p, base + 0x5E, static_cast<std::uint32_t>(sd.govt_discount(p, kColonyShipCost)));
        ds.players.w8(p, base + 0x60, 10);
    }

    // ---- colonies -----------------------------------------------------------------------------------------------
    // Free every colony slot, then make the home colonies and the advanced start's.
    void colonies() {
        const sim::GeneratedGalaxy& g = in_.galaxy;
        auto& co = es_.colonies;
        for (int c = 0; c < co.count(); ++c) {
            co.w8(c, kCOwner, 0xFF);
            co.w8(c, kCReserved, 0xFF);
            co.w16(c, kCPlanet, 0xFFFF);
            co.w16(c, kCMarker, 0xFFFF);
        }
        // Slot order: the home colonies by star, then the colonies of the advanced start in the order they were made.
        std::vector<std::pair<int, int>> homes;
        std::vector<std::pair<int, int>> extra;
        for (std::size_t k = 0; k < g.colonies.size(); ++k) {
            (k < static_cast<std::size_t>(players()) ? homes : extra).emplace_back(g.colonies[k]);
        }
        std::stable_sort(homes.begin(), homes.end(), [&](const auto& a, const auto& b) {
            return g.planets[static_cast<std::size_t>(a.second)].star <
                   g.planets[static_cast<std::size_t>(b.second)].star;
        });
        std::vector<std::pair<int, int>> order = homes;
        order.insert(order.end(), extra.begin(), extra.end());
        int slot = 0;
        for (const auto& [owner, planet] : order) {
            make_colony(slot++, owner, planet);
        }
        es_.num_colonies = slot;
    }

    void make_colony(int c, int owner, int planet) {
        auto& co = es_.colonies;
        auto& pl = es_.planets;
        for (int i = 0; i < co.record_size(); ++i) {
            co.w8(c, i, 0);
        }
        co.w8(c, kCOwner, owner);
        co.w8(c, kCReserved, 0xFF);
        co.w16(c, kCPlanet, planet);
        co.w16(c, kCMarker, 0xFFFF);
        pl.w16(planet, kPlColony, c);
        const bool is_home = in_.galaxy.home_planets[static_cast<std::size_t>(owner)] == planet;
        for (int s = 0; s < 7; ++s) {
            co.w16(c, kCQueue + 2 * s, 0xFFFF);
        }
        co.w16(c, kCLast, 0xFFFF);
        co.w8(c, kCIntegration, 4);
        sim::set_up_start_colony(es_, *in_.economy, *in_.ai, *in_.new_game, c, is_home, in_.settings.tech_level);
        const int star = pl.u8(planet, kPlStar);
        const int bit = sim::layout_of(es_.players).bit(owner);
        es_.stars.add_to_mask(star, kStColonised, bit);
        es_.stars.add_to_mask(star, kStVisited, bit);
    }

    // ---- leaders ------------------------------------------------------------------------------------------------
    // The 67 leader records from the player's file, with the start's skills, offers and stranded leaders.
    void leaders() {
        auto& le = es_.leaders;
        for (std::size_t i = 0; i < kPoolLeaders; ++i) {
            for (std::size_t b = 0; b < kLeaderRecordBytes; ++b) {
                le.w8(static_cast<int>(i), static_cast<int>(b), in_.leader_pool[i][b]);
            }
        }
        const auto& d = in_.start.leaders;
        const auto special = [&](int record, const std::array<std::uint32_t, 2>& m) {
            le.w32(record, kLCommon, m[1]);
            le.w32(record, kLSpecial, m[0]);
        };
        special(0x29, d.colony_special);
        special(0x34, d.officer_special);
        le.w8(0x41, kLTrait, d.tech_a);
        le.w8(0x41, kLTrait + 1, d.tech_b);
        for (std::size_t i = 0; i < in_.galaxy.leaders.size() && i < kPoolLeaders; ++i) {
            if (in_.galaxy.leaders[i] == kLStranded) {
                le.w8(static_cast<int>(i), kLStatus, kLStranded);
            }
        }
        for (const auto& [leader, star] : in_.galaxy.stranded) {
            le.w16(leader, kLAssigned, star);
        }
        for (std::size_t i = 0; i < kPoolLeaders; ++i) {
            le.w16(static_cast<int>(i), kLRating, hire_value(static_cast<int>(i)));
        }
        // Advanced start: the leaders offered to the empires, and those that waited at a star the start colonised go
        // back to the pool.
        for (const auto& [leader, empire] : in_.galaxy.offers) {
            le.w8(leader, kLStatus, kLOffered);
            le.w8(leader, kLEmployer, empire);
        }
        sim::LeaderState ls;
        ls.leaders = es_.leaders;
        ls.players = es_.players;
        ls.num_players = players();
        for (int i = static_cast<int>(kPoolLeaders) - 1; i >= 0; --i) {
            const bool waits = std::any_of(in_.galaxy.stranded.begin(), in_.galaxy.stranded.end(),
                                           [i](const auto& entry) { return entry.first == i; });
            if (le.u8(i, kLStatus) == kLStranded && !waits) {
                sim::Leaders(ls, *in_.leaders).release(i);
            }
        }
        es_.leaders = ls.leaders;
    }

    // The hire value (+0x32): the points of the skills that fit the leader's kind, plus 1, 3 or 4 for every extra
    // ability by the cost of its research field (0x946B7, docs/re/new-game-state.md).
    [[nodiscard]] int hire_value(int record) const {
        const auto& le = es_.leaders;
        const int kind = le.u8(record, kLKind);
        const std::uint32_t common = le.u32(record, kLCommon);
        const std::uint32_t special = le.u32(record, kLSpecial);
        int sum = 0;
        for (std::size_t k = 0; k < sim::kLeaderSkillCount; ++k) {
            const auto& row = in_.leaders->skills[k];
            const auto mask = static_cast<std::uint32_t>(row[1]);
            const bool has = row[0] == 0
                                 ? (common & mask) != 0
                                 : ((row[0] == 1 && kind == 0) || (row[0] == 2 && kind == 1)) && (special & mask) != 0;
            if (!has) {
                continue;
            }
            int points = kSkillPoints[k];
            if (k == 2 || k == 3) {
                points = (k == 2 ? 3 : 6) / (kind == 0 ? 1 : 3);
            }
            sum += points;
        }
        for (int t = 0; t < 3; ++t) {
            const int app = le.u8(record, kLTrait + t);
            if (app == 0 || app >= sim::kResearchApps) {
                continue;
            }
            const int field = in_.research->app_field[static_cast<std::size_t>(app)];
            if (field < 0) {
                sum = 1;  // quirk: a technology of no field sets the sum to 1 instead of adding 1
                continue;
            }
            constexpr int kCheap = 1000, kDear = 5000;
            const int cost = in_.research->field_cost[static_cast<std::size_t>(field)];
            sum += cost < kCheap ? 1 : (cost < kDear ? 3 : 4);
        }
        return sum;
    }

    // ---- ships --------------------------------------------------------------------------------------------------
    void clear_ships() {
        auto& sh = es_.ships;
        for (int i = 0; i < sh.count(); ++i) {
            sh.w8(i, kShMode, kShipFreeMode);
            sh.w16(i, kShStar, 0xFFFF);  // free slots: no destination, no officer
            sh.w16(i, 0x74, 0xFFFF);
        }
        es_.num_ships = 0;
    }

    void monsters() {
        for (const auto& [star, owner] : in_.galaxy.monster_list) {
            if (es_.num_ships < es_.ships.count()) {
                write_monster(es_.num_ships++, star, owner);
            }
        }
    }

    // The empires' first ships, each a copy of one of its designs.
    void start_fleets() {
        auto& sh = es_.ships;
        sim::FleetInputs fi;
        fi.tech_level = in_.settings.tech_level;
        fi.homes = sim::home_stars(in_.galaxy);
        fi.monsters = in_.galaxy.monster_ships;
        for (int p = 0; p < players(); ++p) {
            std::array<std::uint8_t, 6> hulls{};
            for (int d = 0; d < 6; ++d) {
                hulls[static_cast<std::size_t>(d)] =
                    static_cast<std::uint8_t>(es_.players.u8(p, kPDesigns + d * kDesignSize + 0x10));
            }
            fi.design_hulls.push_back(hulls);
            fi.command_points.push_back(es_.players.i16(p, kPCommandPoints));
            fi.cap_tech_known.push_back(es_.players.u8(p, kPTech + in_.new_game->advanced_tech) == 3);
        }
        for (const sim::StartShip& s : sim::start_ships(*in_.new_game, fi)) {
            if (advanced()) {
                refresh_designs(s.owner);
            }
            std::array<std::uint8_t, sim::kDesignBytes> design{};
            for (int b = 0; b < kDesignSize; ++b) {
                design[static_cast<std::size_t>(b)] =
                    static_cast<std::uint8_t>(es_.players.u8(s.owner, kPDesigns + s.design_slot * kDesignSize + b));
            }
            const auto rec = sim::ship_record(design, s);
            for (std::size_t b = 0; b < rec.size(); ++b) {
                sh.w8(s.slot, static_cast<int>(b), rec[b]);
            }
            if (!in_.settings.tactical_combat) {  // with tactical combat off the name gets the count of its hull class
                std::string name;
                for (int b = 0; b < 16 && rec[static_cast<std::size_t>(b)] != 0; ++b) {
                    name += static_cast<char>(rec[static_cast<std::size_t>(b)]);
                }
                put_text(sh, s.slot, 0, std::format("{} {}", name, s.name_number), 16);
                const int hull = rec[0x10];
                const int counter = 0x578 + 2 * hull;
                es_.players.w16(s.owner, counter, es_.players.u16(s.owner, counter) + 1);
            }
            es_.num_ships = std::max<int>(es_.num_ships, s.slot + 1);
        }
    }

    void write_monster(int slot, int star, int owner) {
        auto& sh = es_.ships;
        const auto which =
            static_cast<std::size_t>(owner - sim::layout_of(es_.players).code(sim::SpecialOwner::guardian));
        const auto& tail = kMonsterTail.at(which);
        for (std::size_t b = 0; b < tail.size(); ++b) {
            sh.w8(slot, 0x10 + static_cast<int>(b), tail[b]);
        }
        sh.w8(slot, kShBuilder, owner);  // the table has the original's codes
        sh.w8(slot, kShOwner, owner);
        put_text(sh, slot, 0, in_.monster_names.at(which), 16);
        sh.w16(slot, kShStar, star);
        sh.w16(slot, kShX, static_cast<std::uint16_t>(in_.galaxy.stars[static_cast<std::size_t>(star)].x));
        sh.w16(slot, kShY, static_cast<std::uint16_t>(in_.galaxy.stars[static_cast<std::size_t>(star)].y));
    }

    // ---- derived values -----------------------------------------------------------------------------------------
    void economy() {
        sim::Economy eco(es_, *in_.economy);
        eco.all_colony_calculations();
    }

    // ---- the file -----------------------------------------------------------------------------------------------
    // Header and tables into the flat file, which is parsed again.
    Expected<SaveFile, SaveError> flatten() {
        Flat f(layout_);
        const sim::GeneratedGalaxy& g = in_.galaxy;
        const auto& s = in_.settings;
        // Header (docs/re/formats/save.md "Settings block"; the player's own options are the defaults).
        f.w32(0, kFormatVersion);
        f.text(4, description(), 37);
        f.w32(0x29, static_cast<std::uint32_t>(in_.new_game->start_stardate_x10));
        f.w8(0x2D, in_.more_rulers.empty() ? 0 : 1);  // game mode: 1 = several humans at one computer
        const std::array<std::uint8_t, 12> option_flags{1, 1, 1, 0, 0, 1, 1, 0, 1, 1, 0, 1};
        for (std::size_t i = 0; i < option_flags.size(); ++i) {
            f.w8(0x2E + i, option_flags[i]);
        }
        f.w8(0x30, s.random_events ? 1 : 0);
        f.w8(0x3F, 1);  // switch and volume pairs of the options (volume 50)
        f.w8(0x40, 50);
        f.w8(0x41, 1);
        f.w8(0x42, 50);
        f.w8(0x43, 0xFF);
        f.w8(0x101, s.antarans ? 1 : 0);
        f.w8(0x102, s.difficulty);
        f.w8(0x103, s.players);
        f.w8(0x104, s.galaxy_size);
        f.w8(0x105, s.galaxy_age);
        f.w8(0x106, s.tactical_combat ? 0 : 1);
        f.w8(0x107, s.tech_level);
        f.w32(0x108, in_.seed);
        f.w8(0x10C, 2);
        f.w8(0x10E, 1);
        f.w8(0x110, 0x82);
        // The last step of the original's set-up puts the generator back on the galaxy seed (#946): every game starts
        // its first turn there, whatever the set-up drew.
        f.w32(0x257, in_.seed);
        f.w16(0x25B, static_cast<std::uint32_t>(es_.num_colonies));
        // Tables.
        f.bytes(kColonyOffset, es_.colonies.bytes());
        f.w16(kPlanetCountOffset, static_cast<std::uint32_t>(g.planets.size()));
        f.bytes(kPlanetOffset, es_.planets.bytes());
        f.w16(kStarCountOffset, static_cast<std::uint32_t>(g.stars.size()));
        f.bytes(kStarOffset, es_.stars.bytes());
        f.bytes(kStarGapOffset, es_.leaders.bytes());
        f.w16(kPlayerCountOffset, static_cast<std::uint32_t>(players()));
        f.bytes(kPlayerOffset, es_.players.bytes());
        f.w16(kShipCountOffset, static_cast<std::uint32_t>(es_.num_ships));
        f.bytes(kShipOffset, es_.ships.bytes());
        tail(f);
        auto parsed = parse_save(f.data(), name_, layout_);
        if (!parsed) {
            return Unexpected{parsed.error()};
        }
        if (layout_.wide) {
            share_message_queue(*parsed, *parsed);  // the longer list; the original's: tail()
        }
        return std::move(*parsed);
    }

    [[nodiscard]] std::string description() const {
        int own = 0;
        for (int c = 0; c < es_.num_colonies; ++c) {
            own += es_.colonies.u8(c, kCOwner) == 0 ? 1 : 0;
        }
        const std::string_view noun = own == 1 ? "colony" : "colonies";
        return std::format("{}, {}, {} {}", in_.human_ruler, race_name(0), own, noun);
    }

    // The part behind the ship table as a fresh game has it.
    void tail(Flat& f) const {
        constexpr std::size_t kBoxes = 0x31B4C;
        // The popup boxes of the map and their order (constants of a fresh game, hypothesis).
        f.w16(kBoxes + 0x00 + 2, 0xFFFF);
        f.w16(kBoxes + 0x04, 0x01E0);
        f.w16(kBoxes + 0x06, 0x0280);
        f.w16(kBoxes + 0x08, 0x16);
        f.w16(kBoxes + 0x0A, 0x16);
        for (std::size_t b = 0; b < 5; ++b) {
            f.w8(kBoxes + 0x1C * b, static_cast<std::uint32_t>(b));
        }
        for (const std::size_t b : {1U, 3U, 4U}) {
            f.w32(kBoxes + 0x1C * b + 8, 0xFFFFFFFFU);
        }
        f.w16(kBoxes + 0x1C * 2 + 2, 0xFFFF);
        f.w16(kBoxes + 0x1C * 2 + 4, 0x0110);
        f.w16(kBoxes + 0x1C * 2 + 6, 0x00C8);
        f.w16(kBoxes + 0x1C * 2 + 8, 0x16);
        f.w16(kBoxes + 0x1C * 2 + 10, 0x16);
        f.w16(kBoxes + 0x1C * 2 + 0x14, 0x00C8);
        f.w16(kBoxes + 0x1C * 2 + 0x16, 0x27);
        for (std::size_t b = 0; b < 5; ++b) {
            f.w16(0x31BD8 + 2 * b, static_cast<std::uint32_t>(b));
        }
        // Galaxy block (docs/re/formats/save.md #61).
        constexpr std::array<std::uint16_t, 4> kWholeScale{10, 15, 20, 30};
        const auto size = static_cast<std::size_t>(in_.settings.galaxy_size % 4);
        // a larger Remake galaxy shows its whole map at its own scale (14, 21, 28, 42)
        const std::uint16_t whole_scale = in_.galaxy.dimensions.whole_scale > 0
                                              ? static_cast<std::uint16_t>(in_.galaxy.dimensions.whole_scale)
                                              : kWholeScale[size];
        f.w16(0x31BE2, 0);
        f.w16(0x31BE4, whole_scale);
        f.w16(0x31BE6, static_cast<std::uint32_t>(size));
        f.w8(0x31BE8, 2);
        f.w16(0x31BE9, in_.galaxy.width);
        f.w16(0x31BEB, in_.galaxy.height);
        for (std::size_t n = 0; n < in_.galaxy.nebula_slots.size(); ++n) {
            f.w16(0x31BEF + 5 * n, in_.galaxy.nebula_slots[n].x);
            f.w16(0x31BEF + 5 * n + 2, in_.galaxy.nebula_slots[n].y);
            f.w8(0x31BEF + 5 * n + 4, in_.galaxy.nebula_slots[n].kind);
        }
        f.w8(0x31C03, static_cast<std::uint32_t>(std::min<std::size_t>(in_.galaxy.nebulae.size(), 4)));
        // History block: step 2, no turn recorded yet, the four scales start at 1.
        f.w16(0x31C04, 2);
        for (std::size_t k = 0; k < 4; ++k) {
            f.w16(0x31C08 + 2 * k, 1);
        }
        // Event slots: empty.
        for (std::size_t e = 0; e < 36; ++e) {
            const std::size_t at = kEventOffset_ + 9 * e;
            f.w8(at, 0xFF);
            for (std::size_t b = 3; b < 9; ++b) {
                f.w8(at + b, 0xFF);
            }
        }
        // The message queue of the empires: 100 records shared (first record, capacity, count).
        const int n = layout_.wide ? 0 : players();  // more than 8 empires: flatten()
        for (int e = 0; e < n; ++e) {
            f.w8(0x32826 + static_cast<std::size_t>(e), static_cast<std::uint32_t>(100 * e / n));
            f.w8(0x3282E + static_cast<std::size_t>(e), static_cast<std::uint32_t>(100 * (e + 1) / n - 100 * e / n));
        }
        f.w16(0x32842, 25);  // the first council meets after 25 turns
        f.w32(0x3284A, static_cast<std::uint32_t>(in_.new_game->start_stardate_x10));
        f.w16(0x32892, whole_scale);
    }

    static constexpr std::size_t kEventOffset_ = 0x31FDA;

    const NewGameStateInput& in_;
    std::string_view name_;
    SaveLayout layout_{};
    sim::EconomyState es_{};
    sim::Rng rng_{};
};

}  // namespace

Expected<SaveFile, SaveError> build_new_game_save(const NewGameStateInput& in, std::string_view name,
                                                  std::uint32_t* setup_end) {
    Builder builder(in, name);
    auto built = builder.run();
    if (setup_end != nullptr) {
        *setup_end = builder.generator();
    }
    return built;
}

}  // namespace openmoo2::save
