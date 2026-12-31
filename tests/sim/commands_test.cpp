// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Player commands (docs/design/commands.md): the colony production orders on a small hand-made state, their
// refusals, the text form. The parity with the original is the data-gated commands_parity_test.cpp.
#include "openmoo2/sim/commands.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <string>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/build_screen_view.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/command_summary.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/fleet_details.hpp"
#include "openmoo2/sim/log_words.hpp"
#include "openmoo2/sim/rule_fixes.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/ship_design.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

// The classic turn rules from data/rules.
TurnRules classic_rules() {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    auto rules = TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    return *rules;
}

constexpr int kColonyBaseRefund = 100;  // half the cost of building 11
constexpr int kColony = 0;
constexpr int kPlayer = 0;

// One human empire with one colony of four working pops on a planet of star 0; a second, free planet at the star.
TurnState small_state() {
    TurnState s;
    for (int c = 0; c < kColonySlotCount; ++c) {
        s.colonies.w8(c, 0, 0xFF);
    }
    for (int st = 0; st < kStarSlotCount; ++st) {
        for (int k = 0; k < 8; ++k) {
            s.stars.w8(st, 0x42 + k, 0xFF);
        }
        for (int k = 0; k < 5; ++k) {
            s.stars.w16(st, 0x4A + 2 * k, 0xFFFF);
        }
    }
    for (int l = 0; l < kLeaderSlotCount; ++l) {
        s.leaders.w8(l, 0x3A, 0xFF);
    }
    for (int sh = 0; sh < kShipSlotCount; ++sh) {
        s.ships.w8(sh, 0x63, 0xFF);
        s.ships.w8(sh, 0x64, 5);
        s.ships.w16(sh, 0x74, 0xFFFF);
    }
    s.num_players = 2;
    s.num_colonies = 1;
    s.num_ships = 4;
    s.num_stars = 1;
    s.players.w8(kPlayer, 0x28, 100);  // human
    s.players.w8(1, 0x28, 1);
    s.players.w32(kPlayer, 0x32, 1000);  // treasury
    s.stars.w16(0, 0x4A, 0);
    s.stars.w16(0, 0x4C, 1);
    s.planets.w16(0, 0, kColony);
    s.planets.w8(0, 2, 0);
    s.planets.w8(0, 4, 3);
    s.planets.w8(0, 5, 2);
    s.planets.w8(0, 6, 1);
    s.planets.w16(1, 0, 0xFFFF);
    s.planets.w8(1, 2, 0);
    s.planets.w8(1, 4, 3);
    s.colonies.w8(kColony, 0, kPlayer);
    s.colonies.w16(kColony, 2, 0);
    s.colonies.w8(kColony, 0x0A, 4);
    for (int k = 0; k < 4; ++k) {
        s.colonies.w32(kColony, 0x0C + 4 * k, 0x200 | (1U << 7));  // race 0, working, job 1 (worker)
    }
    s.colonies.w8(kColony, 0xE2, 5);
    s.colonies.w16(kColony, 0xE9, 6);  // industry
    for (int k = 0; k < kQueueSlots; ++k) {
        s.colonies.w16(kColony, 0x115 + 2 * k, 0xFFFF);
    }
    s.colonies.w16(kColony, 0x115, static_cast<std::uint16_t>(kQueueSpy));
    return s;
}

// A command that buys the colony's current production.
Command buy(int colony = kColony) {
    return {.player = kPlayer, .order = BuyProduction{.colony = static_cast<std::uint16_t>(colony)}};
}

// A command that sets the colony's build queue.
Command queue(std::array<std::int16_t, kQueueSlots> items, bool autobuild = false) {
    return {.player = kPlayer, .order = SetBuildQueue{.colony = kColony, .items = items, .autobuild = autobuild}};
}

// The build queue as it stands in the colony record.
std::array<std::int16_t, kQueueSlots> queue_of(const TurnState& s) {
    std::array<std::int16_t, kQueueSlots> q{};
    for (int k = 0; k < kQueueSlots; ++k) {
        q[static_cast<std::size_t>(k)] = static_cast<std::int16_t>(s.colonies.i16(kColony, 0x115 + 2 * k));
    }
    return q;
}

// True when the game's record tables are byte for byte the same.
bool same_tables(const TurnState& a, const TurnState& b) {
    return a.colonies.bytes() == b.colonies.bytes() && a.players.bytes() == b.players.bytes() &&
           a.ships.bytes() == b.ships.bytes() && a.planets.bytes() == b.planets.bytes() &&
           a.stars.bytes() == b.stars.bytes() && a.rng.seed() == b.rng.seed();
}

}  // namespace

TEST_CASE("commands: the text form round-trips and names what does not fit", "[commands]") {
    const Command q = queue({kQueueSpy, kQueueFreighters, -1, -1, -1, -1, -1}, true);
    CHECK(to_text(q) == "build-queue 0 0 1 -7 -15 -1 -1 -1 -1 -1");
    CHECK(to_text(buy(12)) == "buy 0 12");
    for (const Command& c : {q, buy(12)}) {
        const auto back = parse_command(to_text(c));
        REQUIRE(back.has_value());
        CHECK(*back == c);
    }
    CHECK(parse_command("  buy   3   7 ").has_value());
    CHECK(parse_command("").error() == "empty command");
    CHECK(parse_command("swap 0 1").error().find("unknown command \"swap\"") != std::string::npos);
    CHECK(parse_command("buy 0").error().find("needs 2 words") != std::string::npos);
    CHECK(parse_command("buy 13 1").error().find("player \"13\"") != std::string::npos);
    CHECK(parse_command("buy 0 1275").error().find("colony \"1275\"") != std::string::npos);
    CHECK(parse_command("build-queue 0 1 2 -1 -1 -1 -1 -1 -1 -1").error().find("automatic build flag") !=
          std::string::npos);
    CHECK(parse_command("build-queue 0 1 0 -1 -1 -1 x -1 -1 -1").error().find("queue slot 3") != std::string::npos);
}

TEST_CASE("commands: an order has one answer and a largest size (#942)", "[commands][limits]") {
    REQUIRE(parse_command("agreed propose 0 1 7 0").has_value());
    CHECK(parse_command("declined propose 0 1 7 0")->consent == false);
    CHECK(parse_command("agreed").error() == "empty command");
    // A value without a kind of offer would be lost in the order's own text (found by fuzz_order).
    CHECK(parse_command("propose 0 1 7 0 4 100").has_value());
    CHECK_FALSE(parse_command("propose 0 1 7 0 0 100").has_value());
    for (const char* two : {"agreed agreed propose 0 1 7 0", "agreed declined propose 0 1 7 0", "declined\tagreed"}) {
        INFO(two);
        CHECK(parse_command(two).error().find("an order has one answer") != std::string::npos);
    }
    // Texts no player's program writes: each is refused at once, whatever its size.
    for (const std::size_t times : {std::size_t{500}, std::size_t{200'000}}) {
        std::string many;
        for (std::size_t k = 0; k < times; ++k) {
            many += k % 2 == 0 ? "agreed " : "declined ";
        }
        CHECK_FALSE(parse_command(many + "propose 0 1 7 0").has_value());
    }
    std::string ships = "move 0 12 -1";
    while (ships.size() + 2 <= kMostOrderText) {
        ships += " 7";
    }
    CHECK(parse_command(ships).has_value());
    CHECK(parse_command(ships + " 7 7").error().find("16384") != std::string::npos);
}

// Found by fuzz_order: each sign of a name that is no letter and no digit takes three characters in the order's own
// text.
TEST_CASE("commands: an order whose own text would be too long is refused (#1463)", "[commands][limits]") {
    const std::string start = "rename-ship 0 7 ";
    const std::string longest(5456, '-');
    const auto fits = parse_command(start + longest);
    REQUIRE(fits.has_value());
    CHECK(to_text(*fits).size() == kMostOrderText);
    const auto again = parse_command(to_text(*fits));
    REQUIRE(again.has_value());
    CHECK(*again == *fits);
    // The shortest text that was read as an order nobody could read again.
    CHECK(parse_command(start + longest + "-").error().find("16387") != std::string::npos);
    CHECK_FALSE(parse_command("agreed " + start + longest).has_value());
    const std::string design = "design 0 2 1:9:2:1///";
    CHECK(parse_command(design + std::string(5454, '_')).has_value());
    CHECK_FALSE(parse_command(design + std::string(5455, '_')).has_value());
    // What this program has written is no longer than that, so recordings and lists of orders are read as before.
    CHECK(parse_command(start + std::string(kMostOrderText - start.size(), 'a')).has_value());
}

// Orders with a few characters changed, cut and doubled: they are read or refused, and what is read comes back the
// same.
TEST_CASE("commands: changed texts of orders are read or refused (#942)", "[commands][limits]") {
    const std::vector<std::string> good{
        "build-queue 0 0 1 -7 -15 -1 -1 -1 -1 -1",
        "build-queue 0 2 0 -50 -1 -1 -1 -1 -1 -1 refit 17 2 1 refit-design 18 0 1:9:2:1/4,3,1,2,0;14,1,16,0,5/7/Q%201",
        "buy 0 2",
        "jobs 0 1 3 2",
        "send 0 1 3 4 -1 2",
        "sell 0 3 7",
        "research 0 41 96",
        "move 0 12 -1 7 8 9",
        "colonise 0 7 1",
        "settle 0 3 -1",
        "found 0 7 12",
        "name-star 0 3 New Home",
        "tax 0 30",
        "scrap-freighters 0 2",
        "leaders 0 hire 3 assign 4 12",
        "leader-offer 0 1",
        "read 0 3 1 4",
        "scrap 0 7 8",
        "relocate 0 -1 3",
        "engage 0 3",
        "unload 0 1 7",
        "portal-attack 0 7",
        "agreed propose 0 1 7 0",
        "propose 0 1 7 0 1 100",
        "demand 0 1 2 3",
        "gift 0 1 0 100",
        "exchange 0 1 3 4",
        "break 0 1 7",
        "war 0 1 1",
        "surrender 0 1",
        "ignore 0 1",
        "spy-mode 0 1 2",
        "talk 0 1 1",
        "answer 0 1 1 0",
        "conquered 0 1 1",
        "rename-ship 0 7 Far%20Star",
        "design 0 2 1:9:2:1/4,3,1,2,0;14,1,16,0,5/7/Qtest%201",
        "race-picks 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0"};
    for (const std::string& text : good) {
        INFO(text);
        CHECK(parse_command(text).has_value());
    }
    Rng rng(0x942);
    const auto below = [&rng](std::size_t n) {
        return static_cast<std::size_t>(rng.rnd0(static_cast<std::uint32_t>(n)));
    };
    constexpr std::string_view kSigns = " 0123456789-%:/;,xagreed\t";
    std::size_t read = 0;
    for (int round = 0; round < 20'000; ++round) {
        std::string text = good[below(good.size())];
        for (std::size_t changes = 1 + below(3); changes > 0; --changes) {
            const std::size_t at = below(text.size() + 1);
            switch (below(4)) {
                case 0:
                    text.insert(at, 1, kSigns[below(kSigns.size())]);
                    break;
                case 1:
                    text.resize(at);
                    break;
                case 2:
                    text += ' ' + good[below(good.size())];
                    break;
                default:
                    if (at < text.size()) {
                        text[at] = kSigns[below(kSigns.size())];
                    }
                    break;
            }
        }
        if (const auto order = parse_command(text)) {
            ++read;
            const auto again = parse_command(to_text(*order));
            INFO(text);
            REQUIRE(again.has_value());
            REQUIRE(*again == *order);
        }
    }
    CHECK(read > 1000);
}

// The largest warship of simple battles shares the sixth design slot with the colony, outpost and transport ships. Seen
// in the running original on 2026-12-28: clicked first it stays a warship, also with a colony ship moved in front of
// it.
TEST_CASE("commands: the largest warship keeps its design behind a colony ship (#2071)", "[commands][ship_design]") {
    const TurnRules rules = classic_rules();
    constexpr int kSixth = 0x515, kHullByte = 0x10, kKind = 0x11;
    TurnState s = small_state();
    s.options.tactical_combat_off = 1;
    s.hull_names = {"Qa0", "Qb1", "Qc2", "Qd3", "Qe4", "Qf5"};
    s.players.w16(kPlayer, 0x324, 1);
    s.players.w8(kPlayer, 0x14E, 3);   // the technology of the largest hull class
    s.colonies.w8(kColony, 0x15E, 1);  // an orbital base with a yard
    for (int k = 1; k < 204; ++k) {
        s.players.w8(kPlayer, 0x117 + k, 3);
    }
    s.players.w8(kPlayer, 0x5A0, 1);
    s.num_ships = 5;
    for (const int free : {5, 6}) {
        s.ships.w8(free, 0x63, kPlayer);
    }
    REQUIRE(apply_command(s, rules, {.player = kPlayer, .order = OpenBuildScreen{}}).ok());
    DesignRecordBytes warship{};
    for (std::size_t k = 0; k < warship.size(); ++k) {
        warship[k] = static_cast<std::uint8_t>(s.players.u8(kPlayer, kSixth + static_cast<int>(k)));
    }
    REQUIRE(warship[kHullByte] == 5);
    SetBuildQueue order{.colony = kColony, .items = {-12, -16, -1, -1, -1, -1, -1}};
    SECTION("the order brings the design of the click") {
        order.kept = {{.item = 1, .design = warship}};
        const Command ships{.player = kPlayer, .order = order};
        const auto read = parse_command(to_text(ships));
        REQUIRE(read.has_value());
        CHECK(*read == ships);
        const CommandResult r = apply_command(s, rules, ships);
        INFO(r.message);
        REQUIRE(r.ok());
        CHECK(s.ships.u8(5, kKind) == 1);
        CHECK(s.ships.u8(6, kKind) == 0);
        CHECK(s.ships.u8(6, kHullByte) == 5);
    }
    SECTION("without it the slot counts, as in every order and recording from before") {
        const CommandResult r = apply_command(s, rules, {.player = kPlayer, .order = order});
        INFO(r.message);
        REQUIRE(r.ok());
        CHECK(s.ships.u8(6, kKind) == 1);
    }
    SECTION("with battles by hand no such design is taken") {
        s.options.tactical_combat_off = 0;
        order.kept = {{.item = 1, .design = warship}};
        CHECK(apply_command(s, rules, {.player = kPlayer, .order = order}).refusal == CommandRefusal::bad_design);
    }
}

// The original makes a ship at the click, so it keeps the design its slot held then (#1258; seen in the running
// original, 2026-12-26). The order brings that design along when the slot has got another one since.
TEST_CASE("commands: a new ship and a refit take the design they were chosen with (#1258)", "[commands][ship_design]") {
    const TurnRules rules = classic_rules();
    constexpr int kBeam = 3, kSlot = 0x326, kOld = 4;
    TurnState s = small_state();
    s.options.tactical_combat_off = 0;
    s.players.w16(kPlayer, 0x324, 1);
    s.players.w8(kPlayer, 0x5A0, 1);
    s.players.w8(kPlayer, 0xDA, 3);  // the technologies behind REFIT
    s.players.w8(kPlayer, 0xDB, 3);
    s.players.w8(kPlayer, 0x117 + rules.design.weapon[kBeam][0], 3);
    s.ships.w8(kOld, 0x63, kPlayer);  // a ship in orbit at the colony's star, and two free records
    s.ships.w8(kOld, 0x5D, kPlayer);
    s.ships.w8(kOld, 0x64, 0);
    s.ships.w16(kOld, 0x65, 0);
    s.ships.w8(kOld, 0x10, 1);
    s.ships.w8(kOld, 0x5C, 9);
    s.num_ships = 5;
    for (const int free : {5, 6}) {
        s.ships.w8(free, 0x63, kPlayer);
    }
    const auto store = [&](const std::string& name, int hull, int beams) {
        DesignSpec d;
        d.name = name;
        d.hull = static_cast<std::uint8_t>(hull);
        d.picture = static_cast<std::uint8_t>(8 * hull);
        d.weapons[0] = {.weapon = kBeam, .count = static_cast<std::uint8_t>(beams), .arc = 1, .mods = 0, .ammo = 0};
        REQUIRE(apply_command(s, rules, {.player = kPlayer, .order = StoreDesign{.slot = 0, .design = d}}).ok());
        DesignRecordBytes out{};
        for (std::size_t k = 0; k < out.size(); ++k) {
            out[k] = static_cast<std::uint8_t>(s.players.u8(kPlayer, kSlot + static_cast<int>(k)));
        }
        return out;
    };
    const auto ship_is = [](const TurnState& t, int ship, const DesignRecordBytes& design) {
        for (int k = 0; k < 0x5D; ++k) {  // up to the owner byte; the price of a refit is another one
            if (t.ships.u8(ship, k) != design[static_cast<std::size_t>(k)]) {
                return false;
            }
        }
        return true;
    };
    const DesignRecordBytes first = store("First", 1, 2);
    const DesignRecordBytes second = store("Second", 2, 1);  // the colony has no yard for this hull class
    REQUIRE(first != second);

    SetBuildQueue order{.colony = kColony, .items = {-50, kQueueSpy, -1, -1, -1, -1, -1}};
    order.kept = {{.item = 0, .design = first}};
    const Command ships{.player = kPlayer, .order = order};
    const std::string text = to_text(ships);
    CHECK(text.starts_with("build-queue 0 0 0 -50 -7 -1 -1 -1 -1 -1 ship-kept 0 0 4669727374"));
    const auto read = parse_command(text);
    REQUIRE(read.has_value());
    CHECK(*read == ships);
    CHECK(command_log_text(ships).find("4669727374") == std::string::npos);  // the name is the player's own
    SECTION("a new ship") {
        // Without the design the slot counts, as in every order and recording from before.
        CHECK(apply_command(s, rules, queue({-50, kQueueSpy, -1, -1, -1, -1, -1})).refusal ==
              CommandRefusal::item_not_available);
        REQUIRE(apply_command(s, rules, ships).ok());
        CHECK(queue_of(s)[0] == -105);
        CHECK(ship_is(s, 5, first));
        CHECK(s.ships.u16(5, 0x5E) == (first[0x5E] | first[0x5F] << 8));
        for (std::size_t k = 0; k < second.size(); ++k) {
            REQUIRE(s.players.u8(kPlayer, kSlot + static_cast<int>(k)) == second[k]);  // the slot is not touched
        }
    }
    SECTION("several people at one computer: the slot's price is made with the techniques of somebody else") {
        // At the end of a round the slots get the prices of the person who sits there: a cheap government, small
        // weapons.
        constexpr int kGovernment = 0x89F, kFieldState = 0xC4, kFields = 0x4B, kOther = 1;
        s.players.w8(kPlayer, kGovernment, 4);
        const DesignRecordBytes own = store("Full", 1, 4);
        const int today = own[0x5E] | own[0x5F] << 8;
        s.players.w8(kOther, kGovernment, 1);
        for (int field = 1; field < kFields; ++field) {
            s.players.w8(kOther, kFieldState + field, 3);
        }
        DesignState round;
        round.num_players = 2;
        round.players = s.players;
        round.ships = s.ships;
        round.current = kOther;
        ShipDesign(rules.design, round).refresh_player_designs(kPlayer);
        s.players = round.players;
        DesignRecordBytes cheap{};
        for (std::size_t k = 0; k < cheap.size(); ++k) {
            cheap[k] = static_cast<std::uint8_t>(s.players.u8(kPlayer, kSlot + static_cast<int>(k)));
        }
        const int price = cheap[0x5E] | cheap[0x5F] << 8;
        CAPTURE(today, price);
        REQUIRE(price > 0);
        REQUIRE(3 * price + 3 < today);  // less than any government of the owner gives
        (void)store("Second", 2, 1);
        TurnState t = s;
        order.kept[0].design = cheap;
        REQUIRE(apply_command(t, rules, {.player = kPlayer, .order = order}).ok());
        CHECK(ship_is(t, 5, cheap));
        CHECK(t.ships.u16(5, 0x5E) == price);
        order.items = {-(kOld + 100), -1, -1, -1, -1, -1, -1};
        order.kept.clear();
        order.refits = {{.ship = kOld, .design_slot = 0, .kept = cheap}};
        const auto old = s.ships.u32(kOld, 0x10);
        TurnState other = s;
        other.players.set_mark(kWatchRefits, static_cast<std::uint32_t>(kPlayer + 2));  // another empire's fleet
        REQUIRE(apply_command(other, rules, {.player = kPlayer, .order = order}).ok());
        CHECK(other.players.mark(refit_mark(kOld) + kRefitWords - 1) == 0);
        s.players.set_mark(kWatchRefits, static_cast<std::uint32_t>(kPlayer + 1));
        REQUIRE(apply_command(s, rules, {.player = kPlayer, .order = order}).ok());
        CHECK(s.players.mark(refit_mark(kOld) + 4) == old);
        CHECK(s.players.mark(refit_mark(kOld) + kRefitWords - 1) != 0);
        CHECK(ship_is(s, kOld, cheap));
    }
    SECTION("two ships of the same slot, before and after the change; an empty place in the list counts") {
        (void)store("Third", 1, 1);
        const TurnState before = s;
        order.items = {kQueueSpy, -1, -50, -50, -1, -1, -1};
        order.kept = {{.item = 2, .design = first}};
        REQUIRE(apply_command(s, rules, {.player = kPlayer, .order = order}).ok());
        CHECK(ship_is(s, 5, first));
        CHECK(s.ships.u8(6, 0) == 'T');
        CHECK(before.players.record(kPlayer).size() == s.players.record(kPlayer).size());
    }
    SECTION("a refit") {
        order.items = {-(kOld + 100), -1, -1, -1, -1, -1, -1};
        order.kept.clear();
        order.refits = {{.ship = kOld, .design_slot = 0}};
        CHECK(apply_command(s, rules, {.player = kPlayer, .order = order}).refusal == CommandRefusal::bad_refit);
        // CANCEL or taken out again: the changed slot must not hold the player on the screen, with the rule as without.
        for (const bool back : {false, true}) {
            TurnRules some = rules;
            some.small.fix_refit_taken_back = back;
            SetBuildQueue out = order;
            out.items = {kQueueSpy, -1, -1, -1, -1, -1, -1};
            TurnState t = s;
            REQUIRE(apply_command(t, some, {.player = kPlayer, .order = out}).ok());
            CHECK(t.ships.u8(kOld, 0x64) == (back ? 0 : 5));
        }
        {  // a design nobody can have had goes nowhere, not even with a ship that is lost
            SetBuildQueue odd = order;
            odd.items = {kQueueSpy, -1, -1, -1, -1, -1, -1};
            odd.refits[0].kept = first;
            (*odd.refits[0].kept)[0x10] = 6;
            TurnState t = s;
            REQUIRE(apply_command(t, rules, {.player = kPlayer, .order = odd}).ok());
            CHECK(t.ships.u8(kOld, 0x64) == 5);
            CHECK(t.players.u8(kPlayer, 0x515 + 0x10) == 2);
        }
        order.refits[0].kept = first;
        const Command refit{.player = kPlayer, .order = order};
        CHECK(to_text(refit).starts_with("build-queue 0 0 0 -104 -1 -1 -1 -1 -1 -1 refit-kept 4 0 4669727374"));
        const auto back = parse_command(to_text(refit));
        REQUIRE(back.has_value());
        CHECK(*back == refit);
        REQUIRE(apply_command(s, rules, refit).ok());
        CHECK(s.ships.u8(kOld, 0x64) == 4);
        CHECK(ship_is(s, kOld, first));
        CHECK(s.players.u8(kPlayer, 0x515) == 'F');  // left in the sixth slot, as the original does
        CHECK(s.players.u8(kPlayer, kSlot) == 'S');
    }
    SECTION("a design the empire cannot have had is refused and changes nothing") {
        const TurnState before = s;
        const auto refused = [&](const std::string& words, auto change) {
            Command c = ships;
            auto& o = std::get<SetBuildQueue>(c.order);
            change(o, o.kept[0].design);
            const CommandResult r = apply_command(s, rules, c);
            INFO(r.message);
            CHECK(r.refusal == CommandRefusal::bad_design);
            CHECK(r.message.find(words) != std::string::npos);
            CHECK(same_tables(s, before));
        };
        refused("no name", [](SetBuildQueue&, DesignRecordBytes& d) { d[0] = 0; });
        refused("no name", [](SetBuildQueue&, DesignRecordBytes& d) { std::fill_n(d.begin(), 16, std::uint8_t{'x'}); });
        refused("no warship", [](SetBuildQueue&, DesignRecordBytes& d) { d[0x10] = 6; });
        refused("no warship", [](SetBuildQueue&, DesignRecordBytes& d) { d[0x11] = 1; });
        refused("not known", [](SetBuildQueue&, DesignRecordBytes& d) { d[0x12] = 5; });
        refused("not known", [](SetBuildQueue&, DesignRecordBytes& d) { d[0x13] = 200; });
        refused("parsecs", [](SetBuildQueue&, DesignRecordBytes& d) { d[0x14] = 99; });
        refused("special system 7", [](SetBuildQueue&, DesignRecordBytes& d) { d[0x17] = 0x80; });
        refused("weapon 38", [](SetBuildQueue&, DesignRecordBytes& d) { d[0x1C] = 38; });
        refused("space", [](SetBuildQueue&, DesignRecordBytes& d) { d[0x1E] = d[0x1F] = 90; });
        refused("costs 0", [](SetBuildQueue&, DesignRecordBytes& d) { d[0x5E] = d[0x5F] = 0; });
        refused("no ship of a design slot", [](SetBuildQueue& o, DesignRecordBytes&) { o.kept[0].item = 1; });
        refused("two designs", [](SetBuildQueue& o, DesignRecordBytes&) { o.kept.push_back(o.kept[0]); });
        refused("no such item", [](SetBuildQueue& o, DesignRecordBytes&) { o.kept[0].item = 7; });
    }
    SECTION(
        "in the clicks of Classic the design comes with the click, and a refit gives its record back there (#2128)") {
        using Kind = ShipClick::Kind;
        SetBuildQueue visit{.colony = kColony, .items = {-50, -1, -1, -1, -1, -1, -1}};
        visit.refits = {{.ship = kOld, .design_slot = 0, .kept = first}};
        visit.clicks = {{.item = -50, .place = 0, .design = first}, {.kind = Kind::refit_out, .number = kOld}};
        const Command c{.player = kPlayer, .order = visit};
        const auto back = parse_command(to_text(c));
        REQUIRE(back.has_value());
        CHECK(*back == c);
        CHECK(command_log_text(c).find("4669727374") == std::string::npos);
        TurnState other = s;
        REQUIRE(apply_command(s, rules, c).ok());
        CHECK(queue_of(s)[0] == -105);  // made before the refit was taken out
        CHECK(ship_is(s, 5, first));
        CHECK(s.ships.u8(kOld, 0x64) == 5);
        std::swap(visit.clicks[0], visit.clicks[1]);
        REQUIRE(apply_command(other, rules, {.player = kPlayer, .order = visit}).ok());
        CHECK(queue_of(other)[0] == -100 - kOld);
        CHECK(other.ships.u8(kOld, 0x64) == 6);
        CHECK(ship_is(other, kOld, first));
        // Fallen out of the list behind a moved pair: under refit in no list, its record is not free (2026-12-29).
        TurnState fallen = other;
        fallen.ships.w8(kOld, 0x64, 0);
        fallen.ships.w8(kOld, 0x10, 1);
        fallen.colonies.w16(kColony, 0x115, static_cast<std::uint16_t>(kQueueSpy));
        SetBuildQueue gone{.colony = kColony, .items = {-50, -1, -1, -1, -1, -1, -1}};
        gone.refits = {{.ship = kOld, .design_slot = 0, .kept = first}};
        gone.clicks = {{.kind = Kind::refit_lost, .number = kOld}, {.item = -50, .place = 0, .design = first}};
        const Command lost_refit{.player = kPlayer, .order = gone};
        const auto again = parse_command(to_text(lost_refit));
        REQUIRE(again.has_value());
        CHECK(*again == lost_refit);
        REQUIRE(apply_command(fallen, rules, lost_refit).ok());
        CHECK(fallen.ships.u8(kOld, 0x64) == 4);
        CHECK(queue_of(fallen)[0] == -105);
        // An officer who stayed aboard: taken out by a click the original forgets him, CANCEL frees him (2026-12-29).
        constexpr int kLeader = 5, kPost = 0x35, kState = 0x39, kAboard = 0x74;
        for (const bool fixed : {false, true}) {
            for (const bool cancel : {false, true}) {
                CAPTURE(fixed, cancel);
                TurnState with = other;
                with.ships.w8(kOld, 0x64, 0);  // in orbit again, with him
                with.ships.w8(kOld, 0x10, 1);
                with.ships.w16(kOld, kAboard, kLeader);
                with.leaders.w8(kLeader, 0x23, 0);
                with.leaders.w16(kLeader, kPost, kOld);
                with.leaders.w8(kLeader, kState, 1);
                with.colonies.w16(kColony, 0x115, static_cast<std::uint16_t>(kQueueSpy));
                TurnRules own = rules;
                own.economy.fix_lost_refit_officer = fixed;
                SetBuildQueue lost{.colony = kColony, .items = {kQueueSpy, -1, -1, -1, -1, -1, -1}};
                lost.refits = {{.ship = kOld, .design_slot = 0, .kept = first}};
                if (!cancel) {
                    lost.clicks = {{.kind = Kind::refit_out, .number = kOld}};
                }
                REQUIRE(apply_command(with, own, {.player = kPlayer, .order = lost}).ok());
                CHECK(with.ships.u8(kOld, 0x64) == 5);
                CHECK(with.leaders.u8(kLeader, kState) == (fixed || cancel ? 0 : 1));
                CHECK(with.leaders.i16(kLeader, kPost) == (fixed || cancel ? -1 : kOld));
            }
        }
        visit.clicks[1].design->at(0) = 0;
        CHECK(apply_command(other, rules, {.player = kPlayer, .order = visit}).refusal != CommandRefusal::none);
    }
    SECTION("broken texts") {
        const std::string head = "build-queue 0 0 0 -50 -7 -1 -1 -1 -1 -1 ";
        CHECK(parse_command(head + "ship-kept 0 0 46").error().find("198 hexadecimal digits") != std::string::npos);
        CHECK(parse_command(head + "ship-kept 0 0 " + std::string(198, 'g')).error().find("198 hexadecimal digits") !=
              std::string::npos);
        CHECK(parse_command(head + "ship-kept 7 0 " + std::string(198, '0')).error().find("item of the kept design") !=
              std::string::npos);
        CHECK_FALSE(parse_command(head + "ship-kept 0 " + std::string(198, '0')).has_value());
        CHECK_FALSE(parse_command(head + "refit-kept 2000 0 " + std::string(198, '0')).has_value());
    }
}

// Classic (#2128, seen in the running original 2026-12-28 and 29): a new ship takes the lowest free record at the
// click, gives it back when it is taken out again, and a ship of the list gives its record back only at OK.
TEST_CASE("commands: with the clicks of the visit new ships get the numbers of the original (#2128)", "[commands]") {
    const TurnRules rules = classic_rules();
    constexpr int kModeAt = 0x64, kNumbers = 0x578, kArk = kQueueColonyShip, kOutpost = kQueueOutpostShip;
    using Click = ShipClick;
    const auto made = [](int item, int place) {
        return Click{.item = static_cast<std::int16_t>(item), .place = static_cast<std::uint8_t>(place)};
    };
    const auto out = [](int number) {
        return Click{.kind = Click::Kind::out, .number = static_cast<std::uint16_t>(number)};
    };
    TurnState s = small_state();
    s.colony_ship_name = "Ark";
    s.outpost_ship_name = "Post";
    s.players.w16(kPlayer, 0x324, 1);
    s.players.w8(kPlayer, 0x5A0, 1);
    s.players.w8(kPlayer, 0x140, 3);
    s.players.w8(kPlayer, 0x184, 3);
    s.options.tactical_combat_off = 1;
    for (const int free : {2, 3, 6, 7}) {  // the last two are behind the four ships of the table
        s.ships.w8(free, 0x63, kPlayer);
    }
    const auto order = [](std::array<std::int16_t, kQueueSlots> items, std::vector<Click> clicks) {
        return Command{.player = kPlayer,
                       .order = SetBuildQueue{.colony = kColony, .items = items, .clicks = std::move(clicks)}};
    };
    const auto name = [&s](int ship) {
        std::string n;
        for (int k = 0; k < 16 && s.ships.u8(ship, k) != 0; ++k) {
            n.push_back(static_cast<char>(s.ships.u8(ship, k)));
        }
        return n;
    };
    SECTION("the first of two out again, then a third") {
        const Command c = order({kQueueSpy, kOutpost, kArk, -1, -1, -1, -1},
                                {made(kArk, 7), made(kOutpost, 1), out(0), made(kArk, 2)});
        const std::string text = to_text(c);
        CHECK(text ==
              "build-queue 0 0 0 -7 -17 -12 -1 -1 -1 -1 ship-new -12 7 - ship-new -17 1 - ship-out 0 0 0 "
              "ship-new -12 2 -");
        const auto read = parse_command(text);
        REQUIRE(read.has_value());
        CHECK(*read == c);
        TurnState by_list = s;
        REQUIRE(apply_command(s, rules, c).ok());
        CHECK(queue_of(s)[1] == -103);
        CHECK(queue_of(s)[2] == -102);
        CHECK(name(3) == "Post 1");
        CHECK(name(2) == "Ark 2");  // the ship that was taken out has used a number, too
        CHECK(s.players.u16(kPlayer, kNumbers) == 3);
        // An order without clicks, from the Remake or an older recording: the list decides as ever.
        REQUIRE(apply_command(by_list, rules, queue({kQueueSpy, kOutpost, kArk, -1, -1, -1, -1})).ok());
        CHECK(queue_of(by_list)[1] == -102);
        CHECK(queue_of(by_list)[2] == -103);
        CHECK(by_list.players.u16(kPlayer, kNumbers) == 2);
    }
    SECTION("moved: the click counts, not the place") {
        REQUIRE(apply_command(s, rules,
                              order({kArk, kOutpost, kQueueSpy, -1, -1, -1, -1}, {made(kOutpost, 1), made(kArk, 0)}))
                    .ok());
        CHECK(queue_of(s)[0] == -103);
        CHECK(queue_of(s)[1] == -102);
    }
    SECTION("a ship of the list has its record until OK") {
        REQUIRE(apply_command(s, rules, order({kArk, -1, -1, -1, -1, -1, -1}, {made(kArk, 0)})).ok());
        REQUIRE(queue_of(s)[0] == -102);
        TurnState by_list = s;
        REQUIRE(apply_command(s, rules, order({kOutpost, -1, -1, -1, -1, -1, -1}, {made(kOutpost, 0)})).ok());
        CHECK(queue_of(s)[0] == -103);
        CHECK(s.ships.u8(2, kModeAt) == 5);
        CHECK(s.ships.u8(3, kModeAt) == 6);
        // None free: the one of the list does not help. In the Remake it does.
        s = by_list;
        for (const int ship : {3, 6, 7}) {
            s.ships.w8(ship, 0x63, 1);
            by_list.ships.w8(ship, 0x63, 1);
        }
        const TurnState before = s;
        const CommandResult r = apply_command(s, rules, order({kOutpost, -1, -1, -1, -1, -1, -1}, {made(kOutpost, 0)}));
        CHECK(r.refusal == CommandRefusal::no_free_ship);
        CHECK(same_tables(s, before));
        REQUIRE(apply_command(by_list, rules, queue({kOutpost, -1, -1, -1, -1, -1, -1})).ok());
        CHECK(queue_of(by_list)[0] == -102);
    }
    SECTION("CANCEL leaves the list alone, but the numbers of the names and the count of ships go on") {
        REQUIRE(apply_command(s, rules,
                              order({kQueueSpy, -1, -1, -1, -1, -1, -1},
                                    {made(kArk, 7), made(kArk, 7), made(kArk, 7), out(2), out(1), out(0)}))
                    .ok());
        CHECK(queue_of(s)[0] == kQueueSpy);
        CHECK(s.players.u16(kPlayer, kNumbers) == 3);
        CHECK(s.num_ships == 7);
        for (const int ship : {2, 3, 6}) {
            CHECK(s.ships.u8(ship, kModeAt) == 5);
        }
    }
    SECTION("a damaged save: the list names a ship whose record is free, and a new ship gets just that one") {
        s.colonies.w16(kColony, 0x115, static_cast<std::uint16_t>(-102));
        REQUIRE(s.ships.u8(2, kModeAt) == 5);
        REQUIRE(apply_command(s, rules, order({kArk, -1, -1, -1, -1, -1, -1}, {made(kArk, 0)})).ok());
        CHECK(queue_of(s)[0] == -102);
        CHECK(s.ships.u8(2, kModeAt) == 6);  // not free again: the next new ship gets another one
        REQUIRE(apply_command(s, rules, order({-102, kArk, -1, -1, -1, -1, -1}, {made(kArk, 1)})).ok());
        CHECK(queue_of(s)[1] == -103);
    }
    SECTION("a ship lost behind a moved pair keeps its record") {
        REQUIRE(apply_command(s, rules,
                              order({kArk, kQueueRepeat, kArk, -1, -1, -1, -1},
                                    {made(kArk, 0), made(kOutpost, 7), made(kArk, 2)}))
                    .ok());
        CHECK(queue_of(s)[0] == -102);
        CHECK(queue_of(s)[2] == -106);
        CHECK(s.ships.u8(3, kModeAt) == 6);
    }
    SECTION("orders no screen can give are refused and change nothing") {
        const TurnState before = s;
        const std::array<std::int16_t, kQueueSlots> two{kQueueSpy, kArk, -1, -1, -1, -1, -1};
        const auto refused = [&](std::vector<Click> clicks, CommandRefusal why = CommandRefusal::bad_item) {
            const CommandResult r = apply_command(s, rules, order(two, std::move(clicks)));
            INFO(r.message);
            CHECK(r.refusal == why);
            CHECK(same_tables(s, before));
        };
        refused({made(kArk, 7)});                                 // nobody made the ship of the list
        refused({made(kOutpost, 1)});                             // another item stands there
        refused({made(kArk, 1), made(kArk, 1)});                  // two for one place
        refused({made(kArk, 1), out(0)});                         // the list holds it
        refused({made(kArk, 1), out(1)});                         // no such ship
        refused({made(kArk, 1), made(kArk, 7), out(1), out(1)});  // out twice
        refused({made(kArk, 1), made(kQueueSpy, 7)});             // no ship
        refused({made(kArk, 1), {.kind = Click::Kind::refit_out, .number = 2}});
        refused({made(kArk, 1), made(kQueueTransport, 7)}, CommandRefusal::item_not_available);
        refused({made(kArk, 1), made(kArk, 7), made(kArk, 7), made(kArk, 7), made(kArk, 7)},
                CommandRefusal::no_free_ship);
        SetBuildQueue both{.colony = kColony, .items = two, .clicks = {made(kArk, 1)}};
        both.kept = {{.item = 1}};
        CHECK_FALSE(apply_command(s, rules, {.player = kPlayer, .order = both}).ok());
        CHECK(same_tables(s, before));
        const std::string head = "build-queue 0 0 0 -12 -1 -1 -1 -1 -1 -1 ";
        for (const char* bad : {"refit-lost 1 0 1", "ship-new -12 8 -", "ship-new -12 0 46", "ship-new x 0 -",
                                "ship-out 0 1 0", "ship-out -1 0 0", "refit-out 2000 0 0", "ship-new -12 0"}) {
            CHECK_FALSE(parse_command(head + bad).has_value());
        }
    }
}

// fix.design.largest_class_simple writes the warship into the sixth slot before it builds one, so what stands there
// before says nothing about the colony: the screen and the order look at the warship.
TEST_CASE("commands: with the simple largest class the yard counts, not what stands in the slot (#2128)",
          "[commands]") {
    TurnRules rules = classic_rules();
    rules.design.fix_largest_class_simple = true;
    constexpr int kSlot = 0x326 + 5 * 99, kYard = 0x15E, kColonyShip = 1, kTransport = 2;
    for (const bool yard : {true, false}) {
        for (const int kind : {0, kColonyShip, kTransport}) {
            for (const bool clicks : {false, true}) {
                CAPTURE(yard, kind, clicks);
                TurnState s = small_state();
                s.options.tactical_combat_off = 1;
                s.players.w16(kPlayer, 0x324, 1);
                s.players.w8(kPlayer, 0x5A0, 1);
                s.players.w8(kPlayer, 0x14E, 3);
                s.players.w8(kPlayer, 0x140, 3);
                s.players.w8(kPlayer, 0x1D4, 3);
                s.players.w8(kPlayer, kSlot + 0x10, kind == 0 ? 5 : 0);
                s.players.w8(kPlayer, kSlot + 0x11, kind);
                s.colonies.w8(kColony, kYard, yard ? 1 : 0);
                s.ships.w8(2, 0x63, kPlayer);
                const auto view = build_screen_view(s, rules, kPlayer, kColony);
                REQUIRE(view.has_value());
                const auto line = std::ranges::find(view->ships, kQueueLargestHull, &BuildListEntry::code);
                REQUIRE(line != view->ships.end());
                CHECK(line->dim == !yard);
                SetBuildQueue order{.colony = kColony, .items = {kQueueLargestHull, -1, -1, -1, -1, -1, -1}};
                if (clicks) {
                    order.clicks = {{.item = kQueueLargestHull, .place = 0}};
                }
                const TurnState before = s;
                const CommandResult r = apply_command(s, rules, {.player = kPlayer, .order = order});
                INFO(r.message);
                CHECK(r.refusal == (yard ? CommandRefusal::none : CommandRefusal::item_not_available));
                if (yard) {
                    CHECK(s.ships.u8(2, 0x10) == 5);
                    CHECK(s.ships.u8(2, 0x11) == 0);
                } else {
                    CHECK(same_tables(s, before));
                }
            }
        }
    }
}

// Seen in the original (2026-12-29): the line of the largest hull class is dim without a yard, unless its slot holds a
// ship that needs none.
TEST_CASE("build screen view: the largest hull class is dim where the colony has no yard (#2128)", "[commands]") {
    const TurnRules rules = classic_rules();
    constexpr int kSlot = 0x326 + 5 * 99, kYard = 0x15E;
    TurnState s = small_state();
    s.options.tactical_combat_off = 1;
    s.players.w16(kPlayer, 0x324, 1);
    s.players.w8(kPlayer, 0x5A0, 1);
    s.players.w8(kPlayer, 0x14E, 3);
    s.players.w8(kPlayer, 0x140, 3);
    s.players.w8(kPlayer, kSlot + 0x10, 5);
    const auto dim = [&] {
        const auto view = build_screen_view(s, rules, kPlayer, kColony);
        REQUIRE(view.has_value());
        const auto line = std::ranges::find(view->ships, kQueueLargestHull, &BuildListEntry::code);
        REQUIRE(line != view->ships.end());
        return line->dim;
    };
    CHECK(dim());
    s.players.w8(kPlayer, kSlot + 0x10, 0);
    s.players.w8(kPlayer, kSlot + 0x11, 1);  // a colony ship
    CHECK_FALSE(dim());
    s.players.w8(kPlayer, kSlot + 0x10, 5);
    s.players.w8(kPlayer, kSlot + 0x11, 0);
    s.colonies.w8(kColony, kYard, 1);
    CHECK_FALSE(dim());
}

// Seen in the original (2026-12-29): the panel names the price of the design in the sixth slot.
TEST_CASE("build screen view: the largest hull class has the price of its design (#2346)", "[commands]") {
    TurnRules rules = classic_rules();
    constexpr int kSlot = 0x326 + 5 * 99, kPrice = 0x5E, kTechs = 0x117;
    for (const bool simple : {false, true}) {  // the design of the player's visit, or fix.design.largest_class_simple
        CAPTURE(simple);
        rules.design.fix_largest_class_simple = simple;
        TurnState s = small_state();
        s.options.tactical_combat_off = 1;
        s.hull_names = {"Qa0", "Qb1", "Qc2", "Qd3", "Qe4", "Qf5"};
        for (int k = 1; k < 204; ++k) {
            s.players.w8(kPlayer, kTechs + k, 3);
        }
        s.players.w16(kPlayer, 0x324, 1);
        s.players.w8(kPlayer, 0x5A0, 1);
        s.players.w16(kPlayer, kSlot + kPrice, 5307);
        const auto view = build_screen_view(s, rules, kPlayer, kColony);
        REQUIRE(view.has_value());
        const BuildItemFacts* facts = view->find_facts(kQueueLargestHull);
        REQUIRE(facts != nullptr);
        const auto made = std::ranges::find(view->new_ships, kQueueLargestHull, &QueueShip::code);
        REQUIRE(made != view->new_ships.end());
        CHECK(facts->cost == made->design[kPrice] + 256 * made->design[kPrice + 1]);
        CHECK(facts->cost > 0);
        CHECK((facts->cost == 5307) == !simple);
        CHECK(s.players.u16(kPlayer, kSlot + kPrice) == 5307);  // the view changes nothing
    }
}

TEST_CASE("commands: buying pays the cost to buy and stores the missing production as carry", "[commands]") {
    const TurnRules rules = classic_rules();
    TurnState s = small_state();
    const std::uint32_t seed = s.rng.seed();
    // The spy costs 100 (verified 2026-12-16): 2 x 50 + 5 x 40 + 10 x 10 = 400 BC from zero progress.
    const CommandResult r = apply_command(s, rules, buy());
    REQUIRE(r.ok());
    CHECK(r.bc == 400);
    CHECK(r.production == 100);
    CHECK(s.players.u32(kPlayer, 0x32) == 600);
    CHECK(s.colonies.u16(kColony, 0x12C) == 100);
    CHECK(s.rng.seed() == seed);  // commands never draw

    const TurnState before = s;
    const CommandResult again = apply_command(s, rules, buy());
    CHECK(again.refusal == CommandRefusal::already_bought);
    CHECK(same_tables(s, before));
}

TEST_CASE("commands: buying is refused as the original refuses it", "[commands]") {
    const TurnRules rules = classic_rules();
    SECTION("short of money: the result names the missing BC (the original's notice says 338 here)") {
        TurnState s = small_state();
        s.players.w32(kPlayer, 0x32, 62);
        const TurnState before = s;
        const CommandResult r = apply_command(s, rules, buy());
        CHECK(r.refusal == CommandRefusal::cannot_afford);
        CHECK(r.bc == 338);
        CHECK(same_tables(s, before));
    }
    SECTION("half done: 2 BC per missing point") {
        TurnState s = small_state();
        s.colonies.w16(kColony, 0x125, 60);
        const CommandResult r = apply_command(s, rules, buy());
        REQUIRE(r.ok());
        CHECK(r.bc == 80);
        CHECK(r.production == 40);
    }
    SECTION("housing, trade goods and an empty queue cannot be bought") {
        for (const std::int16_t q : {kQueueHousing, kQueueTradeGoods, kQueueEmpty}) {
            TurnState s = small_state();
            s.colonies.w16(kColony, 0x115, static_cast<std::uint16_t>(q));
            CHECK(apply_command(s, rules, buy()).refusal == CommandRefusal::not_buyable);
        }
    }
    SECTION("a blockade of the buyer at the star") {
        TurnState s = small_state();
        s.stars.w8(0, 0x2A, 1U << kPlayer);
        CHECK(apply_command(s, rules, buy()).refusal == CommandRefusal::blockaded);
    }
    SECTION("someone else's colony, a free slot, an outpost, an unknown empire") {
        TurnState s = small_state();
        CHECK(apply_command(s, rules, Command{.player = 1, .order = BuyProduction{.colony = kColony}}).refusal ==
              CommandRefusal::not_owner);
        CHECK(apply_command(s, rules, buy(5)).refusal == CommandRefusal::unknown_colony);
        CHECK(apply_command(s, rules, Command{.player = 4, .order = BuyProduction{.colony = kColony}}).refusal ==
              CommandRefusal::unknown_player);
        s.colonies.w8(kColony, 6, 1);
        CHECK(apply_command(s, rules, buy()).refusal == CommandRefusal::outpost);
    }
}

// The build screen offers him, asks, and puts him into the list after YES (docs/re/build-screen.md "Androids").
TEST_CASE("commands: a built person can be ordered in a full colony and takes a place there (#1268)", "[commands]") {
    constexpr std::int16_t kBuiltWorker = -5;
    constexpr int kKnowsWorker = 0x117 + 8, kPops = 0x0A, kBuiltKind = 8;
    std::vector<std::string> every;
    for (const RuleOptionDef& o : rule_option_registry()) {
        every.emplace_back(o.id);
    }
    for (const bool remake : {false, true}) {
        TurnRules rules = classic_rules();
        if (remake) {
            apply_rule_fixes(rules, every);
        }
        for (const int limit : {32, 42}) {
            CAPTURE(remake, limit);
            TurnState s = small_state();
            s.planets.w8(0, 5, 4);  // the largest size and the best climate
            s.planets.w8(0, 8, 9);
            s.players.w8(kPlayer, 0x8B1, 1);  // eats nothing
            if (limit == 42) {
                s.players.w8(kPlayer, 0x8AC, 1);  // lives below the ground as well
            }
            s.players.w8(kPlayer, 0x117 + 3, 3);  // the technology and the building for more people
            s.colonies.w8(kColony, 0x136 + 15, 1);
            s.colonies.w8(kColony, kPops, limit);
            for (int k = 0; k < limit; ++k) {
                s.colonies.w32(kColony, 0x0C + 4 * k, 0x200 | (1U << 7));
            }
            TurnState unknown = s;
            CHECK(apply_command(unknown, rules, queue({kBuiltWorker, -1, -1, -1, -1, -1, -1})).refusal ==
                  CommandRefusal::item_not_available);
            s.players.w8(kPlayer, kKnowsWorker, 3);
            const CommandResult r = apply_command(s, rules, queue({kBuiltWorker, kQueueSpy, -1, -1, -1, -1, -1}));
            INFO(r.message);
            REQUIRE(r.ok());
            CHECK(queue_of(s)[0] == kBuiltWorker);
            // Finished: as many people as before, one of them built.
            s.colonies.w16(kColony, 0x125, 20000);
            EconomyState e;
            e.players = s.players;
            e.colonies = s.colonies;
            e.planets = s.planets;
            e.stars = s.stars;
            e.ships = s.ships;
            e.leaders = s.leaders;
            e.num_players = s.num_players;
            e.num_colonies = s.num_colonies;
            e.num_ships = s.num_ships;
            Economy econ(e, rules.economy);
            econ.use_building_routines(true);
            REQUIRE(econ.colony_race_max_pop(kColony, kPlayer) == limit);
            econ.apply_colony_changes(kColony, true);
            CHECK(e.colonies.u8(kColony, kPops) == limit);
            int built = 0;
            for (int k = 0; k < limit; ++k) {
                built += (e.colonies.u32(kColony, 0x0C + 4 * k) & 0xFU) == kBuiltKind ? 1 : 0;
            }
            CHECK(built == 1);
        }
    }
}

TEST_CASE("commands: the build queue takes what the build screen could have put there", "[commands]") {
    const TurnRules rules = classic_rules();
    SECTION("gaps are closed, the flag is written") {
        TurnState s = small_state();
        const CommandResult r = apply_command(s, rules, queue({-1, kQueueTradeGoods, -1, kQueueSpy, -1, -1, -1}, true));
        REQUIRE(r.ok());
        CHECK(queue_of(s) == std::array<std::int16_t, kQueueSlots>{kQueueTradeGoods, kQueueSpy, -1, -1, -1, -1, -1});
        CHECK(s.colonies.u8(kColony, 0x129) == 1);
    }
    SECTION("a building needs its technology; with it, it goes in once") {
        TurnState s = small_state();
        CHECK(apply_command(s, rules, queue({5, -1, -1, -1, -1, -1, -1})).refusal ==
              CommandRefusal::item_not_available);
        s.players.w8(kPlayer, 0x117 + rules.ai.building_tech[5], 3);
        CHECK(apply_command(s, rules, queue({5, 5, -1, -1, -1, -1, -1})).refusal == CommandRefusal::duplicate_item);
        CHECK(apply_command(s, rules, queue({5, kQueueRepeat, kQueueSpy, -1, -1, -1, -1})).ok());
        CHECK(queue_of(s)[0] == 5);
    }
    SECTION("markers and specials") {
        TurnState s = small_state();
        // fix.ui.lone_repeat: a marker without an item is refused, unless it stands there already (an older save,
        // #878).
        TurnRules fixed = rules;
        fixed.small.fix_lone_repeat = true;
        CHECK(apply_command(s, fixed, queue({kQueueRepeat, -1, -1, -1, -1, -1, -1})).refusal ==
              CommandRefusal::misplaced_repeat);
        CHECK(apply_command(s, fixed, queue({kQueueSpy, kQueueRepeat, kQueueRepeat, -1, -1, -1, -1})).refusal ==
              CommandRefusal::misplaced_repeat);
        TurnState lone = small_state();
        CHECK(apply_command(lone, rules, queue({kQueueRepeat, kQueueSpy, -1, -1, -1, -1, -1})).ok());
        CHECK(queue_of(lone)[0] == kQueueRepeat);
        CHECK(apply_command(lone, fixed, queue({kQueueRepeat, kQueueSpy, kQueueSpy, -1, -1, -1, -1})).ok());
        // The list may change around it (#1094): something goes before it, or it is alone at the end. No second one
        // comes.
        CHECK(apply_command(lone, fixed, queue({kQueueSpy, kQueueRepeat, kQueueRepeat, -1, -1, -1, -1})).ok());
        CHECK(apply_command(lone, fixed, queue({kQueueSpy, kQueueSpy, kQueueRepeat, kQueueRepeat, -1, -1, -1})).ok());
        CHECK(apply_command(lone, fixed, queue({kQueueSpy, kQueueRepeat, kQueueRepeat, kQueueRepeat, -1, -1, -1}))
                  .refusal == CommandRefusal::misplaced_repeat);
        CHECK(apply_command(lone, fixed, queue({kQueueRepeat, -1, -1, -1, -1, -1, -1})).ok());
        CHECK(apply_command(lone, fixed, queue({kQueueSpy, -1, -1, -1, -1, -1, -1})).ok());
        CHECK(apply_command(lone, fixed, queue({kQueueSpy, kQueueRepeat, kQueueRepeat, -1, -1, -1, -1})).refusal ==
              CommandRefusal::misplaced_repeat);  // it is gone, and stays so
        CHECK(build_screen_view(lone, rules, kPlayer, kColony)->lone_repeat);
        CHECK_FALSE(build_screen_view(lone, fixed, kPlayer, kColony)->lone_repeat);
        TurnState moved = small_state();  // what a move on the original's build screen can leave
        CHECK(apply_command(moved, rules, queue({kQueueSpy, kQueueHousing, kQueueRepeat, -1, -1, -1, -1})).ok());
        CHECK(apply_command(s, rules, queue({kQueueHousing, kQueueHousing, -1, -1, -1, -1, -1})).refusal ==
              CommandRefusal::duplicate_item);
        CHECK(apply_command(s, rules, queue({kQueueFreighters, -1, -1, -1, -1, -1, -1})).refusal ==
              CommandRefusal::item_not_available);
        s.players.w8(kPlayer, 0x15C, 3);
        CHECK(apply_command(s, rules, queue({kQueueFreighters, kQueueFreighters, kQueueSpy, kQueueSpy, -1, -1, -1}))
                  .ok());
        CHECK(apply_command(s, rules, queue({-11, -1, -1, -1, -1, -1, -1})).refusal ==
              CommandRefusal::item_not_available);  // no designs, no shipyard technology
        CHECK(apply_command(s, rules, queue({-50, -1, -1, -1, -1, -1, -1})).refusal ==
              CommandRefusal::item_not_available);
        CHECK(apply_command(s, rules, queue({-30, -1, -1, -1, -1, -1, -1})).refusal == CommandRefusal::bad_item);
        CHECK(apply_command(s, rules, queue({60, -1, -1, -1, -1, -1, -1})).refusal == CommandRefusal::bad_item);
    }
    SECTION("building 11: no more often than free planets at the star") {
        TurnState s = small_state();
        s.players.w8(kPlayer, 0x117 + rules.ai.building_tech[kColonyBaseBuilding], 3);
        CHECK(apply_command(s, rules, queue({kColonyBaseBuilding, -1, -1, -1, -1, -1, -1})).ok());
        CHECK(apply_command(s, rules, queue({kColonyBaseBuilding, kColonyBaseBuilding, -1, -1, -1, -1, -1})).refusal ==
              CommandRefusal::duplicate_item);
    }
    SECTION("building 11: the planet of an outpost counts as free, that of a colony does not (#235)") {
        TurnState s = small_state();
        s.num_colonies = 2;
        s.planets.w16(1, 0, kColony + 1);
        s.colonies.w8(kColony + 1, 0, kPlayer);
        s.colonies.w16(kColony + 1, 2, 1);
        s.players.w8(kPlayer, 0x117 + rules.ai.building_tech[kColonyBaseBuilding], 3);
        CHECK_FALSE(apply_command(s, rules, queue({kColonyBaseBuilding, -1, -1, -1, -1, -1, -1})).ok());
        CHECK(build_screen_view(s, rules, kPlayer, kColony)->free_planets == 0);
        s.colonies.w8(kColony + 1, 6, 1);
        CHECK(apply_command(s, rules, queue({kColonyBaseBuilding, -1, -1, -1, -1, -1, -1})).ok());
        CHECK(build_screen_view(s, rules, kPlayer, kColony)->building11_listed);
        CHECK(build_screen_view(s, rules, kPlayer, kColony)->free_planets == 1);
    }
    SECTION("ships under construction: kept, reordered or dropped (then released); never invented") {
        TurnState s = small_state();
        s.ships.w8(2, 0x63, kPlayer);  // in this yard: only then it goes with its item (#2264)
        s.ships.w8(2, 0x64, 6);
        s.ships.w16(2, 0x65, 0);
        s.colonies.w16(kColony, 0x117, static_cast<std::uint16_t>(-102));
        CHECK(apply_command(s, rules, queue({kQueueSpy, -103, -1, -1, -1, -1, -1})).refusal ==
              CommandRefusal::ship_not_queued);
        REQUIRE(apply_command(s, rules, queue({-102, kQueueSpy, -1, -1, -1, -1, -1})).ok());
        CHECK(s.ships.u8(2, 0x64) == 6);
        s.ships.w16(2, 0x74, 3);  // an officer on board: back to the pool when the ship is dropped
        s.leaders.w16(3, 0x35, 2);
        s.leaders.w8(3, 0x23, 0);
        s.leaders.w8(3, 0x39, 1);
        s.leaders.w8(3, 0x37, 1);
        REQUIRE(apply_command(s, rules, queue({kQueueSpy, -1, -1, -1, -1, -1, -1})).ok());
        CHECK(s.ships.u8(2, 0x64) == 5);
        CHECK(s.ships.u16(2, 0x65) == 0xFFFF);
        CHECK(s.ships.u16(2, 0x74) == 0xFFFF);
        CHECK(s.leaders.u16(3, 0x35) == 0xFFFF);
        CHECK(s.leaders.u8(3, 0x39) == 0);
        CHECK(s.leaders.u8(3, 0x37) == 0);
    }
    SECTION("new ship items take ship records of the empire (docs/re/build-screen.md \"Ships in the queue\")") {
        TurnState s = small_state();
        for (const int slot : {4, 5}) {
            s.ships.w8(slot, 0x63, kPlayer);  // two free records of the empire (the table holds four ships)
        }
        s.players.w16(kPlayer, 0x324, 1);  // one design, a shipyard
        s.players.w8(kPlayer, 0x5A0, 1);
        const char name[] = "Raider";
        for (std::size_t i = 0; i < sizeof(name); ++i) {
            s.players.w8(kPlayer, 0x326 + static_cast<int>(i), static_cast<std::uint8_t>(name[i]));
        }
        s.players.w8(kPlayer, 0x326 + 0x10, 1);    // hull class 1, kind 0
        s.players.w16(kPlayer, 0x326 + 0x5E, 77);  // cost
        s.stars.w16(0, 0x0F, 334);
        s.stars.w16(0, 0x11, 124);
        const TurnState before = s;
        // The design slot 1 is empty: the build check refuses it; code -13 is the design screen, never an item.
        CHECK(apply_command(s, rules, queue({-51, -1, -1, -1, -1, -1, -1})).refusal ==
              CommandRefusal::item_not_available);
        CHECK(apply_command(s, rules, queue({-13, -1, -1, -1, -1, -1, -1})).refusal == CommandRefusal::bad_item);
        CHECK(same_tables(s, before));
        REQUIRE(apply_command(s, rules, queue({-50, kQueueSpy, -50, -1, -1, -1, -1})).ok());
        CHECK(queue_of(s) == std::array<std::int16_t, kQueueSlots>{-104, kQueueSpy, -105, -1, -1, -1, -1});
        for (const int slot : {4, 5}) {
            CHECK(s.ships.u8(slot, 0x64) == 6);
            CHECK(s.ships.u8(slot, 0x63) == kPlayer);
            CHECK(s.ships.u8(slot, 0x5D) == kPlayer);
            CHECK(s.ships.u8(slot, 0x00) == 'R');
            CHECK(s.ships.u8(slot, 0x10) == 1);
            CHECK(s.ships.u16(slot, 0x5E) == 77);
            CHECK(s.ships.u16(slot, 0x65) == 0);  // the colony's star
            CHECK(s.ships.u16(slot, 0x67) == 334);
            CHECK(s.ships.u16(slot, 0x69) == 124);
            CHECK(s.ships.u16(slot, 0x74) == 0xFFFF);
        }
        CHECK(s.num_ships == 6);
        // No third record: the order is refused and nothing changes; dropping a queued ship frees its record for it.
        const TurnState full = s;
        CHECK(apply_command(s, rules, queue({-104, -105, -50, -1, -1, -1, -1})).refusal ==
              CommandRefusal::no_free_ship);
        CHECK(same_tables(s, full));
        REQUIRE(apply_command(s, rules, queue({-104, -50, -1, -1, -1, -1, -1})).ok());
        CHECK(queue_of(s)[1] == -105);  // the record the order releases is the first free one again: slot 5
        CHECK(s.ships.u8(5, 0x64) == 6);
    }
    SECTION("the automatic designs write the support design into design slot 5 and need their technology") {
        TurnState s = small_state();
        s.ships.w8(4, 0x63, kPlayer);
        s.players.w16(kPlayer, 0x324, 1);
        s.players.w8(kPlayer, 0x5A0, 1);
        CHECK(apply_command(s, rules, queue({-12, -1, -1, -1, -1, -1, -1})).refusal ==
              CommandRefusal::item_not_available);
        s.players.w8(kPlayer, 0x140, 3);  // colony ship technology
        REQUIRE(apply_command(s, rules, queue({-12, -1, -1, -1, -1, -1, -1})).ok());
        CHECK(queue_of(s)[0] == -104);
        CHECK(s.ships.u8(4, 0x64) == 6);
        CHECK(s.ships.u8(4, 0x11) == 1);  // kind 1: colony ship
        CHECK(s.players.u8(kPlayer, 0x515 + 0x11) == 1);
        CHECK(s.ships.u16(4, 0x5E) == 334);  // 500 BC less the government's discount (government 0)
        s.players.w8(kPlayer, 0x184, 3);     // outpost ship technology
        s.ships.w8(5, 0x63, kPlayer);
        REQUIRE(apply_command(s, rules, queue({-104, -17, -1, -1, -1, -1, -1})).ok());
        CHECK(s.ships.u8(5, 0x11) == 4);
        CHECK(s.ships.u16(5, 0x5E) == 67);
    }
    SECTION("a refit takes the design into the ship, marks it being refitted and needs the popups' conditions") {
        TurnState s = small_state();
        s.players.w16(kPlayer, 0x324, 1);  // one design, a shipyard
        s.players.w8(kPlayer, 0x5A0, 1);
        const char name[] = "Raider";
        for (std::size_t i = 0; i < sizeof(name); ++i) {
            s.players.w8(kPlayer, 0x326 + static_cast<int>(i), static_cast<std::uint8_t>(name[i]));
        }
        s.players.w8(kPlayer, 0x326 + 0x10, 1);  // hull class 1
        s.players.w8(kPlayer, 0x326 + 0x5C, 7);
        s.ships.w8(4, 0x63, kPlayer);  // an old ship of the empire in orbit at the colony's star (star 0)
        s.ships.w8(4, 0x5D, kPlayer);
        s.num_ships = 5;
        s.ships.w8(4, 0x64, 0);
        s.ships.w16(4, 0x65, 0);
        s.ships.w8(4, 0x10, 1);
        s.ships.w8(4, 0x5C, 3);
        s.ships.w16(4, 0x5E, 50);
        s.ships.w16(4, 0x74, 0xFFFF);
        const auto refit_queue = [&](int ship, int slot, bool pool = false) {
            SetBuildQueue order{.colony = kColony,
                                .items = {static_cast<std::int16_t>(-(ship + 100)), -1, -1, -1, -1, -1, -1},
                                .autobuild = false,
                                .refits = {{.ship = static_cast<std::uint16_t>(ship),
                                            .design_slot = static_cast<std::uint8_t>(slot),
                                            .officer_to_pool = pool}}};
            return Command{.player = kPlayer, .order = order};
        };
        // Without the two technologies behind REFIT the order is refused and nothing changes.
        const TurnState before = s;
        CHECK(apply_command(s, rules, refit_queue(4, 0)).refusal == CommandRefusal::bad_refit);
        CHECK(same_tables(s, before));
        s.players.w8(kPlayer, 0xDA, 3);
        s.players.w8(kPlayer, 0xDB, 3);
        s.ships.w8(4, 0x5C, 0x2C);  // the special unit cannot be refitted
        CHECK(apply_command(s, rules, refit_queue(4, 0)).refusal == CommandRefusal::bad_refit);
        s.ships.w8(4, 0x5C, 3);
        s.ships.w8(4, 0x5D, kPlayer + 1);  // a captured ship cannot either
        CHECK(apply_command(s, rules, refit_queue(4, 0)).refusal == CommandRefusal::bad_refit);
        s.ships.w8(4, 0x5D, kPlayer);
        CHECK(apply_command(s, rules, refit_queue(4, 1)).refusal == CommandRefusal::bad_refit);  // empty slot
        s.ships.w8(4, 0x10, 0);                                                                  // another hull class
        CHECK(apply_command(s, rules, refit_queue(4, 0)).refusal == CommandRefusal::bad_refit);
        s.ships.w8(4, 0x10, 1);
        s.ships.w8(4, 0x64, 6);  // already waiting in a queue
        CHECK(apply_command(s, rules, refit_queue(4, 0)).refusal == CommandRefusal::bad_refit);
        s.ships.w8(4, 0x64, 0);
        // A design made on the design screen for this ship goes with the order (#246) instead of a slot's one.
        {
            TurnState own = s;
            Command c = refit_queue(4, 0);
            auto& refit = std::get<SetBuildQueue>(c.order).refits[0];
            refit.design = DesignSpec{};
            refit.design->name = "Own";
            refit.design->hull = 1;
            refit.design->picture = 9;
            CHECK(to_text(c) == "build-queue 0 0 0 -104 -1 -1 -1 -1 -1 -1 refit-design 4 0 1:9:0:0///Own");
            const auto back = parse_command(to_text(c));
            REQUIRE(back.has_value());
            CHECK(*back == c);
            REQUIRE(apply_command(own, rules, c).ok());
            CHECK(own.ships.u8(4, 0x64) == 4);
            CHECK(own.ships.u8(4, 0x00) == 'O');
            CHECK(own.ships.u8(4, 0x5C) == 9);
            CHECK(own.players.u8(kPlayer, 0x515) == 'O');
            CHECK(own.players.u8(kPlayer, 0x326) == 'R');  // the five slots stay
            refit.design->hull = 2;                        // a refit keeps the hull class
            refit.design->picture = 17;
            const TurnState was = s;
            CHECK(apply_command(s, rules, c).refusal == CommandRefusal::bad_refit);
            CHECK(same_tables(s, was));
        }
        {
            // A refit that was ordered and taken out of the queue again: the ship is refitted and lost.
            TurnState lost = s;
            Command c = refit_queue(4, 0);
            std::get<SetBuildQueue>(c.order).items[0] = kQueueTradeGoods;
            REQUIRE(apply_command(lost, rules, c).ok());
            CHECK(queue_of(lost)[0] == kQueueTradeGoods);
            CHECK(lost.ships.u8(4, 0x64) == 5);  // the record is free
            CHECK(lost.ships.u16(4, 0x65) == 0xFFFF);
            CHECK(lost.ships.u8(4, 0x00) == 'R');
            CHECK(lost.players.u8(kPlayer, 0x515) == 'R');
            // fix.colony.refit_taken_back (#996): nothing at all happens to the ship, its officer or the designs.
            TurnRules kept = rules;
            kept.small.fix_refit_taken_back = true;
            TurnState back = s;
            back.ships.w8(4, 0x71, 3);  // an experienced crew
            TurnState plain = back;
            REQUIRE(apply_command(back, kept, c).ok());
            Command without = c;
            std::get<SetBuildQueue>(without.order).refits.clear();
            REQUIRE(apply_command(plain, kept, without).ok());
            CHECK(same_tables(back, plain));
            CHECK(back.ships.u8(4, 0x64) == 0);
            CHECK(back.ships.u8(4, 0x5C) == 3);
            CHECK(back.ships.u8(4, 0x71) == 3);
            // A refit that stays in the queue is ordered as ever.
            REQUIRE(apply_command(back, kept, refit_queue(4, 0)).ok());
            CHECK(back.ships.u8(4, 0x64) == 4);
            // Ordered before and taken out now: the ship is lost, with the rule as without it.
            REQUIRE(apply_command(back, kept, without).ok());
            CHECK(back.ships.u8(4, 0x64) == 5);
        }
        {
            // The same ship twice in one order would count as two free records.
            const TurnState was = s;
            Command c = refit_queue(4, 0);
            auto& order = std::get<SetBuildQueue>(c.order);
            order.refits.push_back(order.refits[0]);
            order.items = {-50, -50, -1, -1, -1, -1, -1};
            CHECK(apply_command(s, rules, c).refusal == CommandRefusal::bad_refit);
            CHECK(same_tables(s, was));
        }
        TurnState cheap = s;
        cheap.ships.w16(4, 0x5E, 20);
        REQUIRE(apply_command(s, rules, refit_queue(4, 0)).ok());
        CHECK(queue_of(s)[0] == -104);
        CHECK(s.ships.u8(4, 0x64) == 4);  // being refitted
        CHECK(s.ships.u8(4, 0x00) == 'R');
        CHECK(s.ships.u8(4, 0x5C) == 7);             // the design's bytes
        CHECK(s.players.u8(kPlayer, 0x515) == 'R');  // design slot 5 holds the chosen design
        CHECK(s.ships.u8(4, 0x63) == kPlayer);
        // The price (docs/re/ship-design.md section 11, #1194): a new ship costs 47, the empty hull of 70 less the
        // discount of government 0. This one had cost 50, so the least counts, a quarter of the hull; one that had cost
        // 20 pays twice the difference.
        CHECK(s.ships.u16(4, 0x5E) == 17);
        REQUIRE(apply_command(cheap, rules, refit_queue(4, 0)).ok());
        CHECK(cheap.ships.u16(4, 0x5E) == 54);
        // The text form carries the refit and parses back to the same command.
        const Command again = refit_queue(7, 3, true);
        CHECK(to_text(again) == "build-queue 0 0 0 -107 -1 -1 -1 -1 -1 -1 refit 7 3 1");
        const auto parsed = parse_command(to_text(again));
        REQUIRE(parsed.has_value());
        CHECK(*parsed == again);
    }
    SECTION("fix.colony.bought_item_locked: a bought first item stays first; a refused order changes nothing (#719)") {
        TurnState s = small_state();
        REQUIRE(apply_command(s, rules, buy()).ok());
        TurnRules fixed = rules;
        fixed.small.fix_bought_item_locked = true;
        const TurnState before = s;
        CHECK(apply_command(s, fixed, queue({kQueueTradeGoods, kQueueSpy, -1, -1, -1, -1, -1})).refusal ==
              CommandRefusal::bought_item_locked);
        CHECK(apply_command(s, fixed, queue({-1, -1, -1, -1, -1, -1, -1})).refusal ==
              CommandRefusal::bought_item_locked);
        CHECK(same_tables(s, before));
        // Classic "None": the other item stands first and has the production that was bought.
        TurnState none = s;
        const int bought = none.colonies.u16(kColony, 0x12C);
        CHECK(bought > 0);
        CHECK(apply_command(none, rules, queue({kQueueTradeGoods, kQueueSpy, -1, -1, -1, -1, -1})).ok());
        CHECK(none.colonies.u16(kColony, 0x115) == static_cast<std::uint16_t>(kQueueTradeGoods));
        CHECK(none.colonies.u16(kColony, 0x12C) == bought);
        CHECK(apply_command(s, fixed, queue({kQueueSpy, kQueueTradeGoods, -1, -1, -1, -1, -1})).ok());
        CHECK_FALSE(
            build_screen_view(s, fixed, kPlayer, kColony)->bought_gone);  // more: colony_faults_test.cpp (#1180)
        CHECK(build_screen_view(s, fixed, kPlayer, kColony)->bought_locked);
        CHECK_FALSE(build_screen_view(s, rules, kPlayer, kColony)->bought_locked);
    }
    SECTION("fix.colony.repeat_cancel_after_purchase: the repeat of a bought item cannot be cancelled") {
        TurnState s = small_state();
        REQUIRE(apply_command(s, rules, queue({kQueueSpy, kQueueRepeat, -1, -1, -1, -1, -1})).ok());
        REQUIRE(apply_command(s, rules, buy()).ok());
        TurnRules fixed = rules;
        fixed.small.fix_repeat_cancel_after_purchase = true;
        // Classic "None": cancelling the repeat is allowed (the original's exploit).
        TurnState none = s;
        CHECK(apply_command(none, rules, queue({kQueueSpy, -1, -1, -1, -1, -1, -1})).ok());
        // With the fix the order is refused and changes nothing; keeping the repeat is still fine.
        const TurnState before = s;
        CHECK(apply_command(s, fixed, queue({kQueueSpy, -1, -1, -1, -1, -1, -1})).refusal ==
              CommandRefusal::bought_item_locked);
        CHECK(same_tables(s, before));
        CHECK(apply_command(s, fixed, queue({kQueueSpy, kQueueRepeat, kQueueTradeGoods, -1, -1, -1, -1})).ok());
        // The build screen knows it, only with the fix on (#693).
        CHECK(build_screen_view(s, fixed, kPlayer, kColony)->repeat_locked);
        CHECK_FALSE(build_screen_view(s, rules, kPlayer, kColony)->repeat_locked);
        // Without a purchase the repeat can be cancelled with the fix on too.
        TurnState fresh = small_state();
        REQUIRE(apply_command(fresh, fixed, queue({kQueueSpy, kQueueRepeat, -1, -1, -1, -1, -1})).ok());
        CHECK(apply_command(fresh, fixed, queue({kQueueSpy, -1, -1, -1, -1, -1, -1})).ok());
    }
}

// ---- colony jobs ----

// A command that moves a colonist to another job.
Command jobs(int pop, int job, int colony = kColony) {
    return {.player = kPlayer,
            .order = MoveColonists{.colony = static_cast<std::uint16_t>(colony),
                                   .pop = static_cast<std::uint8_t>(pop),
                                   .job = static_cast<std::uint8_t>(job)}};
}

// The 32-bit record of colonist `k`.
std::uint32_t pop_word(const TurnState& s, int k) {
    return s.colonies.u32(kColony, 0x0C + 4 * k);
}

TEST_CASE("commands: colonists move between jobs as clicks on the colony screen do", "[commands]") {
    const TurnRules rules = classic_rules();
    TurnState s = small_state();
    // pops: 0, 1 workers; 2, 3 scientists (identical pairs)
    s.colonies.w32(kColony, 0x0C + 8, 0x200 | (2U << 7));
    s.colonies.w32(kColony, 0x0C + 12, 0x200 | (2U << 7));
    SECTION("the colonist and the identical ones after it move together") {
        const auto result = apply_command(s, rules, jobs(2, 1));
        REQUIRE(result.ok());
        CHECK(pop_word(s, 2) == (0x200U | (1U << 7)));
        CHECK(pop_word(s, 3) == (0x200U | (1U << 7)));
        CHECK(pop_word(s, 0) == (0x200U | (1U << 7)));
    }
    SECTION("only identical colonists after the clicked one are taken") {
        REQUIRE(apply_command(s, rules, jobs(1, 2)).ok());  // worker 1 (not worker 0) goes to the scientists
        CHECK(pop_word(s, 0) == (0x200U | (1U << 7)));
        CHECK(pop_word(s, 1) == (0x200U | (2U << 7)));
        CHECK((pop_word(s, 2) >> 7 & 3U) == 2U);
    }
    SECTION("farming needs a planet that grows food") {
        const TurnState before = s;
        const auto result = apply_command(s, rules, jobs(2, 0));
        CHECK(result.refusal == CommandRefusal::no_food_here);
        CHECK(same_tables(s, before));
        s.colonies.w8(kColony, 0xE0, 0xFF);
        CHECK(apply_command(s, rules, jobs(2, 0)).ok());
        CHECK((pop_word(s, 3) >> 7 & 3U) == 0U);
    }
    SECTION("kind 9 cannot be picked up, kind 8 keeps its job, every colonist keeps one working bit") {
        s.colonies.w32(kColony, 0x0C, 0x200 | 9U);
        CHECK(apply_command(s, rules, jobs(0, 1)).refusal == CommandRefusal::pop_locked);
        s.colonies.w32(kColony, 0x0C, 0x200 | 8U);
        CHECK(apply_command(s, rules, jobs(0, 2)).refusal == CommandRefusal::pop_locked);
        CHECK(apply_command(s, rules, jobs(0, 0)).ok());  // its own job again: re-employed, no change
        CHECK(pop_word(s, 0) == (0x200U | 8U));
    }
    SECTION("refusals") {
        CHECK(apply_command(s, rules, jobs(4, 1)).refusal == CommandRefusal::bad_pop);
        CHECK(apply_command(s, rules, jobs(0, 3)).refusal == CommandRefusal::bad_pop);
        CHECK(apply_command(s, rules, jobs(0, 1, 5)).refusal == CommandRefusal::unknown_colony);
        Command other = jobs(0, 1);
        other.player = 1;
        CHECK(apply_command(s, rules, other).refusal == CommandRefusal::not_owner);
    }
    SECTION("the text form") {
        CHECK(to_text(jobs(2, 1)) == "jobs 0 0 2 1");
        const auto parsed = parse_command("jobs 0 0 2 1");
        REQUIRE(parsed.has_value());
        CHECK(*parsed == jobs(2, 1));
        CHECK(!parse_command("jobs 0 0 2 7").has_value());
    }
}

// ---- research choice ----

TEST_CASE("commands: the research choice offers what the box lists and nothing else", "[commands]") {
    const TurnRules rules = classic_rules();
    TurnState s = small_state();
    const int field = rules.research.column_chain_start[1];  // column 2
    const int app = rules.research.field_apps[static_cast<std::size_t>(field)][0];
    s.players.w8(kPlayer, 0xC4 + field, 2);
    s.players.w8(kPlayer, 0x117 + app, 1);
    const auto choose = [&](int f, int a) {
        return Command{
            .player = kPlayer,
            .order = ChooseResearch{.field = static_cast<std::uint8_t>(f), .app = static_cast<std::uint16_t>(a)}};
    };
    SECTION("a listed field and app becomes the target; the points stay") {
        s.players.w32(kPlayer, 0x1EB, 777);
        REQUIRE(apply_command(s, rules, choose(field, app)).ok());
        CHECK(s.players.u8(kPlayer, 0x321) == field);
        CHECK(s.players.u8(kPlayer, 0x322) == app);
        CHECK(s.players.u32(kPlayer, 0x1EB) == 777U);
        // the box lists the current target's field too
        CHECK(apply_command(s, rules, choose(field, app)).ok());
    }
    SECTION("refusals change nothing") {
        const TurnState before = s;
        CHECK(apply_command(s, rules, choose(rules.research.column_chain_start[2], 1)).refusal ==
              CommandRefusal::bad_field);
        CHECK(apply_command(s, rules, choose(field, app + 1)).refusal == CommandRefusal::bad_app);
        Command other = choose(field, app);
        other.player = 7;
        CHECK(apply_command(s, rules, other).refusal == CommandRefusal::unknown_player);
        CHECK(same_tables(s, before));
    }
    SECTION("the text form") {
        CHECK(to_text(choose(55, 66)) == "research 0 55 66");
        const auto parsed = parse_command("research 0 55 66");
        REQUIRE(parsed.has_value());
        CHECK(*parsed == choose(55, 66));
    }
}

// ---- move orders ----

TEST_CASE("commands: ships between two stars obey only with the right communication (#242)", "[commands]") {
    TurnState s = small_state();
    const int ship = 1;
    s.ships.w8(ship, 0x63, kPlayer);
    s.ships.w16(ship, 0x67, 100);  // star 0 stands at 0, 0: 4 parsecs away
    s.ships.w16(ship, 0x69, 0);
    for (const auto& [mode, obeys] : {std::pair{0, true}, {1, false}, {2, true}, {3, false}, {6, false}}) {
        s.ships.w8(ship, 0x64, static_cast<std::uint8_t>(mode));
        CHECK(ship_takes_orders(s, ship) == obeys);
    }
    s.ships.w8(ship, 0x64, 1);
    s.players.w8(kPlayer, 0x117 + 0xB4, 3);
    s.stars.w8(0, 0x3B, 1U << kPlayer);
    CHECK_FALSE(ship_takes_orders(s, ship));  // this one reaches 2 parsecs
    s.ships.w16(ship, 0x67, 60);
    CHECK(ship_takes_orders(s, ship));
    s.ships.w16(ship, 0x67, 150);
    s.stars.w8(0, 0x3C, 1U << 1);
    CHECK_FALSE(ship_takes_orders(s, ship));  // another empire's base
    s.stars.w8(0, 0x3C, 1U << kPlayer);
    CHECK(ship_takes_orders(s, ship));  // 5 parsecs
    s.ships.w16(ship, 0x67, 151);
    CHECK_FALSE(ship_takes_orders(s, ship));
    const CommandResult refused =
        apply_command(s, classic_rules(), Command{.player = kPlayer, .order = MoveShips{.ships = {1}, .star = 0}});
    CHECK(refused.refusal == CommandRefusal::bad_ship);
    s.players.w8(kPlayer, 0x117 + 0x5B, 3);
    CHECK(ship_takes_orders(s, ship));  // the best one: everywhere
}

TEST_CASE("commands: a move order goes through the trip planner", "[commands]") {
    const TurnRules rules = classic_rules();
    TurnState s = small_state();
    s.num_stars = 3;
    s.num_planets = 2;
    // star 0 at the origin (the empire's colony), star 1 two parsecs east, star 2 far away
    s.stars.w16(0, 0xF, 0);
    s.stars.w16(0, 0x11, 0);
    s.stars.w16(1, 0xF, 60);
    s.stars.w16(1, 0x11, 0);
    s.stars.w16(2, 0xF, 3000);
    s.stars.w16(2, 0x11, 0);
    s.stars.w8(0, 0x38, 1);             // colonised by empire 0
    s.players.w16(kPlayer, 0x324, 10);  // ship range
    s.players.w8(kPlayer, 0x5A0, 3);    // parsecs per turn
    s.players.w8(kPlayer, 0x59F, 1);
    for (const int sh : {1, 2}) {
        s.ships.w8(sh, 0x63, kPlayer);
        s.ships.w8(sh, 0x64, 0);
        s.ships.w16(sh, 0x65, 0);
        s.ships.w16(sh, 0x67, 0);
        s.ships.w16(sh, 0x69, 0);
    }
    s.ships.w8(3, 0x63, 1);
    s.ships.w8(3, 0x64, 0);
    const auto go = [&](std::vector<std::uint16_t> ships, int star, int planet = -1) {
        return Command{.player = kPlayer,
                       .order = MoveShips{.ships = std::move(ships),
                                          .star = static_cast<std::uint8_t>(star),
                                          .colonise_planet = static_cast<std::int16_t>(planet)}};
    };
    SECTION("the ships get the order the planner plans") {
        const auto result = apply_command(s, rules, go({1, 2}, 1));
        INFO(result.message);
        REQUIRE(result.ok());
        for (const int sh : {1, 2}) {
            CHECK(s.ships.u8(sh, 0x64) == 2);
            CHECK(s.ships.u16(sh, 0x65) == 1001);
        }
        CHECK(s.ships.u8(0, 0x64) == 5);  // untouched
    }
    SECTION("a trip beyond the supply range is refused and nothing changes") {
        const TurnState before = s;
        const auto result = apply_command(s, rules, go({1}, 2));
        CHECK(result.refusal == CommandRefusal::trip_refused);
        CHECK(same_tables(s, before));
    }
    SECTION("ships of another empire, free slots, split groups and unknown stars are refused") {
        CHECK(apply_command(s, rules, go({3}, 1)).refusal == CommandRefusal::bad_ship);
        CHECK(apply_command(s, rules, go({0}, 1)).refusal == CommandRefusal::bad_ship);
        CHECK(apply_command(s, rules, go({}, 1)).refusal == CommandRefusal::no_ships);
        CHECK(apply_command(s, rules, go({1}, 9)).refusal == CommandRefusal::bad_star);
        s.ships.w16(2, 0x67, 30);
        CHECK(apply_command(s, rules, go({1, 2}, 1)).refusal == CommandRefusal::bad_ship);
        CHECK(apply_command(s, rules, go({1, 1}, 1)).refusal == CommandRefusal::bad_ship);
    }
    SECTION("the planner's answer without an order (the fleet panel's hover readout)") {
        const TurnState before = s;
        const auto near = plan_move(s, rules, kPlayer, {1, 2}, 1);
        REQUIRE(near.has_value());
        CHECK(near->ok);
        CHECK(near->eta == 1);
        const auto far = plan_move(s, rules, kPlayer, {1}, 2);
        REQUIRE(far.has_value());
        CHECK(!far->ok);
        CHECK(far->out_of_range);
        CHECK(far->range_gap > 0);
        CHECK(!far->blocked);
        CHECK(!plan_move(s, rules, kPlayer, {3}, 1).has_value());  // another empire's ship
        CHECK(!plan_move(s, rules, kPlayer, {}, 1).has_value());
        CHECK(!plan_move(s, rules, kPlayer, {1}, 9).has_value());
        CHECK(same_tables(s, before));    // nothing was ordered
        s.players.w8(kPlayer, 0x5A0, 0);  // no drive: not ok, and not the range's fault
        const auto stuck = plan_move(s, rules, kPlayer, {1}, 1);
        REQUIRE(stuck.has_value());
        CHECK(!stuck->ok);
        CHECK(stuck->no_drive);
    }
    SECTION("the figures of a ship are the planner's and leave the tables as they were (#170)") {
        s.players.w8(kPlayer, 0x5A0, 4);
        s.players.w16(kPlayer, 0x324, 5);
        s.ships.w8(1, 0x10, 3);  // hull class
        s.ships.w8(1, 0x80, 0);
        const TurnState before = s;
        const ShipTravel t = ship_travel(s, rules, 1);
        CHECK(t.speed == 4);
        CHECK(t.range == 5);
        CHECK(t.command == 4);
        CHECK(same_tables(s, before));
        s.ships.w8(1, 0x80, 1);  // built in this turn
        CHECK(ship_travel(s, rules, 1).command == 0);
    }
    SECTION("the colonise order is stored with the planet") {
        s.ships.w8(1, 0x11, 1);  // a colony ship
        CHECK(apply_command(s, rules, go({1, 2}, 1, 1)).refusal == CommandRefusal::bad_ship);
        CHECK(apply_command(s, rules, go({1}, 1, 1)).refusal == CommandRefusal::bad_planet);  // planet 1 is at star 0
        s.planets.w8(1, 2, 1);
        REQUIRE(apply_command(s, rules, go({1}, 1, 1)).ok());
        CHECK(s.ships.u16(1, 0x24) == 1);
        CHECK(s.ships.u16(1, 0x1C) == 1);
    }
    SECTION("the text form") {
        CHECK(to_text(go({1, 2}, 1, -1)) == "move 0 1 -1 1 2");
        const auto parsed = parse_command("move 0 1 4 7");
        REQUIRE(parsed.has_value());
        CHECK(*parsed == go({7}, 1, 4));
        CHECK(!parse_command("move 0 1 4").has_value());
    }
}

TEST_CASE("build screen view: the lists, the facts and the numbers of a colony", "[commands][build]") {
    const TurnRules rules = classic_rules();
    TurnState s = small_state();
    s.colonies.w16(kColony, 0x125, 40);  // progress
    s.colonies.w8(kColony, 0xF0, 1);     // industry upkeep
    const auto v = build_screen_view(s, rules, kPlayer, kColony);
    REQUIRE(v.has_value());
    CHECK(v->colony == kColony);
    CHECK(v->planet_place == 1);
    CHECK(v->queue[0] == kQueueSpy);
    CHECK(v->industry == 6);
    CHECK(v->industry_upkeep == 1);
    CHECK(v->progress == 40);
    CHECK(!v->autobuild);
    CHECK(v->bought == 0);
    CHECK(v->treasury == 1000);
    CHECK(v->free_planets == 1);  // the second planet of the star
    // The spy costs 100 here; trade goods and housing nothing; the spy and the freighters are offered.
    REQUIRE(v->find_facts(kQueueSpy) != nullptr);
    CHECK(v->find_facts(kQueueSpy)->cost == 100);
    CHECK(v->find_facts(kQueueTradeGoods)->cost == 0);
    bool spy = false;
    for (const BuildListEntry& e : v->ships) {
        spy = spy || e.code == kQueueSpy;
        CHECK(e.code != kQueueFreighters);  // no freighter technology in the hand-made state
    }
    CHECK(spy);
    CHECK(v->design_buttons == false);
    CHECK(!v->refit_known);
    CHECK(v->building_ids.empty());  // no building technology
    // REFIT needs both technologies at player +0xDA and +0xDB.
    s.players.w8(kPlayer, 0xDA, 3);
    CHECK(!build_screen_view(s, rules, kPlayer, kColony)->refit_known);
    s.players.w8(kPlayer, 0xDB, 3);
    CHECK(build_screen_view(s, rules, kPlayer, kColony)->refit_known);
}

TEST_CASE("build screen view: refusals name the colony; the buy preview changes nothing", "[commands][build]") {
    const TurnRules rules = classic_rules();
    TurnState s = small_state();
    CHECK(!build_screen_view(s, rules, 1, kColony).has_value());  // not the viewer's colony
    CHECK(!build_screen_view(s, rules, kPlayer, 7).has_value());  // no such colony
    const TurnState before = s;
    const CommandResult r = preview_buy(s, rules, kPlayer, kColony);
    REQUIRE(r.ok());
    CHECK(r.bc == 400);
    CHECK(r.production == 100);
    CHECK(same_tables(s, before));
    s.players.w32(kPlayer, 0x32, 62);
    CHECK(preview_buy(s, rules, kPlayer, kColony).bc == 338);
}

// ---- the colonise question (issue #204, docs/re/colonise-question.md) ----

TEST_CASE("commands: the colonise question after an arrival", "[commands]") {
    const TurnRules rules = classic_rules();
    TurnState s = small_state();
    s.num_stars = 1;
    s.num_planets = 1;
    s.num_ships = 4;
    s.planets.w16(0, 0, 0xFFFF);
    s.planets.w8(0, 2, 0);
    s.planets.w8(0, 4, 3);
    for (int k = 0; k < 5; ++k) {
        s.stars.w16(0, 0x4A + 2 * k, k == 0 ? 0 : 0xFFFF);
    }
    s.stars.w8(0, 0x14, 0xFF);
    s.stars.w8(0, 0x37, kPlayer);  // the turn's controller pass: the empire may settle here
    s.stars.w8(0, 0x34, 1);        // the arrival mark of empire 0
    s.stardate = 35010;
    s.colonies.w8(s.num_colonies, 1, kPlayer);  // a reserved colony slot
    const int ship = 2;
    s.ships.w8(ship, 0x11, 1);
    s.ships.w8(ship, 0x63, kPlayer);
    s.ships.w8(ship, 0x64, 0);
    s.ships.w16(ship, 0x65, 0);
    s.ships.w16(ship, 0x1C, 0);
    s.ships.w16(ship, 0x24, 1);
    const auto answer = [&](bool yes) {
        return Command{.player = kPlayer, .order = ColoniseShip{.ship = ship, .accept = yes}};
    };
    SECTION("the ship asks whether the star was explored before or not; a declined star or one of another empire not") {
        for (const int arrival_mark : {1, 0}) {
            s.stars.w8(0, 0x34, arrival_mark);
            const auto q = next_colonise_question(s, kPlayer);
            REQUIRE(q);
            CHECK(q->ship == ship);
            CHECK(q->planet == 0);
            CHECK(!q->outpost);
        }
        s.stars.w8(0, 0x35, 1);
        CHECK(!next_colonise_question(s, kPlayer));
        CHECK(apply_command(s, rules, answer(true)).refusal == CommandRefusal::bad_ship);
        s.stars.w8(0, 0x35, 0);
        s.stars.w8(0, 0x37, 0xFF);
        CHECK(!next_colonise_question(s, kPlayer));
    }
    SECTION("a ship completed in this turn does not ask, and it counts as an old one once nothing asks") {
        s.ships.w8(ship, 0x80, 1);
        s.players.w8(kPlayer, 0x28, 100);
        s.players.w8(kPlayer, 0x5A1, 0xFF);  // no leader offers itself
        s.stars.w8(0, 0x34, 0);              // and no star report waits
        CHECK(!next_colonise_question(s, kPlayer));
        finish_turn_reports(s, rules);
        CHECK(s.ships.u8(ship, 0x80) == 0);
        CHECK((s.reports_done & 1) != 0);
    }
    SECTION("YES with a colony ship founds the colony and frees the ship") {
        const auto r = apply_command(s, rules, answer(true));
        INFO(r.message);
        REQUIRE(r.ok());
        const int colony = s.planets.u16(0, 0);
        REQUIRE(colony != 0xFFFF);
        CHECK(s.colonies.i8(colony, 0) == kPlayer);
        CHECK(s.colonies.u8(colony, 6) == 0);
        CHECK(s.num_colonies == colony + 1);  // else no turn would look at the colony
        CHECK(s.ships.u8(ship, 0x64) == 5);
        CHECK(s.ships.u16(ship, 0x24) == 0);
        CHECK(s.stars.u8(0, 0x14) == kPlayer);
        CHECK((s.stars.u8(0, 0x34) & 1) != 0);  // the star report is a window of its own (turn_windows_test.cpp)
        CHECK(!next_colonise_question(s, kPlayer));
    }
    SECTION("an order can name every ship of the largest game (#1382)") {
        MoveShips all{.ships = {}, .star = 1};
        for (int i = 0; i < kMostShipSlots; ++i) {
            all.ships.push_back(static_cast<std::uint16_t>(i));
        }
        const Command order{.player = kPlayer, .order = all};
        const std::string text = to_text(order);
        CHECK(text.size() < kMostOrderText);
        const auto read = parse_command(text);
        REQUIRE(read);
        CHECK(*read == order);
    }
    SECTION("YES without a colony record for the empire founds nothing, and the ship asks again (#1382)") {
        for (int c = 0; c < s.colonies.count(); ++c) {
            s.colonies.w8(c, 1, 0xFF);
        }
        const auto r = apply_command(s, rules, answer(true));
        CHECK(r.refusal == CommandRefusal::no_free_colony);
        CHECK(to_string(r.refusal) == "no-free-colony");
        CHECK(s.planets.u16(0, 0) == 0xFFFF);
        CHECK(s.ships.u8(ship, 0x64) == 0);
        CHECK(next_colonise_question(s, kPlayer));
        // The player has read why: the star is done for this turn, and the ship is still there.
        const Command wait{.player = kPlayer, .order = ReadReport{.kind = ReadReport::Kind::no_room, .number = 0}};
        CHECK(to_text(wait) == "read 0 6 0");
        const auto back = parse_command(to_text(wait));
        REQUIRE(back);
        CHECK(*back == wait);
        s.colonies.w8(s.num_colonies, 1, kPlayer);  // with a record left the question wants an answer
        CHECK(apply_command(s, rules, wait).refusal == CommandRefusal::not_possible);
        s.colonies.w8(s.num_colonies, 1, 0xFF);
        CHECK(apply_command(s, rules,
                            {.player = kPlayer, .order = ReadReport{.kind = ReadReport::Kind::no_room, .number = 1}})
                  .refusal == CommandRefusal::bad_star);
        REQUIRE(apply_command(s, rules, wait).ok());
        CHECK(!next_colonise_question(s, kPlayer));
        CHECK(s.ships.u8(ship, 0x64) == 0);
        CHECK(s.ships.u16(ship, 0x1C) == 0);  // its order stays for the next turn
    }
    SECTION("YES with an outpost ship founds a bare outpost record") {
        s.ships.w8(ship, 0x11, 4);
        REQUIRE(next_colonise_question(s, kPlayer).value().outpost);
        REQUIRE(apply_command(s, rules, answer(true)).ok());
        const int colony = s.planets.u16(0, 0);
        REQUIRE(colony != 0xFFFF);
        CHECK(s.colonies.u8(colony, 6) == 1);
        CHECK(s.num_colonies == colony + 1);
        CHECK(s.colonies.u8(colony, 0xA) == 0);
        CHECK(s.colonies.u16(colony, 0x115) == 0xFFFF);
        CHECK(s.colonies.u8(colony, 0x12F) == 4);
        CHECK((s.stars.u8(0, 0x38) & 1) != 0);
        CHECK(s.stars.u8(0, 0x37) == kPlayer);
    }
    SECTION("NO clears the order and keeps the ship in orbit") {
        REQUIRE(apply_command(s, rules, answer(false)).ok());
        CHECK(s.planets.u16(0, 0) == 0xFFFF);
        CHECK(s.ships.u8(ship, 0x64) == 0);
        CHECK(s.ships.u16(ship, 0x1C) == 0xFFFF);
        CHECK(s.ships.u16(ship, 0x24) == 0);
        CHECK((s.stars.u8(0, 0x34) & 1) != 0);
        CHECK((s.stars.u8(0, 0x35) & 1) != 0);
        CHECK((s.colonise_done[0] & 1) != 0);
        CHECK(!next_colonise_question(s, kPlayer));
    }
    SECTION("a refused answer changes nothing") {
        s.planets.w16(0, 0, 3);  // somebody settled the planet meanwhile: the planet choice opens instead
        const TurnState before = s;
        REQUIRE(next_colonise_question(s, kPlayer));
        CHECK(next_colonise_question(s, kPlayer)->planet == kNoColonisePlanet);
        CHECK(apply_command(s, rules, answer(true)).refusal == CommandRefusal::bad_ship);
        CHECK(same_tables(s, before));
    }
    SECTION("the text form round-trips") {
        const auto parsed = parse_command(to_text(answer(true)));
        REQUIRE(parsed);
        CHECK(*parsed == answer(true));
        for (const Command& c : {Command{.player = 1, .order = SettleStar{.star = 7, .planet = -1}},
                                 Command{.player = 1, .order = SettleStar{.star = 7, .planet = 31}},
                                 Command{.player = 1, .order = FoundByShip{.ship = 12, .planet = 31}}}) {
            const auto back = parse_command(to_text(c));
            REQUIRE(back);
            CHECK(*back == c);
        }
        CHECK(!parse_command("settle 0 7"));
        CHECK(!parse_command("found 0 7 -1"));
    }
    SECTION("a turn whose reports are through asks nothing more (a loaded save)") {
        s.reports_done = 1;
        CHECK(!next_colonise_question(s, kPlayer));
    }
    SECTION("a ship without an order opens the planet choice; the choice checks the planet") {
        s.ships.w16(ship, 0x24, 0);
        const auto q = next_colonise_question(s, kPlayer);
        REQUIRE(q);
        CHECK(q->ship == ship);
        CHECK(q->planet == kNoColonisePlanet);
        const auto settle = [](int planet) {
            return Command{.player = kPlayer,
                           .order = SettleStar{.star = 0, .planet = static_cast<std::int16_t>(planet)}};
        };
        CHECK(apply_command(s, rules, answer(true)).refusal == CommandRefusal::bad_ship);
        CHECK(apply_command(s, rules, settle(1)).refusal == CommandRefusal::bad_planet);  // not at this star
        s.planets.w8(0, 4, 2);                                                            // a gas giant or asteroids
        CHECK(apply_command(s, rules, settle(0)).refusal == CommandRefusal::bad_planet);
        s.planets.w8(0, 4, 3);
        const auto r = apply_command(s, rules, settle(0));
        INFO(r.message);
        REQUIRE(r.ok());
        CHECK(s.planets.u16(0, 0) != 0xFFFF);
        CHECK(s.ships.u8(ship, 0x64) == 5);
        CHECK((s.colonise_done[0] & 1) != 0);  // no free planet is left
    }
    SECTION("the fleet panel founds at once, whatever was declined, and only where the empire rules alone") {
        s.stars.w8(0, 0x35, 1);
        const Command found{.player = kPlayer, .order = FoundByShip{.ship = ship, .planet = 0}};
        s.stars.w8(0, 0x37, 1);
        CHECK(apply_command(s, rules, found).refusal == CommandRefusal::bad_star);
        s.stars.w8(0, 0x37, kPlayer);
        REQUIRE(apply_command(s, rules, found).ok());
        const int colony = s.planets.u16(0, 0);
        REQUIRE(colony != 0xFFFF);
        CHECK(s.colonies.u16(colony, 0x115) == 0xFFFF);  // the colony screen did not open: queue and notice as founded
        CHECK(s.colonies.u16(colony, 0x123) == 0xFFD9);
        CHECK(s.num_colonies == colony + 1);
        CHECK(s.ships.u8(ship, 0x64) == 5);
        CHECK(s.colonise_done[0] == 0);
        CHECK(apply_command(s, rules, found).refusal == CommandRefusal::bad_ship);
    }
}

TEST_CASE("commands: a finished colony base asks for its planet or is paid back", "[commands]") {
    const TurnRules rules = classic_rules();
    TurnState s = small_state();  // star 0: the empire's colony on planet 0 and the free planet 1
    constexpr int kBase = 0x136 + 11;
    s.stars.w8(0, 0x37, kPlayer);
    s.stars.w8(0, 0x35, 1);  // declining for ships does not concern a base
    s.num_planets = 2;
    s.stardate = 35010;
    s.planets.w8(1, 4, 3);
    s.players.w32(kPlayer, 0x32, 250);
    s.colonies.w8(s.num_colonies, 1, kPlayer);  // a reserved colony slot
    CHECK(!next_colonise_question(s, kPlayer));
    s.colonies.w8(kColony, kBase, 1);
    const auto q = next_colonise_question(s, kPlayer);
    REQUIRE(q);
    CHECK(q->ship == kNoColoniseShip);
    CHECK(q->planet == kNoColonisePlanet);
    CHECK(q->star == 0);
    CHECK(!q->outpost);
    const auto settle = [&](int planet) {
        return apply_command(
            s, rules,
            Command{.player = kPlayer, .order = SettleStar{.star = 0, .planet = static_cast<std::int16_t>(planet)}});
    };
    SECTION("an inhabited planet is refused, a free one gets the colony and the base is used up") {
        CHECK(settle(0).refusal == CommandRefusal::bad_planet);
        CHECK(s.colonies.u8(kColony, kBase) == 1);
        const auto r = settle(1);
        INFO(r.message);
        REQUIRE(r.ok());
        CHECK(r.bc == 0);
        CHECK(s.planets.u16(1, 0) != 0xFFFF);
        CHECK(s.num_colonies == s.planets.u16(1, 0) + 1);
        CHECK(s.colonies.u8(kColony, kBase) == 0);
        CHECK(s.players.u32(kPlayer, 0x32) == 250);
        CHECK(!next_colonise_question(s, kPlayer));
    }
    SECTION("closing the choice pays half of the cost back") {
        const auto r = settle(-1);
        REQUIRE(r.ok());
        CHECK(r.bc == kColonyBaseRefund);
        CHECK(s.players.u32(kPlayer, 0x32) == 350);
        CHECK(s.colonies.u8(kColony, kBase) == 0);
        CHECK(s.planets.u16(1, 0) == 0xFFFF);
        CHECK(!next_colonise_question(s, kPlayer));
    }
}

// ---- the star name prompt after a landing (issue #205, docs/re/colonise-question.md "The star name prompt") ----

TEST_CASE("commands: naming the star of a new colony", "[commands]") {
    const TurnRules rules = classic_rules();
    TurnState s = small_state();  // star 0: the empire's colony on planet 0 and the free planet 1
    for (int k = 0; k < 15; ++k) {
        s.stars.w8(0, k, k < 3 ? 'O' : 0);
    }
    const auto name = [&](std::string text) {
        return Command{.player = kPlayer, .order = NameStar{.star = 0, .name = std::move(text)}};
    };
    const auto star_name = [&]() {
        std::string out;
        for (int k = 0; k < 15 && s.stars.u8(0, k) != 0; ++k) {
            out.push_back(static_cast<char>(s.stars.u8(0, k)));
        }
        return out;
    };
    SECTION("the only colony of the star: the name is stored, spaces at the ends dropped, the rest of the field 0") {
        const auto r = apply_command(s, rules, name("  New Hope "));
        REQUIRE(r.ok());
        CHECK(star_name() == "New Hope");
        CHECK(s.stars.u8(0, 8) == 0);
        CHECK(s.stars.u8(0, 14) == 0);
    }
    SECTION("a name of 14 characters fits, 15 do not; empty and non-printable names are refused") {
        CHECK(apply_command(s, rules, name("ABCDEFGHIJKLMN")).ok());
        CHECK(apply_command(s, rules, name("ABCDEFGHIJKLMNO")).refusal == CommandRefusal::bad_name);
        CHECK(apply_command(s, rules, name("   ")).refusal == CommandRefusal::bad_name);
        CHECK(apply_command(s, rules, name("A\tB")).refusal == CommandRefusal::bad_name);
        CHECK(star_name() == "ABCDEFGHIJKLMN");
    }
    SECTION("a second colonised body, another empire's colony or a bad star: refused, nothing changes") {
        s.planets.w16(1, 0, 1);
        s.colonies.w8(1, 0, kPlayer);
        CHECK(apply_command(s, rules, name("Two")).refusal == CommandRefusal::not_allowed);
        s.planets.w16(1, 0, 0xFFFF);
        s.colonies.w8(kColony, 0, 1);
        CHECK(apply_command(s, rules, name("Theirs")).refusal == CommandRefusal::not_allowed);
        CHECK(apply_command(s, rules, Command{.player = kPlayer, .order = NameStar{.star = 7, .name = "X"}}).refusal ==
              CommandRefusal::bad_star);
        CHECK(star_name() == "OOO");
    }
    SECTION("text form: the name is the rest of the line") {
        CHECK(to_text(name("New Hope")) == "name-star 0 0 New Hope");
        const auto back = parse_command("name-star 0 3 Two  Words ");
        REQUIRE(back.has_value());
        const auto& order = std::get<NameStar>(back->order);
        CHECK(order.star == 3);
        CHECK(order.name == "Two  Words");
        CHECK(parse_command("name-star 0 3").error().find("needs 3 words") != std::string::npos);
        // A letter of a game that went on with other data (#2149): the journal holds ASCII only.
        const Command far = name("No 1 M\xFCll");
        CHECK(to_text(far) == "name-star-signs 0 0 No%201%20M%FCll");
        CHECK(parse_command(to_text(far)).value() == far);
        CHECK(apply_command(s, rules, far).ok());
        CHECK(star_name() == "No 1 M\xFCll");
        CHECK(parse_command(to_text(name(" x"))).value() == name(" x"));
        CHECK_FALSE(parse_command("name-star-signs 0 0 M%F").has_value());
        CHECK_FALSE(parse_command("name-star-signs 0 0").has_value());
    }
}

TEST_CASE("commands: the tax rate takes the six values of the tax box and recalculates the empire", "[commands]") {
    const TurnRules rules = classic_rules();
    TurnState s = small_state();
    const auto tax = [&](int percent) {
        return apply_command(s, rules,
                             {.player = kPlayer, .order = SetTaxRate{.percent = static_cast<std::uint8_t>(percent)}});
    };
    s.planets.w8(0, 0x0A, 4);  // rich in minerals
    s.colonies.w8(kColony, 0x0A, 12);
    for (int k = 4; k < 12; ++k) {
        s.colonies.w32(kColony, 0x0C + 4 * k, s.colonies.u32(kColony, 0x0C));
    }
    REQUIRE(tax(0).ok());
    const int income = s.players.i16(kPlayer, 0xB2);
    const int industry = s.players.i16(kPlayer, 0xAA);
    REQUIRE(industry > 0);
    for (int percent = 10; percent <= kTaxRateMax; percent += kTaxRateStep) {
        const CommandResult r = tax(percent);
        INFO(r.message);
        REQUIRE(r.ok());
        CHECK(s.players.u8(kPlayer, 0x31) == percent);
    }
    // Half of the industry became money at once, without a turn.
    CHECK(s.players.i16(kPlayer, 0xB2) > income);
    CHECK(s.players.i16(kPlayer, 0xAA) < industry);

    const TurnState before = s;
    for (const int wrong : {5, 60, 100, 255}) {
        CHECK(tax(wrong).refusal == CommandRefusal::bad_tax_rate);
    }
    CHECK(apply_command(s, rules, {.player = 5, .order = SetTaxRate{.percent = 10}}).refusal ==
          CommandRefusal::unknown_player);
    CHECK(same_tables(s, before));
}

TEST_CASE("commands: only freighters that carry no colonists can be scrapped", "[commands]") {
    const TurnRules rules = classic_rules();
    TurnState s = small_state();
    s.players.w16(kPlayer, 0x36, 20);
    s.players.w16(kPlayer, 0x40, 2);  // two colonists on their way take ten
    CHECK(freighters_to_scrap(s, kPlayer) == 10);
    CHECK(freighters_to_scrap(s, 7) == 0);
    const TurnState before = s;
    const auto scrap = [&](std::uint16_t count) {
        return apply_command(s, rules, {.player = kPlayer, .order = ScrapFreighters{.count = count}});
    };
    CHECK(scrap(0).refusal == CommandRefusal::bad_freighters);
    CHECK(scrap(11).refusal == CommandRefusal::bad_freighters);
    CHECK(same_tables(s, before));
    REQUIRE(scrap(4).ok());
    CHECK(s.players.i16(kPlayer, 0x36) == 16);
    CHECK(freighters_to_scrap(s, kPlayer) == 6);
    CHECK(s.players.u32(kPlayer, 0x32) == before.players.u32(kPlayer, 0x32));  // nothing is paid back
}

TEST_CASE("commands: the text form of the map panel's orders", "[commands]") {
    const Command tax{.player = 2, .order = SetTaxRate{.percent = 30}};
    const Command scrap{.player = 0, .order = ScrapFreighters{.count = 21}};
    CHECK(to_text(tax) == "tax 2 30");
    CHECK(to_text(scrap) == "scrap-freighters 0 21");
    for (const Command& c : {tax, scrap}) {
        const auto back = parse_command(to_text(c));
        REQUIRE(back.has_value());
        CHECK(*back == c);
    }
    CHECK(parse_command("tax 0").error().find("needs 2 words") != std::string::npos);
    CHECK(parse_command("tax 0 300").error().find("tax rate \"300\"") != std::string::npos);
    CHECK(parse_command("scrap-freighters 0 x").error().find("freighters \"x\"") != std::string::npos);
}

TEST_CASE("command summary: its parts add up to the empire's recalculated record", "[commands]") {
    const TurnRules rules = classic_rules();
    TurnState s = small_state();
    const auto build = [&](int colony, int building) { s.colonies.w8(colony, 0x136 + building, 1); };
    build(kColony, 8);                // a base of the middle size
    s.players.w8(kPlayer, 0x89F, 3);  // the government with the bonus
    s.leaders.w8(3, 0x3A, kPlayer);
    s.leaders.w8(3, 0x39, 1);
    s.leaders.w8(3, 0x27, 4);
    const auto ship = [&](int slot, int hull, int kind) {
        s.ships.w8(slot, 0x63, kPlayer);
        s.ships.w8(slot, 0x64, 0);
        s.ships.w8(slot, 0x10, static_cast<std::uint8_t>(hull));
        s.ships.w8(slot, 0x11, static_cast<std::uint8_t>(kind));
        s.ships.w8(slot, 0x80, 0);
    };
    ship(0, 3, 0);
    ship(1, 3, 0);
    ship(2, 5, 0);
    ship(3, 0, 1);
    const TurnState before = s;
    const CommandSummary c = command_summary(s, rules, kPlayer);
    CHECK(same_tables(s, before));
    CHECK(c.middle_bases == 1);
    CHECK(c.small_bases + c.large_bases == 0);
    CHECK(c.officer == 3);
    CHECK(c.officer_points >= 2);
    CHECK(c.government_points == (5 + 2 + c.officer_points) / 2);
    CHECK(c.total == 5 + 2 + c.officer_points + c.government_points);
    CHECK(c.ships == std::array<int, 9>{0, 0, 0, 2, 0, 1, 0, 0, 0});
    CHECK(c.noncombat == 1);
    CHECK(c.used == 2 * 4 + 6 + 1);
    CHECK(c.missing() == std::max(c.used - c.total, 0));
    CHECK(c.maintenance == 10 * c.missing());  // a human pays 10 BC for every missing point

    // The same numbers as the recalculation after an order writes them.
    REQUIRE(apply_command(s, rules, {.player = kPlayer, .order = SetTaxRate{.percent = 10}}).ok());
    CHECK(s.players.i16(kPlayer, 0x3A) == c.total);
    CHECK(s.players.i16(kPlayer, 0x3C) == c.used);
    CHECK(s.players.i16(kPlayer, 0xBC) == c.maintenance);
    CHECK(command_summary(s, rules, 7) == CommandSummary{});
}
