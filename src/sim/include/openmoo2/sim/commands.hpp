// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Player orders as commands of the simulation (ADR 0005, docs/design/commands.md, issue #184): the UI, tests, replays
// and later AI controllers and network play never change the game state themselves; they send a Command, the sim
// validates it against the state and the rule tables and applies it, or refuses it with a reason and changes nothing.
// Pure and deterministic: no I/O, no clock, random draws only where the original draws, from the state's generator. The
// app logs every command and keeps its text form in the save sidecar's journal.
//
// Order types so far: the colony production orders of the 1.31 build screen and BUY (docs/re/build-queue.md), colony
// jobs (docs/re/colony-jobs.md), the research choice (docs/re/research.md 4.1) and ship move orders
// (docs/re/fleet-movement.md, docs/re/planets-list.md "Sending ships"), diplomacy, the colonise answer and the leader
// orders (leader_orders.hpp, docs/re/leaders-screen.md "Actions").
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/sim/audience_view.hpp"
#include "openmoo2/sim/building_rules.hpp"
#include "openmoo2/sim/design_spec.hpp"
#include "openmoo2/sim/fleet_orders.hpp"
#include "openmoo2/sim/galaxy.hpp"
#include "openmoo2/sim/leader_orders.hpp"
#include "openmoo2/sim/picks_again.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::sim {

inline constexpr int kQueueSlots = 7;  // colony +0x115, seven s16 codes

// Queue codes with a fixed meaning (docs/re/economy.md "Production"); 1..48 are building ids, <= -100 ships under
// construction (-100 - ship slot), -50..-99 the empire's design slots.
inline constexpr std::int16_t kQueueEmpty = -1;
inline constexpr std::int16_t kQueueTradeGoods = -2;
inline constexpr std::int16_t kQueueHousing = -3;
inline constexpr std::int16_t kQueueSpy = -7;
inline constexpr std::int16_t kQueueRepeat = -10;  // "repeat the item before me"
inline constexpr std::int16_t kQueueFreighters = -15;
inline constexpr std::int16_t kColonyBaseBuilding = 11;  // offered in the ship list, limited by the free planets

// One refit the build screen's REFIT popups chose (docs/re/build-screen.md "REFIT"): the ship (a record of the empire
// in orbit at the colony's star) takes the design of `design_slot` (0..4, the same hull class) and waits in the queue
// as the item `-(ship + 100)`; `officer_to_pool` = the player answered the question about the ship's leader with "send
// to the pool".
struct RefitOrder {
    std::uint16_t ship = 0;
    std::uint8_t design_slot = 0;
    bool officer_to_pool = false;
    // A design made for this ship alone on the design screen (#246): it goes through the empire's sixth design record,
    // `design_slot` is ignored then.
    std::optional<DesignSpec> design{};
    // The design the slot held when the player chose it; only when the slot has got another one since (#1258).
    // `design_slot` is ignored then, too.
    std::optional<DesignRecordBytes> kept{};
    friend bool operator==(const RefitOrder&, const RefitOrder&) = default;
};

// A new ship of the order whose design slot has got another design since the player put it into the list: the design it
// was chosen with (the original makes the ship at the click, #1258). `item` is its place in SetBuildQueue::items.
struct KeptDesign {
    std::uint8_t item = 0;
    DesignRecordBytes design{};
    friend bool operator==(const KeptDesign&, const KeptDesign&) = default;
};

// One click of the visit that took or freed a ship record, in the order of the clicks (Classic, #2128): 1.31 makes a
// new ship at the click, in the empire's lowest free record, and frees it when the item is taken out again; so which
// number a ship has, the number in its name and whether one is left all follow the clicks.
struct ShipClick {
    enum class Kind : std::uint8_t {
        made,       // the item `item` was put into the list
        out,        // the ship of the `number`-th `made` click (from 0) was taken out again
        refit_out,  // ship `number`, refitted on this visit, was taken out and is lost
        refit_lost  // the same ship fell out of the list behind a moved pair: 1.31 leaves it under refit in no list
    };
    Kind kind = Kind::made;
    std::int16_t item = 0;
    std::uint8_t place = kQueueSlots;  // `made`: where it stands in SetBuildQueue::items; kQueueSlots = nowhere
    std::uint16_t number = 0;
    std::optional<DesignRecordBytes> design{};  // `made`: as KeptDesign
    friend bool operator==(const ShipClick&, const ShipClick&) = default;
};

// The build screen's OK: the colony's whole queue (empty slots are closed up) and its automatic-build flag (+0x129).
// `refits` lists the ships the player ordered to be refitted on the screen. The original changes the ship record at the
// click, so a ship whose item is not in `items` (taken out again, or CANCEL) is refitted and then lost.
// `clicks`: with them (Classic) the new ships are made in the order of the clicks, and `items` holds their items as
// ever; without them (Remake, and every order of before #2128) in the order of the list. A `made` ship that is neither
// in the list nor taken out stays under construction in no list, as in 1.31 behind a moved pair (fix.ui.queue_moves).
struct SetBuildQueue {
    std::uint16_t colony = 0;
    std::array<std::int16_t, kQueueSlots> items{kQueueEmpty, kQueueEmpty, kQueueEmpty, kQueueEmpty,
                                                kQueueEmpty, kQueueEmpty, kQueueEmpty};
    bool autobuild = false;
    std::vector<RefitOrder> refits{};
    std::vector<KeptDesign> kept{};
    std::vector<ShipClick> clicks{};
    friend bool operator==(const SetBuildQueue&, const SetBuildQueue&) = default;
};

// BUY on the colony screen, the colonies list or the build screen: the treasury pays the rest of the first queue item.
struct BuyProduction {
    std::uint16_t colony = 0;
    friend bool operator==(const BuyProduction&, const BuyProduction&) = default;
};

// A click on a colonist icon of the colony screen followed by a click on a job row: the colonist `pop` and every
// colonist from it on that is identical (same job, kind, race and origin) are taken off their work, then they and every
// other unemployed colonist of the colony go to `job` (0 farmers, 1 workers, 2 scientists). The first one that may not
// take the job ends it: the order is refused when that is the first of all, else it counts for those before
// (CommandResult::rest names the reason) and the others work again as before.
struct MoveColonists {
    std::uint16_t colony = 0;
    std::uint8_t pop = 0;  // index in the colony's population list
    std::uint8_t job = 0;
    friend bool operator==(const MoveColonists&, const MoveColonists&) = default;
};

// Colonists picked up like MoveColonists does and put down in another colony of the empire (a click on its row of the
// colonies list, docs/re/colony-jobs.md "Sending colonists to another colony"): the first `count` of them leave. At the
// same star they are there at once, else they travel and use five freighters each. `job` is the job they take
// (checked in the colony they leave) or kKeepJob. The colonists picked up that do not go stay at their work.
// plan_send_colonists (colonist_transport.hpp) says beforehand what each one meets.
inline constexpr std::int8_t kKeepJob = -1;
struct SendColonists {
    std::uint16_t from = 0;
    std::uint8_t pop = 0;  // index in the colony's population list
    std::uint16_t to = 0;
    std::int8_t job = kKeepJob;
    std::uint8_t count = 1;
    friend bool operator==(const SendColonists&, const SendColonists&) = default;
};

// A line of the research box (or of the choice dialog at the start of a turn): the next research target of the empire.
// The points collected so far stay with the new target.
struct ChooseResearch {
    std::uint8_t field = 0;
    std::uint16_t app = 0;  // 0 = the placeholder line of a field whose applications are all given or hidden
    friend bool operator==(const ChooseResearch&, const ChooseResearch&) = default;
};

// Whether a ship obeys orders now: in orbit or with an order not yet carried out always; between two stars only with
// the best of the three communication technologies, or with one of the other two near an own base that has it (5 and 2
// parsecs); ships in any other state never (docs/re/fleet-panel.md "Fleets in transit").
[[nodiscard]] bool ship_takes_orders(const TurnState& state, int ship);

// A move order: the ships fly to `star` (a star number). With `colonise_planet` >= 0 the ship also gets the colonise
// order for that planet (the planets list's SEND buttons). The ships must be the empire's own, all at one place.
struct MoveShips {
    std::vector<std::uint16_t> ships{};  // ship slots
    std::uint8_t star = 0;
    std::int16_t colonise_planet = -1;
    friend bool operator==(const MoveShips&, const MoveShips&) = default;
};

// The answer to the question the original asks after a turn at a star where a colony ship or outpost ship waits with a
// colonise order (docs/re/colonise-question.md): YES founds the colony (colony ship) or the outpost (outpost ship) on
// the ordered planet and frees the ship; NO clears the ship's colonise order and leaves it in orbit. `ship` must be the
// one of `next_colonise_question`.
struct ColoniseShip {
    std::uint16_t ship = 0;
    bool accept = false;
    friend bool operator==(const ColoniseShip&, const ColoniseShip&) = default;
};

// The answer to the planet choice of a star (`next_colonise_question` without a planet: a finished colony base, or a
// ship without an order for a free planet): the chosen planet, or -1 for a closed box, which leaves a ship in orbit and
// gives every finished base of the empire at the star back for half of its cost.
struct SettleStar {
    std::uint8_t star = 0;
    std::int16_t planet = -1;
    friend bool operator==(const SettleStar&, const SettleStar&) = default;
};

// The colonise and outpost buttons of the fleet panel (docs/re/fleet-panel.md): a colony or outpost ship in orbit of a
// star the empire may settle founds on `planet` at once, without an order and between turns.
struct FoundByShip {
    std::uint16_t ship = 0;
    std::int16_t planet = -1;
    friend bool operator==(const FoundByShip&, const FoundByShip&) = default;
};

// The star name prompt that follows the landing scene of a colony ship (docs/re/colonise-question.md "The star name
// prompt"): the empire names the star of a colony when that colony is the only colonised body there (the original asks
// only then). Leading and trailing spaces are dropped; an empty name is refused (the original keeps the old name).
inline constexpr std::size_t kStarNameMax = 14;  // characters; the star record's name field holds 15 bytes with the NUL
struct NameStar {
    std::uint8_t star = 0;
    std::string name{};
    friend bool operator==(const NameStar&, const NameStar&) = default;
};

// A window the original shows after a turn was read (docs/re/turn-reports.md section 1, `sim/turn_windows.hpp`); the
// original changes the game when it closes. `breakthrough`: the research flag goes; `arrival`: the mark of the star
// `number` goes; `message`: what the empire `number` said is done (a war, the end of the treaties, a gift) and
// forgotten; `leader`: the mark of the leader `number`, who reached a new level, goes; `spies`: the record `number` of
// the spies' reports counts as shown; `all`: nothing is left to show, the reports of this turn are through; `no_room`:
// the settlers at the star `number` find no free colony record (CommandRefusal::no_free_colony): they wait, and the
// star does not ask again in this turn (Remake only, #1382). `wordings` (message only): how many wordings the player's
// data has for the message. The scene draws its tune and the wording from the game's generator (`draw_message_scene`),
// so the number belongs to the order: a replay and the other computers of a network game draw the same whatever
// language they use. 0 = nothing is drawn.
struct ReadReport {
    enum class Kind : std::uint8_t { all, breakthrough, arrival, message, leader, spies, no_room };
    Kind kind = Kind::all;
    std::uint8_t number = 0;
    std::uint8_t wordings = 0;
    friend bool operator==(const ReadReport&, const ReadReport&) = default;
};

// The answer to an empire that came by itself after a turn and asked something (`is_proposal_message`,
// docs/re/diplomacy-actions.md "Requests of other empires", #270). `take`: the technology the player chooses when the
// empire wants to exchange (message 0x65). The empire's reply is in the result.
struct AnswerEmpire {
    std::uint8_t empire = 0;
    bool accept = false;
    std::uint16_t take = 0;
    friend bool operator==(const AnswerEmpire&, const AnswerEmpire&) = default;
};

// ---- diplomacy (docs/re/diplomacy-actions.md, issue #190): the audience scene's proposals and the diplomacy screen's
// buttons. `other` is the empire the player talks to (an AI that the player has met). They draw random numbers from the
// state's generator, as the original's answers do; the answer is a function of the state, so the same command on the
// same state always has the same result (the UI previews on a copy and then sends the command).

// A treaty proposal in the audience: kind 1 non-aggression pact, 2 alliance, 3 peace, 7 trade treaty, 8 research
// treaty. When the empire answers with a counter-offer (CommandResult::offer_kind), `accept_counter` says whether the
// player takes it; without a counter-offer it has no meaning. A human who is proposed to may ask for a better offer
// (docs/re/hotseat.md "Talks of two humans"): then the proposer says what he adds, `pay_kind` 1 money (`pay_value` BC),
// 2 a system (the star), 4 a technology (the application number); 0 nothing.
struct ProposeTreaty {
    std::uint8_t other = 0;
    std::uint8_t kind = 0;
    bool accept_counter = false;
    std::uint8_t pay_kind = 0;
    std::uint16_t pay_value = 0;
    friend bool operator==(const ProposeTreaty&, const ProposeTreaty&) = default;
};

// Ending something in the audience: 1 the pact, 2 the alliance, 7 the trade treaty, 8 the research treaty, 9 the
// tribute the player pays. The other empire may answer with war or by ending the pact itself.
struct BreakTreaty {
    std::uint8_t other = 0;
    std::uint8_t which = 0;
    friend bool operator==(const BreakTreaty&, const BreakTreaty&) = default;
};

// Declaring war: `at_once` is the audience's entry (the war starts now), otherwise the screen's DECLARE WAR mode (the
// war starts when the turn ends).
struct DeclareWar {
    std::uint8_t other = 0;
    bool at_once = false;
    friend bool operator==(const DeclareWar&, const DeclareWar&) = default;
};

// The audience's "surrender": the player's empire serves `other`.
struct Surrender {
    std::uint8_t other = 0;
    friend bool operator==(const Surrender&, const Surrender&) = default;
};

// The screen's IGNORE mode: flips the bit of `other` in the player's ignore mask (its proposals are not shown).
struct ToggleIgnore {
    std::uint8_t other = 0;
    friend bool operator==(const ToggleIgnore&, const ToggleIgnore&) = default;
};

// The three spy buttons of an empire's panel: 0 espionage, 1 sabotage, 2 hide. The spy count stays.
struct SetSpyMode {
    std::uint8_t other = 0;
    std::uint8_t mode = 0;
    friend bool operator==(const SetSpyMode&, const SetSpyMode&) = default;
};

// Spies carried from one row of the races screen to another (docs/re/diplomacy-screen.md "Spies on the way"): `from`
// and `to` are empires, the player's own number stands for those at home. The task of both rows stays.
struct SendSpies {
    std::uint8_t from = 0;
    std::uint8_t to = 0;
    std::uint8_t count = 0;
    friend bool operator==(const SendSpies&, const SendSpies&) = default;
};
inline constexpr int kMostSpies = 63;  // of an empire at one place, also at home

// The audience's "demand" (docs/re/diplomacy-actions.md): `kind` 0 the empire declares war on empire `target`, 1 makes
// peace with it, 2 breaks its alliance with it, 3 / 4 pays a tribute of 5% / 10%, 5 stops spying, 6 gives the
// technology `target`, 7 gives the star `target`, 8 removes its fleets from the player's systems. `target` only has a
// meaning for the kinds 0, 1, 2, 6 and 7. The answer is in `answer` and `reply`; a demand costs relations even when it
// is accepted.
struct Demand {
    std::uint8_t other = 0;
    std::uint8_t kind = 0;
    std::uint16_t target = 0;
    friend bool operator==(const Demand&, const Demand&) = default;
};

// The audience's "offer gift": `kind` 0 a tribute of 5%, 1 of 10%, 2 the technology `amount`, 3 the star `amount`, 4
// the money `amount` (BC). The empire thanks (reply message); attitude and the value it drifts to grow.
struct OfferGift {
    std::uint8_t other = 0;
    std::uint8_t kind = 0;
    std::uint16_t amount = 0;
    friend bool operator==(const OfferGift&, const OfferGift&) = default;
};

// The audience's "exchange technology": the player gives its technology `give` and takes the empire's technology
// `take` (both from the lists the original offers).
struct ExchangeTech {
    std::uint8_t other = 0;
    std::uint16_t give = 0;
    std::uint16_t take = 0;
    friend bool operator==(const ExchangeTech&, const ExchangeTech&) = default;
};

// The scene of a talk opens (`opens`) or, with another human at the same computer, changes sides: no order of the
// player, but the scene draws from the game's generator (docs/re/hotseat.md "Talks of two humans", #411;
// docs/re/diplomacy-audience.md "Draws of an audience", #458).
struct TalkScene {
    std::uint8_t other = 0;
    bool opens = false;
    friend bool operator==(const TalkScene&, const TalkScene&) = default;
};

// The build screen opens in a game with simple battles: no order of the player, but the original makes the design of
// the largest ship class afresh then (0xB4041), with the routine of tactical battles and its random numbers, and puts
// it into the sixth design slot, from which item -16 is built (#1031). With fix.design.largest_class_simple or in a
// Remake game begun before, only a support ship in that slot gives way to the simple design
// (TurnState::largest_design).
// The numbers start from the number of the colony shown before; the game's own generator stays as it was (#1972).
struct OpenBuildScreen {
    std::uint16_t seed_colony = 0;
    friend bool operator==(const OpenBuildScreen&, const OpenBuildScreen&) = default;
};

// The colonies list was opened since the last turn: no order of the player and nothing in the save changes, but in the
// original the list leaves bytes on the stack which the computer empires' defence reads in the next turn (#2049,
// docs/re/ai-fleet-planner.md section 5). Only Classic gives it, once a turn; the journal keeps it.
struct SeeColoniesList {
    friend bool operator==(const SeeColoniesList&, const SeeColoniesList&) = default;
};

// ---- the right panel of the galaxy map (docs/re/galaxy-map.md "The boxes behind the panel values", issue #243)

// The tax rate of the empire in percent of the industry: 0 to 50 in steps of 10.
inline constexpr int kTaxRateMax = 50;
inline constexpr int kTaxRateStep = 10;
struct SetTaxRate {
    std::uint8_t percent = 0;
    friend bool operator==(const SetTaxRate&, const SetTaxRate&) = default;
};

// Freighters taken out of service for good (nothing is paid back): 1 to freighters_to_scrap().
struct ScrapFreighters {
    std::uint16_t count = 0;
    friend bool operator==(const ScrapFreighters&, const ScrapFreighters&) = default;
};

// A building or satellite is sold for half its price (docs/re/colony-screen.md "Orders on the screen"): one per colony
// and turn. building_refund (colony_orders.hpp) tells the price beforehand.
inline constexpr std::uint8_t kCapitalBuilding = 9;  // never for sale
struct SellBuilding {
    std::uint16_t colony = 0;
    std::uint8_t building = 0;  // building id 1..48
    friend bool operator==(const SellBuilding&, const SellBuilding&) = default;
};

// BUILD of the ship design screen (docs/re/ship-design-screen.md "Editing", #246): the design goes into the empire's
// slot 0..4. Everything in it must be something the screen would have offered (sim/design_editor.hpp `check_design`).
struct StoreDesign {
    std::uint8_t slot = 0;
    DesignSpec design{};
    // Made by the program for a free slot (#700, text form "design-fill"): the slot stays free for the next filling.
    bool filled = false;
    friend bool operator==(const StoreDesign&, const StoreDesign&) = default;
};

// What happens to the conquered people of a colony (docs/re/colony-screen.md "Conquered people"): they are killed, one
// per turn, or become citizens over the turns. Asked once per conquest; killing can be ended later, never started
// again.
struct TreatConquered {
    std::uint16_t colony = 0;
    bool annihilate = false;
    friend bool operator==(const TreatConquered&, const TreatConquered&) = default;
};

// The person of this empire leaves a game of several computers (Remake, S206). Only the computer that decides gives
// this order (person_leaves in turn.hpp): a computer player goes on with the empire, by the character given here, or
// the empire leaves the game as one without a colony does.
struct LeaveGame {
    bool to_computer = false;
    // As ai_init (new_game.hpp) draws them; 0 when the empire leaves the game.
    std::uint8_t personality = 0, objective = 0, class_mix = 0, theme = 0;
    friend bool operator==(const LeaveGame&, const LeaveGame&) = default;
};
inline constexpr int kMostPersonality = 5, kMostObjective = 5, kMostClassMix = 3, kMostTheme = 6;

// The answer to a question of a mod (Remake, #2845, TurnState::mod_questions): it changes nothing of the game, its
// script hears of it at the end of this turn. `turn`: of the question, so that an answer that comes late never counts
// for a later one.
struct AnswerMod {
    std::uint8_t script = 0;  // its place among the scripts of the game
    std::uint8_t answer = 0;  // from 0
    std::uint32_t turn = 0;
    friend bool operator==(const AnswerMod&, const AnswerMod&) = default;
};

// One order of one player.
struct Command {
    PlayerId player = 0;  // the empire that gives the order
    std::variant<SetBuildQueue, BuyProduction, MoveColonists, ChooseResearch, MoveShips, ProposeTreaty, BreakTreaty,
                 DeclareWar, Surrender, ToggleIgnore, SetSpyMode, Demand, OfferGift, ExchangeTech, ColoniseShip,
                 SettleStar, FoundByShip, NameStar, SetTaxRate, ScrapFreighters, LeaderOrders, AnswerLeaderOffer,
                 SendColonists, SellBuilding, StoreDesign, ReadReport, ScrapShips, RelocateShips, EngageStar,
                 UnloadTransports, PortalAttack, TreatConquered, ChoosePicksAgain, RenameShip, AnswerEmpire, TalkScene,
                 SendSpies, OpenBuildScreen, SeeColoniesList, LeaveGame, AnswerMod>
        order{};
    // An order of the audience with another human at the same computer (game mode 1, docs/re/hotseat.md): what he
    // answered. Gifts, wars, ends of treaties and surrenders need no agreement, but he has to have been shown them.
    // Text form: `agreed ` or `declined ` before the order.
    std::optional<bool> consent{};
    friend bool operator==(const Command&, const Command&) = default;
};

// Why a command was refused; stable identifiers (to_string) for logs and tests.
enum class CommandRefusal : std::uint8_t {
    none,
    unknown_player,      // no such empire, or it is out of the game
    unknown_colony,      // no colony in that slot
    not_owner,           // the colony belongs to another empire
    outpost,             // outposts have no production
    bad_item,            // a code that is never a queue item
    item_not_available,  // the colony cannot build it now (technology, planet, buildings)
    duplicate_item,      // a building, housing or trade goods twice, or building 11 more often than free planets
    ship_not_queued,     // a ship code that is not under construction in this colony's queue
    misplaced_repeat,    // a repeat marker first, after another marker or after housing / trade goods
    bought_item_locked,  // the first item was bought this turn and must stay first
    unsupported,         // the original allows it, the remake does not model it yet (named in the message)
    already_bought,      // BUY twice in one turn
    blockaded,           // BUY at a star an enemy blockades
    not_buyable,         // nothing to buy: housing, trade goods, empty, or already paid in full
    cannot_afford,       // the treasury is short (CommandResult::bc = the missing BC)
    bad_pop,             // no colonist with that index in the colony
    pop_locked,          // the colonist cannot be taken off its work (a special kind) or may not take that job
    no_food_here,        // the planet grows no food: nobody can farm it
    job_full,            // 42 colonists do this work already, or there is a farmer for every field
    already_sold,        // a building of the colony was sold this turn
    cannot_settle,       // a colonist cannot go to the other colony (the message names the reason)
    bad_field,           // not a research field, or one the box does not list
    bad_app,             // the application is not one the field offers now
    no_ships,            // an empty ship list
    bad_ship,            // no such ship, not the empire's, not a ship that can be ordered, or the group is split
    bad_star,            // no such star
    trip_refused,        // the trip planner says no (range, drive, black hole lane, hyperspace flux)
    bad_planet,          // the colonise order names a planet that is not a target (not at the star, not free)
    no_free_ship,        // the ship table has no free record left for a new ship item
    bad_refit,           // a refit the popups would not have allowed (technology, ship, design slot, yard rule)
    no_contact,          // diplomacy: the player has not met that empire
    will_not_talk,       // diplomacy: the empire refuses an audience (relations at the bottom, or total war)
    not_possible,        // diplomacy: the original's menu would show the entry dim (nothing to change, a war runs ...);
                         // an answer to a mod that has not asked
    bad_proposal,        // diplomacy: a proposal or break number the audience does not have
    not_allowed,         // the star may not be named by this empire now (not its only colony there)
    bad_leader,          // no such leader in the empire's service or waiting for its answer
    bad_name,            // an empty name, one longer than kStarNameMax or with a character the fonts cannot print
    bad_tax_rate,        // not 0 to 50 in steps of 10
    bad_freighters,      // no freighters to scrap, or more than the empire can spare
    bad_design,          // a ship design the design screen would not have allowed (named in the message)
    bad_picks,           // race picks the screen of technology #62 does not offer
    bad_spies,           // no spies named, more than there are, more than fit at the other place, or no way to go
    no_free_colony,      // the colony table of the game has no free record left for this empire (#1382)
};
[[nodiscard]] std::string_view to_string(CommandRefusal refusal) noexcept;

// The answer to an order: refusal and message, with the money or production it moved.
struct CommandResult {
    CommandRefusal refusal = CommandRefusal::none;
    std::string message{};  // one sentence with the values involved (own words, never game texts)
    std::int32_t bc = 0;    // BUY: BC paid, or BC missing when refused for cannot_afford; a sale: BC received
    CommandRefusal rest = CommandRefusal::none;  // MoveColonists: why some of them did not take the job
    std::int32_t production = 0;                 // BUY: production points bought
    // Diplomacy: `answer` 1 when the other empire accepted (a treaty proposal), else 0; `reply` the number of its reply
    // message (an index into the player's own diplomacy texts, 0 = no new message); a counter-offer shows in
    // `offer_kind` (1 BC the player pays, 2 a system, 3 a tribute, 4 a technology) with the values it carries. Without
    // an offer `offer_star` is the star that a refusal names (0x92, 0x97), -1 when there is none.
    std::int32_t answer = 0;
    std::int32_t reply = 0;
    std::int32_t offer_kind = 0;
    std::int32_t offer_bc = 0;
    std::int32_t offer_tech = 0;
    std::int32_t offer_star = 0;
    std::int32_t offer_tribute = 0;
    // Scrapping: the applications drawn, with the foreign-built ship each came from. 0 = an empty part of the ship:
    // nothing was learned; the same one can come twice (docs/re/original-bugs.md V190).
    struct Learned {
        std::uint16_t ship = 0;
        int app = 0;
        friend bool operator==(const Learned&, const Learned&) = default;
    };
    std::vector<Learned> technologies{};
    std::int32_t offer_heading = 0;  // which of the two wordings the question of the counter-offer has (0 or 1)
    // The generator right before the draw that picks the wording of the reply (and of the counter-offer's message): the
    // number of wordings is in the player's own data, so the scene makes the pick (`rnd(wordings)`).
    std::uint32_t reply_wording = 0;
    std::uint32_t offer_wording = 0;
    std::optional<std::uint32_t> farewell_wording{};  // the same for the message that ends the talks, when one follows
    // The audience's exchange lines (technology the player gets, technology the empire wants), set only by the commands
    // after which the original builds the list again; every other command leaves the list as the audience has it.
    std::optional<std::vector<std::pair<std::uint16_t, std::uint16_t>>> exchange_lines{};
    // The technologies a demand has just brought (one can bring a second): their lines leave the list of the exchange.
    // Only with fix.diplomacy.exchange_demanded_tech; the original keeps the lines (#1227).
    std::vector<std::uint16_t> exchange_lines_gone{};
    bool treaty_kept = false;  // AnswerEmpire: the wish was void, because a campaign keeps the treaty as it is
    [[nodiscard]] bool ok() const noexcept { return refusal == CommandRefusal::none; }
};

// What the audience's demand and gift menus offer the player now (the entries' flags and the picker lists, in the
// original's order). Changes nothing (it works on a copy of the generator). `orders_hidden`: what another human has
// ordered in this turn does not show in them (ViewOptions::orders_of_others_hidden).
[[nodiscard]] AudienceOffers audience_offers(TurnState& state, const TurnRules& rules, PlayerId player, int other,
                                             bool orders_hidden = false);

// The stars empire `giver` may hand over to empire `taker` (the original's test 0xE4A09 on every star the giver has a
// colony at): the demand "give me a system" (giver = the empire, taker = the player) and the gift of a system. Changes
// nothing.
[[nodiscard]] std::vector<int> systems_to_hand_over(TurnState& state, const TurnRules& rules, int giver, int taker);

// Whether OpenBuildScreen does anything for this empire now (#1031, #1813): with simple battles the original makes the
// design of the largest class; where the simple design holds, only a support ship in the sixth slot is repaired.
[[nodiscard]] bool build_screen_makes_design(const TurnState& state, const TurnRules& rules, PlayerId player);

// Validates `command` against `state` and, when it is valid, applies it (then recalculates the colony and its empire's
// sums as the original's screens do). A refused command leaves `state` unchanged. Only the audience's commands draw
// random numbers (the answers and the wording of the replies).
[[nodiscard]] CommandResult apply_command(TurnState& state, const TurnRules& rules, const Command& command);

// What the original asks the player after a turn at one star (docs/re/colonise-question.md): found the colony (or the
// outpost) on the ordered planet, or choose a planet of the star for the finished colony base or the waiting ship.
inline constexpr std::uint16_t kNoColoniseShip = 0xFFFF;
inline constexpr std::uint16_t kNoColonisePlanet = 0xFFFF;
struct ColoniseQuestion {
    std::uint16_t ship = kNoColoniseShip;      // the ship that asks; none: a finished colony base asks
    std::uint16_t planet = kNoColonisePlanet;  // the ordered planet (answer: ColoniseShip); none: choose (SettleStar)
    std::uint8_t star = 0;
    bool outpost = false;  // outpost ship (kind 4) instead of colony ship (kind 1) or base
    friend bool operator==(const ColoniseQuestion&, const ColoniseQuestion&) = default;
};
// The question the empire has to answer now (one star at a time, highest star number first); nullopt when there is
// none. Changes nothing.
// `settlers_together`: the game's fix.fleets.settlers_together (TurnSmallRules).
[[nodiscard]] std::optional<ColoniseQuestion> next_colonise_question(const TurnState& state, PlayerId player,
                                                                     bool settlers_together = false);
// Whether a colony ship of a person waits where it may really found a colony now: the empire holds the star, a planet
// there takes a colony and a record is free. An earlier NO does not count: the fleet's button still settles (#2004).
[[nodiscard]] bool colony_ship_has_place(const TurnState& state, const TurnRules& rules, PlayerId player);
// Whether a finished settlement base of the empire at the star has another one behind it, first in the list of its
// colony: with opt.colony.repeat_settlement_base that list stands still until the finished one has settled (#2474).
[[nodiscard]] bool base_holds_list(const TurnState& state, PlayerId player, int star);

// The figures of the question that follows the choice of a planet for a colony (0xE5430): what a colonist of the empire
// makes there without buildings, the penalties and the largest population.
struct ColonyOutlook {
    std::int32_t food_half = 0;  // per farmer, in half units
    std::int32_t industry = 0;   // per worker
    std::int32_t research = 0;   // per scientist
    std::int32_t maintenance_percent = 0;
    std::int32_t worker_percent = 0;  // gravity: 0, -25 or -50
    std::int32_t max_population = 0;
    friend bool operator==(const ColonyOutlook&, const ColonyOutlook&) = default;
};
// `real_upkeep` (fix.ui.planet_numbers): the extra upkeep of a bad climate for a tolerant race too, which pays it.
[[nodiscard]] ColonyOutlook colony_outlook(const EconomyState& state, const EconomyRules& rules, int planet, int player,
                                           bool real_upkeep = false);

// The most freighters the empire can scrap now: all but the five of every colonist on its way (0xFF477).
[[nodiscard]] int freighters_to_scrap(const TurnState& state, PlayerId player);
[[nodiscard]] int freighters_to_scrap(const RecordTable& players, PlayerId player);  // of an empire that plays

// Does the audience of `player` with `other` build the lists of the exchange of technologies when it opens (one draw)?
// Only a computer player who talks and offers the full menu does (#458).
[[nodiscard]] bool audience_builds_lists(const TurnState& state, PlayerId player, int other);
// Whether an empire talks to the player at all (0x16C4E): not with a relation at the bottom, and nobody does after a
// ruling of the council, neither one for the player nor one that he has refused.
[[nodiscard]] bool empire_talks(const TurnState& state, PlayerId player, int other);

// True for the orders of the diplomacy screen and the audience (they draw from the generator and may change designs).
[[nodiscard]] bool is_diplomacy_order(const Command& command);

// What the trip planner says about sending ships to a star (the fleet panel's hover readout, docs/re/fleet-panel.md
// "Status line"): the original's 14-byte planner result without the order. Changes nothing.
struct MovePlan {
    bool ok = false;
    std::uint8_t eta = 0;        // turns (meaningful when ok)
    bool blocked = false;        // a black hole lies in the lane
    bool no_drive = false;       // the empire has no drive
    bool out_of_range = false;   // the star is outside the supply range
    std::uint8_t range_gap = 0;  // parsecs beyond the range (0 with out_of_range: a black hole blocks the range)
    bool refused = false;        // the hyperspace flux forbids the move
    friend bool operator==(const MovePlan&, const MovePlan&) = default;
};
// Plans a move of `ships` (slots, the empire's own, all at one place) to `star` without ordering it. nullopt when the
// ships or the star do not exist or the planner does not end. The nebula pictures must be in `state.movement_shell`.
[[nodiscard]] std::optional<MovePlan> plan_move(TurnState& state, const TurnRules& rules, PlayerId player,
                                                const std::vector<std::uint16_t>& ships, std::uint8_t star);
// The same for every star of the galaxy at once: the tables are made ready one time, not for each star (#1957). Empty
// when the ships do not exist or take no orders.
[[nodiscard]] std::vector<std::optional<MovePlan>> plan_moves(TurnState& state, const TurnRules& rules, PlayerId player,
                                                              const std::vector<std::uint16_t>& ships);

// The text form of a command, one line, for logs, the sidecar journal and --order:
//   build-queue <player> <colony> <autobuild 0|1> <code> x7     buy <player> <colony>
//     behind it, four words each: refit ..., ship-kept ..., and in Classic the clicks: ship-new <code> <place 0..7>
//     <design or ->, ship-out <which ship-new> 0 0, refit-out <ship> 0 0, refit-lost <ship> 0 0
//     (docs/design/commands.md)
//   jobs <player> <colony> <pop> <job 0..2>     research <player> <field> <app>
//   send <player> <colony> <pop> <target colony> <job -1..2> <count>
//   sell <player> <colony> <building 1..48>
//   move <player> <star> <colonise planet or -1> <ship> [<ship> ...]
//   colonise <player> <ship> <0|1>     settle <player> <star> <planet or -1>     found <player> <ship> <planet>
//   name-star <player> <star> <name>     name-star-signs <player> <star> <name with %XX> (a letter above ASCII)
//   tax <player> <percent>                      scrap-freighters <player> <count>
//   leaders <player> {hire <leader> | pool <leader> | dismiss <leader> | assign <leader> <ship or star>} ...
//   leader-offer <player> <answer 0|1>
//   read <player> <0 all, 1 breakthrough, 2 arrival, 3 message> <number>
//   scrap <player> <ship> [<ship> ...]     relocate <player> <from star or -1 = all> <to star or -1 = none>
//   engage <player> <star>     unload <player> <colony> <ship> [...]     portal-attack <player> <ship> [...]
//   race-picks <player> <31 pick values>
//   design <player> <slot 0..4> <design>     design-fill <player> <slot 0..4> <design> (the program's own, #700)
//   spy-mode <player> <empire> <0 espionage, 1 sabotage, 2 hide>
//   build-screen <player> <colony shown before>     (the screen opens in simple battles, #1031)
//   colonies-list <player>                          (the list was opened, #2049)
//   leave-game <player> [<personality> <objective> <class mix> <theme>]     (with them a computer player goes on)
//   spies <player> <from empire> <to empire> <count>          (the player's own number = at home)
//   mod-answer <player> <script> <turn of the question> <answer>     (both counted from 0, #2845)
[[nodiscard]] std::string to_text(const Command& command);
// The longest text of an order: more than any order needs, and as much as a line of a save's list of orders holds.
inline constexpr std::size_t kMostOrderText = 16384;  // a move of 2000 ships has up to 10,000 (#1382)
// Reads the text form; the error names the word and the value that do not fit. What is read has a text of its own that
// is no longer than kMostOrderText either: to_text of it reads back as the same order.
[[nodiscard]] Expected<Command, std::string> parse_command(std::string_view text);

}  // namespace openmoo2::sim
