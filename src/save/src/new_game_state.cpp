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

#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/sim/advanced_start.hpp"
#include "openmoo2/sim/ai.hpp"
#include "openmoo2/sim/economy.hpp"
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
              kPNoPending = 0x59E, kPPendingOffer = 0x5A1, kPPicks = 0x89F, kPPicksCopy = 0x8BE, kPFixup = 0x897,
              kPDesigns = 0x326, kPCommandPoints = 0x3A, kPTech = 0x117, kPArea = 0xC4, kPTarget = 0x321,
              kPTargetApp = 0x322, kPCitizens = 0x5A2, kPCitizensAll = 0x5C4;
constexpr int kDesignSize = static_cast<int>(sim::kDesignBytes);  // bytes of one design slot
constexpr int kNameField = 20;  // text fields of the player record: 20 bytes, at most 19 characters
constexpr std::int32_t kStartTreasury = 50;
constexpr std::int64_t kColonyShipCost = 500;

// Colony record offsets.
constexpr int kCOwner = 0, kCReserved = 1, kCPlanet = 2, kCMarker = 4, kCPop = 0xA, kCPopList = 0xC, kCQueue = 0x115,
              kCLast = 0x123, kCIntegration = 0x12F, kCInfantry = 0x130, kCBuilding = 0x136;
constexpr int kMaxPopSlots = 42;  // room of the pop list
constexpr int kStartPop = 8;
constexpr int kStartInfantry = 3;
constexpr std::array<int, 3> kStartBuildings{9, 22, 40};
constexpr int kReserveRounds = 6;  // reserved colony slots per empire (the original refills them every turn)

// Planet record offsets.
constexpr int kPlColony = 0, kPlStar = 2, kPlOrbit = 3, kPlKind = 4, kPlSize = 5, kPlGravity = 6, kPlZone = 7,
              kPlClimate = 8, kPlPicture = 9, kPlMinerals = 0xA, kPlFood = 0xB, kPlFarms = 0xD, kPlSpecial = 0xF;

// Star record offsets.
constexpr int kStName = 0, kStX = 0xF, kStY = 0x11, kStSize = 0x13, kStOwner = 0x14, kStPicture = 0x15, kStClass = 0x16,
              kStLanes = 0x1F, kStSpecial = 0x28, kStWormhole = 0x29, kStVisited = 0x33, kStGuard = 0x35,
              kStController = 0x37, kStColonised = 0x38, kStLeaders = 0x42, kStOrbit = 0x4A, kStWords = 0x54,
              kStMarks = 0x64, kStNebula = 0x6F, kStArtifacts = 0x70;
constexpr int kSpecialArtifacts = 10;
constexpr int kStNameBytes = 15;

// Ship record offsets.
constexpr int kShKind = 0x11, kShOwner = 0x63, kShMode = 0x64, kShStar = 0x65, kShX = 0x67, kShY = 0x69;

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

SaveError fail(SaveErrorCode code, std::string_view name, std::uint64_t offset, const std::string& detail) {
    return {.code = code,
            .file = std::string{name},
            .offset = offset,
            .message = std::format("{}: new game state: at offset 0x{:X}: {}", name, offset, detail)};
}

void put_text(sim::RecordTable& t, int record, int offset, std::string_view text, int field) {
    for (int i = 0; i < field; ++i) {
        t.w8(record, offset + i, 0);
    }
    const std::size_t n = std::min<std::size_t>(text.size(), static_cast<std::size_t>(field - 1));
    for (std::size_t i = 0; i < n; ++i) {
        t.w8(record, offset + static_cast<int>(i), static_cast<unsigned char>(text[i]));
    }
}

// The flat file while it is written. Offsets are the 1.31 file's; with a larger Remake galaxy (#163) they are moved
// into the layout of its larger star and planet tables (SaveLayout).
class Flat {
public:
    explicit Flat(SaveLayout layout) : l_(layout), b_(layout.at(kStandardSize), 0) {}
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

class Builder {
public:
    Builder(const NewGameStateInput& in, std::string_view name) : in_(in), name_(name) {}

    Expected<SaveFile, SaveError> run() {
        // The table sizes of the galaxy (the original's, or more slots for a larger Remake galaxy, #163).
        const sim::GalaxyDimensions& d = in_.galaxy.dimensions;
        if (d.star_slots > static_cast<int>(kStarSlots)) {
            layout_.star_slots = static_cast<std::size_t>(d.star_slots);
        }
        if (d.planet_slots > static_cast<int>(kPlanetSlots)) {
            layout_.planet_slots = static_cast<std::size_t>(d.planet_slots);
        }
        if (auto err = check()) {
            return Unexpected{*err};
        }
        es_.stars = sim::RecordTable(sim::kStarRecord, static_cast<int>(layout_.star_slots));
        es_.planets = sim::RecordTable(sim::kPlanetRecord, static_cast<int>(layout_.planet_slots));
        es_.num_players = in_.settings.players;
        es_.difficulty = in_.settings.difficulty;
        rng_.set_seed(in_.seed);  // the generator ends on the galaxy seed: the draws after the galaxy continue from it
        players_identity();
        galaxy_tables();
        if (in_.settings.tech_level == 2) {
            if (auto err = advanced_start()) {
                return Unexpected{*err};
            }
            return flatten();
        }
        research_start();
        designs();
        colonies();
        leaders();
        ships();  // the home fleets exist before the first job planning (their upkeep is in the balance)
        economy();
        colony_jobs();
        economy();
        star_marks();
        economy();
        if (in_.post_warp_start && in_.settings.tech_level == 1) {
            post_warp();
            designs();
            economy();
        }
        return flatten();
    }

private:
    // The advanced start in the original's order, so that every step draws from the place in the random stream where
    // the original does (docs/re/advanced-start.md).
    std::optional<SaveError> advanced_start() {
        rng_.set_seed(in_.start.rng_after);  // the empires' technologies and designs follow their personalities
        for (int p = 0; p < players(); ++p) {
            if (!advanced_technologies(p)) {
                return fail(SaveErrorCode::value_out_of_range, name_, kPlayerOffset,
                            std::format("no technology could be chosen for empire {}", p));
            }
            designs_of(p);
        }
        colonies();
        rng_.set_seed(in_.galaxy.rng_after);  // the fleets' designs follow the galaxy and the leader offers
        leaders();
        clear_ships();
        monsters();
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
        economy();  // the command points of every empire: the lowest is the budget of all start fleets
        for (int p = players() - 1; p >= 0; --p) {
            sim::explore_start_range(shell, movement, p);
            sim::set_start_freighters(es_.players, *in_.new_game, p);
        }
        shell.give_back_stars(es_.stars);
        start_fleets();
        economy();
        advanced_marks();
        return std::nullopt;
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

    bool advanced_technologies(int p) {
        sim::ResearchState rs = research_shell();
        const int fields = in_.new_game->start_field_counts[in_.settings.tech_level];
        const bool ok = sim::start_technologies(rs, *in_.research, *in_.new_game, p, fields);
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

    // Star masks, owner marks, controllers, the citizen counters and the reserved free ship slots of an advanced start.
    void advanced_marks() {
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
            if (es_.colonies.u8(c, kCOwner) == 0) {
                es_.stars.w8(star, kStOwner, 0);  // the map marks the human's own stars only
            }
            if (es_.stars.u8(star, kStSpecial) == kSpecialArtifacts) {
                es_.stars.w8(star, kStArtifacts, 1);  // the artifacts of a settled star are used up
            }
        }
        sim::TurnState ts;
        ts.players = es_.players;
        ts.colonies = es_.colonies;
        ts.ships = es_.ships;
        ts.num_players = players();
        ts.num_colonies = es_.num_colonies;
        ts.num_ships = es_.num_ships;
        ts.stardate = in_.new_game->start_stardate_x10;
        sim::ship_slots_reserve(ts, *in_.turn_small, 0);
        es_.ships = ts.ships;
    }

    [[nodiscard]] std::optional<SaveError> check() const {
        if (in_.new_game == nullptr || in_.research == nullptr || in_.design == nullptr || in_.economy == nullptr ||
            in_.leaders == nullptr || in_.ai == nullptr || in_.movement == nullptr || in_.turn_small == nullptr) {
            return fail(SaveErrorCode::value_out_of_range, name_, 0, "a rule table pointer is not set");
        }
        const std::size_t players = in_.settings.players;
        if (players < 1 || players > kPlayerSlots || in_.start.players.size() != players) {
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
        if (in_.leader_pool.size() != kLeaderCount) {
            return fail(
                SaveErrorCode::count_out_of_range, name_, 0x19A9B,
                std::format("the leader file has {} records, {} are needed", in_.leader_pool.size(), kLeaderCount));
        }
        return std::nullopt;
    }

    [[nodiscard]] int players() const { return in_.settings.players; }

    // ---- players ------------------------------------------------------------------------------------------------
    void players_identity() {
        auto& pl = es_.players;
        for (int p = 0; p < players(); ++p) {
            const sim::PlayerSetup& s = in_.start.players[static_cast<std::size_t>(p)];
            put_text(pl, p, kPName, p == 0 ? in_.human_ruler : ruler_name(s), kNameField);
            put_text(pl, p, kPRaceName, race_name(s.race), kNameField);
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
            // One date per empire; the other start levels still write five, whatever the number of empires is.
            const int stamps = in_.settings.tech_level == 2 ? players() : 5;
            for (int k = 0; k < stamps; ++k) {
                pl.w32(p, kPStamp + 4 * k, static_cast<std::uint32_t>(in_.new_game->start_stardate_x10));
            }
            pl.w8(p, kPNoPending, 0xFF);
            pl.w8(p, kPPendingOffer, 0xFF);
            pl.w8(p, 0xE71, 0xFF);  // council vote and surrender choice: none
            pl.w8(p, 0xE72, 0xFF);
            pl.w8(p, 0xE5F, 0x4F);
            // Per-pair arrays that start as -1 (docs/re/new-game-state.md, hypothesis: AI bookkeeping): one entry per
            // empire.
            pl.w8(p, 0x7C7, 0xFF);
            pl.w8(p, 0x7C8, 0xFF);
            pl.w8(p, 0x7CB, 0xFF);
            for (int e = 0; e < players(); ++e) {
                pl.w8(p, 0x7E4 + e, 0xFF);
                pl.w8(p, 0x7F6 + e, 0xFF);
                pl.w16(p, 0x837 + 2 * e, 0xFFFF);
                pl.w8(p, kPFixup + e, 0xFF);
            }
        }
    }

    [[nodiscard]] std::string ruler_name(const sim::PlayerSetup& s) const {
        const std::size_t index =
            static_cast<std::size_t>(s.race) * static_cast<std::size_t>(in_.new_game->names_per_race) +
            static_cast<std::size_t>(std::max<int>(s.name_index, 0));
        return index < in_.ruler_names.size() ? in_.ruler_names[index] : std::string{};
    }
    [[nodiscard]] std::string race_name(std::uint8_t race) const {
        return race < in_.race_names.size() ? in_.race_names[race] : std::string{};
    }
    [[nodiscard]] std::int32_t treasury(const sim::PlayerSetup& s) const {
        if (in_.settings.tech_level == 2) {
            return sim::advanced_treasury(*in_.new_game, s.picks[5]);
        }
        return kStartTreasury;
    }

    // ---- stars, planets -----------------------------------------------------------------------------------------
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
            st.w8(s, kStVisited, gs.visited);
            st.w8(s, kStController, 0xFF);
            for (int k = 0; k < 8; ++k) {
                st.w8(s, kStLeaders + k, 0xFF);
                st.w16(s, kStWords + 2 * k, 0xFFFF);
            }
            for (int o = 0; o < 5; ++o) {
                st.w16(s, kStOrbit + 2 * o, static_cast<std::uint16_t>(gs.orbits[static_cast<std::size_t>(o)]));
            }
            for (int e = 0; e < players(); ++e) {
                st.w8(s, kStMarks + 3 + e, 0xFF);  // one mark per empire, -1 at the start
            }
            st.w8(s, kStNebula, gs.in_nebula);
            for (const std::int16_t planet : gs.orbits) {
                if (in_.settings.tech_level != 2 && planet >= 0 &&
                    g.planets[static_cast<std::size_t>(planet)].special == kSpecialArtifacts) {
                    st.w8(s, kStArtifacts, 1);  // the star has an artifact planet (advanced start: advanced_marks)
                }
            }
        }
        for (std::size_t i = 0; i < g.planets.size(); ++i) {
            const int p = static_cast<int>(i);
            const sim::GeneratedPlanet& gp = g.planets[i];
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
        // The home stars carry the home name of their race (the player's data).
        for (int p = 0; p < players(); ++p) {
            const int planet = in_.galaxy.home_planets[static_cast<std::size_t>(p)];
            const int star = pl.u8(planet, kPlStar);
            const std::uint8_t race = in_.start.players[static_cast<std::size_t>(p)].race;
            if (race < in_.home_star_names.size()) {
                put_text(st, star, kStName, in_.home_star_names[race], kStNameBytes);
            }
        }
    }

    // ---- research -----------------------------------------------------------------------------------------------
    void research_start() {
        sim::ResearchState rs = research_shell();
        sim::Research research(rs, *in_.research);
        const sim::ResearchRules& r = *in_.research;
        for (int p = 0; p < players(); ++p) {
            const bool random_research = rs.players.u8(p, 0x8B4) == 1;
            for (int f = 0; f < sim::kResearchFields; ++f) {
                rs.players.w8(p, kPArea + f, 1);
            }
            rs.players.w8(p, kPArea, 3);         // field 0 ("nothing") counts as done
            rs.players.w8(p, kPArea + 0x4A, 0);  // the field no chain reaches
            for (const std::int32_t f : r.column_chain_start) {
                rs.players.w8(p, kPArea + f, 2);  // the first field of every branch can be researched
            }
            for (int a = 1; a < sim::kResearchApps; ++a) {
                const int field = r.app_field[static_cast<std::size_t>(a)];
                int state = 0;
                if (field == 0) {
                    state = 3;
                } else if (field > 0 && field != 6 && field < sim::kResearchFields) {
                    const bool legal =
                        (rs.options.tactical_combat_off == 0 || r.app_flag[static_cast<std::size_t>(a)] == 1) &&
                        (a != 0x34 || rs.options.invader_attacks != 0);
                    const bool start_listed = r.field_cost[static_cast<std::size_t>(field)] == 50 || field == 23;
                    state = legal && (!random_research || start_listed) ? 1 : 0;
                }
                rs.players.w8(p, kPTech + a, state);
            }
            // A field without a selectable app makes one hidden app selectable (one draw per hidden candidate).
            for (int f = 1; f < sim::kResearchFields; ++f) {
                reveal(rs, r, p, f);
            }
            const int count = in_.new_game->start_field_counts[in_.settings.tech_level];
            for (int k = 0; k < count && k < static_cast<int>(in_.new_game->start_fields.size()); ++k) {
                const int field = in_.new_game->start_fields[static_cast<std::size_t>(k)];
                rs.players.w8(p, kPTarget, field);
                if (!research.complete_field(p, field, 0)) {
                    break;
                }
            }
            for (int b = 0; b < 3; ++b) {
                rs.players.w8(p, kPTarget + b, 0);  // no research target, no gain flag at the start
            }
        }
        es_.players = rs.players;
        rng_ = rs.rng;
    }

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

    // The hidden-app pick of the research set-up: like Research::reveal_app, but field 6 takes part (verified on the
    // recorded games: exactly one of its four apps is selectable at the start, a different one per empire).
    static void reveal(sim::ResearchState& rs, const sim::ResearchRules& r, int p, int f) {
        int pick = -1;
        int avail = 0;
        int cand = 0;
        for (int slot = 3; slot >= 0; --slot) {
            const int a = r.field_apps[static_cast<std::size_t>(f)][static_cast<std::size_t>(slot)];
            if (a <= 0) {
                continue;
            }
            const int state = rs.players.u8(p, kPTech + a);
            if (state == 1) {
                ++avail;
            } else if (state == 0 && (rs.options.invader_attacks != 0 || a != 0x34) &&
                       (rs.options.tactical_combat_off == 0 || r.app_flag[static_cast<std::size_t>(a)] != 0)) {
                ++cand;
                if (rs.rng.rnd(static_cast<std::uint32_t>(cand)) == 1) {
                    pick = a;
                }
            }
        }
        if (avail == 0 && cand > 0) {
            rs.players.w8(p, kPTech + pick, 1);
        }
    }

    // ---- designs ------------------------------------------------------------------------------------------------
    [[nodiscard]] sim::DesignState design_state() const {
        sim::DesignState ds;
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
        sim::DesignState ds = design_state();
        sim::ShipDesign sd(*in_.design, ds);
        sd.update_player_ship_designs(p, in_.hull_names, p != 0, in_.settings.difficulty, 0);
        es_.players = ds.players;
        rng_ = ds.rng;
    }

    void designs() {
        for (int p = 0; p < players(); ++p) {
            designs_of(p);
        }
    }

    void designs_of(int p) {
        sim::DesignState ds = design_state();
        sim::ShipDesign sd(*in_.design, ds);
        sd.init_player_ship_designs(p, in_.hull_names, in_.settings.tech_level == 2, in_.settings.difficulty);
        if (in_.settings.tech_level == 1) {
            colony_ship_design(ds, sd, p);
        }
        // The supply range (parsecs of the best known fuel cell) and the AI choices made at the start.
        ds.players.w16(p, 0x324,
                       static_cast<std::uint32_t>(in_.design->fuel[static_cast<std::size_t>(sd.best_fuel(p))][1]));
        ds.players.w8(p, 0x59F, 1);
        ds.players.w8(p, 0x5A0, ds.players.u8(p, kPPicks + 29) == 1 ? 4 : 2);  // ship speed (fast ships pick)
        ds.players.w8(p, kPCitizens, kStartPop);
        ds.players.w8(p, kPCitizensAll, kStartPop);
        ds.players.w8(p, 0x584 + p, 1);  // an empire knows itself
        ds.players.w8(p, 0x595 + p, 1);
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
        ds.players.w8(p, base + 0x14, 2);  // no shield
        ds.players.w8(p, base + 0x16, 1);  // the first armour
        ds.players.w8(p, base + 0x18, 0x08);
        ds.players.w8(p, base + 0x5C, 0x2D);
        ds.players.w16(p, base + 0x5E, static_cast<std::uint32_t>(sd.govt_discount(p, kColonyShipCost)));
        ds.players.w8(p, base + 0x60, 10);
    }

    // ---- colonies -----------------------------------------------------------------------------------------------
    void colonies() {
        const sim::GeneratedGalaxy& g = in_.galaxy;
        auto& co = es_.colonies;
        for (int c = 0; c < static_cast<int>(kColonySlots); ++c) {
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
        if (in_.settings.tech_level == 2) {
            return;  // nobody has a colony ship at a star yet, so no slot is reserved
        }
        // Reserved slots for the empires' later colonies (hypothesis: the original refills them every turn).
        for (int round = 0; round < kReserveRounds; ++round) {
            for (int p = 0; p < players(); ++p) {
                if (slot < static_cast<int>(kColonySlots)) {
                    co.w8(slot++, kCReserved, p);
                }
            }
        }
    }

    void make_colony(int c, int owner, int planet) {
        auto& co = es_.colonies;
        auto& pl = es_.planets;
        for (int i = 0; i < sim::kColonyRecord; ++i) {
            co.w8(c, i, 0);
        }
        co.w8(c, kCOwner, owner);
        co.w8(c, kCReserved, 0xFF);
        co.w16(c, kCPlanet, planet);
        co.w16(c, kCMarker, 0xFFFF);
        pl.w16(planet, kPlColony, c);
        const bool is_home = in_.galaxy.home_planets[static_cast<std::size_t>(owner)] == planet;
        const auto& pp = es_.players;
        for (int s = 0; s < 7; ++s) {
            co.w16(c, kCQueue + 2 * s, 0xFFFF);
        }
        co.w16(c, kCLast, 0xFFFF);
        co.w8(c, kCIntegration, 4);
        if (in_.settings.tech_level == 2) {
            sim::set_up_start_colony(es_, *in_.economy, *in_.ai, *in_.new_game, c, is_home, 2);
        } else {
            co.w8(c, kCPop, kStartPop);
            std::uint32_t word =
                0x200U | static_cast<std::uint32_t>(owner & 0xF) | (static_cast<std::uint32_t>(owner & 7) << 4);
            if (pl.u8(planet, kPlFood) == 0 || pp.u8(owner, 0x8B1) != 0 || pp.u8(owner, 0x8B0) != 0) {
                word |= 0x80;
            }
            for (int k = 0; k < kStartPop; ++k) {
                co.w32(c, kCPopList + 4 * k, word);
            }
            co.w16(c, kCInfantry, kStartInfantry);
            for (const int id : kStartBuildings) {
                if (id == 9 && pp.u8(owner, 0x8B4) == 1) {
                    continue;  // hypothesis: the random-research races start without building 9
                }
                co.w8(c, kCBuilding + id, 1);
            }
        }
        const int star = pl.u8(planet, kPlStar);
        const auto bit = static_cast<std::uint8_t>(1 << (owner & 7));
        es_.stars.w8(star, kStColonised, es_.stars.u8(star, kStColonised) | bit);
        es_.stars.w8(star, kStVisited, es_.stars.u8(star, kStVisited) | bit);
    }

    // The job planner of the AI also sets the first jobs of every colony (hypothesis, checked in the parity test).
    void colony_jobs() {
        sim::Ai ai(es_, *in_.economy, *in_.ai);
        for (int p = players() - 1; p >= 0; --p) {
            ai.collect(p);
            ai.jobs(p, false);
        }
        // The original keeps the pops of a colony in the order farmers, workers, scientists.
        for (int c = 0; c < es_.num_colonies; ++c) {
            std::array<std::uint32_t, kMaxPopSlots> words{};
            for (int k = 0; k < kMaxPopSlots; ++k) {
                words[static_cast<std::size_t>(k)] = es_.colonies.u32(c, kCPopList + 4 * k);
            }
            const auto live = std::stable_partition(words.begin(), words.end(), [](std::uint32_t w) { return w != 0; });
            std::stable_sort(words.begin(), live,
                             [](std::uint32_t a, std::uint32_t b) { return ((a >> 7) & 3) < ((b >> 7) & 3); });
            for (int k = 0; k < kMaxPopSlots; ++k) {
                es_.colonies.w32(c, kCPopList + 4 * k, words[static_cast<std::size_t>(k)]);
            }
        }
    }

    // ---- leaders ------------------------------------------------------------------------------------------------
    void leaders() {
        auto& le = es_.leaders;
        for (std::size_t i = 0; i < kLeaderCount; ++i) {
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
        for (std::size_t i = 0; i < in_.galaxy.leaders.size() && i < kLeaderCount; ++i) {
            if (in_.galaxy.leaders[i] == kLStranded) {
                le.w8(static_cast<int>(i), kLStatus, kLStranded);
            }
        }
        for (const auto& [leader, star] : in_.galaxy.stranded) {
            le.w16(leader, kLAssigned, star);
        }
        for (std::size_t i = 0; i < kLeaderCount; ++i) {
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
        for (int i = static_cast<int>(kLeaderCount) - 1; i >= 0; --i) {
            const bool waits = std::any_of(in_.galaxy.stranded.begin(), in_.galaxy.stranded.end(),
                                           [i](const auto& entry) { return entry.first == i; });
            if (le.u8(i, kLStatus) == kLStranded && !waits) {
                sim::Leaders(ls, *in_.leaders).release(i);
            }
        }
        es_.leaders = ls.leaders;
    }

    // The hire value (+0x32): the points of the skills that fit the leader's kind, plus 1, 3 or 4 for every extra
    // ability by the tier of its research field (docs/re/new-game-state.md; the classes are a hypothesis fitted to the
    // 67 leaders of three recorded games).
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
            const int tier = field > 0 ? in_.research->field_tier[static_cast<std::size_t>(field)] : 0;
            sum += tier <= 7 ? 1 : (tier <= 13 ? 3 : 4);
        }
        return sum;
    }

    // ---- ships --------------------------------------------------------------------------------------------------
    // Average start: the home fleets first, then the monsters and the guardian. Advanced start: the other way round,
    // the fleets once the command points are known.
    void ships() {
        clear_ships();
        start_fleets();
        monsters();
        reserve_ship_slots(es_.num_ships);
    }

    void clear_ships() {
        auto& sh = es_.ships;
        for (int i = 0; i < static_cast<int>(kShipSlots); ++i) {
            sh.w8(i, kShMode, kShipFreeMode);
            sh.w16(i, kShStar, 0xFFFF);  // free slots: no destination, no officer
            sh.w16(i, 0x74, 0xFFFF);
        }
        es_.num_ships = 0;
    }

    void monsters() {
        for (const auto& [star, owner] : in_.galaxy.monster_list) {
            if (es_.num_ships < static_cast<int>(kShipSlots)) {
                write_monster(es_.num_ships++, star, owner);
            }
        }
    }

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
            if (in_.settings.tech_level == 2) {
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

    // The free ship slots are reserved for the empires (hypothesis: the original refills them every turn): two slots
    // of the monster owner code 8, then a run for the human, then rounds of the other empires with the human once in
    // every `run` rounds. An advanced start runs the routine of the turn instead (advanced_marks).
    void reserve_ship_slots(int first) {
        constexpr int run = 7;
        auto& sh = es_.ships;
        int slot = first;
        const auto give = [&](int owner) {
            if (slot < static_cast<int>(kShipSlots)) {
                sh.w8(slot++, kShOwner, owner);
            }
        };
        give(8);
        give(8);
        for (int k = 0; k < run; ++k) {
            give(0);
        }
        for (int round = 0; slot < static_cast<int>(kShipSlots); ++round) {
            if (round >= run) {
                give(0);
            }
            for (int p = 1; p < players(); ++p) {
                give(p);
            }
        }
    }

    void write_monster(int slot, int star, int owner) {
        auto& sh = es_.ships;
        const auto& tail = kMonsterTail[static_cast<std::size_t>(owner - 9)];
        for (std::size_t b = 0; b < tail.size(); ++b) {
            sh.w8(slot, 0x10 + static_cast<int>(b), tail[b]);
        }
        if (static_cast<std::size_t>(owner - 9) < in_.monster_names.size()) {
            put_text(sh, slot, 0, in_.monster_names[static_cast<std::size_t>(owner - 9)], 16);
        }
        sh.w16(slot, kShStar, star);
        sh.w16(slot, kShX, static_cast<std::uint16_t>(in_.galaxy.stars[static_cast<std::size_t>(star)].x));
        sh.w16(slot, kShY, static_cast<std::uint16_t>(in_.galaxy.stars[static_cast<std::size_t>(star)].y));
    }

    // ---- star marks of the ships and colonies --------------------------------------------------------------------
    void star_marks() {
        sim::Ai ai(es_, *in_.economy, *in_.ai);
        for (std::size_t s = 0; s < in_.galaxy.stars.size(); ++s) {
            ai.star_masks(static_cast<int>(s));
            std::uint8_t guard = 0;
            int controller = -1;
            bool contested = false;
            for (int i = 0; i < es_.num_ships; ++i) {
                const auto& sh = es_.ships;
                if (sh.u8(i, kShMode) != 0 || sh.u16(i, kShStar) != static_cast<int>(s) ||
                    sh.u8(i, kShOwner) >= players()) {
                    continue;
                }
                const int kind = sh.u8(i, kShKind);
                if (kind != 1 && kind != 4) {
                    continue;
                }
                const int owner = sh.u8(i, kShOwner);
                guard = static_cast<std::uint8_t>(guard | (1 << owner));
                if (controller >= 0 && controller != owner) {
                    contested = true;
                }
                controller = owner;
            }
            es_.stars.w8(static_cast<int>(s), kStGuard, guard);
            es_.stars.w8(static_cast<int>(s), kStController, contested || controller < 0 ? 0xFF : controller);
        }
    }

    // ---- derived values -----------------------------------------------------------------------------------------
    void economy() {
        sim::Economy eco(es_, *in_.economy);
        eco.all_colony_calculations();
    }

    // ---- the file -----------------------------------------------------------------------------------------------
    Expected<SaveFile, SaveError> flatten() {
        Flat f(layout_);
        const sim::GeneratedGalaxy& g = in_.galaxy;
        const auto& s = in_.settings;
        // Header (docs/re/formats/save.md "Settings block"; the player's own options are the defaults).
        f.w32(0, kFormatVersion);
        f.text(4, description(), 37);
        f.w32(0x29, static_cast<std::uint32_t>(in_.new_game->start_stardate_x10));
        f.w8(0x2D, 0);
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
        f.w32(0x257, rng_.seed());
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
        return std::move(*parsed);
    }

    [[nodiscard]] std::string description() const {
        int own = 0;
        for (int c = 0; c < es_.num_colonies; ++c) {
            own += es_.colonies.u8(c, kCOwner) == 0 ? 1 : 0;
        }
        const std::string_view noun = own == 1 ? "colony" : "colonies";
        return std::format("{}, {}, {} {}", in_.human_ruler, race_name(in_.start.players[0].race), own, noun);
    }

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
        for (std::size_t n = 0; n < in_.galaxy.nebulae.size() && n < 4; ++n) {
            f.w16(0x31BEF + 5 * n, in_.galaxy.nebulae[n].x);
            f.w16(0x31BEF + 5 * n + 2, in_.galaxy.nebulae[n].y);
            f.w8(0x31BEF + 5 * n + 4, in_.galaxy.nebulae[n].kind);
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
        const int n = players();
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

Expected<SaveFile, SaveError> build_new_game_save(const NewGameStateInput& in, std::string_view name) {
    return Builder(in, name).run();
}

}  // namespace openmoo2::save
