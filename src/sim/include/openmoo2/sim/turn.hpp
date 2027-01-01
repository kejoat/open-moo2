// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The turn loop (docs/re/turn-sequence.md, issue #141): one whole end-of-turn in the order of the original's 51 steps,
// wiring the ports of the single areas (economy, research, diplomacy, espionage, leaders, events, council) through one
// state and ONE random stream. Pure integer code, no I/O and no clock (ADR 0005).
//
// One state, many ports: the ports keep their own state structs (each with its own copy of the tables they read). The
// loop owns the tables once (TurnState) and lends them to the port of a step by swapping the byte vectors in and out
// (no copy of the data), together with the generator. Everything a port reports besides table changes (messages,
// building changes, ship completion, ...) lands in TurnState::effects, numbers only.
//
// Steps without a port are explicit hook points (TurnHooks::replace); without a hook they do nothing and say so in the
// report. A hook that is set replaces the built-in step completely. The movement (#139: steps 20, 25 and 29) and the AI
// colony planner (#140: steps 5, 12 and 13) are built in; the parts they leave open (rating draws, ship strengths) are
// hooks.
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/rule_file.hpp"
#include "openmoo2/sim/ai.hpp"
#include "openmoo2/sim/ai_fleets.hpp"
#include "openmoo2/sim/ai_rules.hpp"
#include "openmoo2/sim/battle_film.hpp"
#include "openmoo2/sim/battles.hpp"
#include "openmoo2/sim/colony_attack.hpp"
#include "openmoo2/sim/combat_rules.hpp"
#include "openmoo2/sim/combat_summary.hpp"
#include "openmoo2/sim/council.hpp"
#include "openmoo2/sim/council_rules.hpp"
#include "openmoo2/sim/design_rules.hpp"
#include "openmoo2/sim/diplomacy.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/espionage.hpp"
#include "openmoo2/sim/event_rules.hpp"
#include "openmoo2/sim/events.hpp"
#include "openmoo2/sim/leader_rules.hpp"
#include "openmoo2/sim/leaders.hpp"
#include "openmoo2/sim/movement.hpp"
#include "openmoo2/sim/movement_rules.hpp"
#include "openmoo2/sim/picks_again.hpp"
#include "openmoo2/sim/research.hpp"
#include "openmoo2/sim/tactical_rules.hpp"
#include "openmoo2/sim/turn_message.hpp"
#include "openmoo2/sim/turn_small.hpp"

namespace openmoo2::sim {

struct CombatState;
struct TacticalSetup;  // tactical_campaign.hpp

inline constexpr int kTurnStepCount = 51;

// The call numbers of the end-of-turn routine (turn-sequence.md section 2); the two passes of the colony calculation
// are 30 and 34.
enum TurnStep : int {
    kStepScreenCallbackAssign = 1,
    kStepTurnProgressSlices,
    kStepInvaderTurn,
    kStepPlayerPicksRestore,
    kStepAiComputeData,
    kStepDiplomacyPendingActions,
    kStepDiplomacyWarMemoryUpdate,
    kStepDiplomacyTurnBegin,
    kStepDiplomacyAiPlannerPass,
    kStepDiplomacyAttitudeDrift,
    kStepAiLeaderTurn,
    kStepAiEmpireNeeds,
    kStepAiColonyPlannerPass,
    kStepAiFleetPass,
    kStepAiColonisePass,
    kStepAiResearchPass,
    kStepShipsRemoveDead,
    kStepReportsClear,
    kStepTreatyValuesStep,
    kStepFleetMovementPass,
    kStepSpyTurn,
    kStepTurnColonyStep,
    kStepAbsorbPass,
    kStepFrameStackPop,
    kStepTurnBattleSearch,
    kStepDetermineEvent,
    kStepLeaderCrewTrainingStep,
    kStepEventTurnEffects,
    kStepSupplyRecallPass,
    kStepEconColonyPass,
    kStepTurnPlayerEconomyStep,
    kStepStarBlockadePass,
    kStepPopTransportsStep,
    kStepEconColonyPassSecond,
    kStepShipSlotsReserve,
    kStepLeaderExperiencePass,
    kStepLeaderTimers,
    kStepColonyGroundPass,
    kStepShipsDriveUpgrade,
    kStepStarControllerPass,
    kStepContactRecalc,
    kStepDiplomacyFirstContact,
    kStepStarHoldMaskUpdate,
    kStepDiplomacyAiMessages,
    kStepDiplomacyTurnEnd,
    kStepCouncilTrigger,
    kStepLeaderOfferRoll,
    kStepEventMessages,
    kStepLeaderStrandedMarks,
    kStepHistoryRecord,
    kStepMouseFieldTableSet,
};

// What a step does in this build.
enum class StepKind : std::uint8_t {
    ui_only,     // screen or progress bar only: nothing to simulate
    ported,      // the whole step is the C++ port of its area
    partial,     // a port covers part of the step; the rest is named in StepInfo::note
    not_ported,  // an explicit hook point: no-op unless TurnHooks::replace[step] is set
};

// One row of the table of steps; `note` says what the step does or what is missing.
struct StepInfo {
    int number = 0;
    const char* label = "";
    StepKind kind = StepKind::not_ported;
    const char* note = "";
};

// The 51 steps in call order (index 0 = step 1).
[[nodiscard]] const std::array<StepInfo, kTurnStepCount>& turn_steps();

// All rule tables the steps read.
struct TurnRules {
    EconomyRules economy;
    ResearchRules research;
    DiplomacyRules diplomacy;
    EspionageRules espionage;
    LeaderRules leaders;
    EventRules events;
    CouncilRules council;
    MovementRules movement;
    AiRules ai;
    DesignRules design;       // the AI's ship strength rating and design routine
    RuleMatrix<5, 4> crew{};  // combat.crew: experience, attack, defence, boarding column by crew level
    CombatRules combat;       // the AI ratings of the data pass read the ground troop rules
    TurnSmallRules small;
    EndgameRules endgame;    // the bodies of the council's hand-over and absorption (spies cap)
    TacticalRules tactical;  // the tactical battle of a human with Tactical Combat on (step 25)
    TacticalSetupRules tactical_setup;
    PicksAgainRules picks_again;  // the screen after technology #62

    // All rule tables of a turn from the rule file.
    [[nodiscard]] static Expected<TurnRules, std::string> from_rule_file(const RuleFile& file);
};

// A side effect of a step that leaves the tables: the port that reported it, its kind number and its values.
struct TurnEffect {
    int step = 0;
    std::string source;
    std::vector<std::int64_t> v;
    friend bool operator==(const TurnEffect&, const TurnEffect&) = default;
};

// The human's decisions at a galactic council (docs/re/council.md section 3): `vote` 0 the first candidate, 1 the
// second, 2 abstain (the original's three menu entries); `answer` 0 accept the ruling when a candidate wins, 1 refuse
// it, 2 leave without an answer (a function key in Classic: the election stands, nothing of a refusal happens).
struct CouncilPlan {
    int vote = 0;
    int answer = 0;
};
// Nobody at the computer answers: abstains and refuses a ruling, so the votes of the others still count.
inline constexpr CouncilPlan kCouncilNobody{.vote = 2, .answer = 1};

inline constexpr std::size_t kSpyReportBytes = 19;
// A sabotage names the planet at +6. Its part above a byte goes here, but only in a game with more planet slots than
// the original, which leaves the byte 0.
inline constexpr std::size_t kSpyPlanetHigh = 8;
inline constexpr std::size_t kSpyReportSlots = 50;
inline constexpr std::size_t kWideSpyReportSlots = 82;  // of a game for 13 empires, in proportion
// The most spy reports of one turn in a game with this player table.
[[nodiscard]] inline std::size_t spy_report_slots(const RecordTable& players) noexcept {
    return layout_of(players).slots > wide::kOld ? kWideSpyReportSlots : kSpyReportSlots;
}

// The state of one game at the turn boundary. The record tables have the original's byte layout (docs/re/formats/
// save.md), so every field can be compared with a save. Port shells hold the scalars and hooks of one port; their own
// tables are empty except while a step runs.
// Whose design of the largest class a person gets with simple battles (#1813), and whether an order for a support ship
// gives the sixth slot back afterwards. The app sets it for every order.
enum class LargestDesign : std::uint8_t {
    original,             // Classic: the build screen makes the original's design, a support ship stays in the slot
    remake,               // a new Remake game: the original's design, but never a support ship under its name
    remake_begun_before,  // a Remake game from before: the simple design, repaired when the slot holds a support ship
};

// A question of a mod that waits for a person (#2845): all that the rules have to know of it. Its words are the mod's.
struct ModQuestion {
    std::uint8_t script = 0;  // place among the scripts of the game
    std::uint8_t empire = 0;
    std::uint8_t answers = 0;  // how many there are
    std::uint32_t turn = 0;
    std::optional<std::uint8_t> given{};  // from 0
    friend bool operator==(const ModQuestion&, const ModQuestion&) = default;
};

struct TurnState {
    RecordTable players{kPlayerRecord, kPlayerSlotCount};
    RecordTable colonies{kColonyRecord, kColonySlotCount};
    RecordTable planets{kPlanetRecord, kPlanetSlotCount};
    RecordTable stars{kStarRecord, kStarSlotCount};
    RecordTable leaders{kLeaderRecord, kLeaderSlotCount};
    RecordTable events{kEventRecord, kEventSlotCount};
    RecordTable ships{kShipRecord, kShipSlotCount};
    int num_players = 0;
    int num_colonies = 0;  // high-water mark of the colony table
    int num_ships = 0;
    int num_stars = 0;
    int difficulty = 0;
    int num_planets = 0;            // planets of the galaxy (the planet table holds more slots)
    int galaxy_size = 0;            // 0 small .. 4 huge
    int game_mode = 0;              // 0 single player, 1, 2 and 3 multiplayer
    std::int64_t stardate = 35000;  // stardate x 10; one turn adds 1
    ResearchOptions
        options{};  // tactical combat, race 13, civilization level (difficulty and stardate come from above)
    Rng rng{};
    std::vector<Draw> draws{};        // every draw of the turn in order (filled by run_turn)
    std::size_t step_first_draw = 0;  // index into `draws` where the running step began
    std::vector<TurnEffect> effects{};
    // The colonies that came to an empire by natives who join in this turn: the program gives a human's the player's
    // build list (#2073). Not in a save, no effect on the game.
    std::vector<std::uint16_t> joined_colonies{};
    std::vector<std::string> notes{};  // unmodelled situations the ports met

    // Port shells.
    DiplomacyState diplomacy{};  // scalars, hooks of the galaxy lookups; the shell's own table is empty
    EspionageState espionage{};
    LeaderState leader_state{};
    EventWorld event_world{};
    CouncilState council{};
    EconomyState economy_shell{};
    // The job memory a turn started with (set by the caller, else empty) and left behind (fix.economy.job_memory off).
    JobMemory job_memory{};
    // The colonies list was opened since the last turn (set by the caller, Classic only, #2049).
    bool colonies_list_seen = false;
    // The questions of mods that wait (set by the caller for an order, else empty): AnswerMod is checked against them
    // and notes the answer here. No turn reads them.
    std::vector<ModQuestion> mod_questions{};
    ResearchState research_shell{};
    MovementState movement_shell{};  // nebula pictures (not in a save) go into movement_shell.nebulae
    // AI data of the turn: the data pass (step 5) fills `ai_data`, the needs pass (step 12) `ai_needs`; both are
    // runtime tables of the original and not in a save.
    AiData ai_data{};
    AiNeeds ai_needs{};
    WordTable ai_strengths{};  // step 5 fills it (u16 per ship and empire, 8 per ship); step 12 reads it
    // The data pass tables only the fleet planner reads (step 5 fills them, step 14 reads them; #192).
    AiFleetData ai_fleet_data{};
    // The texts the monster design routines copy into a new monster's design (player's data, never in the rules):
    // owners 10..14.
    std::array<std::string, 5> monster_names{};
    // Galaxy size in map units (save 0x31BE9 / 0x31BEB) and the scale of the galaxy map (0x32892, 0 = worked out from
    // the size): the position of an event's monster depends on them. The original takes the zoom the player left the
    // map at, and so does Classic (the app sets it before a turn, #1233); in the Remake it is always the whole galaxy.
    int galaxy_width = 0;
    int galaxy_height = 0;
    int map_scale = 0;
    // Texts of the player's own data the AI's design routines copy into designs (never in the rules): the hull class
    // names (class 5 is the largest AI design) and the names of the colony ship, transport and scout designs. Empty is
    // fine.
    std::vector<std::string> hull_names{};
    std::string colony_ship_name{};
    std::string transport_name{};
    std::string outpost_ship_name{};
    std::string scout_name{};  // the first design with Tactical Combat on
    // The texts of the tactical screen from the player's own data (the program fills them; empty is fine): the planet
    // names by planet slot as the game prints them, and the names of the orbital bases of kinds 6..8 (index kind - 6).
    std::vector<std::string> planet_names{};
    std::vector<std::string> base_names{};
    std::string ship_name_format{};  // the ship name option's formats: "%s %d" and "%s%d" of the player's own texts
    std::string ship_name_format_short{};
    std::vector<std::string> ship_names{};  // the ship name list (SHIPNAME entry 0) the AI's designs are named from
    int no_design_global = 0;               // the global the design class routine compares with -1000
    int current_player = 0;                 // the "current player" global the design cost routines read
    // The tactical battle with AUTO (step 25 without TurnHooks::tactical_battle): the option bytes of the game
    // settings, the explosion picture sizes of the player's data and the rule options (not in a save; the app sets
    // them).
    TacticalSettings tactical_settings{};
    EffectPictures effect_pictures{};
    TacticalOptions tactical_options{};
    LargestDesign largest_design = LargestDesign::original;
    // Remake, several humans at one computer: nothing in the turn depends on who of them ended it last. A changed
    // treaty is told to all who know one of the two empires (the original asks first whether that human does, so the
    // others may hear nothing, #598), and whoever attacks the extra star has his ships on the left (#938).
    bool people_equal = false;
    // The computer's side modes the last tactical battle ended with: the original never clears them, and the first
    // round of the next battle reads them (docs/re/original-bugs.md Q14). Not in any save, so every turn starts with
    // zero, as the original does after a program start.
    std::array<std::uint8_t, kTacticalSides> tactical_side_modes{};
    // The fighters' weapons per empire the last battles wrote: kept for the same reason. A monster's fire decision
    // reads the entries of other empires (docs/re/original-bugs.md).
    FighterWeapons tactical_fighter_beam{};
    FighterWeapons tactical_fighter_bomb{};
    // The invaders (step 3): their resource pools and ship counters. Free ship slots are reserved for the built ones at
    // step 35. `invader_names`: the texts their five designs copy (player's data).
    InvaderState invaders{};
    std::array<std::string, kInvaderDesigns> invader_names{};
    std::string prize_ship_name{};  // the ship the empire that beats the guardian gets (the player's data too)
    // Set by the program before a turn on the map of a campaign (map_counts.hpp), and in every game of the Remake for
    // the records of the empires (empire_record.hpp): the turn then reports battles, lost
    // ships and lost colonies in effects of the source kMapCountEffect, too. Not in a save, no effect on the game.
    bool counts_for_campaign = false;
    bool story_map = false;  // A campaign can use the fortress officer elsewhere.
    int step = 0;            // the step that runs (set by run_turn; hooks may read it)
    // "Something happened to empire k this turn" flags (save 0x31FC9..0x31FD0; step 18 clears them, the arrival of a
    // ship and a shortfall of an empire at step 31 set them).
    PerEmpire<std::uint8_t> interesting{};
    // Save 0x31FC8: bit k set once the report probe of the human empire k found nothing to show (after the first
    // turn; see `update_reports_done`); step 18 clears it.
    EmpireMask reports_done = 0;
    // Save 0x31C10: what the spies of all empires did in this turn (step 21 appends a record for both sides of a deed,
    // step 18 empties the list); see `next_spy_deed`. The bytes behind +7 hold
    // nothing but the one of `kSpyPlanetHigh`.
    std::vector<std::array<std::uint8_t, kSpyReportBytes>> spy_reports{};
    // Save 0x31FD1..0x31FD9: one bit per star, set when the star has no colonise question left in this turn (step 18
    // clears them). The original's save has room for 72 stars; the bits of higher stars stand in its reserved block.
    std::array<std::uint8_t, 32> colonise_done{};
    // History block (save 0x31C06..0x31C0F): the next write position of the graph arrays (the "turn number", wraps at
    // 350) and the four graph scales (population, buildings, ships, known technology).
    std::uint16_t history_index = 0;
    std::array<std::uint16_t, 4> history_scale{};
};

// Step 50: appends one value per graph and empire to the history arrays of the players (+0x8DF, +0xA3D, +0xB9B,
// +0xCF9, 350 bytes each), rescales the arrays when a value outgrows the scale, and advances `history_index`.
// Public for the synthetic test.
void record_history(TurnState& state, const EconomyRules& economy);
// Source of the turn effect of a colony taken by mind control: planet, former and new owner.
inline constexpr const char* kMindTaken = "mind-control";
// The same for a planet a computer player destroyed: planet, owner of its colony, attacker (#1499).
inline constexpr const char* kPlanetDestroyed = "planet-destroyed";
// The same for a leader who died with his employer's last colony at a star, when another empire took it: planet,
// employer, leader (#2192).
inline constexpr const char* kLeaderLost = "leader-lost";
// The same for spies who had to go because an empire had no money: empire, their number.
inline constexpr const char* kSpiesLeft = "spies-left";
// First value of the "battles" effect of an empire without a colony that leaves the game; the empire follows.
inline constexpr int kBattleEffectBeaten = 9;
// Source of the effects about colonies that went with their star: colony, planet (the news still name the place,
// #2005).
inline constexpr const char* kColonyGone = "colony gone";
// The cost of all buildings of each empire: the second graph, and the news' ranking by production.
[[nodiscard]] PerEmpire<std::uint32_t> building_worth(const TurnState& state, const EconomyRules& economy);

// The report probe the original's map screen runs for the human empires after a turn: when nothing is pending
// (stardate not 3500.0, no pending leader offer, no empire flag +0x30, no pending
// report of kind +0x155, no colonise question) the empire's bit in `reports_done` is set. The other probe checks are
// not ported: the remake produces no such reports. Public for the unit test.
void update_reports_done(TurnState& state, bool settlers_together = false);

// Several humans at one computer (game mode 1, docs/re/hotseat.md): the reports of a turn belong to the human at the
// computer (`current_player`) and wait until each of them sits down, so a turn's end leaves them alone.
inline constexpr int kHotseatMode = 1;
// `player` sits down: he is the current player, the stars show the owners he knows, and his reports are probed.
void take_seat(TurnState& state, const TurnRules& rules, PlayerId player);

// The owner marks of all stars (+0x14) as the current player knows them; the original writes them again whenever the
// map comes back, so also after a hired leader made the empire see everything (docs/re/leaders.md section 4).
void refresh_owner_marks(TurnState& state, const TurnRules& rules);

// Every colony of `player` and the sums of the empire are calculated again, as after an order that touches them all.
void recalculate_empire(TurnState& state, const TurnRules& rules, int player);

// Marks the stars without a colonise question on the way to the first star that has one (commands_colonise.cpp);
// returns whether a star asks.
bool mark_settled_stars(TurnState& state, int player, bool settlers_together = false);

// The end of the reports of a turn: `update_reports_done`, and once no star asks a human empire and no message
// waits for it any more, the ships it
// completed in this turn lose their "new" flag, leave for the star their home sends them to, and the empire is
// calculated again with their command points (0xFE793, `send_new_ships`). Runs after a turn and after every answer of a
// colonise question.
void finish_turn_reports(TurnState& state, const TurnRules& rules);

// The records of the turn summary travel in the effects (source "message": empire, kind, priority, bytes 2..9).
void push_message(TurnState& state, int empire, const Message& m);
// The empire and the record of such an effect, nothing for any other effect.
[[nodiscard]] std::optional<std::pair<int, Message>> message_of(const TurnEffect& effect);

// What one step did in a turn.
struct StepRun {
    int step = 0;
    const char* label = "";
    StepKind kind = StepKind::not_ported;
    bool ran = false;     // false when the condition of the call was not met
    bool hooked = false;  // a TurnHooks::replace entry ran instead of the built-in step
    std::size_t first_draw = 0;
    std::size_t draws = 0;
    std::size_t effects = 0;
};

// The result of run_turn(): every step in call order. After an error the state is half a turn on: throw it away.
struct TurnReport {
    std::vector<StepRun> runs{};
    bool ok = true;     // false when a port reported that the original would not have finished
    std::string error;  // names the step and the port
    // The empires before their new ships were counted: the original counts them when the player is through the windows
    // of the turn, so until then its map shows these numbers (docs/re/turn-reports.md section 1).
    RecordTable players_before_reports{};
    RecordTable ships_before_reports{};  // the ships at that moment: the new ones are still in orbit
    // Per star the owner mark (+0x14) as the steps left it: written last in step 29 (or by an absorption), so before
    // the contacts of step 41. The original's map shows these behind the windows of the turn (#1780).
    std::vector<std::uint8_t> marks_before_reports{};
};

// Where the program and the tests step in: the player's decisions, what to show, stand-ins for a step. Empty hooks play
// the turn without a player.
struct TurnHooks {
    using StepFn = std::function<void(TurnState&)>;
    // Index = step number (1..51): replaces the built-in step completely.
    std::array<StepFn, kTurnStepCount + 1> replace{};
    // The 100 draws of the AI empire ratings that open the research pass (step 16); not ported there. The data pass
    // (step 5) runs its own ratings since #192 and does not call the hook.
    StepFn ai_ratings{};
    // Step 12: the ship strengths the needs pass reads (u16 per ship and empire, 8 per ship). Without a hook the table
    // the data pass computed (step 5, `TurnState::ai_strengths`) is used.
    std::function<std::vector<std::uint16_t>(TurnState&)> ai_ship_strengths{};
    // Step 31, after each empire's research check (empires highest first): the AI ship design rolls of an AI that
    // gained a technology would run here. `draws_so_far` = draws of the step up to now.
    std::function<void(TurnState&, int player)> after_player_research{};
    // Step 46, a council convened and the AIs have voted: the human's vote and answer (#481). `meeting` is a copy of
    // the council as it stands then, for the screens (council_view, council_outcome); the turn waits and goes on from
    // there. Without a hook a convened council is skipped (note).
    std::function<CouncilPlan(const CouncilState& meeting, const CouncilRules& rules)> council_vote{};
    // Step 25, the battles (docs/re/turn-sequence.md section 9). The tables of the step are those of `tables` (lent
    // for the step). The select-combat dialog of a human who may attack at a star: (side, colony) to attack, (-1, -1)
    // none; without a hook the human does not attack (the AI's and the monsters' attacks on the human still happen).
    std::function<std::pair<int, int>(TurnState&, EconomyState& tables, int star, int human)> battle_target{};
    // Step 25, a monster arrived at a colony of the human and asks for money: the star it shall go to instead (it must
    // be another one and the human needs the money), -1 = refused, it attacks. Without a hook it attacks.
    std::function<int(TurnState&, EconomyState& tables, int star, int human)> monster_demand{};
    // Step 25, the human is the defender of a battle that happens (single player): the popup that names the attacker,
    // before the fight (any kind). The arguments are the empires (8 and above: a non-player side), the colony slot
    // (-1: the star is meant) and the star. No effect on the simulation; without a hook nothing is shown.
    std::function<void(TurnState&, EconomyState& tables, int attacker, int defender, int colony, int star)>
        battle_attacked{};
    // Step 25, before that popup: a computer empire attacks as it had planned in secret, and its leader tells the human
    // `defender` why (diplomacy message `message`, a statement without consequences: the war was declared in step 14).
    // Returns how many wordings the player's texts have for it: the scene draws with them (draw_message_scene). 0, or
    // without a hook: nothing is shown and nothing drawn.
    std::function<int(TurnState&, EconomyState& tables, int attacker, int defender, int message)> battle_speech{};
    // Step 25, after such a battle: the ships the human `defender` had there were no warships and are lost.
    std::function<void(TurnState&, EconomyState& tables, int defender)> noncombat_lost{};
    // Step 25, after an auto-resolve battle with a human side: the box with the counts of both
    // sides. Called after the battle's effects (the tables are the result's), no effect on the simulation.
    std::function<void(TurnState&, EconomyState& tables, const CombatSummary&)> battle_summary{};
    // Step 25, a moment at which the original plays a film for a human (#260), called when the change it shows is made.
    // No effect on the simulation; without a hook nothing is shown.
    std::function<void(TurnState&, EconomyState& tables, const BattleFilm&)> battle_film{};
    // Step 25, after a bombing of a human's colony (by a monster or an empire's fleet): the results box, called at the
    // moment the original opens it (#278). `record` = the bombing record, `colony` and `attacker` as of then (the
    // colony is gone afterwards when record[0x42] is set). No effect on the simulation.
    std::function<void(TurnState&, EconomyState& tables, int colony, int attacker, const BombRecord& record)>
        colony_bombed{};
    // Step 25, for the script of a campaign (#159): every battle that happens, whoever fights it, on a screen or by the
    // rules alone, before anything of it, and after its effects with the number of its rounds (0 = it was over before
    // the first one). The tables are at home in the state for the call, which must not change them. Never out of a
    // forecast.
    std::function<void(const TurnState&, const BattleFight&)> battle_begins{};
    std::function<void(const TurnState&, const BattleFight&, int rounds)> battle_fought{};
    // Use the short calculation for this fight, before any tactical set-up. The game's rule stays as it is.
    std::function<bool(const BattleFight&)> force_strategic{};
    // A battle with a human side while Tactical Combat is on: returns the original's 16-bit result (> 0 the attacker
    // won). Without a hook the battle is played with AUTO for both sides (run_tactical_battle); where that reaches a
    // path that is not ported, the auto-resolve battle is fought instead and a note is made.
    std::function<int(TurnState&, EconomyState& tables, const BattleFight&)> tactical_battle{};
    // A human attacker beat a colony (the original's popups): -1 leave it, 1 destroy the planet, 2 bomb, 3 invade,
    // 4 mind control (ColonyChoice; stage 2 asks again after a bombing). Without a hook the colony is left alone.
    std::function<int(TurnState&, EconomyState& tables, const ColonyChoice&)> colony_choice{};
    // The popup that shows the bombing and asks again (ColonyAttackEnv::human_bombing). Without a hook all hits fall at
    // once and `colony_choice` asks with stage 2.
    std::function<int(TurnState&, EconomyState& tables, const ColonyChoice&, const ColonyBombing&)> colony_bombing{};
    // After an invasion with a human on one side: `won` = the colony changed hands (the original replays the fight on a
    // screen).
    // `replay` = the side blocks and the generator state before the fight (what the ground combat screen replays).
    std::function<void(TurnState&, EconomyState& tables, int colony, int attacker, bool won, const InvasionResult&)>
        invasion_shown{};
    // Step 25, after the human `attacker` has taken a colony by its troops or by mind control: the technologies he got
    // with it, in the order they were drawn, one to four (the original shows them in the laboratory, #1196). No effect
    // on the simulation, no draw.
    std::function<void(TurnState&, EconomyState& tables, int colony, int attacker, const std::vector<int>& techs)>
        techs_captured{};
    // Stands in for the bombardment of a beaten colony with Tactical Combat on (0x42781, sim::tactical_bombardment):
    // fills +2..+7 of the record (bomb and biological hits). Without a hook the routine runs.
    std::function<void(TurnState&, EconomyState& tables, const std::vector<int>& fleet, BombRecord& rec)>
        tactical_bombardment{};
    // Called by run_tactical_battle after the set-up (phase 0) and after the round loop (phase 1; tests compare them).
    // False stops the battle there (it is then fought by the auto-resolve, as a path that is not ported).
    std::function<bool(TurnState&, const TacticalSetup&, int phase)> tactical_probe{};
    // Tests only. The recorder of the battle cases (battle_search_ref.py) has stand-ins for four calls of step 25 that
    // leave the battles: the owner marks of the stars (0x8A4C4), the recalculation of an empire (0xE2D72) and the
    // elimination of an empire with its news (0xE45FF, 0x233AB). True leaves them out here too. The whole turns of
    // turn_steps_ref.py compare them (issue #172).
    bool battles_alone = false;
    // Plays the round loop of a battle run_tactical_battle has set up (a screen that shows the battle and lets the
    // human press AUTO; issue #187 part 5) in place of TacticalBattle::play: it leaves the end state in `setup.state`
    // and returns the winner check (> 0 the attacker won, < 0 the defender, 666 nobody left). Empty = the battle did
    // not end or reached a path that is not ported: the tables are left unchanged and the auto-resolve is fought.
    std::function<std::optional<int>(TurnState&, TacticalSetup& setup)> tactical_play{};
    // After a battle played on screen, with final losses and the campaign result (0 for a draw). `unseen`: so many of
    // the attacker's ships were gone before the first picture (the defender's mines): only their owner knows of them.
    // `fought` false: the mines took them and no battle followed, as when nobody was left (#2892).
    std::function<void(EconomyState&, const CombatState&, int star, int result, int unseen, bool fought)>
        tactical_report{};
    // A battle with a human side that could not be fought on the screen, or not to its end: the auto-resolve has fought
    // it, and no window tells its result.
    std::function<void(EconomyState&, const CombatSummary&)> fallback_report{};
    // Called before and after every step that runs (the parity test compares draws and resyncs the generator there).
    std::function<void(TurnState&, int step)> before_step{};
    std::function<void(TurnState&, const StepRun&)> after_step{};
};

// The state of the hyperspace flux event (event slot 9) for the rules that ask for it; every step of the turn and the
// movement commands set it.
void update_flux_state(TurnState& state);

// Runs what the original's technology gain routine does besides changing the player record (0xE4204): the effects that
// `Research::gain_app` listed (design lists, star marks, the empire's colonies and sums). `state.players` must hold the
// empire table; the generator is used by the design lists of an AI empire.
void apply_tech_gain_effects(TurnState& state, const TurnRules& rules, const std::vector<ResearchEffect>& effects);

// Runs the bodies behind the council's `star_handover` and `absorb` effects (docs/re/council.md sections 5 and 9b): the
// colonies of an absorbed empire and of a handed-over star pass to the new owner, its ships change owner (the officers
// go back to the pool), it gives its technologies and is eliminated. Other effects in the list are ignored. The turn
// runs this itself after the absorb pass and the council session; it is public for the tests.
void apply_council_bodies(TurnState& state, const TurnRules& rules, const std::vector<CouncilEffect>& effects);

struct LeaveGame;  // commands.hpp
// The order LeaveGame, checked already: `empire` is a person's and in the game. Its treaties, colonies, ships, leaders,
// spies and research stay with it when a computer player goes on. An empire that leaves the game ends like one without
// a colony (docs/re/council.md section 9b), nobody gets points for it, and the news of the next turn name it.
void person_leaves(TurnState& state, const TurnRules& rules, int empire, const LeaveGame& order);

// The two colony bodies of the council's hand-over and absorption alone (0xE481F: the colony passes to `owner` with
// the recalculations; 0xDCDAC: the colony is destroyed without a message), for the comparison with the original.
void apply_colony_hand_over(TurnState& state, const TurnRules& rules, int colony, int owner);
void apply_colony_destruction(TurnState& state, const TurnRules& rules, int colony);

// Runs one end-of-turn on `state`: the 51 steps in order, then the stardate counter + 1. Every draw is logged in
// state.draws; the generator's log pointer is reset on return. Steps whose condition is not met are listed with
// ran = false.
TurnReport run_turn(TurnState& state, const TurnRules& rules, const TurnHooks& hooks = {});

// The tactical battle with AUTO for both sides on the turn's tables, as step 25 fights it without
// TurnHooks::tactical_battle: set-up (viewer = state.current_player), TacticalBattle::play, end of combat with the
// campaign routines of the turn (ship and officer removal, relations, leader experience). Empty, with nothing changed,
// when the battle reaches a path that is not ported (`why` names it). Public for tests and for a screen that plays
// the battle itself and needs the set-up.
std::optional<int> run_tactical_battle(TurnState& state, const TurnRules& rules, const TurnHooks& hooks,
                                       const BattleFight& fight, std::string* why = nullptr);

}  // namespace openmoo2::sim
