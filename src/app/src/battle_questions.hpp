// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The questions a human gets in the turn's battle step besides the tactical battle (issue #187,
// docs/re/turn-sequence.md section 9 "Dialogs of a human attacker"): whom to attack at a star, what to do with a beaten
// colony, the bombing that may be stopped, the notice after an invasion, the popup that names an attacker and the
// report after an auto-resolve battle (#226). The turn waits while one of them is open.
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/battle_film.hpp"
#include "openmoo2/sim/colony_attack.hpp"
#include "openmoo2/sim/colony_popup.hpp"
#include "openmoo2/sim/combat_summary.hpp"
#include "openmoo2/sim/council.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/star_system_popup.hpp"

namespace openmoo2::app {

// What the box over an enemy colony shows and the copy of a person at another computer does not hold: how many
// buildings there are, never which ones (#2386).
struct ColonyTold {
    int buildings = 0;
    int shield = -1;  // the building number of its best planetary shield, -1 = none
    int job = 0;      // the work of the first colonist, 0 without people
    // Of the defender; false for troops that are not there.
    bool better_tanks = false, better_infantry = false;
    friend bool operator==(const ColonyTold&, const ColonyTold&) = default;
};
[[nodiscard]] ColonyTold colony_told(const sim::EconomyState& tables, const sim::ColonyChoice& choice);
// What the box shows. `told`: the tables are those of a copy, and this came with the question.
[[nodiscard]] sim::ColonyPopupView shown_colony(const sim::EconomyState& tables, const sim::ColonyChoice& choice,
                                                const sim::BombRecord* record, const std::optional<ColonyTold>& told);

// The same for one side of a ground battle: its officer and its better weapons (#2387).
struct GroundTold {
    std::string officer{};  // the name, empty = none
    bool ship_officer = false;
    int level = 0;
    bool better_tanks = false, better_infantry = false;
    friend bool operator==(const GroundTold&, const GroundTold&) = default;
};

// The meeting of the council after the others have voted, as its chamber shows it: never why somebody voted so
// (#2388). The names come with the copy.
struct CouncilTold {
    struct Voter {
        int empire = 0;
        int votes = 0;  // the weight
        int vote = 0;   // 0 abstained or has not voted yet, 1 the first candidate, 2 the second
        friend bool operator==(const Voter&, const Voter&) = default;
    };
    std::array<int, 2> candidate{}, candidate_votes{}, tally{};
    int total = 0;
    int weight = 0;  // of the person who is asked
    int stardate = 0;
    std::vector<Voter> voters{};
    friend bool operator==(const CouncilTold&, const CouncilTold&) = default;
};
[[nodiscard]] CouncilTold council_told(const sim::CouncilState& meeting, const sim::CouncilRules& rules);
// The meeting again, on the copy that came with it. The luck in it is a number for show: the words of a ceremony are
// picked with it and nothing else.
[[nodiscard]] Expected<sim::CouncilState, std::string> council_meeting(const save::SaveFile& copy,
                                                                       const CouncilTold& told, int human,
                                                                       const sim::CouncilRules& rules);

// One question of the turn's battle step: the kind and what its window shows.
struct BattleQuestion {
    enum class Kind : std::uint8_t {  // the numbers stand in saves (turn_record.hpp): new ones at the end
        target,
        choice,
        bombing,
        invasion,
        attacked,
        report,
        noncombat,
        monster,
        film,
        bombed,
        speech,
        captured,
        council  // only to a person at another computer: at this one the turn waits for the council itself
    };
    // Whether the original draws its map for the window, the films' frame with them. A statement and the laboratory are
    // screens of their own: a ground combat before them still counts as the last thing shown (0x191F39, #1780).
    [[nodiscard]] static constexpr bool draws_the_map(Kind kind) noexcept {
        return kind != Kind::speech && kind != Kind::captured;
    }
    Kind kind = Kind::target;
    sim::TurnState* turn = nullptr;       // valid while the turn waits
    sim::EconomyState* tables = nullptr;  // the same; the battle step keeps the tables here
    int star = -1;                        // target
    int human = -1;
    sim::ColonyChoice choice{};  // choice, bombing
    sim::ColonyBombing bombing{};
    int colony = -1;  // invasion
    int attacker = -1;
    bool won = false;
    int defender = -1;  // attacked: the human defends against `attacker` (colony slot in `colony`, star in `star`)
    sim::CombatSummary summary{};  // report: the counts of the battle just fought, as told_summary() gives them
    int unseen_attackers = 0;      // of the attacker's losses: gone before the battle was seen (turn.hpp)
    bool attacker_only = false;    // report: no battle followed the mines, the defender has nothing to read (#2892)
    bool after_notice = false;     // report: the window "attacked" came before (the title's outline colour, #272)
    std::uint64_t report = 0;      // at a guest, from the game and window numbers
    // monster: the one in orbit at `star` asks `human` for money. The style the galaxy map's panel was written in last.
    std::function<render::TextStyle()> panel_style{};
    bool told = false;    // its line stands in the message log already (a loaded game)
    bool halted = false;  // bombing: no bomb falls until the player says so (a loaded game, #2188)
    // Invasion: the blocks and the generator state before the fight (the screen replays it).
    sim::InvasionResult replay{};
    sim::BattleFilm film{};    // film: which one, and what the box after it says
    int message = 0;           // speech: why `attacker` attacks the human `defender` (diplomacy message)
    sim::BombRecord record{};  // bombed: what the bombing of `colony` by `attacker` destroyed (#278)
    std::vector<int> techs{};  // captured: the technologies the human `attacker` got with `colony` (#1196)
    // Only in a question that goes to another computer (door_host.cpp).
    std::optional<ColonyTold> colony_told{};                 // choice
    std::optional<std::array<GroundTold, 2>> ground_told{};  // invasion: attacker, defender
    CouncilTold council{};
};

// What the human answers: for `target` (side, colony), -1/-1 = no attack; for `monster` the star it goes to, -1 = none;
// for `speech` the number of wordings the scene drew with; for `council` (vote, answer to a ruling) as in
// sim::CouncilPlan; otherwise the first number is the choice.
using BattleAnswer = std::pair<int, int>;
// Does this window only tell something? The others wait for a decision of the player.
[[nodiscard]] bool only_tells(BattleQuestion::Kind kind) noexcept;
inline constexpr BattleAnswer kNoBattleAnswer{-1, -1};
// The answer when the window of the question offers it, else kNoBattleAnswer: the turn itself takes every number. For
// what a person at another computer sends and for what stands in a save.
[[nodiscard]] BattleAnswer allowed_answer(const BattleQuestion& q, BattleAnswer answer);

// The player pairs whose treaties the human has already agreed to break in this turn (the original asks once).
using ConfirmedAttacks = std::set<std::pair<int, int>>;

// The game as the battle step sees it at this moment: the galaxy map behind the dialogs and their star system box show
// it. The session's own save only changes when the turn is over. `reader`: the human whose map it is (Remake, several
// people); -1 = the one who was asked for a target last, as in the original.
[[nodiscard]] Expected<std::shared_ptr<const save::SaveFile>, std::string> battle_snapshot(const Session& session,
                                                                                           const BattleQuestion& q,
                                                                                           int reader = -1);

// The screen of the question; `reply` is called exactly once, before the screen closes. `confirmed` outlives it.
// `lost`: gets the reason when a part of the window is left out.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> battle_question_screen(
    Session& session, const BattleQuestion& q, std::shared_ptr<const save::SaveFile> snapshot,
    std::shared_ptr<ConfirmedAttacks> confirmed, std::function<void(BattleAnswer)> reply, std::string* lost = nullptr);

// The monster's dialog (monster_demand_window.cpp, #262).
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> monster_demand_screen(
    Session& session, const BattleQuestion& q, const save::SaveFile& game, std::function<void(BattleAnswer)> reply);

// The scene in which the leader of the attacker says why he comes (turn_windows.cpp, #870), as the current player of
// `game` sees it. It answers with the number of wordings when it opens.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> attack_speech_screen(
    Session& session, const BattleQuestion& q, const save::SaveFile& game, std::function<void(BattleAnswer)> reply);

// The texts of the bombing results box (E strings of the player's data) and its lines (#278): the planet bombed by the
// attacker, the pops, infantry, tanks and pops by biological weapons killed, every building destroyed (`buildings` by
// kind, the building names), the colony itself when it is gone. `record` is the bombing record.
struct BombTexts {
    std::string bombed_by{}, pops{}, infantry{}, tanks{}, biological{}, destroyed{};
    std::vector<std::string> buildings{};
};
[[nodiscard]] std::vector<std::string> bombing_report_lines(const sim::BombRecord& record, const std::string& planet,
                                                            const std::string& attacker, const BombTexts& texts);

// The name in a leader record; empty for a number outside the table.
[[nodiscard]] std::string leader_name(const sim::RecordTable& leaders, int record);

// What GroundTold has, for both sides of the battle in `q`, read from its tables.
[[nodiscard]] std::array<GroundTold, 2> ground_told(const Session& session, const BattleQuestion& q);

// The lines of the question before an attack on a partner of a treaty; empty = no treaty, no question.
struct TreatyTexts {
    std::string heading{}, trade{}, research{}, tribute{}, question{};
    std::array<std::string, 4> treaties{};  // by treaty number
};
[[nodiscard]] std::string treaty_warning(const sim::EconomyState& tables, int attacker, int defender,
                                         const TreatyTexts& texts);

// The name of a non-player side in the report after an auto-resolve battle. The original prints words of its
// program; the same words stand among the player's E strings (`text` reads one by number). The race name of the
// invaders has one letter more than the original's word there, which is the middle one of the three words of the attack
// notice in English. Empty for another side.
[[nodiscard]] std::string report_side_name(const sim::EmpireLayout& layout, int side, bool english,
                                           const std::function<std::string(std::size_t)>& text);
// The name of the invaders' star: the last word of `destination`, the line of a fleet under way to it.
[[nodiscard]] std::string extra_star_name(std::string_view destination);

// From app.cpp: the star system box of a star in `game` as `viewer` sees it, and a planet's printed name.
[[nodiscard]] Expected<std::shared_ptr<const ui::StarSystemPopupArt>, std::string> system_box_art(
    Session& session, const save::SaveFile& game, std::uint16_t star, std::uint16_t viewer, ui::PopupOptions options,
    sim::StarSystemView* view = nullptr);
[[nodiscard]] std::string printed_planet_name(Session& session, std::uint16_t star, std::uint16_t planet);
// The two parts of that name: the planet's place among those of the star (1 = the first), and the name made of the
// star's and the place; "" without both.
[[nodiscard]] int place_of_planet(const Session& session, std::uint16_t star, std::uint16_t planet);
[[nodiscard]] int place_of_planet(const save::SaveFile& game, std::uint16_t star, std::uint16_t planet);
[[nodiscard]] std::string planet_label(Session& session, const std::string& star, int place);

}  // namespace openmoo2::app
