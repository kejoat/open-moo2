// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The player options of the original's settings dialog (the SETTINGS page of its GAME menu, docs/re/game-menu.md):
// thirteen switches, the number of the save slot used last and the choices of the last new game. The original keeps
// them in its settings file and never takes them from a save; the remake keeps them in its own settings file
// (comfort_settings.hpp), in both modes.
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace openmoo2 {

// The longest text of the answers at Continue that the settings file takes (also in versions before #2305).
inline constexpr std::size_t kMostDeclinedText = 30000;
// The same of the mods that may give orders (about 135 of them); a longer text counts as none.
inline constexpr std::size_t kMostModOrders = 10'000;

// The five switches of a battle's options panel. The original keeps them with the player's settings: each battle starts
// with what the one before left, a load does not change them (docs/re/tactical-combat-screen.md "Options panel").
struct BattleSwitches {
    bool fast = false;            // fast animations
    bool moves = false;           // the legal moves
    bool missile_warning = true;  // counts in the rules: a ship stops before a missile hits it
    bool shields = false;         // shield arcs
    bool grid = false;
    // Remake (#2427): the fast animations at half their gain, never together with `fast`. Only the pictures: the battle
    // is played as at the normal speed, so no save, no recorded turn and no rule knows of it. It has no line in the
    // table below; the key battle_fast holds both.
    bool half_fast = false;

    friend bool operator==(const BattleSwitches&, const BattleSwitches&) = default;
};
struct BattleSwitchField {
    std::string_view key;
    bool BattleSwitches::* field;
};
// In the order of the original's settings block (+0xB4 .. +0xB8; 0xE2 .. 0xE6 of a save).
inline constexpr std::array<BattleSwitchField, 5> kBattleSwitchFields{{
    {"battle_fast", &BattleSwitches::fast},
    {"battle_moves", &BattleSwitches::moves},
    {"battle_missile_warning", &BattleSwitches::missile_warning},
    {"battle_shields", &BattleSwitches::shields},
    {"battle_grid", &BattleSwitches::grid},
}};

// The player's switches after a turn: only what a battle has changed from `began` to `left` is taken over. A turn that
// goes on after loading began with the switches of the save and not with the player's; so the fast animations and the
// pace between can come from two places, and then what the battle left counts (#2427).
[[nodiscard]] constexpr BattleSwitches switches_after(BattleSwitches player, const BattleSwitches& began,
                                                      const BattleSwitches& left) noexcept {
    for (const BattleSwitchField& f : kBattleSwitchFields) {
        if (left.*f.field != began.*f.field) {
            player.*f.field = left.*f.field;
        }
    }
    if (left.half_fast != began.half_fast) {
        player.half_fast = left.half_fast;
    }
    if (player.fast && player.half_fast) {
        (left.fast ? player.half_fast : player.fast) = false;
    }
    return player;
}

// The choices of the page before a new game, as the player accepted them last (#952): the original keeps them in the
// same settings file, and its page opens with them (docs/re/new-game.md "New game options"). The numbers are those of
// sim::NewGameSettings.
struct LastNewGame {
    static constexpr int kMostPlayers = 13;  // the Remake's; Classic takes 8 at most
    int difficulty = 0;                      // 0 .. 4
    int galaxy_size = 1;                     // 0 .. 3
    int galaxy_age = 1;                      // 0 .. 2
    int players = 5;                         // 2 .. kMostPlayers: as many as wished, a small galaxy may hold fewer
    bool random_players = false;             // the Remake draws the number (#705)
    int tech_level = 1;                      // 0 .. 2
    bool tactical_combat = false;
    bool random_events = true;
    bool antarans = true;

    friend bool operator==(const LastNewGame&, const LastNewGame&) = default;
};

// The personal settings that became rules of a Remake game, counted in the order in which they did (#940): 1 = ship
// initiative. The number stands in every Remake save and in the player's settings, so that each is taken over once.
inline constexpr int kMovedSettings = 1;

struct GameOptions {
    bool turn_summary = true;         // the reports after a turn end
    bool turn_wait = true;            // off = turns in which nothing happens follow each other
    bool enemy_moves = false;         // without effect, as in the original (nothing reads it)
    bool expanding_help = false;      // the star system box and the fleet box grow when they open
    bool auto_select_ships = true;    // a fleet panel opens with its ships chosen
    bool animations = true;           // menu slide, landing scene, audience, council, news studio
    bool auto_select_colony = false;  // a star with an own colony opens the colony at once
    bool relocation_lines = true;     // lines from stars that send their new ships elsewhere
    bool event_news = true;           // random events as news; off = only a text box
    bool drop_endless_items = false;  // trade goods and housing leave a build list that gets something else to build
    bool auto_save = true;            // the game before every 4th turn end goes to slot 10
    bool serious_reports = false;     // the turn summary opens for serious messages only
    // Tactical battles: both sides act in one turn, in falling initiative (#228). Classic only: in the Remake a rule of
    // the game (#940, app/moved_settings.hpp).
    bool ship_initiative = false;
    int last_slot = 0;              // the save slot used last (1 .. 99, in Classic 1 .. 10), 0 = none
    BattleSwitches battle{};        // not on the settings page: switched in the battle itself
    LastNewGame new_game{};         // nor these: the page before a new game writes them
    std::string declined_states{};  // nor this: the further states "Continue" is not to offer again (#1122)
    std::string load_folder{};      // the folder chosen last on the page LOAD, UTF-8 (#1800, Remake)
    std::string allowed_scripts{};  // nor this: the scripts of campaigns the player has said yes to (#159)
    std::string mod_panels{};       // nor this: the panels of mods he has switched on (#2846, app/mod_panels.hpp)
    std::string mod_orders{};       // nor this: the mods that may give orders for him (#2847, app/mod_orders.hpp)

    friend bool operator==(const GameOptions&, const GameOptions&) = default;
};

inline constexpr std::size_t kGameOptionCount = 13;

struct GameOptionField {
    std::string_view key;  // the name in the settings file
    bool GameOptions::* field;
};
// In the order of the original's dialog.
inline constexpr std::array<GameOptionField, kGameOptionCount> kGameOptionFields{{
    {"game_turn_summary", &GameOptions::turn_summary},
    {"game_turn_wait", &GameOptions::turn_wait},
    {"game_enemy_moves", &GameOptions::enemy_moves},
    {"game_expanding_help", &GameOptions::expanding_help},
    {"game_auto_select_ships", &GameOptions::auto_select_ships},
    {"game_animations", &GameOptions::animations},
    {"game_auto_select_colony", &GameOptions::auto_select_colony},
    {"game_relocation_lines", &GameOptions::relocation_lines},
    {"game_event_news", &GameOptions::event_news},
    {"game_drop_endless_items", &GameOptions::drop_endless_items},
    {"game_auto_save", &GameOptions::auto_save},
    {"game_serious_reports", &GameOptions::serious_reports},
    {"ship_initiative", &GameOptions::ship_initiative},
}};

// The switches as one number, a bit each in the order above (a replay gives a turn the switches it ran with, #300),
// then the two battle switches that count in a turn. The missile warning is stored turned round: numbers from before it
// was kept say "on", as those turns ran.
inline constexpr unsigned kPackedBattleFast = 13, kPackedNoWarning = 14;
// Only in a recorded turn: its news were drawn whether they were shown or not (#939). Turns from before do not have it.
inline constexpr unsigned kPackedNewsDrawn = 15;
[[nodiscard]] constexpr std::uint16_t pack_game_options(const GameOptions& options) noexcept {
    std::uint16_t bits = 0;
    for (std::size_t i = 0; i < kGameOptionFields.size(); ++i) {
        if (options.*kGameOptionFields[i].field) {
            bits = static_cast<std::uint16_t>(bits | (1U << i));
        }
    }
    return static_cast<std::uint16_t>(bits | (options.battle.fast ? 1U << kPackedBattleFast : 0U) |
                                      (options.battle.missile_warning ? 0U : 1U << kPackedNoWarning));
}
constexpr void unpack_game_options(std::uint16_t bits, GameOptions& into) noexcept {
    for (std::size_t i = 0; i < kGameOptionFields.size(); ++i) {
        into.*kGameOptionFields[i].field = ((bits >> i) & 1U) != 0;
    }
    into.battle.fast = ((bits >> kPackedBattleFast) & 1U) != 0;
    into.battle.missile_warning = ((bits >> kPackedNoWarning) & 1U) == 0;
}

}  // namespace openmoo2
