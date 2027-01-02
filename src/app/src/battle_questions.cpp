// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The questions, notices and reports the battles of a turn put on the screen (battle_questions.hpp): target of an
// attack, what to do with a colony, ground combat, attack notice, combat report, bombing result.
#include "battle_questions.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string_view>

#include "battle_log.hpp"
#include "event_films.hpp"
#include "openmoo2/app/forecast.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/german_names.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/colony_state.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/battles.hpp"
#include "openmoo2/sim/colony_popup.hpp"
#include "openmoo2/sim/combat.hpp"
#include "openmoo2/sim/council_view.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/battle_dialogs.hpp"
#include "openmoo2/ui/bombing_report_screen.hpp"
#include "openmoo2/ui/ground_screen.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/science_screen.hpp"
#include "settings_effects.hpp"
#include "shown_names.hpp"
#include "switch_asks.hpp"

namespace openmoo2::app {

bool battle_report_names_fixed(const Session& session) {
    return rule_option_on(session, "fix.ui.battle_report_names");
}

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

// Offsets in the player, colony and planet records.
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

// Names from the save for the texts.

std::string name_of_planet(Session& session, const save::SaveFile& game, const sim::EconomyState& st, int planet) {
    const auto star = static_cast<std::uint16_t>(st.planets.u8(planet, kPlanetStar));
    const auto number = static_cast<std::uint16_t>(planet);
    if (!session.door) {
        return printed_planet_name(session, star, number);
    }
    // At a guest the last map may not even know this star yet.
    return star < game.stars.size() ? planet_label(session, game.stars[star].name, place_of_planet(game, star, number))
                                    : std::string{};
}

std::string planet_name_of(Session& session, const save::SaveFile& game, const sim::EconomyState& st, int colony) {
    return name_of_planet(session, game, st, st.colonies.i16(colony, kColonyPlanet));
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
    ui::TargetFooter forecast{};  // Remake: the battle forecast under the dialog (#303)
    bool original = false;        // Classic's windows
};

std::unique_ptr<ui::Screen> target_dialog(const std::shared_ptr<const TargetSetup>& setup);

// The answer to a pick: a refusal's text number, or the target.
struct Picked {
    std::size_t refusal = 0;
    BattleAnswer answer = kNoBattleAnswer;
    int defender = -1;
};

// Which target a click in the dialog means, or why not.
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

// A click in the target dialog: notice, treaty warning or the answer.
ui::Transition on_pick(const std::shared_ptr<const TargetSetup>& s, const ui::TargetPick& pick) {
    OPENMOO2_LOG_DEBUG("app", "target dialog: pick kind {} value {}", static_cast<int>(pick.kind), pick.value);
    if (pick.kind == ui::TargetPick::Kind::none) {
        s->reply(kNoBattleAnswer);
        return ui::Transition::pop();
    }
    const Picked p = judge_pick(*s, pick);
    if (p.refusal != 0) {
        OPENMOO2_LOG_DEBUG("app", "target dialog: refused, text {}", p.refusal);
        return ui::Transition::push(std::make_unique<ui::NoticeBoxScreen>(
            s->notice, s->fonts, table_text(*s->e, p.refusal), ui::kNoticeTextBaseMap));
    }
    const std::pair<int, int> pair{s->human, p.defender};
    if (sim::layout_of(s->tables->players).empire(p.defender) && !s->confirmed->contains(pair)) {
        const std::string warning = treaty_warning(*s->tables, s->human, p.defender, s->treaty);
        if (!warning.empty()) {
            auto box = std::make_unique<ui::ConfirmBoxScreen>(
                s->confirm, s->fonts, warning,
                [s, pair, answer = p.answer](bool yes) {
                    OPENMOO2_LOG_DEBUG("app", "attack on treaty partner {}: yes={}", pair.second, yes);
                    if (yes) {
                        s->confirmed->insert(pair);
                        s->reply(answer);
                    }
                },
                ui::kQuestionTextBase);
            box->set_weighs();  // the attack breaks a treaty
            // NO: the dialog opens again.
            box->set_follow_up(
                [s](bool yes) { return yes ? ui::Transition::stay() : ui::Transition::push(target_dialog(s)); });
            return ui::Transition::replace(std::move(box));
        }
    }
    OPENMOO2_LOG_DEBUG("app", "target dialog: attack colony {} / fleet of {} (defender {})", p.answer.second,
                       p.answer.first, p.defender);
    s->reply(p.answer);
    return ui::Transition::pop();
}

std::unique_ptr<ui::Screen> target_dialog(const std::shared_ptr<const TargetSetup>& setup) {
    auto dialog = std::make_unique<ui::TargetDialog>(
        setup->art, [setup](const ui::TargetPick& pick) { return on_pick(setup, pick); });
    dialog->set_attackable([setup](const ui::TargetPick& pick) { return judge_pick(*setup, pick).refusal == 0; });
    dialog->set_footer(setup->forecast);
    dialog->set_original(setup->original);
    return dialog;
}

// The "attack which target" dialog of a human attacker at a star.
Expected<std::unique_ptr<ui::Screen>, std::string> target_screen(Session& session, const BattleQuestion& q,
                                                                 const save::SaveFile& game,
                                                                 std::shared_ptr<ConfirmedAttacks> confirmed,
                                                                 std::function<void(BattleAnswer)> reply) {
    ui::Assets& assets = *session.assets;
    auto s = std::make_shared<TargetSetup>();
    s->original = session.program_is_classic();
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
    const std::string race = shown_race(session, game, q.human);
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
    s->forecast =
        forecast_footer(session, target_forecast(session, game, *q.tables, q.star, q.human), ui::kArrivalReportOrigin);
    return target_dialog(s);
}

// The popup about a colony after a won battle (choice) or during the bombing.
Expected<std::unique_ptr<ui::Screen>, std::string> colony_screen(Session& session, const BattleQuestion& q,
                                                                 const save::SaveFile& game,
                                                                 std::function<void(BattleAnswer)> reply) {
    const sim::EconomyState& st = *q.tables;
    const bool bombing = q.kind == BattleQuestion::Kind::bombing;
    // The hits left are counted by the bombing itself.
    auto choice = std::make_shared<sim::ColonyChoice>(q.choice);
    ui::ColonyPopup::Model model;
    model.halted = q.halted;
    model.view = [choice, &st, record = q.bombing.record, told = q.colony_told] {
        return shown_colony(st, *choice, record, told);
    };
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
    model.answer = [reply = std::move(reply), colony = q.choice.colony](int answer) {
        OPENMOO2_LOG_DEBUG("app", "colony {}: the player answers {}", colony, answer);
        reply({answer, -1});
    };
    auto art =
        ui::load_colony_popup_art(*session.assets, model.view(), planet_name_of(session, game, st, q.choice.colony));
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    return std::unique_ptr<ui::Screen>{std::make_unique<ui::ColonyPopup>(std::move(*art), std::move(model))};
}

constexpr std::size_t kPlayerRacePicture = 0x25;   // player byte: the race whose pictures the empire uses
constexpr std::size_t kPlayerAltArmour = 0x12F;    // player byte: 3 = the race's other armour pictures and name
constexpr std::size_t kPlayerAltInfantry = 0x1A7;  // the same for the infantry name

constexpr int kLeaderKind = 0x23;  // leader byte: 0 = ship officer, 1 = colony leader

// The ground combat screen of the invasion (#229): the fight replayed from the sim's own blocks and generator state.
Expected<std::unique_ptr<ui::Screen>, std::string> ground_combat_screen(Session& session, const BattleQuestion& q,
                                                                        const save::SaveFile& game,
                                                                        std::function<void(BattleAnswer)> reply) {
    auto e = session.assets->e_strings();
    auto names = session.assets->shown_tech_names();
    if (!e || !names) {
        return Unexpected<std::string>{!e ? e.error() : names.error()};
    }
    auto view = save::to_colony_view(game, static_cast<std::uint16_t>(q.colony), session.viewer,
                                     session_view_options(session), session.save_name);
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
        return sim::layout_of(st.players).empire(p) ? st.players.u8(p, static_cast<int>(offset)) : 0;
    };
    const bool whole = troop_numbers_whole(session);
    ui::GroundFacts facts{.planet_name = planet_name_of(session, game, st, q.colony),
                          .race = shown_race(session, game, q.attacker)};
    facts.whole_strength = whole;
    facts.name_first = session.assets->language() == static_cast<unsigned>(DataLanguage::italian);
    const std::array<GroundTold, 2> told = q.ground_told ? *q.ground_told : ground_told(session, q);
    std::array<ui::GroundSideArt, 2> sides{};
    for (int side = 0; side < 2; ++side) {
        const auto s = static_cast<std::size_t>(side);
        facts.alt_armour_name[s] = told[s].better_tanks;
        facts.alt_infantry_name[s] = told[s].better_infantry;
        sides[s] = {.colour = sim::empire_colour(player_byte(side, save::kPlayerColourOffset)),
                    .race = static_cast<std::uint8_t>(player_byte(side, kPlayerRacePicture)),
                    .alt_armour = facts.alt_armour_name[s],
                    .alt_infantry = facts.alt_infantry_name[s]};
    }
    auto art = ui::load_ground_art(*session.assets, std::move(*colony_art), *view, sides);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    const auto lines_of = [&](const sim::ground::Block& block, const GroundTold& side) {
        const std::string officer = side.officer.empty()
                                        ? std::string{}
                                        : ui::ground_officer_name(**e, side.ship_officer, side.level, side.officer);
        return ui::ground_item_lines(block, **names, **e, officer, whole);
    };
    std::array<std::vector<ui::GroundLine>, 2> lines{lines_of(q.replay.attacker, told[0]),
                                                     lines_of(q.replay.defender, told[1])};
    OPENMOO2_LOG_DEBUG("app",
                       "ground combat at colony {}: generator {:08x} before the fight, {:08x} when the screen opens",
                       q.colony, q.replay.seed, q.replay.screen_seed);
    const std::int32_t horizon = session.program_is_classic() ? session.ground_horizon : ui::kGroundHorizon;
    OPENMOO2_LOG_DEBUG("app", "ground combat at colony {}: the troops stay below row {}", q.colony, horizon);
    // The turn goes on only after the screen: the screen below it asks for the next event when it gets its turn again.
    reply(kNoBattleAnswer);
    session.shown_colony = static_cast<std::uint16_t>(q.colony);
    auto screen = std::make_unique<ui::GroundScreen>(
        std::move(*art), ui::ground_texts(**e, facts), std::move(lines), q.replay, [] { return ui::Transition::pop(); },
        [&session](const audio::EffectOrder& order) { session.pending_effects.push_back(order); }, horizon);
    session.ground_horizon = ui::kGroundHorizon;  // its own colony leaves the front cells empty
    screen->set_original_clicks(session.program_is_classic());
    return std::unique_ptr<ui::Screen>{std::move(screen)};
}

// The result of an invasion: the ground combat screen, else a notice.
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
    const std::string planet = planet_name_of(session, game, *q.tables, q.colony);
    const std::string race = shown_race(session, game, q.attacker);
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
    if (q.kind == BattleQuestion::Kind::report && q.summary.planet >= 0) {
        return name_of_planet(session, game, *q.tables, q.summary.planet);  // the colony may be gone
    }
    if (colony >= 0) {
        return planet_name_of(session, game, *q.tables, colony);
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
// Non-player attackers by EmpireLayout::special_index (the default is the last).
constexpr std::array<std::size_t, 7> kENonPlayerSides{0x1FF, 0x202, 0x9F, 0xA0, 0xA1, 0xA2, 0xA3};
constexpr std::size_t kENonPlayerOther = 0xA4;

// "X attacks Y at Z".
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
    const sim::EmpireLayout& layout = sim::layout_for_slots(game.players.size());
    std::string attacker;
    if (layout.empire(q.attacker)) {
        const std::string race = shown_race(session, game, q.attacker);
        // Italian data: the original names the race alone, without the words for its fleet (#1565).
        const bool alone = session.assets->language() == static_cast<unsigned>(DataLanguage::italian);
        attacker = alone
                       ? race
                       : format_game_text(table_text(**e, kEFleetOf), std::array<FormatArg, 1>{std::string_view{race}});
    } else {
        const auto k = static_cast<std::size_t>(layout.special_index(q.attacker));
        attacker = table_text(
            **e, layout.special(q.attacker) && k < kENonPlayerSides.size() ? kENonPlayerSides[k] : kENonPlayerOther);
    }
    std::string defender;
    if (layout.empire(q.defender)) {
        const std::string race = shown_race(session, game, q.defender);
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
    if (!english && !battle_report_names_fixed(session)) {
        if (auto words = session.assets->english_e_strings()) {
            side_texts = *words;
            english = true;
        } else {
            OPENMOO2_LOG_WARN("app", "battle report: no English names in the data: {}", words.error());
        }
    }
    return std::function<std::string(int)>{[&session, &game, english, side_texts](int side) {
        const sim::EmpireLayout& layout = sim::layout_for_slots(game.players.size());
        return layout.empire(side) ? shown_race(session, game, side)
                                   : report_side_name(layout, side, english, [&](std::size_t number) {
                                         return table_text(*side_texts, number);
                                     });
    }};
}

// The combat report of a battle from its summary.
Expected<ui::CombatReport, std::string> make_report(Session& session, const sim::CombatSummary& s,
                                                    const std::string& place, const save::SaveFile& game) {
    auto namer = side_namer(session, game);
    if (!namer) {
        return Unexpected<std::string>{namer.error()};
    }
    const std::function<std::string(int)>& side_name = *namer;
    auto tech = session.assets->shown_tech_names();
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
    if (session.program_is_classic()) {
        report->screen_before = session.battle_choice_palette;
    }
    reply(kNoBattleAnswer);
    return std::unique_ptr<ui::Screen>{std::make_unique<ui::CombatReportScreen>(*notice, *fonts, std::move(*report))};
}

constexpr std::size_t kRNoncombatLost = 60;

// The human's ships at the star were no warships and are lost.
Expected<std::unique_ptr<ui::Screen>, std::string> noncombat_notice(Session& session,
                                                                    std::function<void(BattleAnswer)> reply) {
    auto r = session.assets->r_strings();
    auto fonts = session.assets->fonts();
    auto notice = ui::load_notice_box_art(*session.assets);
    if (!r || !fonts || !notice) {
        return Unexpected<std::string>{!r ? r.error() : !fonts ? fonts.error() : notice.error()};
    }
    reply(kNoBattleAnswer);
    return std::unique_ptr<ui::Screen>{std::make_unique<ui::NoticeBoxScreen>(
        *notice, *fonts, table_text(**r, kRNoncombatLost), ui::kNoticeTextBaseMap)};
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
    auto tech = session.assets->shown_tech_names();
    auto namer = side_namer(session, game);
    if (!e || !fonts || !notice || !tech || !namer) {
        return Unexpected<std::string>{!e        ? e.error()
                                       : !fonts  ? fonts.error()
                                       : !notice ? notice.error()
                                       : !tech   ? tech.error()
                                                 : namer.error()};
    }
    session.shown_colony = static_cast<std::uint16_t>(q.colony);
    const std::string planet = planet_name_of(session, game, *q.tables, q.colony);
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
    const sim::EmpireLayout layout = sim::layout_for_slots(game.players.size());
    const std::string attacker_name =
        layout.empire(q.attacker)
            ? shown_race(session, game, q.attacker)
            : report_side_name(layout, q.attacker, false, [&](std::size_t number) { return table_text(**e, number); });
    std::vector<std::string> lines = bombing_report_lines(q.record, planet, attacker_name, texts);
    if (natural_names(session)) {
        lines.front() = inflected_text(lines.front());  // "bombed by the ..."
    }
    reply(kNoBattleAnswer);                                    // the turn goes on when the box is closed
    const bool after_film = layout.from_guardian(q.attacker);  // a monster's bombing follows the film of the colony
    return std::unique_ptr<ui::Screen>{std::make_unique<ui::BombingReportScreen>(
        *notice, *fonts, table_text(**e, kEBombTitle), std::move(lines), after_film)};
}

constexpr std::size_t kScienceCaptionCaptured = 3;  // BILLTEXT.LBX: new technology was taken from <planet>

// The laboratory with everything the conqueror got with the colony (0x10D0DA, #1196): one scene, a click goes on to the
// next technology.
Expected<std::unique_ptr<ui::Screen>, std::string> captured_screen(Session& session, const BattleQuestion& q,
                                                                   const save::SaveFile& game,
                                                                   std::function<void(BattleAnswer)> reply) {
    const sim::EconomyState& st = *q.tables;
    if (q.attacker < 0 || q.attacker >= st.players.count()) {
        return Unexpected<std::string>{std::format("technologies captured by empire {}", q.attacker)};
    }
    std::vector<std::uint16_t> techs;
    for (const int tech : q.techs) {
        techs.push_back(static_cast<std::uint16_t>(tech));
    }
    auto art = ui::load_science_art(
        *session.assets, st.players.u8(q.attacker, static_cast<int>(kPlayerRacePicture)), 0, techs,
        {.message = kScienceCaptionCaptured, .planet = planet_name_of(session, game, st, q.colony), .soldier = true});
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    reply(kNoBattleAnswer);  // the turn goes on when the scene is closed
    return std::unique_ptr<ui::Screen>{std::make_unique<ui::ScienceScreen>(*art, session.options.animations)};
}

}  // namespace

// The lines of the bombing box from the bombing record.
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

// The name of a monster or invader side; "" for an empire. See the header.
std::string report_side_name(const sim::EmpireLayout& layout, int side, bool english,
                             const std::function<std::string(std::size_t)>& text) {
    constexpr std::size_t kEInvaderFleet = 0x1FF;
    constexpr std::array<std::size_t, 7> kNames{658, 659, 173, 246, 272, 281, 324};
    const auto k = static_cast<std::size_t>(layout.special_index(side));
    if (!layout.special(side) || k >= kNames.size()) {
        return {};
    }
    if (k == 0 && english) {
        const std::string fleet = text(kEInvaderFleet);
        const std::size_t first = fleet.find(' ');
        const std::size_t second = first == std::string::npos ? first : fleet.find(' ', first + 1);
        if (second != std::string::npos && fleet.find(' ', second + 1) == std::string::npos) {
            return fleet.substr(first + 1, second - first - 1);
        }
    }
    return text(kNames[k]);
}

std::string extra_star_name(std::string_view destination) {
    const std::size_t space = destination.rfind(' ');
    return std::string{space == std::string_view::npos ? destination : destination.substr(space + 1)};
}

// The name stored in a leader record (up to 15 characters).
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

bool only_tells(BattleQuestion::Kind kind) noexcept {
    using Kind = BattleQuestion::Kind;
    switch (kind) {
        case Kind::attacked:
        case Kind::report:
        case Kind::noncombat:
        case Kind::bombed:
        case Kind::invasion:
        case Kind::captured:
        case Kind::film:
        case Kind::speech:
            return true;
        case Kind::target:
        case Kind::choice:
        case Kind::bombing:
        case Kind::monster:
        case Kind::council:
            return false;
    }
    return false;
}

namespace {

// The number that a button of the colony's window answers with; -1 = it leaves the colony, or refuses.
int answer_of(sim::ColonyPopupButton button, const sim::ColonyChoice& choice) {
    using Button = sim::ColonyPopupButton;
    switch (button) {
        case Button::destroy:
            return 1;
        case Button::bomb:
            return 2;
        case Button::invade:
            return 3;
        case Button::mind_control:
            return choice.mind_control == sim::MindControlRefusal::none ? 4 : -1;
        default:
            return -1;
    }
}

}  // namespace

BattleAnswer allowed_answer(const BattleQuestion& q, BattleAnswer answer) {
    using Kind = BattleQuestion::Kind;
    if (q.kind == Kind::council) {
        const auto [vote, reaction] = answer;
        return vote >= 0 && vote <= 2 && (reaction == 0 || reaction == 1) ? answer : kNoBattleAnswer;
    }
    const sim::EconomyState& st = *q.tables;
    const auto star_of = [&st](int colony) {
        const int planet = colony >= 0 && colony < st.colonies.count() ? st.colonies.i16(colony, 2) : -1;
        return planet >= 0 && planet < st.planets.count() ? int{st.planets.u8(planet, 2)} : -1;
    };
    if (q.kind == Kind::target) {
        const auto [side, colony] = answer;
        if (colony >= 0) {
            return star_of(colony) == q.star && st.colonies.i8(colony, 0) != q.human ? BattleAnswer{-1, colony}
                                                                                     : kNoBattleAnswer;
        }
        // A fleet at a colony of its owner: the window sends him to the colony, and the turn has no such
        // target (#2379).
        for (int c = 0; side >= 0 && c < st.num_colonies; ++c) {
            if (st.colonies.i8(c, 0) == side && star_of(c) == q.star) {
                return kNoBattleAnswer;
            }
        }
        constexpr int kOwner = 0x63, kMode = 0x64, kStar = 0x65;
        for (int s = 0; side >= 0 && side != q.human && s < st.num_ships; ++s) {
            if (st.ships.u8(s, kOwner) == side && st.ships.u8(s, kMode) == 0 && st.ships.u16(s, kStar) == q.star) {
                return {side, -1};
            }
        }
        return kNoBattleAnswer;
    }
    if (q.kind == Kind::choice || q.kind == Kind::bombing) {
        if (star_of(q.choice.colony) < 0) {
            return kNoBattleAnswer;
        }
        // The buttons come from the function that his window has them from. After the bombs it has none for more
        // (#2379).
        sim::ColonyChoice choice = q.choice;
        if (q.kind == Kind::bombing || choice.stage == 2) {
            choice.bombs = -1;
        }
        const auto shown = sim::colony_popup_buttons(sim::colony_popup_view(st, choice), nullptr);
        for (int k = 0; k < shown.count; ++k) {
            if (answer_of(shown.list.at(static_cast<std::size_t>(k)), q.choice) == answer.first) {
                return {answer.first, -1};
            }
        }
        return kNoBattleAnswer;
    }
    if (q.kind == Kind::monster) {
        return {answer.first >= 0 && answer.first < q.turn->num_stars && answer.first != q.star ? answer.first : -1,
                -1};
    }
    return kNoBattleAnswer;
}

ColonyTold colony_told(const sim::EconomyState& tables, const sim::ColonyChoice& choice) {
    const sim::ColonyPopupView view = sim::colony_popup_view(tables, choice);
    return {.buildings = view.buildings,
            .shield = view.shield,
            .job = view.population > 0 ? view.colonist_job : 0,
            .better_tanks = view.defender.counts[0] > 0 && view.defender.better_tanks,
            .better_infantry = view.defender.counts[1] > 0 && view.defender.better_infantry};
}

sim::ColonyPopupView shown_colony(const sim::EconomyState& tables, const sim::ColonyChoice& choice,
                                  const sim::BombRecord* record, const std::optional<ColonyTold>& told) {
    sim::ColonyPopupView view = sim::colony_popup_view(tables, choice, record);
    if (told) {
        view.buildings = told->buildings;
        view.shield = told->shield;
        view.colonist_job = told->job;
        view.defender.better_tanks = told->better_tanks;
        view.defender.better_infantry = told->better_infantry;
    }
    return view;
}

std::array<GroundTold, 2> ground_told(const Session& session, const BattleQuestion& q) {
    const sim::EconomyState& st = *q.tables;
    const bool whole = rule_option_on(session, "fix.ui.troop_numbers");
    const auto side = [&](const sim::ground::Block& block, bool defends) {
        constexpr int kTanks = 0xA, kInfantry = 0xC;  // how many
        GroundTold told;
        const int empire = sim::ground::word(block, 0);
        if (sim::layout_of(st.players).empire(empire)) {
            // Of troops that are not there the window shows nothing. But all troops walk slower when the defender has
            // the better tanks, also without a single one there (GroundModel::step, as in the original).
            told.better_tanks = (defends || sim::ground::word(block, kTanks) > 0) &&
                                st.players.u8(empire, static_cast<int>(kPlayerAltArmour)) == 3;
            told.better_infantry = sim::ground::word(block, kInfantry) > 0 &&
                                   st.players.u8(empire, static_cast<int>(kPlayerAltInfantry)) == 3;
        }
        const int record = ui::ground_officer(block, whole);
        if (record >= 0 && record < st.leaders.count()) {
            told.officer = leader_name(st.leaders, record);
            told.ship_officer = st.leaders.u8(record, kLeaderKind) == 0;
            told.level =
                session.rules ? sim::Economy(*q.tables, play_rules(session)->economy).officer_level(record) : 0;
        }
        return told;
    };
    return {side(q.replay.attacker, false), side(q.replay.defender, true)};
}

namespace {

constexpr int kPlayerPopulation = 0xA6;  // s16: the weight of a vote comes from it
constexpr int kPlayerLastVote = 0xE71;   // the candidate, 0xFF = abstained

}  // namespace

CouncilTold council_told(const sim::CouncilState& meeting, const sim::CouncilRules& rules) {
    const sim::CouncilView view = sim::council_view(meeting, rules);
    CouncilTold told{.candidate = view.candidate,
                     .candidate_votes = view.candidate_votes,
                     .tally = view.tally,
                     .total = view.total,
                     .weight = view.human_votes,
                     .stardate = static_cast<int>(view.stardate_x10)};
    for (std::size_t n = 0; n < meeting.voters.size(); ++n) {  // in the meeting's order, which the chamber sorts itself
        const auto voter = std::ranges::find(view.voters, meeting.voters[n], &sim::CouncilVoterView::empire);
        if (voter != view.voters.end()) {
            told.voters.push_back({.empire = voter->empire, .votes = voter->votes, .vote = std::max(voter->vote, 0)});
        }
    }
    return told;
}

Expected<sim::CouncilState, std::string> council_meeting(const save::SaveFile& copy, const CouncilTold& told, int human,
                                                         const sim::CouncilRules& rules) {
    auto state = save::to_turn_state(copy, "copy");
    if (!state) {
        return Unexpected<std::string>{state.error().message};
    }
    sim::CouncilState meeting = state->council;
    meeting.players = state->players;
    meeting.num_players = state->num_players;
    meeting.rng.set_seed(copy.header.rng_seed);  // of a copy: save::luck_for_show()
    meeting.current = human;
    meeting.session = sim::council_in_session;
    meeting.stardate = told.stardate;
    meeting.cand = told.candidate;
    meeting.cand_votes = told.candidate_votes;
    meeting.tally = told.tally;
    meeting.total = told.total;
    meeting.voters.clear();
    meeting.votes.clear();
    for (const CouncilTold::Voter& voter : told.voters) {
        meeting.voters.push_back(voter.empire);
        meeting.votes.push_back(voter.votes);
        meeting.players.w8(voter.empire, kPlayerLastVote,
                           voter.vote == 1   ? told.candidate[0]
                           : voter.vote == 2 ? told.candidate[1]
                                             : 0xFF);
    }
    // People may have been born since his copy was made: his weight is the one of the meeting.
    meeting.players.w16(human, kPlayerPopulation, std::int64_t{told.weight} * rules.vote_divisor);
    return meeting;
}

namespace {

// The council for the person at this computer when another one decides.
Expected<std::unique_ptr<ui::Screen>, std::string> council_question(Session& session, const BattleQuestion& q,
                                                                    const save::SaveFile& copy,
                                                                    std::function<void(BattleAnswer)> reply) {
    if (!session.rules) {
        return Unexpected<std::string>{"the council: no rule tables are loaded"};
    }
    const sim::CouncilRules rules = play_rules(session)->council;
    auto meeting = council_meeting(copy, q.council, q.human, rules);
    if (!meeting) {
        return Unexpected<std::string>{meeting.error()};
    }
    // The computer that decides waits for it, so it does not wait for the ceremony.
    return open_council_screen(
        session, *meeting, rules,
        [reply = std::move(reply)](sim::CouncilPlan plan) { reply({plan.vote, plan.answer}); }, true);
}

}  // namespace

// The text of the question before an attack on a partner; empty without any agreement.
std::string treaty_warning(const sim::EconomyState& st, int attacker, int defender, const TreatyTexts& texts) {
    std::string lines;
    const int treaty = st.players.u8_of(attacker, kPlayerTreaty, defender);
    const auto add = [&lines](const std::string& line) { lines += line + "\n"; };
    if (treaty > 0 && treaty < static_cast<int>(texts.treaties.size())) {
        add(texts.treaties.at(static_cast<std::size_t>(treaty)));
    }
    if (st.players.u8_of(attacker, kPlayerTrade, defender) != 0) {
        add(texts.trade);
    }
    if (st.players.u8_of(attacker, kPlayerResearch, defender) != 0) {
        add(texts.research);
    }
    if (st.players.i16_of(defender, kPlayerTribute, attacker) != 0) {
        add(texts.tribute);
    }
    return lines.empty() ? lines : texts.heading + "\n" + lines + texts.question;
}

// A copy of the game as the battle step sees it, for the pictures behind a dialog.
Expected<std::shared_ptr<const save::SaveFile>, std::string> battle_snapshot(const Session& session,
                                                                             const BattleQuestion& q, int reader) {
    auto game = std::make_shared<save::SaveFile>(*session.save);
    if (auto err = save::apply_economy_state(*game, *q.tables, session.save_name)) {
        return Unexpected<std::string>{err->message};
    }
    save::set_full_stardate(*game, static_cast<std::uint32_t>(q.turn->stardate));
    game->before_orders = {};  // the turn runs: what its orders did is done for everybody
    save::set_current_player(*game, static_cast<std::uint16_t>(reader >= 0 ? reader : q.turn->current_player));
    return std::shared_ptr<const save::SaveFile>{std::move(game)};
}

namespace {

// A question about a star, opened as the original does it over the map.
Expected<std::unique_ptr<ui::Screen>, std::string> at_star(Session& session, int star, render::Size picture,
                                                           Expected<std::unique_ptr<ui::Screen>, std::string> asked) {
    if (!asked) {
        return asked;
    }
    return open_at_star(session, star, picture, std::move(*asked));
}

// The star of a colony, -1 = none.
int star_of_colony(const sim::EconomyState& st, int colony) {
    if (colony < 0 || colony >= st.colonies.count()) {
        return -1;
    }
    const int planet = st.colonies.i16(colony, 2);
    return planet >= 0 && planet < st.planets.count() ? st.planets.u8(planet, 2) : -1;
}

}  // namespace

sim::CombatSummary told_summary(const Session& session, const sim::EconomyState& tables, sim::CombatSummary summary) {
    if (summary.result < 0 && session.program_is_remake() && session.rules &&
        sim::guardian_holds_out(tables, summary.attacker, summary.star) &&
        play_rules(session)->combat.fix_guardian_must_fall) {
        summary.result = 0;
    }
    return summary;
}

void log_computed_battle(Session& session, sim::EconomyState& tables, const sim::CombatSummary& summary, bool once) {
    if (!session.program_is_remake() || (!session.comforts.message_log && !session.guests) || !session.save) {
        return;
    }
    const BattleQuestion q{
        .kind = BattleQuestion::Kind::report, .tables = &tables, .summary = told_summary(session, tables, summary)};
    log_battle(session, q, *session.save, battle_place(session, q, *session.save, summary.colony, summary.star), once);
}

void log_tactical_battle(Session& session, sim::EconomyState& tables, const sim::CombatState& combat, int star,
                         int result, int unseen, bool once, bool fought) {
    if (!session.program_is_remake() || !session.comforts.message_log || !session.save) {
        return;
    }
    BattleQuestion q{.kind = BattleQuestion::Kind::report, .tables = &tables};
    q.unseen_attackers = unseen;
    q.attacker_only = !fought;
    auto& summary = q.summary;
    summary.attacker = combat.attacker_player;
    summary.defender = combat.defender_player;
    summary.star = star;
    summary.colony = combat.colony_slot;
    summary.result = result;
    if (summary.colony >= 0) {
        summary.planet = combat.colony_tab.i16(summary.colony, kColonyPlanet);
    }
    // Slot 0 is the planet. The owner before the battle stands in the ship table it began with: a captured ship is a
    // loss of that side, whatever became of it. A ship that escaped has the mark of a lost one, too.
    constexpr int kRemoved = 5, kEscaped = 2, kCampaignShip = 0x1E, kShipOwner = 0x63;
    const auto& ships = combat.ships;
    for (int i = 1; i < combat.count; ++i) {
        const int ship = ships.i16(i, kCampaignShip);
        if (ship < 0 && ships.u8(i, sim::sf::drive) == 0) {
            continue;  // an orbital base; a monster has no drive either, but its place in the ship table
        }
        const int now = ships.u8(i, sim::sf::owner);
        const int before = ship >= 0 && ship < combat.ship_tab.count() ? combat.ship_tab.u8(ship, kShipOwner)
                                                                       : ships.u8(i, sim::sf::original_owner);
        const bool gone = ships.u8(i, sim::sf::removed) == kRemoved && ships.u8(i, sim::sf::retreating) != kEscaped;
        if (!gone && now == before) {
            continue;
        }
        const bool attacking = before == summary.attacker;
        auto& lost = attacking ? summary.attacker_killed : summary.defender_killed;
        const auto hull = static_cast<std::size_t>(ships.u8(i, sim::sf::hull_class));
        if (hull < lost.size()) {
            ++lost[hull];
        }
    }
    summary = told_summary(session, tables, summary);
    log_battle(session, q, *session.save, battle_place(session, q, *session.save, summary.colony, star), once);
}

// The screen of one question of the turn; `reply` gets the answer and lets the turn go on.
Expected<std::unique_ptr<ui::Screen>, std::string> battle_question_screen(
    Session& session, const BattleQuestion& q, std::shared_ptr<const save::SaveFile> snapshot,
    std::shared_ptr<ConfirmedAttacks> confirmed, std::function<void(BattleAnswer)> reply, std::string* lost) {
    if (q.kind == BattleQuestion::Kind::council && session.assets && snapshot) {
        return council_question(session, q, *snapshot, std::move(reply));  // it has no tables of a turn
    }
    if (!session.assets || !snapshot || q.tables == nullptr || q.turn == nullptr) {
        return Unexpected<std::string>{"battle question: no game or no pictures are loaded"};
    }
    OPENMOO2_LOG_DEBUG("app", "battle step: question {} (star {}, colony {}), generator {:08x}",
                       static_cast<int>(q.kind), q.star,
                       q.kind == BattleQuestion::Kind::invasion ? q.colony : q.choice.colony, q.tables->rng.seed());
    const bool for_guests = session.guests && q.kind == BattleQuestion::Kind::report;
    if ((session.comforts.message_log || for_guests) && leaves_log_line(q) && !q.told) {
        const BattlePlace at = battle_place_of(q);
        log_battle(session, q, *snapshot, battle_place(session, q, *snapshot, at.colony, at.star));
    }
    if (session.comforts.message_log && q.kind == BattleQuestion::Kind::bombing) {
        const std::string place = battle_place(session, q, *snapshot, q.choice.colony, -1);
        reply = [&session, q, snapshot, place, then = std::move(reply)](BattleAnswer answer) {
            log_human_bombing(session, q, *snapshot, place);
            then(answer);
        };
    }
    const sim::BattleFilm film = q.film;
    switch (q.kind) {
        case BattleQuestion::Kind::target:
            return at_star(session, q.star, ui::kPopupSize,
                           target_screen(session, q, *snapshot, std::move(confirmed), std::move(reply)));
        case BattleQuestion::Kind::choice:
            return at_star(session, star_of_colony(*q.tables, q.choice.colony),
                           {ui::kColonyPopupBox.w, ui::kColonyPopupBox.h},
                           colony_screen(session, q, *snapshot, std::move(reply)));
        case BattleQuestion::Kind::bombing:  // the original leaves the map alone while bombs fall
            return colony_screen(session, q, *snapshot, std::move(reply));
        case BattleQuestion::Kind::invasion:
            return invasion_notice(session, q, *snapshot, std::move(reply));
        case BattleQuestion::Kind::attacked:
            return attacked_notice(session, q, *snapshot, std::move(reply));
        case BattleQuestion::Kind::report:
            return report_screen(session, q, *snapshot, std::move(reply));
        case BattleQuestion::Kind::noncombat:
            return noncombat_notice(session, std::move(reply));
        case BattleQuestion::Kind::monster:
            return at_star(session, q.star, ui::kScreenSize,  // its picture is as large as the screen
                           monster_demand_screen(session, q, *snapshot, std::move(reply)));
        case BattleQuestion::Kind::bombed:
            return bombed_screen(session, q, *snapshot, std::move(reply));
        case BattleQuestion::Kind::speech:
            return attack_speech_screen(session, q, *snapshot, std::move(reply));
        case BattleQuestion::Kind::captured:
            return captured_screen(session, q, *snapshot, std::move(reply));
        case BattleQuestion::Kind::film:
            reply(kNoBattleAnswer);  // the turn goes on when the film is over
            return battle_film_screen(session, film, lost);
        case BattleQuestion::Kind::council:
            break;
    }
    return Unexpected<std::string>{"battle question: unknown kind"};
}

}  // namespace openmoo2::app
