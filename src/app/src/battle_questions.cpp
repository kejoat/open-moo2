// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "battle_questions.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string_view>

#include "event_films.hpp"
#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/colony_state.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/sim/colony_popup.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/battle_dialogs.hpp"
#include "openmoo2/ui/bombing_report_screen.hpp"
#include "openmoo2/ui/ground_screen.hpp"
#include "openmoo2/ui/message_box.hpp"

namespace openmoo2::app {
namespace {

// E strings of the dialogs.
constexpr std::size_t kESelectTitle = 0x45;     // attacker's race, star
constexpr std::size_t kEFleetAtColony = 0x24E;  // the owner also has a colony here: attack that
constexpr std::size_t kENoColonyPlace = 0x24F;  // asteroids, gas giant
constexpr std::size_t kENoColonyPlanet = 0x250;
constexpr std::size_t kEOwnColony = 0x252;
constexpr std::size_t kEOwnFleet = 0x253;
constexpr std::size_t kEDefended = 0x3D;  // planet, attacker's race
constexpr std::size_t kETaken = 0x3E;
constexpr std::size_t kETreatyWords = 0x275;  // + treaty number
// R strings of the question before an attack on a treaty partner.
constexpr std::size_t kRTreatyHeading = 61;
constexpr std::size_t kRTrade = 62;
constexpr std::size_t kRResearch = 63;
constexpr std::size_t kRTribute = 64;
constexpr std::size_t kRRiskWar = 65;

constexpr int kEmpires = 8;
constexpr int kPlayerTreaty = 0x627;
constexpr int kPlayerTrade = 0x62F;
constexpr int kPlayerResearch = 0x637;
constexpr int kPlayerTribute = 0x63F;  // s16 per empire
constexpr int kColonyPlanet = 0x02;
constexpr int kPlanetStar = 0x02;
constexpr std::uint8_t kKindPlanet = 3;

std::string table_text(const formats::StringTable& table, std::size_t number) {
    const auto s = table.at(number);
    return s ? std::string{*s} : std::string{};
}

std::string race_name(const save::SaveFile& game, int player) {
    return player >= 0 && static_cast<std::size_t>(player) < game.players.size()
               ? game.players[static_cast<std::size_t>(player)].race
               : std::string{};
}

std::string planet_name_of(Session& session, const sim::EconomyState& st, int colony) {
    const int planet = st.colonies.i16(colony, kColonyPlanet);
    return printed_planet_name(session, static_cast<std::uint16_t>(st.planets.u8(planet, kPlanetStar)),
                               static_cast<std::uint16_t>(planet));
}

// Everything the target dialog and its notices share; the dialog may be built again (after a NO).
struct TargetSetup {
    std::shared_ptr<const ui::StarSystemPopupArt> art{};
    std::shared_ptr<const ui::NoticeBoxArt> notice{};
    std::shared_ptr<const ui::ConfirmBoxArt> confirm{};
    std::shared_ptr<const render::FontSet> fonts{};
    std::shared_ptr<const formats::StringTable> e{};
    TreatyTexts treaty{};
    sim::StarSystemView system{};
    const sim::EconomyState* tables = nullptr;
    int human = -1;
    std::shared_ptr<ConfirmedAttacks> confirmed{};
    std::function<void(BattleAnswer)> reply{};
};

std::unique_ptr<ui::Screen> target_dialog(const std::shared_ptr<const TargetSetup>& setup);

// The answer to a pick: a refusal's text number, or the target.
struct Picked {
    std::size_t refusal = 0;
    BattleAnswer answer = kNoBattleAnswer;
    int defender = -1;
};

Picked judge_pick(const TargetSetup& s, const ui::TargetPick& pick) {
    const auto& slots = s.system.slots;
    if (pick.kind == ui::TargetPick::Kind::planet) {
        const sim::SystemSlot& slot = slots.at(static_cast<std::size_t>(pick.value));
        if (slot.colony == sim::kNoColony) {
            return {slot.kind == kKindPlanet ? kENoColonyPlanet : kENoColonyPlace, {}, -1};
        }
        if (static_cast<int>(slot.owner) == s.human) {
            return {kEOwnColony, {}, -1};
        }
        // The caller takes the colony and derives the defender from it.
        return {0, {-1, slot.colony}, static_cast<int>(slot.owner)};
    }
    if (pick.value == s.human) {
        return {kEOwnFleet, {}, -1};
    }
    const bool at_home = std::ranges::any_of(slots, [&pick](const sim::SystemSlot& slot) {
        return slot.present && slot.colony != sim::kNoColony && static_cast<int>(slot.owner) == pick.value;
    });
    if (at_home) {
        return {kEFleetAtColony, {}, -1};
    }
    return {0, {pick.value, -1}, pick.value};
}

ui::Transition on_pick(const std::shared_ptr<const TargetSetup>& s, const ui::TargetPick& pick) {
    if (pick.kind == ui::TargetPick::Kind::none) {
        s->reply(kNoBattleAnswer);
        return ui::Transition::pop();
    }
    const Picked p = judge_pick(*s, pick);
    if (p.refusal != 0) {
        return ui::Transition::push(std::make_unique<ui::NoticeBoxScreen>(
            s->notice, s->fonts, table_text(*s->e, p.refusal), ui::kNoticeTextBaseMap));
    }
    const std::pair<int, int> pair{s->human, p.defender};
    if (p.defender >= 0 && p.defender < kEmpires && !s->confirmed->contains(pair)) {
        const std::string warning = treaty_warning(*s->tables, s->human, p.defender, s->treaty);
        if (!warning.empty()) {
            auto box = std::make_unique<ui::ConfirmBoxScreen>(
                s->confirm, s->fonts, warning,
                [s, pair, answer = p.answer](bool yes) {
                    if (yes) {
                        s->confirmed->insert(pair);
                        s->reply(answer);
                    }
                },
                ui::kQuestionTextBase);
            // NO: the dialog opens again.
            box->set_follow_up(
                [s](bool yes) { return yes ? ui::Transition::stay() : ui::Transition::push(target_dialog(s)); });
            return ui::Transition::replace(std::move(box));
        }
    }
    s->reply(p.answer);
    return ui::Transition::pop();
}

std::unique_ptr<ui::Screen> target_dialog(const std::shared_ptr<const TargetSetup>& setup) {
    return std::make_unique<ui::TargetDialog>(setup->art,
                                              [setup](const ui::TargetPick& pick) { return on_pick(setup, pick); });
}

Expected<std::unique_ptr<ui::Screen>, std::string> target_screen(Session& session, const BattleQuestion& q,
                                                                 const save::SaveFile& game,
                                                                 std::shared_ptr<ConfirmedAttacks> confirmed,
                                                                 std::function<void(BattleAnswer)> reply) {
    ui::Assets& assets = *session.assets;
    auto s = std::make_shared<TargetSetup>();
    auto e = assets.e_strings();
    auto r = assets.r_strings();
    auto fonts = assets.fonts();
    auto notice = ui::load_notice_box_art(assets);
    auto confirm = ui::load_confirm_box_art(assets);
    if (!e || !r || !fonts || !notice || !confirm) {
        return Unexpected<std::string>{!e        ? e.error()
                                       : !r      ? r.error()
                                       : !fonts  ? fonts.error()
                                       : !notice ? notice.error()
                                                 : confirm.error()};
    }
    const std::string race = race_name(game, q.human);
    const auto star = static_cast<std::size_t>(q.star);
    if (star >= game.stars.size()) {
        return Unexpected<std::string>{std::format("star {} of {}", q.star, game.stars.size())};
    }
    ui::PopupOptions options;
    options.title_override =
        format_game_text(table_text(**e, kESelectTitle),
                         std::array<FormatArg, 2>{std::string_view{race}, std::string_view{game.stars[star].name}});
    options.ring_cut_now = true;
    auto art = system_box_art(session, game, static_cast<std::uint16_t>(star), static_cast<std::uint16_t>(q.human),
                              std::move(options), &s->system);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    s->art = std::move(*art);
    if (const auto map = assets.font_palette(0)) {
        formats::Vga6Palette palette = (*map)->colours;
        ui::popup_planet_colours(*s->art, palette);
        session.battle_choice_palette = std::make_shared<const formats::Vga6Palette>(palette);
    }
    s->notice = *notice;
    s->confirm = *confirm;
    s->fonts = *fonts;
    s->e = *e;
    s->treaty = {.heading = table_text(**r, kRTreatyHeading),
                 .trade = table_text(**r, kRTrade),
                 .research = table_text(**r, kRResearch),
                 .tribute = table_text(**r, kRTribute),
                 .question = table_text(**r, kRRiskWar)};
    for (std::size_t k = 0; k < s->treaty.treaties.size(); ++k) {
        s->treaty.treaties.at(k) = table_text(**e, kETreatyWords + k);
    }
    s->tables = q.tables;
    s->human = q.human;
    s->confirmed = std::move(confirmed);
    s->reply = std::move(reply);
    return target_dialog(s);
}

Expected<std::unique_ptr<ui::Screen>, std::string> colony_screen(Session& session, const BattleQuestion& q,
                                                                 std::function<void(BattleAnswer)> reply) {
    const sim::EconomyState& st = *q.tables;
    const bool bombing = q.kind == BattleQuestion::Kind::bombing;
    // The hits left are counted by the bombing itself.
    auto choice = std::make_shared<sim::ColonyChoice>(q.choice);
    ui::ColonyPopup::Model model;
    model.view = [choice, &st, record = q.bombing.record] { return sim::colony_popup_view(st, *choice, record); };
    if (bombing) {
        model.drop = [choice, &st, drop = q.bombing.drop, before = q.bombing.hits]() mutable {
            const int left = drop();
            OPENMOO2_LOG_DEBUG("app", "bombing of colony {}: {} hits left, generator {:08x}", choice->colony, left,
                               st.rng.seed());
            if (left >= 0) {
                choice->bombs -= before - left;
                before = left;
            }
            return left;
        };
    }
    model.answer = [reply = std::move(reply)](int answer) { reply({answer, -1}); };
    auto art = ui::load_colony_popup_art(*session.assets, model.view(), planet_name_of(session, st, q.choice.colony));
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    return std::unique_ptr<ui::Screen>{std::make_unique<ui::ColonyPopup>(std::move(*art), std::move(model))};
}

constexpr std::size_t kPlayerRacePicture = 0x25;   // player byte: the race whose pictures the empire uses
constexpr std::size_t kPlayerAltArmour = 0x12F;    // player byte: 3 = the race's other armour pictures and name
constexpr std::size_t kPlayerAltInfantry = 0x1A7;  // the same for the infantry name

constexpr int kLeaderKind = 0x23;            // leader byte: 0 = ship officer, 1 = colony leader
constexpr std::size_t kBlockOfficer = 0x36;  // side block: the officer whose skill helps the side

// The ground combat screen of the invasion (#229): the fight replayed from the sim's own blocks and generator state.
Expected<std::unique_ptr<ui::Screen>, std::string> ground_combat_screen(Session& session, const BattleQuestion& q,
                                                                        const save::SaveFile& game,
                                                                        std::function<void(BattleAnswer)> reply) {
    auto e = session.assets->e_strings();
    auto names = session.assets->tech_names();
    if (!e || !names) {
        return Unexpected<std::string>{!e ? e.error() : names.error()};
    }
    auto view = save::to_colony_view(game, static_cast<std::uint16_t>(q.colony), session.viewer, session.save_name);
    if (!view) {
        return Unexpected<std::string>{view.error().message};
    }
    auto colony_art = ui::load_colony_screen_art(*session.assets, *view);
    if (!colony_art) {
        return Unexpected<std::string>{colony_art.error()};
    }
    const std::array<int, 2> player{sim::ground::word(q.replay.attacker, 0), sim::ground::word(q.replay.defender, 0)};
    const sim::EconomyState& st = *q.tables;
    const auto player_byte = [&](int side, std::size_t offset) -> int {
        const int p = player[static_cast<std::size_t>(side)];
        return p >= 0 && p < kEmpires ? st.players.u8(p, static_cast<int>(offset)) : 0;
    };
    ui::GroundFacts facts{.planet_name = planet_name_of(session, st, q.colony), .race = race_name(game, q.attacker)};
    std::array<ui::GroundSideArt, 2> sides{};
    for (int side = 0; side < 2; ++side) {
        const auto s = static_cast<std::size_t>(side);
        facts.alt_armour_name[s] = player_byte(side, kPlayerAltArmour) == 3;
        facts.alt_infantry_name[s] = player_byte(side, kPlayerAltInfantry) == 3;
        sides[s] = {.colour = static_cast<std::uint8_t>(player_byte(side, save::kPlayerColourOffset) & 7),
                    .race = static_cast<std::uint8_t>(player_byte(side, kPlayerRacePicture)),
                    .alt_armour = facts.alt_armour_name[s],
                    .alt_infantry = facts.alt_infantry_name[s]};
    }
    auto art = ui::load_ground_art(*session.assets, std::move(*colony_art), *view, sides);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    const auto lines_of = [&](const sim::ground::Block& block) {
        const int record = static_cast<std::int8_t>(block[kBlockOfficer]);
        std::string officer;
        if (record > 0 && record < st.leaders.count()) {
            const int level = session.rules ? sim::Economy(*q.tables, session.rules->economy).officer_level(record) : 0;
            officer = ui::ground_officer_name(**e, st.leaders.u8(record, kLeaderKind) == 0, level,
                                              leader_name(st.leaders, record));
        }
        return ui::ground_item_lines(block, **names, **e, officer);
    };
    std::array<std::vector<ui::GroundLine>, 2> lines{lines_of(q.replay.attacker), lines_of(q.replay.defender)};
    OPENMOO2_LOG_DEBUG("app",
                       "ground combat at colony {}: generator {:08x} before the fight, {:08x} when the screen opens",
                       q.colony, q.replay.seed, q.replay.screen_seed);
    // The turn goes on only after the screen: the screen below it asks for the next event when it gets its turn again.
    reply(kNoBattleAnswer);
    return std::unique_ptr<ui::Screen>{std::make_unique<ui::GroundScreen>(
        std::move(*art), ui::ground_texts(**e, facts), std::move(lines), q.replay, [] { return ui::Transition::pop(); },
        [&session](const audio::EffectOrder& order) { session.pending_effects.push_back(order); })};
}

Expected<std::unique_ptr<ui::Screen>, std::string> invasion_notice(Session& session, const BattleQuestion& q,
                                                                   const save::SaveFile& game,
                                                                   std::function<void(BattleAnswer)> reply) {
    if (q.replay.seed != 0 || q.replay.attacker != sim::ground::Block{}) {
        auto screen = ground_combat_screen(session, q, game, reply);
        if (screen) {
            return screen;
        }
        OPENMOO2_LOG_WARN("app", "ground combat screen: {}; showing the notice instead", screen.error());
    }
    auto e = session.assets->e_strings();
    auto fonts = session.assets->fonts();
    auto notice = ui::load_notice_box_art(*session.assets);
    if (!e || !fonts || !notice) {
        return Unexpected<std::string>{!e ? e.error() : !fonts ? fonts.error() : notice.error()};
    }
    const std::string planet = planet_name_of(session, *q.tables, q.colony);
    const std::string race = race_name(game, q.attacker);
    const std::string text =
        format_game_text(table_text(**e, q.won ? kETaken : kEDefended),
                         std::array<FormatArg, 2>{std::string_view{planet}, std::string_view{race}});
    // The turn goes on only after the notice: the screen below it asks for the next event when it gets its turn again.
    reply(kNoBattleAnswer);
    return std::unique_ptr<ui::Screen>{
        std::make_unique<ui::NoticeBoxScreen>(*notice, *fonts, text, ui::kNoticeTextBaseMap)};
}

constexpr std::size_t kHExtraStarDestination = 0x68;  // the invaders' star as a fleet's destination

// The place a battle names: the colony's planet, or the star.
std::string battle_place(Session& session, const BattleQuestion& q, const save::SaveFile& game, int colony, int star) {
    if (colony >= 0) {
        return planet_name_of(session, *q.tables, colony);
    }
    if (star >= 0 && static_cast<std::size_t>(star) < game.stars.size() &&
        !game.stars[static_cast<std::size_t>(star)].name.empty()) {
        return game.stars[static_cast<std::size_t>(star)].name;
    }
    auto h = session.assets->h_strings();
    return h ? extra_star_name(table_text(**h, kHExtraStarDestination)) : std::string{};
}

// E strings of the attacker line of the popup.
constexpr std::size_t kEAttacksColony = 0x30;  // attacker, defender, planet
constexpr std::size_t kEAttacksStar = 0x31;    // attacker, defender, star
constexpr std::size_t kEFleetOf = 0x3A;        // the race of a player attacker
constexpr std::size_t kERaceName = 0x46;       // the race of a player defender
constexpr std::size_t kENonPlayerDefender = 0xA5;
// Non-player attackers by side 8..14 (the default is the last).
constexpr std::array<std::size_t, 7> kENonPlayerSides{0x1FF, 0x202, 0x9F, 0xA0, 0xA1, 0xA2, 0xA3};
constexpr std::size_t kENonPlayerOther = 0xA4;

Expected<std::unique_ptr<ui::Screen>, std::string> attacked_notice(Session& session, const BattleQuestion& q,
                                                                   const save::SaveFile& game,
                                                                   std::function<void(BattleAnswer)> reply) {
    auto e = session.assets->e_strings();
    auto fonts = session.assets->fonts();
    if (!e || !fonts) {
        return Unexpected<std::string>{!e ? e.error() : fonts.error()};
    }
    const std::string place = battle_place(session, q, game, q.colony, q.star);
    if (place.empty()) {
        return Unexpected<std::string>{std::format("the popup for the attack at star {} has no place name", q.star)};
    }
    std::string attacker;
    if (q.attacker >= 0 && q.attacker < kEmpires) {
        const std::string race = race_name(game, q.attacker);
        attacker = format_game_text(table_text(**e, kEFleetOf), std::array<FormatArg, 1>{std::string_view{race}});
    } else {
        const std::size_t k = static_cast<std::size_t>(q.attacker) - 8;
        attacker =
            table_text(**e, q.attacker >= 8 && k < kENonPlayerSides.size() ? kENonPlayerSides[k] : kENonPlayerOther);
    }
    std::string defender;
    if (q.defender >= 0 && q.defender < kEmpires) {
        const std::string race = race_name(game, q.defender);
        defender = format_game_text(table_text(**e, kERaceName), std::array<FormatArg, 1>{std::string_view{race}});
    } else {
        defender = table_text(**e, kENonPlayerDefender);
    }
    const std::string text = format_game_text(
        table_text(**e, q.colony >= 0 ? kEAttacksColony : kEAttacksStar),
        std::array<FormatArg, 3>{std::string_view{attacker}, std::string_view{defender}, std::string_view{place}});
    // The turn goes on only after the popup is closed (the screen below asks for the next event after it).
    reply(kNoBattleAnswer);
    return std::unique_ptr<ui::Screen>{std::make_unique<ui::AttackNoticeScreen>(session.assets.get(), *fonts, text)};
}

// The report's texts from the player's own data: KENTEXT1 messages 18 (title), 19 / 20 (column headings), 21..23 (the
// result), the plural hull class names (tech names 551..556), the base names (542 + class) and the names of the colony
// defences (building names, 295 + id).
constexpr std::size_t kKenTitle = 18, kKenStart = 19, kKenKilled = 20, kKenAttackerWon = 21, kKenDefenderWon = 22,
                      kKenNobodyWon = 23;
constexpr std::size_t kHullSingularName = 542, kHullPluralName = 551;
constexpr std::size_t kBuildingName = 295;
// Colony defence bits in the order the report lists them, and the building each stands for.
constexpr std::array<std::pair<int, std::size_t>, 4> kDefenceRows{{{1, 26}, {2, 27}, {8, 47}, {4, 42}}};

// The names of the sides of a battle: an empire by its race, a monster or the invaders by the text of its number.
Expected<std::function<std::string(int)>, std::string> side_namer(Session& session, const save::SaveFile& game) {
    auto e = session.assets->e_strings();
    if (!e) {
        return Unexpected<std::string>{e.error()};
    }
    // The original names monsters and invaders with English words in every language; the fix takes the data's language.
    bool english = session.assets->language() == 0;
    auto side_texts = *e;
    if (!english && !rule_option_on(session, "fix.ui.battle_report_names")) {
        if (auto words = session.assets->english_e_strings()) {
            side_texts = *words;
            english = true;
        } else {
            OPENMOO2_LOG_WARN("app", "battle report: no English names in the data: {}", words.error());
        }
    }
    return std::function<std::string(int)>{[&game, english, side_texts](int side) {
        return side >= 0 && side < kEmpires
                   ? race_name(game, side)
                   : report_side_name(
                         side, english, [&](std::size_t number) { return table_text(*side_texts, number); });
    }};
}

Expected<ui::CombatReport, std::string> make_report(Session& session, const sim::CombatSummary& s,
                                                    const std::string& place, const save::SaveFile& game) {
    auto namer = side_namer(session, game);
    if (!namer) {
        return Unexpected<std::string>{namer.error()};
    }
    const std::function<std::string(int)>& side_name = *namer;
    auto tech = session.assets->tech_names();
    if (!tech) {
        return Unexpected<std::string>{tech.error()};
    }
    const auto name = [&tech](std::size_t k) { return k < (*tech)->size() ? (**tech)[k] : std::string{}; };
    const auto ken = [&session](std::size_t k) { return session.assets->language_message("KENTEXT1.LBX", k); };
    auto title = ken(kKenTitle);
    auto start = ken(kKenStart);
    auto killed = ken(kKenKilled);
    auto result = ken(s.result > 0 ? kKenAttackerWon : s.result < 0 ? kKenDefenderWon : kKenNobodyWon);
    for (const auto* r : {&title, &start, &killed, &result}) {
        if (!*r) {
            return Unexpected<std::string>{r->error()};
        }
    }
    ui::CombatReport report;
    report.title = *title + place;
    report.attacker = side_name(s.attacker);
    report.defender = side_name(s.defender);
    report.start = *start;
    report.killed = *killed;
    report.result = *result;
    const auto count = [](int n) { return n == 0 ? std::string{"-"} : std::to_string(n); };
    for (std::size_t k = 0; k < 6; ++k) {
        if (s.attacker_start[k] + s.defender_start[k] > 0) {
            report.rows.push_back({name(kHullPluralName + k), count(s.attacker_start[k]), count(s.attacker_killed[k]),
                                   count(s.defender_start[k]), count(s.defender_killed[k])});
        }
    }
    if (s.extra_class >= 0) {
        report.rows.push_back({name(kHullSingularName + static_cast<std::size_t>(s.extra_class)),
                               {},
                               {},
                               "1",
                               s.extra_alive ? "-" : "1"});
    }
    for (const auto& [bit, building] : kDefenceRows) {
        if ((s.flags_start & bit) != 0) {
            report.rows.push_back({name(kBuildingName + building), {}, {}, "1", (s.flags_end & bit) == 0 ? "1" : "-"});
        }
    }
    return report;
}

Expected<std::unique_ptr<ui::Screen>, std::string> report_screen(Session& session, const BattleQuestion& q,
                                                                 const save::SaveFile& game,
                                                                 std::function<void(BattleAnswer)> reply) {
    auto fonts = session.assets->fonts();
    auto notice = ui::load_notice_box_art(*session.assets);
    if (!fonts || !notice) {
        return Unexpected<std::string>{!fonts ? fonts.error() : notice.error()};
    }
    const std::string place = battle_place(session, q, game, q.summary.colony, q.summary.star);
    if (place.empty()) {
        return Unexpected<std::string>{std::format("the report of the battle at star {} has no place name", q.star)};
    }
    auto report = make_report(session, q.summary, place, game);
    if (!report) {
        return Unexpected<std::string>{report.error()};
    }
    report->black_outline = !q.after_notice;
    reply(kNoBattleAnswer);
    return std::unique_ptr<ui::Screen>{std::make_unique<ui::CombatReportScreen>(*notice, *fonts, std::move(*report))};
}

// The results box of a bombing (#278): E strings 51 (the planet is bombed by the attacker), 29 / 24 / 17 / 27 (pops,
// infantry, tanks, pops by biological weapons killed), 55 (a building or the colony destroyed), title 498.
constexpr std::size_t kEBombedBy = 51, kEPopsKilled = 29, kEInfantryKilled = 24, kETanksKilled = 17, kEBioKilled = 27,
                      kEDestroyed = 55, kEBombTitle = 498;
constexpr std::size_t kBuildingKinds = 49;

Expected<std::unique_ptr<ui::Screen>, std::string> bombed_screen(Session& session, const BattleQuestion& q,
                                                                 const save::SaveFile& game,
                                                                 std::function<void(BattleAnswer)> reply) {
    auto e = session.assets->e_strings();
    auto fonts = session.assets->fonts();
    auto notice = ui::load_notice_box_art(*session.assets);
    auto tech = session.assets->tech_names();
    auto namer = side_namer(session, game);
    if (!e || !fonts || !notice || !tech || !namer) {
        return Unexpected<std::string>{!e        ? e.error()
                                       : !fonts  ? fonts.error()
                                       : !notice ? notice.error()
                                       : !tech   ? tech.error()
                                                 : namer.error()};
    }
    const std::string planet = planet_name_of(session, *q.tables, q.colony);
    BombTexts texts{.bombed_by = table_text(**e, kEBombedBy),
                    .pops = table_text(**e, kEPopsKilled),
                    .infantry = table_text(**e, kEInfantryKilled),
                    .tanks = table_text(**e, kETanksKilled),
                    .biological = table_text(**e, kEBioKilled),
                    .destroyed = table_text(**e, kEDestroyed)};
    for (std::size_t k = 0; k < kBuildingKinds; ++k) {
        const std::size_t at = kBuildingName + k;
        texts.buildings.push_back(at < (*tech)->size() ? (**tech)[at] : std::string{});
    }
    // Unlike the combat report the box names a monster with the player's own words (verified with German data).
    const std::string attacker_name =
        q.attacker >= 0 && q.attacker < kEmpires
            ? race_name(game, q.attacker)
            : report_side_name(q.attacker, false, [&](std::size_t number) { return table_text(**e, number); });
    std::vector<std::string> lines = bombing_report_lines(q.record, planet, attacker_name, texts);
    reply(kNoBattleAnswer);  // the turn goes on when the box is closed
    return std::unique_ptr<ui::Screen>{
        std::make_unique<ui::BombingReportScreen>(*notice, *fonts, table_text(**e, kEBombTitle), std::move(lines))};
}

}  // namespace

std::vector<std::string> bombing_report_lines(const sim::BombRecord& r, const std::string& planet,
                                              const std::string& attacker, const BombTexts& texts) {
    const auto number = [&r](std::size_t at) {
        return static_cast<std::int32_t>(static_cast<std::int16_t>(r[at] | r[at + 1] << 8));
    };
    std::vector<std::string> lines;
    lines.push_back(format_game_text(texts.bombed_by,
                                     std::array<FormatArg, 2>{std::string_view{planet}, std::string_view{attacker}}));
    const auto counted = [&](const std::string& text, std::int32_t value) {
        lines.push_back(format_game_text(text, std::array<FormatArg, 1>{value}));
    };
    if (number(0xC) != 0) {
        counted(texts.pops, number(0xC));
    }
    if (number(8) != 0) {
        counted(texts.infantry, number(8));
    }
    if (number(0xA) != 0) {
        counted(texts.tanks, number(0xA));
    }
    if (r[5] != 0) {
        counted(texts.biological, number(0x3F));
    }
    // At most 15 lines are listed before the building lines stop (the original also has a "more" text that its own
    // limit never reaches); the colony's loss comes last.
    for (std::size_t k = 0; k < texts.buildings.size() && k < 0x31 && lines.size() < 15; ++k) {
        if (r[0xE + k] != 0) {
            lines.push_back(
                format_game_text(texts.destroyed, std::array<FormatArg, 1>{std::string_view{texts.buildings[k]}}));
        }
    }
    if (r[0x42] != 0) {
        lines.push_back(format_game_text(texts.destroyed, std::array<FormatArg, 1>{std::string_view{planet}}));
    }
    return lines;
}

std::string report_side_name(int side, bool english, const std::function<std::string(std::size_t)>& text) {
    constexpr int kFirst = 8;
    constexpr std::size_t kEInvaderFleet = 0x1FF;
    constexpr std::array<std::size_t, 7> kNames{658, 659, 173, 246, 272, 281, 324};
    if (side < kFirst || side - kFirst >= static_cast<int>(kNames.size())) {
        return {};
    }
    if (side == kFirst && english) {
        const std::string fleet = text(kEInvaderFleet);
        const std::size_t first = fleet.find(' ');
        const std::size_t second = first == std::string::npos ? first : fleet.find(' ', first + 1);
        if (second != std::string::npos && fleet.find(' ', second + 1) == std::string::npos) {
            return fleet.substr(first + 1, second - first - 1);
        }
    }
    return text(kNames[static_cast<std::size_t>(side - kFirst)]);
}

std::string extra_star_name(std::string_view destination) {
    const std::size_t space = destination.rfind(' ');
    return std::string{space == std::string_view::npos ? destination : destination.substr(space + 1)};
}

std::string leader_name(const sim::RecordTable& leaders, int record) {
    if (record < 0 || record >= leaders.count()) {
        return {};
    }
    std::string name;
    for (int i = 0; i < 15 && leaders.u8(record, i) != 0; ++i) {
        name.push_back(static_cast<char>(leaders.u8(record, i)));
    }
    return name;
}

std::string treaty_warning(const sim::EconomyState& st, int attacker, int defender, const TreatyTexts& texts) {
    std::string lines;
    const int treaty = st.players.u8(attacker, kPlayerTreaty + defender);
    const auto add = [&lines](const std::string& line) { lines += line + "\n"; };
    if (treaty > 0 && treaty < static_cast<int>(texts.treaties.size())) {
        add(texts.treaties.at(static_cast<std::size_t>(treaty)));
    }
    if (st.players.u8(attacker, kPlayerTrade + defender) != 0) {
        add(texts.trade);
    }
    if (st.players.u8(attacker, kPlayerResearch + defender) != 0) {
        add(texts.research);
    }
    if (st.players.i16(defender, kPlayerTribute + 2 * attacker) != 0) {
        add(texts.tribute);
    }
    return lines.empty() ? lines : texts.heading + "\n" + lines + texts.question;
}

Expected<std::shared_ptr<const save::SaveFile>, std::string> battle_snapshot(const Session& session,
                                                                             const BattleQuestion& q) {
    auto game = std::make_shared<save::SaveFile>(*session.save);
    if (auto err = save::apply_economy_state(*game, *q.tables, session.save_name)) {
        return Unexpected<std::string>{err->message};
    }
    game->header.stardate_x10 = static_cast<std::uint16_t>(q.turn->stardate & 0xFFFF);
    // The map behind the dialogs is that of the human who was asked for a target last.
    save::set_current_player(*game, static_cast<std::uint16_t>(q.turn->current_player));
    return std::shared_ptr<const save::SaveFile>{std::move(game)};
}

namespace {
// One line of the message log for the report that is gone after a click: a battle, a bombing, a colony taken or held
// (#293). Own sentences; the sides and the place come from the game as the screens show them.
void log_battle(Session& session, const BattleQuestion& q, const save::SaveFile& game) {
    using Kind = BattleQuestion::Kind;
    if (!session.comforts.message_log ||
        (q.kind != Kind::report && q.kind != Kind::bombed && q.kind != Kind::invasion)) {
        return;
    }
    const bool german = session.language == Language::german;
    const auto tr = [&](std::string_view en, std::string_view de) { return std::string{german ? de : en}; };
    const auto side = [&](int p) { return p >= 0 && p < kEmpires ? race_name(game, p) : tr("monsters", "Monster"); };
    int colony = -1;
    int star = -1;
    std::string text;
    const int turn = static_cast<int>(static_cast<std::int64_t>(game.header.stardate_x10) - 35000);
    if (q.kind == Kind::report) {
        colony = q.summary.colony;
        star = q.summary.star;
        const std::string place = battle_place(session, q, game, colony, star);
        const auto sum = [](const std::array<int, 6>& a) { return a[0] + a[1] + a[2] + a[3] + a[4] + a[5]; };
        const std::string result = q.summary.result > 0   ? tr("the attacker won", "der Angreifer siegte")
                                   : q.summary.result < 0 ? tr("the defender won", "der Verteidiger siegte")
                                                          : tr("nobody won", "keiner siegte");
        const std::string attacker = side(q.summary.attacker), defender = side(q.summary.defender);
        const int lost_a = sum(q.summary.attacker_killed), lost_d = sum(q.summary.defender_killed);
        text = std::vformat(german ? "Kampf bei {}: {} gegen {}, {}. Verluste {} und {}."
                                   : "Battle at {}: {} against {}, {}. Losses {} and {}.",
                            std::make_format_args(place, attacker, defender, result, lost_a, lost_d));
    } else {
        colony = q.colony;
        if (colony >= 0 && colony < q.turn->colonies.count()) {
            const int planet = q.turn->colonies.i16(colony, 2);
            star = planet >= 0 && planet < q.turn->planets.count() ? q.turn->planets.u8(planet, 2) : -1;
        }
        const std::string place = battle_place(session, q, game, colony, star);
        const std::string attacker = side(q.attacker);
        if (q.kind == Kind::bombed) {
            text = std::vformat(german ? "{} wurde von {} bombardiert." : "{} was bombed by {}.",
                                std::make_format_args(place, attacker));
        } else {
            const bool mine = q.attacker == static_cast<int>(session.viewer);
            const std::string how = q.won ? (mine ? tr("the colony is taken", "die Kolonie ist erobert")
                                                  : tr("the colony is lost", "die Kolonie ist verloren"))
                                          : (mine ? tr("the invasion failed", "die Invasion scheiterte")
                                                  : tr("the colony holds", "die Kolonie hält stand"));
            text = std::vformat(german ? "Invasion von {} durch {}: {}." : "Invasion of {} by {}: {}.",
                                std::make_format_args(place, attacker, how));
        }
    }
    std::ranges::replace_if(text, [](char c) { return static_cast<unsigned char>(c) < 0x20; }, ' ');
    TurnEvent event{.kind = EventKind::fleet, .turn = turn, .place = EventPlace::none, .number = 0, .text = text};
    if (const auto view = session_galaxy_view(session)) {
        if (colony >= 0 &&
            event_place_known(session, *view, {EventKind::fleet, turn, EventPlace::colony, colony, {}})) {
            event.place = EventPlace::colony;
            event.number = colony;
        } else if (star >= 0 &&
                   event_place_known(session, *view, {EventKind::fleet, turn, EventPlace::star, star, {}})) {
            event.place = EventPlace::star;
            event.number = star;
        }
    }
    session.log.set_limit(static_cast<std::size_t>(session.comforts.log_keep));
    session.log.add(std::move(event));
}
}  // namespace

Expected<std::unique_ptr<ui::Screen>, std::string> battle_question_screen(
    Session& session, const BattleQuestion& q, std::shared_ptr<const save::SaveFile> snapshot,
    std::shared_ptr<ConfirmedAttacks> confirmed, std::function<void(BattleAnswer)> reply) {
    if (!session.assets || !snapshot || q.tables == nullptr || q.turn == nullptr) {
        return Unexpected<std::string>{"battle question: no game or no pictures are loaded"};
    }
    OPENMOO2_LOG_DEBUG("app", "battle step: question {} (star {}, colony {}), generator {:08x}",
                       static_cast<int>(q.kind), q.star,
                       q.kind == BattleQuestion::Kind::invasion ? q.colony : q.choice.colony, q.tables->rng.seed());
    log_battle(session, q, *snapshot);
    const sim::BattleFilm film = q.film;
    switch (q.kind) {
        case BattleQuestion::Kind::target:
            return target_screen(session, q, *snapshot, std::move(confirmed), std::move(reply));
        case BattleQuestion::Kind::choice:
        case BattleQuestion::Kind::bombing:
            return colony_screen(session, q, std::move(reply));
        case BattleQuestion::Kind::invasion:
            return invasion_notice(session, q, *snapshot, std::move(reply));
        case BattleQuestion::Kind::attacked:
            return attacked_notice(session, q, *snapshot, std::move(reply));
        case BattleQuestion::Kind::report:
            return report_screen(session, q, *snapshot, std::move(reply));
        case BattleQuestion::Kind::monster:
            return monster_demand_screen(session, q, *snapshot, std::move(reply));
        case BattleQuestion::Kind::bombed:
            return bombed_screen(session, q, *snapshot, std::move(reply));
        case BattleQuestion::Kind::film:
            reply(kNoBattleAnswer);  // the turn goes on when the film is over
            return battle_film_screen(session, film);
    }
    return Unexpected<std::string>{"battle question: unknown kind"};
}

}  // namespace openmoo2::app
