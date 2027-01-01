// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The new-game settings of the original's options screen and race selection (docs/re/new-game.md): what the player
// chooses before a galaxy is made, how each choice cycles, and the conversion into the generator's settings. Pure
// integer code, no I/O.
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "openmoo2/sim/colony_view.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/galaxy_generator.hpp"
#include "openmoo2/sim/new_game_rules.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/sim/rng.hpp"

namespace openmoo2::sim {

inline constexpr std::uint8_t kDifficultyCount = 5;  // 0 tutor .. 4 impossible
inline constexpr std::uint8_t kGalaxySizeCount = 4;  // 0 small .. 3 huge
inline constexpr std::uint8_t kGalaxyAgeCount = 3;   // 0 mineral rich, 1 average, 2 organic rich
inline constexpr std::uint8_t kMinPlayers = 2;
inline constexpr std::uint8_t kMaxPlayersChoice = 8;
inline constexpr std::uint8_t kTechLevelCount = 3;  // 0 pre-warp, 1 average, 2 advanced
inline constexpr std::uint8_t kBannerCount = 8;
// The Remake's games with 9 to 13 empires (#585, #647). They have a banner number per empire.
inline constexpr std::uint8_t kMostPlayers = static_cast<std::uint8_t>(kMostEmpires);
[[nodiscard]] constexpr std::uint8_t banner_count(std::uint8_t players) noexcept {
    return players > kMaxPlayersChoice ? kMostPlayers : kBannerCount;
}
// A random number of empires (#705) between `least` and `most`, both possible, each as likely. It comes from the seed
// of the game, but from a stream of its own: the game is the one of this seed with that number chosen by hand.
[[nodiscard]] std::uint8_t draw_players(std::uint32_t seed, std::uint8_t least, std::uint8_t most) noexcept;

// The five choices of the options screen that cycle on a left click, plus the three switches.
enum class OptionKind : std::uint8_t { difficulty, galaxy_size, galaxy_age, players, tech_level };
inline constexpr std::size_t kOptionKinds = 5;

// What the author of a campaign says about an empire of the computer (#621); -1 = drawn by lot as in every game.
struct GivenEmpire {
    int race = -1;
    int banner = -1;
    int personality = -1;  // 0..5
    std::string ruler{};   // in the game's characters; empty = one of the race's names
    bool operator==(const GivenEmpire&) const = default;
};

// The choices of the new game screen.
struct NewGameSettings {
    std::uint8_t difficulty = 0;   // settings byte +0xD4
    std::uint8_t galaxy_size = 1;  // +0xD6
    std::uint8_t galaxy_age = 1;   // +0xD7
    std::uint8_t players = 5;      // +0xD5, 2..8; up to kMostPlayers in the Remake
    std::uint8_t tech_level = 1;   // +0xD9 (civilisation level)
    bool tactical_combat = false;  // +0xD8 holds the inverse (1 = off); the original's default is off
    bool random_events = true;     // +0x02
    bool antarans = true;          // +0xD3
    // Only a campaign fills it: one entry per empire of the computer, in their order. Then no drawn race or banner is a
    // given one.
    std::vector<GivenEmpire> given{};
    // Only a campaign fills it, too: the level for which the races of the computer and the galaxy are drawn. So a map
    // whose author knows its stars is the same on every level; the game itself is played on `difficulty`.
    std::optional<std::uint8_t> drawn_for{};
    [[nodiscard]] std::uint8_t drawn_difficulty() const noexcept { return drawn_for.value_or(difficulty); }
    // Remake (#705): the number is drawn when the game starts and told nowhere; until then `players` is the most.
    bool random_players = false;
    bool secret_players = false;  // a campaign has drawn `players` already: nothing the player sees names it (#2637)

    bool operator==(const NewGameSettings&) const = default;
};

// Number of values of an option (players: 7, from 2 to 8; in the Remake up to `most_players`, see EmpireRoom).
[[nodiscard]] std::uint8_t option_value_count(OptionKind kind, std::uint8_t most_players = kMaxPlayersChoice) noexcept;
// The option's current value as an index 0..count-1 (players: players - 2).
[[nodiscard]] std::uint8_t option_index(const NewGameSettings& settings, OptionKind kind) noexcept;
// A left click: the next value, after the last one the first again.
void cycle_option(NewGameSettings& settings, OptionKind kind, std::uint8_t most_players = kMaxPlayersChoice) noexcept;

// The number of empires in the Remake's windows before a new game (#647): what the player asked for and what the galaxy
// holds. The wish stays while the galaxy is too small for it, so it comes back with a larger one.
struct EmpireRoom {
    std::uint8_t wanted = 5;                // 2..kMostPlayers
    std::uint8_t most = kMaxPlayersChoice;  // of the galaxy, most_empires()
    bool random = false;                    // the number is drawn when the game starts (#705)

    // The number of empires; a random one can be as many as this.
    [[nodiscard]] std::uint8_t players() const noexcept { return !random && wanted < most ? wanted : most; }
    // Fewer than asked for, because the galaxy has no more room.
    [[nodiscard]] bool lowered() const noexcept { return !random && wanted > most; }
    // The last number this galaxy allows, though the game knows larger ones.
    [[nodiscard]] bool full() const noexcept { return !random && most < kMostPlayers && wanted >= most; }
    // Another galaxy: its size and the generator's settings.
    void fit(std::uint8_t galaxy_size, const GalaxyOptions& options) noexcept;
    // `by` empires more or fewer than now, never past the ends; one step below the fewest is the random number.
    void step(int by) noexcept;
    // A click: one more, after the last the random number, then the fewest.
    void cycle() noexcept;
    bool operator==(const EmpireRoom&) const = default;
};

// Race traits of the premade races, as the galaxy generator reads them from the 31 pick bytes of a race
// (docs/re/new-game.md "Race traits"); `picks` = the 13 records of 31 signed bytes, record r = race r.
[[nodiscard]] RaceTraits race_traits_from_picks(const std::array<std::int8_t, 31>& pick_record) noexcept;

// The generator's settings for a new game. `traits` = the home world traits of each player (from the players' pick
// bytes, `NewGameStart::players[i].picks`); `seed` = galaxy seed.
[[nodiscard]] GalaxySettings make_galaxy_settings(const NewGameSettings& settings,
                                                  const std::vector<RaceTraits>& traits, std::uint32_t seed);

// ---- Set-up draws of a new game (docs/re/new-game-sim.md) --------------------------------------------------------
// Everything below runs from the start-up random stream, seeded with the galaxy seed, before the galaxy is made.

using PickBlock = std::array<std::int8_t, kPickCount>;  // the 31 pick bytes of a race

// The leader skill roll: {kind skills (leader record +0x2A), common skills (+0x26)}. `kind` 0 common, 1 officer,
// 2 colony leader; with `flag` a draw of 1..7 below 3 turns any roll into a common-skill roll.
[[nodiscard]] std::array<std::uint32_t, 2> random_skills(Rng& rng, const NewGameRules& rules, std::uint8_t kind,
                                                         std::uint8_t count, bool flag);

// Random draws taken for leaders at the start.
struct LeaderStartDraws {
    std::array<std::uint32_t, 2> colony_special{};   // leader record 0x29: {kind skills, common skills}
    std::array<std::uint32_t, 2> officer_special{};  // leader record 0x34
    std::uint8_t tech_a = 0;                         // leader record 0x41: two random technology numbers
    std::uint8_t tech_b = 0;
};
// The draws of the leader set-up: they come first in the stream and so decide the computer players' draws.
[[nodiscard]] LeaderStartDraws leader_init_draws(Rng& rng, const NewGameRules& rules);

// One player of a new game: race, banner colour, ruler name (index among the race's names, -1 for the human) and the
// two pick blocks of the player record (+0x89F and the copy at +0x8BE).
struct PlayerSetup {
    std::uint8_t race = 0;
    std::uint8_t banner = 0;
    std::int8_t name_index = -1;
    PickBlock picks{};
    PickBlock picks_copy{};
    bool human = false;
    // The AI initialisation (docs/re/new-game-state.md): personality (player +0x27), objective (+0x28, 100 for the
    // human), ship class mix (+0x205) and special-system theme (+0x206).
    std::uint8_t personality = 0;
    std::uint8_t objective = 100;
    std::uint8_t class_mix = 0;
    std::uint8_t theme = 0;
};

// Why no game can start with this number of players: more than 13, or fewer races or banners in the rule table than
// players, which would draw for ever. Empty = it can.
[[nodiscard]] std::string player_count_error(const NewGameRules& rules, std::uint8_t players);

// Race customisation of a computer player on the hard levels (draws one variant).
void customise_race(Rng& rng, const NewGameRules& rules, std::uint8_t race, std::uint8_t difficulty, PickBlock& picks,
                    PickBlock& picks_copy);
// Re-map of a computer player's picks 1..9 (0 stays 0).
void remap_picks(const NewGameRules& rules, PickBlock& picks);

// A human of a new game: what he chose on the screens.
struct HumanSetup {
    std::uint8_t race = 0;
    std::uint8_t banner = 0;
    std::optional<PickBlock> picks{};  // of his custom race; unset = those of the race. Two people can have one race
};

// The players in player order: the humans first, as given (several play at one computer, docs/re/hotseat.md), every
// other player draws a race no earlier player has, customises it, re-maps the picks, draws a banner colour (next free
// one upwards) and a ruler name. `race_picks` = the 13 premade records.
[[nodiscard]] std::vector<PlayerSetup> draw_players(Rng& rng, const NewGameRules& rules, std::uint8_t players,
                                                    std::span<const HumanSetup> humans, std::uint8_t difficulty,
                                                    const std::vector<PickBlock>& race_picks,
                                                    std::span<const GivenEmpire> given = {});

// The AI initialisation of every player (the human included; its objective stays 100): four draws per player, in
// player order, after the players' own draws: personality from the race row of the roll table, then the weighted picks
// of the objective, the class mix and the theme (the picks and the difficulty change the weights).
void ai_init(Rng& rng, const NewGameRules& rules, std::uint8_t difficulty, std::vector<PlayerSetup>& players);

// What the set-up of the empires yields for the generator.
struct NewGameStart {
    LeaderStartDraws leaders{};
    std::vector<PlayerSetup> players{};
    std::vector<RaceTraits> traits{};  // home world traits of each player, from the (customised) picks
    std::uint32_t rng_after = 0;       // the start-up stream after all of these draws
};
// The whole set-up from the galaxy seed: leader draws, then the players (the humans are the first ones). `draws`: a
// number of its own for every draw (Rng::set_draws) instead of the seed.
[[nodiscard]] NewGameStart new_game_start(const NewGameRules& rules, const NewGameSettings& settings,
                                          std::span<const HumanSetup> humans, std::uint32_t seed,
                                          const std::vector<PickBlock>& race_picks, DrawSource* draws = nullptr);
// The same with one human.
[[nodiscard]] NewGameStart new_game_start(const NewGameRules& rules, const NewGameSettings& settings,
                                          std::uint8_t human_race, std::uint8_t human_banner, std::uint32_t seed,
                                          const std::vector<PickBlock>& race_picks);

// ---- Start fleets ------------------------------------------------------------------------------------------------
inline constexpr std::size_t kDesignBytes = 99;
inline constexpr std::size_t kShipRecordBytes = 0x81;

// Where an empire starts: its home star, in the order the home colonies are made (ascending star index).
struct HomeStar {
    std::uint8_t player = 0;
    std::uint16_t star = 0;
    std::uint16_t x = 0;
    std::uint16_t y = 0;
};
// The home stars of a generated galaxy, ordered by star index (the order the original makes the home colonies in).
[[nodiscard]] std::vector<HomeStar> home_stars(const GeneratedGalaxy& galaxy);
// A ship of a start fleet. `slot` = ship table slot, `name_number` = the number after the design name.
struct StartShip {
    std::uint16_t slot = 0;
    std::uint8_t owner = 0;
    std::uint8_t design_slot = 0;
    std::uint16_t star = 0;
    std::uint16_t x = 0;
    std::uint16_t y = 0;
    std::uint16_t name_number = 0;
    std::uint16_t built_x10 = 0;  // stardate x 10 (35000)
};

// The design slots of one empire's advanced start: a budget (the lowest command points of all empires) is spent from
// the best class downwards, a ship of slot s costs s + 1.
[[nodiscard]] std::vector<std::uint8_t> advanced_start_slots(const NewGameRules& rules, std::int32_t budget,
                                                             bool cap_tech_known);

// What the start fleets are built from.
struct FleetInputs {
    std::uint8_t tech_level = 1;                              // 0 pre-warp, 1 average, 2 advanced
    std::vector<HomeStar> homes{};                            // ascending star order
    std::uint8_t monsters = 0;                                // GeneratedGalaxy::monster_ships
    std::vector<std::array<std::uint8_t, 6>> design_hulls{};  // per player and design slot: hull class byte
    std::vector<std::int32_t> command_points{};               // per player (advanced start)
    std::vector<bool> cap_tech_known{};                       // per player (advanced start)
};
// The start ships (average start before the monsters, advanced start after them, none for pre-warp).
[[nodiscard]] std::vector<StartShip> start_ships(const NewGameRules& rules, const FleetInputs& in);

// The 0x81-byte ship table record of a start ship from the 99-byte design copy (name bytes as the design's).
[[nodiscard]] std::array<std::uint8_t, kShipRecordBytes> ship_record(
    const std::array<std::uint8_t, kDesignBytes>& design, const StartShip& ship);

// Treasury of an advanced start (BC) from the race's pick byte 5.
[[nodiscard]] std::int32_t advanced_treasury(const NewGameRules& rules, std::int8_t pick_money) noexcept;

// The galaxy map view of the human player (player 0) at the start of a game: every star and nebula is visible; only
// the player's own home star shows its name (in the empire colour `colour`), as on the original's map at the start.
// Home stars carry the home name of their owner's race (`home_names`, per player); other stars the name of the
// shuffled list. Names that do not exist stay empty.
[[nodiscard]] GalaxyView new_game_galaxy_view(const GeneratedGalaxy& galaxy, const std::vector<std::string>& star_names,
                                              const std::vector<std::string>& home_names, std::uint8_t colour);

}  // namespace openmoo2::sim
