#pragma once
// The new-game settings of the original's options screen and race selection (docs/re/new-game.md): what the player
// chooses before a galaxy is made, how each choice cycles, and the conversion into the generator's settings. Pure
// integer code, no I/O.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "openmoo2/sim/colony_view.hpp"
#include "openmoo2/sim/galaxy_generator.hpp"
#include "openmoo2/sim/player_view.hpp"

namespace openmoo2::sim {

inline constexpr std::uint8_t kDifficultyCount = 5;  // 0 tutor .. 4 impossible
inline constexpr std::uint8_t kGalaxySizeCount = 4;  // 0 small .. 3 huge
inline constexpr std::uint8_t kGalaxyAgeCount = 3;   // 0 mineral rich, 1 average, 2 organic rich
inline constexpr std::uint8_t kMinPlayers = 2;
inline constexpr std::uint8_t kMaxPlayersChoice = 8;
inline constexpr std::uint8_t kTechLevelCount = 3;  // 0 pre-warp, 1 average, 2 advanced
inline constexpr std::uint8_t kBannerCount = 8;

// The five choices of the options screen that cycle on a left click, plus the three switches.
enum class OptionKind : std::uint8_t { difficulty, galaxy_size, galaxy_age, players, tech_level };
inline constexpr std::size_t kOptionKinds = 5;

struct NewGameSettings {
    std::uint8_t difficulty = 0;   // settings byte +0xD4
    std::uint8_t galaxy_size = 1;  // +0xD6
    std::uint8_t galaxy_age = 1;   // +0xD7
    std::uint8_t players = 5;      // +0xD5, 2..8
    std::uint8_t tech_level = 1;   // +0xD9 (civilisation level)
    bool tactical_combat = false;  // +0xD8 holds the inverse (1 = off); the original's default is off
    bool random_events = true;     // +0x02
    bool antarans = true;          // +0xD3

    bool operator==(const NewGameSettings&) const = default;
};

// Number of values of an option (players: 7, from 2 to 8).
[[nodiscard]] std::uint8_t option_value_count(OptionKind kind) noexcept;
// The option's current value as an index 0..count-1 (players: players - 2).
[[nodiscard]] std::uint8_t option_index(const NewGameSettings& settings, OptionKind kind) noexcept;
// A left click: the next value, after the last one the first again.
void cycle_option(NewGameSettings& settings, OptionKind kind) noexcept;

// Race traits of the premade races, as the galaxy generator reads them from the 31 pick bytes of a race
// (docs/re/new-game.md "Race traits"); `picks` = the 13 records of 31 signed bytes, record r = race r.
[[nodiscard]] RaceTraits race_traits_from_picks(const std::array<std::int8_t, 31>& pick_record) noexcept;

// The races of all players: `human` is the player's race (0..12), the others draw different races with the given
// seed (our own choice: the original's AI picks are part of its start-up random stream and not modelled here).
[[nodiscard]] std::vector<std::uint8_t> assign_races(std::uint8_t human, std::uint8_t players, std::uint32_t seed);

// The generator's settings for a new game. `races` = the trait record of each premade race; `seed` = galaxy seed.
[[nodiscard]] GalaxySettings make_galaxy_settings(const NewGameSettings& settings,
                                                  const std::vector<std::uint8_t>& player_races,
                                                  const std::vector<RaceTraits>& race_traits, std::uint32_t seed);

// The galaxy map view of the human player (player 0) at the start of a game: every star and nebula is visible; only
// the player's own home star shows its name (in the empire colour `colour`), as on the original's map at the start.
// Home stars carry the home name of their owner's race (`home_names`, per player); other stars the name of the
// shuffled list. Names that do not exist stay empty.
[[nodiscard]] GalaxyView new_game_galaxy_view(const GeneratedGalaxy& galaxy, const std::vector<std::string>& star_names,
                                              const std::vector<std::string>& home_names, std::uint8_t colour);

}  // namespace openmoo2::sim
