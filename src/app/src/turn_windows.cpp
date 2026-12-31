// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The windows after a turn that look at the game (turn_windows.hpp): research, arrival, leader, spy, message of an
// empire, colony without project. Each one marks itself read with a ReadReport order.
#include "turn_windows.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <functional>
#include <initializer_list>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "battle_questions.hpp"
#include "game_inputs.hpp"
#include "leader_offers.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/door.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/own_pictures.hpp"
#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/text.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/before_orders.hpp"
#include "openmoo2/save/fleets.hpp"
#include "openmoo2/save/leaders_screen.hpp"
#include "openmoo2/save/races_screen.hpp"
#include "openmoo2/save/research_state.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/council.hpp"
#include "openmoo2/sim/research_view.hpp"
#include "openmoo2/sim/turn_windows.hpp"
#include "openmoo2/ui/arrival_report_screen.hpp"
#include "openmoo2/ui/audience_screen.hpp"
#include "openmoo2/ui/leader_notice_screen.hpp"
#include "openmoo2/ui/map_boxes.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/research_screen.hpp"
#include "openmoo2/ui/science_screen.hpp"
#include "planet_facts.hpp"
#include "settings_effects.hpp"
#include "shown_names.hpp"

namespace openmoo2::app {

std::string open_field_sentence(std::string_view field, bool german) {
    return render::utf8_to_font_text(german ? "Durchbruch: " : "Breakthrough: ") + std::string{field} +
           render::utf8_to_font_text(german ? ". Das Gebiet hat noch mehr zu bieten."
                                            : ". The field has more to offer.");
}

// Marks one report read; false when the game refused. The orders the player gave in the windows before can still be
// taken back (#1229): the mark joins the last one and is made again after it. The mark of a finished research field
// belongs to the choice of the next one and goes back with it.
bool mark_report_read(Session& session, sim::ReadReport::Kind kind, std::uint8_t number, std::uint8_t wordings) {
    const sim::Command command{.player = session.viewer,
                               .order = sim::ReadReport{.kind = kind, .number = number, .wordings = wordings}};
    session.undo.observe(session);
    if (!issue_command(session, command).ok()) {
        return false;
    }
    if (kind == sim::ReadReport::Kind::breakthrough) {
        session.undo.absorb(session);
    } else {
        session.undo.absorb(session, [command](Session& s) { (void)issue_command(s, command); });
    }
    return true;
}

namespace {

// Result of a check: the window to show, or nothing.
using Window = std::optional<ui::Transition>;
using Read = sim::ReadReport::Kind;

// Offsets in the player records of the save, name table starts and string numbers of the player's data.
constexpr std::size_t kFirstFieldStateByte = 0xC4;  // field 0 is known in every real game
constexpr std::uint8_t kFieldKnown = 3;
constexpr std::int64_t kFirstStardate = 35000;  // the original shows nothing at the start of a game
constexpr std::size_t kRaceByte = 0x25, kTargetFieldByte = 0x321;
constexpr std::size_t kFirstApplicationName = 83, kFirstBuildingName = 295;
constexpr std::size_t kEStringArrival = 456;  // "<ships> arrive at the <star> system"
constexpr std::size_t kEStringLeaderLevel = 1, kEStringLeaderJoins = 0x248, kEStringLeaderLeaves = 0x249;
// R strings of the spies' reports: own theft (as a box only when the scene cannot be shown), own sabotage, the empire
// that is blamed (appended), a theft from the viewer, a sabotage of the viewer.
constexpr std::size_t kRStringOwnTheft = 169, kRStringOwnSabotage = 170, kRStringFramed = 171, kRStringTheft = 172,
                      kRStringSabotage = 173;
constexpr std::size_t kScienceCaptionTheft = 2;  // BILLTEXT.LBX: "<technology> was stolen from <race> by your spy"
constexpr std::size_t kEStringTreaty = 0x275;    // + treaty number
// JIMTEXT2: the words for a trade and a research treaty, a system and a tribute as goods.
constexpr std::size_t kWordTrade = 73, kWordResearch = 74, kGoodsSystem = 58, kGoodsTribute = 72;
constexpr std::string_view kWords = "JIMTEXT2.LBX";

// A window that cannot be shown: log why and go on.
Window skip(const char* what, const std::string& why) {
    OPENMOO2_LOG_WARN("app", "{} not shown: {}", what, why);
    return std::nullopt;
}

// A window that is read already cannot be shown: the next one follows, also when it is of the same kind.
Window lost(Session& session, const char* what, const std::string& why) {
    tell_lost_window(session, what, why);
    return ui::Transition::stay();
}

// The state of the game while the reports of the viewer's turn are not through yet.
std::optional<sim::TurnState> open_reports(const Session& session) {
    if (!session.save || !session.assets || !session.rules || session.viewer >= session.save->players.size()) {
        return std::nullopt;
    }
    auto state = save::to_turn_state(*session.save, session.save_name);
    if (!state || state->stardate == kFirstStardate || ((state->reports_done >> session.viewer) & 1) != 0) {
        return std::nullopt;
    }
    return std::move(*state);
}

std::uint8_t player_byte(const Session& session, std::size_t player, std::size_t at) {
    return player < session.save->players.size() ? session.save->players[player].raw[at] : std::uint8_t{0};
}

// The game has no research target yet although field 0 is known: the player has to choose.
bool needs_first_field(const Session& session) {
    return session.save && save::full_stardate(*session.save) != kFirstStardate &&
           session.viewer < session.save->players.size() &&
           player_byte(session, session.viewer, kTargetFieldByte) == 0 &&
           player_byte(session, session.viewer, kFirstFieldStateByte) == kFieldKnown;
}

// The advisor dialog; null (with the reason in the log) when there is nothing to choose. `breakthrough`: the choice
// answers a finished field.
std::unique_ptr<ui::Screen> advisor(Session& session, bool breakthrough) {
    const auto none = [](const std::string& why) {
        OPENMOO2_LOG_WARN("app", "choice of a research field not shown: {}", why);
        return nullptr;
    };
    auto state = save::to_research_state(*session.save);
    if (!state) {
        return none(state.error().message);
    }
    const auto rules = play_rules(session);  // with the game's switches
    auto view = sim::research_box_view(*state, session.viewer, rules->research, false);
    if (!view) {
        return none(view.error());
    }
    bool any = false;
    for (const sim::ResearchSlot& slot : view->slots) {
        any = any || slot.present;
    }
    if (!any) {
        return none("no field is left");
    }
    // Remake: without the scientist's picture the choice opens all the same, so that the turns can go on (#1803).
    auto art = ui::load_research_advisor_art(*session.assets, *view, player_byte(session, session.viewer, kRaceByte),
                                             session.program_is_remake());
    if (!art) {
        (void)hold_question(session, art.error(), true);
        return none(art.error());
    }
    const ui::ResearchTurns turns = sim::research_turns(*state, session.viewer, *view, rules->research.fix_turns_shown,
                                                        rules->research.whole_numbers);
    const ui::ResearchChances chances =
        sim::research_chances(*state, session.viewer, *view, rules->research.whole_numbers);
    auto screen = std::make_unique<ui::ResearchBoxScreen>(std::move(*art), std::move(*view));
    screen->set_overlays(&session.overlays, turns, session.language);
    screen->set_chances(&session.comforts.research_chance, chances);
    screen->set_pick_handler([&session, breakthrough](std::uint8_t field, std::uint16_t app) -> ui::Transition {
        const sim::CommandResult r = issue_command(
            session, sim::Command{.player = session.viewer, .order = sim::ChooseResearch{.field = field, .app = app}});
        if (!r.ok()) {
            OPENMOO2_LOG_DEBUG("app", "advisor: field {} application {} refused", field, app);
            return ui::Transition::stay();
        }
        if (breakthrough) {
            (void)mark_report_read(session, Read::breakthrough);
        }
        OPENMOO2_LOG_DEBUG("app", "advisor: field {} application {} chosen, breakthrough={}", field, app, breakthrough);
        return ui::Transition::pop();
    });
    return screen;
}

// What an empire gives with its message (codes 0x90 and 0x95), as the original writes it.
// Offsets 0x75F.. in the empire record: tribute, technology, money and system it offers the viewer.
std::string goods_text(Session& session, const sim::TurnState& state, int empire) {
    const auto word = [&](std::size_t n, char code, const std::string& with) {
        auto text = session.assets->language_message(kWords, n);
        std::string out;
        for (const char c : text ? *text : std::string{}) {
            out += c == code ? with : std::string(static_cast<unsigned char>(c) < 0x80 ? 1 : 0, c);
        }
        return out;
    };
    const int viewer = session.viewer;
    if (const int tribute = state.players.u8_of(empire, 0x75F, viewer); tribute != 0) {
        return word(kGoodsTribute, '\x82', std::to_string(5 * tribute));
    }
    if (const auto tech = static_cast<std::size_t>(state.players.u8_of(empire, 0x767, viewer)); tech != 0) {
        auto names = session.assets->shown_tech_names();
        return names && kFirstApplicationName + tech < (*names)->size() ? (**names)[kFirstApplicationName + tech]
                                                                        : std::string{};
    }
    if (const int bc = state.players.i16_of(empire, 0x777, viewer); bc != 0) {
        return std::format("{} BC", bc);
    }
    const int star = state.players.i16_of(empire, 0x7B7, viewer);
    return star >= 0 && static_cast<std::size_t>(star) < session.save->stars.size()
               ? word(kGoodsSystem, '\x81', session.save->stars[static_cast<std::size_t>(star)].name)
               : std::string{};
}

}  // namespace

// The date an empire names: that of the running game, with a point or, in the other languages, a comma.
void add_message_date(const Session& session, std::int64_t stardate, sim::AudienceView& view) {
    const std::int64_t date = stardate + date_shift(session);
    view.facts[0x8E] = std::format("{}{}{}", date / 10, session.assets->language() == 0 ? '.' : ',', date % 10);
}

// The words before the race of the one who hears and of the one who speaks; other languages have none.
void add_articles(const Session& session, sim::AudienceView& view) {
    const auto article = [&](int empire) -> std::string {
        if (session.assets->language() != 0) {
            return {};
        }
        const std::string of = shown_race(session, *session.save, empire);
        return !of.empty() && std::string_view{"AEIOUaeiou"}.find(of.front()) != std::string_view::npos ? "an" : "a";
    };
    view.facts[0x84] = article(static_cast<int>(view.viewer));
    view.facts[0x85] = article(static_cast<int>(view.empire));
}

namespace {

// The texts for the placeholder codes of a statement (docs/re/formats/lbx-text.md "Diplomacy decoder").
void add_facts(Session& session, const sim::TurnState& state, sim::AudienceView& view, int number) {
    const int empire = view.empire, viewer = view.viewer;
    const auto byte = [&](int at) { return static_cast<int>(state.players.u8_of(empire, at, viewer)); };
    const auto words = [&](std::size_t n) {
        auto text = session.assets->language_message(kWords, n);
        return text ? *text : std::string{};
    };
    const auto treaty = [&](int n) {
        auto e = session.assets->e_strings();
        auto text = e ? (*e)->at(kEStringTreaty + static_cast<std::size_t>(n))
                      : decltype((*e)->at(0)){Unexpected{formats::TextError{}}};
        return text ? std::string{*text} : std::string{};
    };
    const auto race = [&](std::size_t n) { return shown_race(session, *session.save, static_cast<int>(n)); };
    const int star = state.players.i16_of(empire, 0x67F, viewer);
    const std::string star_name = star >= 0 && static_cast<std::size_t>(star) < session.save->stars.size()
                                      ? session.save->stars[static_cast<std::size_t>(star)].name
                                      : std::string{};
    const auto third = static_cast<std::size_t>(static_cast<std::uint8_t>(byte(0x787)));
    view.facts[0x94] = race(static_cast<std::size_t>(static_cast<std::uint8_t>(byte(0x7F6))));
    view.facts[0x81] = race(static_cast<std::size_t>(viewer));
    view.facts[0x82] = race(static_cast<std::size_t>(empire));
    add_articles(session, view);
    view.facts[0x86] = view.facts[0x93] = star_name;
    view.facts[0x87] = view.facts[0x88] = view.facts[0x91] = race(third);
    view.facts[0x8B] = third < session.save->players.size() ? session.save->players[third].leader : std::string{};
    const int held = byte(0x627);
    view.facts[0x8A] = held == 1 || held == 2 ? treaty(held)
                       : byte(0x62F) != 0     ? words(kWordTrade)
                       : byte(0x637) != 0     ? words(kWordResearch)
                                              : std::string{};
    const int ended = byte(0x6DF);
    view.facts[0x92] = ended == 7 ? words(kWordTrade) : ended == 8 ? words(kWordResearch) : treaty(ended);
    const int building = state.players.i16_of(empire, 0x66F, viewer);
    if (auto names = session.assets->shown_tech_names(); names && building >= 0) {
        const std::size_t n = kFirstBuildingName + static_cast<std::size_t>(building);
        view.facts[0x8D] = n < (*names)->size() ? (**names)[n] : std::string{};
    }
    if (auto names = session.assets->shown_tech_names(); names && number == kExchangeRequest) {
        const std::size_t n = kFirstApplicationName + static_cast<std::size_t>(byte(0x7AF));
        view.facts[0x89] = n < (*names)->size() ? (**names)[n] : std::string{};
    }
    add_message_date(session, state.stardate, view);
    view.facts[0x90] = view.facts[0x95] = goods_text(session, state, empire);
}

// The scene shows one text of the empire and no menu. `rng`: the generator as the scene finds it.
void make_statement(sim::AudienceView& view, sim::Rng rng, int message, std::uint8_t wordings) {
    const sim::MessageDraws draws = sim::draw_message_scene(rng, wordings);
    view.pick = draws.wording;
    view.hostile_theme = static_cast<std::uint8_t>(sim::kFirstHostileTheme + draws.tune);
    view.statement = true;
    view.talks = false;
    view.refusal_message = static_cast<std::uint8_t>(message);
}

// The popup about a leader: his portrait and skills, the full name above and `sentence(rank name)` below.
Expected<std::unique_ptr<ui::Screen>, std::string> leader_notice(
    Session& session, std::uint8_t leader, const std::function<std::string(const std::string&)>& sentence) {
    auto view = save::to_leader_notice_view(*session.save, session.viewer, leader, play_rules(session)->economy,
                                            play_rules(session)->leaders, session.save_name);
    if (!view) {
        return Unexpected<std::string>{view.error().message};
    }
    show_names(session, view->row);
    auto art =
        ui::load_leader_offer_art(*session.assets, view->row, shown_leader_rules(session), ui::LeaderOfferMode::notice);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    const std::string rank = ui::leader_rank_name((*art)->texts, view->row, view->kind);
    auto screen = std::make_unique<ui::LeaderNoticeScreen>(
        *art, view->row, ui::leader_full_name((*art)->texts, view->row, view->kind), sentence(rank));
    screen->set_skill_help(skill_help(session, ui::BoxPlace::map), view->kind);
    return std::unique_ptr<ui::Screen>{std::move(screen)};
}

// The box over a star's display that tells what the first ship found there; none for a leader, who has a notice.
std::shared_ptr<const ui::FindBoxArt> find_box(Session& session, const sim::ArrivalReport& report) {
    if (report.special == 0 || report.leader >= 0) {
        return nullptr;
    }
    auto art = ui::load_find_box_art(*session.assets, report.special);
    if (!art) {
        tell_lost_window(session, "find of an arrival report", art.error());
        return nullptr;
    }
    return *art;
}

// The notice about the leader who waited there, once the report is read: he joined, or left because the empire has
// enough of his kind.
std::unique_ptr<ui::Screen> found_leader(Session& session, const sim::ArrivalReport& report) {
    if (report.leader < 0) {
        return nullptr;
    }
    auto notice = leader_notice(session, static_cast<std::uint8_t>(report.leader), [&](const std::string& name) {
        const auto now = save::to_turn_state(*session.save, session.save_name);
        const bool joined = now && now->leaders.u8(report.leader, 0x3A) == session.viewer;
        auto e = session.assets->e_strings();
        auto format = e ? (*e)->at(joined ? kEStringLeaderJoins : kEStringLeaderLeaves)
                        : decltype((*e)->at(0)){Unexpected{formats::TextError{}}};
        return format_game_text(format ? std::string{*format} : std::string{},
                                std::array<FormatArg, 1>{std::string_view{name}});
    });
    if (!notice) {
        tell_lost_window(session, "leader found at a star", notice.error());
        return nullptr;
    }
    return std::move(*notice);
}

constexpr render::Size kLeaderNoticeSize{309, 223};  // its picture (MAINPUPS.LBX 0x33)

// The star the original shows with the notice of a new level (0x949A7): the leader's post, for a ship under way or
// without a post the home world's.
int star_of_leader(const Session& session, const sim::TurnState& state, std::uint8_t leader) {
    constexpr int kKind = 0x23, kPost = 0x35, kShipStar = 0x65, kUnderWay = 500, kOrdered = 1000;
    int star = leader < state.leaders.count() ? state.leaders.i16(leader, kPost) : -1;
    if (star >= 0 && state.leaders.u8(leader, kKind) == 0) {  // the post of an officer is his ship
        const int word = star < state.ships.count() ? state.ships.i16(star, kShipStar) : kUnderWay;
        star = word < kUnderWay ? word : (word >= kOrdered ? word - kOrdered : -1);
    }
    return star >= 0 ? star : star_of_tax_box(session);
}

// The scientist's sentence about a breakthrough. The original's says that the field is completed; with
// opt.research.repeat_each_tech it can still be open (#1692), then the sentence is ours.
ui::ScienceCaption breakthrough_caption(Session& session, const sim::Breakthrough& finished) {
    constexpr std::uint8_t kFieldOpen = 2;
    const auto names = session.assets->shown_tech_names();
    if (!finished.one_by_one || !names || finished.field >= (*names)->size() ||
        player_byte(session, session.viewer, kFirstFieldStateByte + finished.field) != kFieldOpen) {
        return {};
    }
    return {.own = open_field_sentence((**names)[finished.field], session.language == Language::german)};
}

}  // namespace

std::string leader_level_sentence(Session& session, std::uint8_t leader) {
    if (!session.save || !session.rules || !session.assets) {
        return {};
    }
    auto view = save::to_leader_notice_view(*session.save, session.viewer, leader, play_rules(session)->economy,
                                            play_rules(session)->leaders, session.save_name);
    // Only the texts of the window: the log has the sentence also while a file with its pictures is missing (#575). It
    // keeps the names of the data; the window has its own sentence.
    auto e = session.assets->data_e_strings();
    if (!view || !e) {
        return {};
    }
    ui::LeadersTexts texts;
    texts.e = *e;
    auto format = (*e)->at(kEStringLeaderLevel);
    if (!format) {
        return {};
    }
    const std::string rank = ui::leader_rank_name(texts, view->row, view->kind);
    return format_game_text(std::string{*format}, std::array<FormatArg, 1>{std::string_view{rank}});
}

// A colony's first word of the build queue, and a value in it that does not count as empty.
constexpr int kColonyQueueAt = 0x115;
constexpr std::uint16_t kQueueSeen = 0xFFFE;

// The box about a colony without a project whose screen cannot be shown: its name and what helps.
void tell_idle_colony(Session& session, std::uint16_t colony, const std::string& error) {
    OPENMOO2_LOG_WARN("app", "colony {} without a project not shown: {}", colony, error);
    if (!stops_the_game(session, error) || colony >= session.save->colonies.size()) {
        return;
    }
    const std::uint16_t planet = session.save->colonies[colony].planet;
    const std::uint16_t star = planet < session.save->planets.size() ? session.save->planets[planet].star : 0;
    session.data_missing = data_file_of(error);  // the next try looks for it
    session.pending_reports.push_back(
        idle_colony_text(session, printed_planet_name(session, star, planet), session.data_missing));
}

// Checks 3 and 4.
Window research_window(Session& session) {
    const auto state = open_reports(session);
    const auto finished =
        state ? sim::next_breakthrough(*state, play_rules(session)->research, session.viewer) : std::nullopt;
    const bool breakthrough = finished.has_value();
    if (!session.assets || !session.rules || (!breakthrough && !needs_first_field(session))) {
        return std::nullopt;
    }
    // The choice of the next field; without one the breakthrough is read all the same, unless a file is missing (#541).
    auto choose = [&session, breakthrough]() -> std::unique_ptr<ui::Screen> {
        auto screen = advisor(session, breakthrough);
        if (!screen && breakthrough && !session.windows_held) {
            (void)mark_report_read(session, Read::breakthrough);
        }
        return screen;
    };
    if (breakthrough && !finished->apps.empty()) {
        auto art = ui::load_science_art(*session.assets, player_byte(session, session.viewer, kRaceByte),
                                        finished->field, finished->apps, breakthrough_caption(session, *finished));
        if (art) {
            OPENMOO2_LOG_INFO("app", "empire {} has finished research field {} ({} applications)", session.viewer,
                              finished->field, finished->apps.size());
            return ui::Transition::push(
                std::make_unique<ui::ScienceScreen>(*art, session.options.animations, [choose]() -> ui::Transition {
                    auto next = choose();
                    return next ? ui::Transition::replace(std::move(next)) : ui::Transition::pop();
                }));
        }
        tell_lost_window(session, "finished research field", art.error());
    }
    auto screen = choose();
    return screen ? Window{ui::Transition::push(std::move(screen))} : std::nullopt;
}

// Check 8.
Window arrival_window(Session& session, bool leaders_only) {
    const auto state = open_reports(session);
    const auto report = state ? sim::next_arrival_report(*state, session.viewer, leaders_only) : std::nullopt;
    if (!report || report->star >= session.save->stars.size()) {
        return std::nullopt;
    }
    constexpr const char* kWhat = "arrival report";
    auto e = session.assets->e_strings();
    const auto text = [&](std::size_t n, const std::string& name) {
        auto format = e ? (*e)->at(n) : decltype((*e)->at(n)){Unexpected{formats::TextError{}}};
        return format_game_text(format ? std::string{*format} : std::string{},
                                std::array<FormatArg, 1>{std::string_view{name}});
    };
    auto popup = system_box_art(session, *session.save, report->star, session.viewer,
                                {.title_override = text(kEStringArrival, session.save->stars[report->star].name)});
    auto find = find_box(session, *report);
    // Read first: a report that cannot be shown must not come back.
    if (!mark_report_read(session, Read::arrival, report->star)) {
        return skip(kWhat, std::format("star {}", report->star));
    }
    if (!popup) {
        return lost(session, kWhat, popup.error());
    }
    auto screen = std::make_unique<ui::ArrivalReportScreen>(
        std::move(*popup), std::move(find), [&session](std::uint16_t colony) -> ui::Transition {
            auto next = open_colony_screen(session, colony);
            return next ? ui::Transition::replace(std::move(*next)) : ui::Transition::stay();
        });
    screen->set_original(session.program_is_classic());
    screen->set_planet_facts(
        [&session, star = report->star](std::uint8_t orbit) { return planet_facts_box(session, star, orbit); });
    if (auto notice = found_leader(session, *report)) {
        screen->set_first(std::move(notice));
    }
    return open_at_star(session, report->star, ui::kPopupSize, ui::Transition::push(std::move(screen)));
}

ArrivalFind read_arrival_at(Session& session, std::uint16_t star) {
    if (!session.save || !session.assets || !session.rules || star >= session.save->stars.size()) {
        return {};
    }
    const auto state = save::to_turn_state(*session.save, session.save_name);
    const auto report = state ? sim::arrival_at(*state, session.viewer, star) : std::nullopt;
    if (!report || !mark_report_read(session, Read::arrival, report->star)) {
        return {};
    }
    OPENMOO2_LOG_DEBUG("app", "star {}: the arrival is told by the choice of a planet, find {}", star, report->special);
    return {.box = find_box(session, *report), .leader = found_leader(session, *report)};
}

// The terms are settled before the ambassador names them, by the rules the answer is held to, so that what is shown is
// what happens (#2040). Gives the empires whose message nothing is left of.
std::vector<std::uint8_t> settle_shown_terms(const Session& session, sim::TurnState& state) {
    constexpr std::size_t kMessageByte = 0x657;  // empire record: what it says to each of the others
    const auto waiting = [&](int empire) { return state.players.u8_of(empire, kMessageByte, session.viewer); };
    std::vector<int> before;
    for (int e = 0; e < state.num_players; ++e) {
        before.push_back(waiting(e));
    }
    sim::settle_requests(state, *play_rules(session));
    std::vector<std::uint8_t> gone;
    for (int e = 0; e < state.num_players; ++e) {
        if (before[static_cast<std::size_t>(e)] != 0 && waiting(e) == 0) {
            gone.push_back(static_cast<std::uint8_t>(e));
        }
    }
    return gone;
}

std::shared_ptr<const save::SaveFile> with_settled_terms(Session& session) {
    // Each pass takes one message from the game, which settles the others anew.
    for (std::size_t n = 0; session.save && session.rules && n <= session.save->players.size(); ++n) {
        auto state = open_reports(session);
        if (!state || !sim::next_empire_message(*state, session.viewer)) {
            break;
        }
        const std::vector<std::uint8_t> gone = settle_shown_terms(session, *state);
        if (!gone.empty() &&
            issue_command(session, {.player = session.viewer,
                                    .order = sim::ReadReport{.kind = Read::message, .number = gone.front()}})
                .ok()) {
            continue;
        }
        auto shown = std::make_shared<save::SaveFile>(*session.save);
        if (const auto error = save::apply_turn_state(*shown, *state, session.save_name)) {
            OPENMOO2_LOG_WARN("app", "the terms for empire {} are not settled: {}", session.viewer, error->message);
            break;
        }
        return shown;
    }
    return session.save;
}

void tell_no_answer(Session& session) {
    session.data_notice = render::utf8_to_font_text(
        session.language == Language::german
            ? "Der Computer, auf dem das Spiel läuft, antwortet nicht. Die Frage eines Reichs wartet."
            : "The computer that runs the game does not answer. The question of an empire waits.");
    session.windows_held = true;
}

std::optional<std::vector<std::uint16_t>> techs_to_choose(Session& session, sim::TurnState& state, int empire) {
    if (session.door) {
        auto offer = session.door->talk(static_cast<std::uint8_t>(empire));
        return offer ? std::optional{std::move(offer->request_techs)} : std::nullopt;
    }
    const auto rules = play_rules(session);
    return sim::empire_request_techs(state, rules->diplomacy, rules->research, session.viewer, empire);
}

// Check 11. A request needs its scene; without it the program refuses it so that the other windows follow.
Window message_window(Session& session) {
    auto state = open_reports(session);
    // A copy at another computer does not know what the others have: the computer that decides has settled it
    // (with_settled_terms).
    if (state && !session.door) {
        for (const std::uint8_t empire : settle_shown_terms(session, *state)) {
            (void)mark_report_read(session, Read::message, empire);  // it is taken from the game
        }
    }
    const auto message = state ? sim::next_empire_message(*state, session.viewer) : std::nullopt;
    if (!message) {
        return std::nullopt;
    }
    constexpr const char* kWhat = "message of an empire";
    const bool question = sim::is_proposal_message(message->message);
    // How many wordings the player's data has: a statement's order draws with it.
    if (!question) {
        if (auto texts = ui::load_diplomacy_message(*session.assets, message->message);
            !texts && hold_question(session, texts.error())) {
            return std::nullopt;
        }
    }
    const std::uint8_t wordings = question ? std::uint8_t{0} : ui::audience_wordings(*session.assets, message->message);
    auto view = save::to_audience_view(*session.save, session.viewer, message->empire, *play_rules(session),
                                       session.save_name, session_view_options(session));
    Expected<std::shared_ptr<const ui::AudienceArt>, std::string> art = Unexpected<std::string>{"no view"};
    if (view) {
        show_names(session, *view);
        sim::Rng rng = state->rng;  // the order draws from the game's generator; a copy tells now what that will be
        if (question) {
            // The music, the wording of the message (prepared, not shown yet), the greeting's, then the request's.
            view->hostile_theme = sim::draw_hostile_theme(rng);
            (void)rng.next_raw();
            view->greeting_wording = rng.seed();
            (void)rng.next_raw();
            view->talks = true;
            view->request = {.message = message->message, .wording = rng.seed()};
            if (message->message == kExchangeRequest) {
                auto techs = techs_to_choose(session, *state, message->empire);
                if (!techs) {
                    // Without the list he could only refuse: the request waits until TURN (sit_down_again). An answer
                    // without a list (more requests than anybody has in a turn) holds nothing: it would come again
                    // and again, and TURN never reached the end of the turn, which always works.
                    OPENMOO2_LOG_WARN("app", "{} not shown: no answer about the exchange with empire {}", kWhat,
                                      message->empire);
                    if (!session.door || session.door->lost()) {
                        tell_no_answer(session);
                    }
                    return std::nullopt;
                }
                view->request.techs = std::move(*techs);
            }
        } else {
            make_statement(*view, rng, message->message, wordings);
        }
        add_facts(session, *state, *view, message->message);
        art = ui::load_audience_art(*session.assets, *view);
    }
    OPENMOO2_LOG_INFO("app", "empire {} has message {} for empire {}", message->empire, message->message,
                      session.viewer);
    if (question && !art && hold_question(session, view ? art.error() : std::string{})) {
        return std::nullopt;  // the player has to answer it himself, when the file is there again (#541)
    }
    // Without its scene a request is refused, so that the other windows follow.
    const bool heard = question ? art || issue_command(session, {.player = session.viewer,
                                                                 .order = sim::AnswerEmpire{.empire = message->empire}})
                                             .ok()
                                : mark_report_read(session, Read::message, message->empire, wordings);
    if (!heard) {
        return skip(kWhat, std::format("empire {}", message->empire));
    }
    if (!art) {
        return lost(session, kWhat, view ? art.error() : view.error().message);
    }
    auto screen = std::make_unique<ui::AudienceScreen>(std::move(*view), std::move(*art));
    screen->set_own_pictures(own_pictures(session, OwnPicture::audience));
    if (question) {
        ui::AudienceHandlers handlers;
        handlers.send = [&session](const sim::Command& command, bool) {
            sim::CommandResult r = issue_command(session, command);
            if (r.treaty_kept) {  // only in a campaign; read as the next window
                session.pending_reports.push_back(render::utf8_to_font_text(
                    session.language == Language::german
                        ? "In dieser Geschichte lässt sich dieses Verhältnis noch nicht ändern. Das Angebot gilt nicht "
                          "mehr, niemand hat etwas bezahlt."
                        : "In this story that treaty cannot be changed yet. The offer is void, nobody has paid."));
            }
            return r;
        };
        screen->set_handlers(std::move(handlers));
    }
    return ui::Transition::push(std::move(screen)).fading(true, false);
}

Window leader_window(Session& session) {
    const auto state = open_reports(session);
    const auto leader = state ? sim::next_leader_level(*state, session.viewer) : std::nullopt;
    if (!leader) {
        return std::nullopt;
    }
    constexpr const char* kWhat = "new level of a leader";
    auto e = session.assets->e_strings();
    auto screen = leader_notice(session, *leader, [&](const std::string& name) {
        auto format = e ? (*e)->at(kEStringLeaderLevel) : decltype((*e)->at(0)){Unexpected{formats::TextError{}}};
        return format_game_text(format ? std::string{*format} : std::string{},
                                std::array<FormatArg, 1>{std::string_view{name}});
    });
    OPENMOO2_LOG_INFO("app", "leader {} of empire {} has reached a new level", *leader, session.viewer);
    const int star = star_of_leader(session, *state, *leader);
    if (!mark_report_read(session, Read::leader, *leader)) {
        return skip(kWhat, std::format("leader {}", *leader));
    }
    if (!screen) {
        return lost(session, kWhat, screen.error());
    }
    return open_at_star(session, star, kLeaderNoticeSize, ui::Transition::push(std::move(*screen)));
}

Window spy_window(Session& session) {
    const auto state = open_reports(session);
    const auto deed = state ? sim::next_spy_deed(*state, session.viewer) : std::nullopt;
    if (!deed) {
        return std::nullopt;
    }
    constexpr const char* kWhat = "report of the spies";
    const auto race = [&](std::size_t n) { return shown_race(session, *session.save, static_cast<int>(n)); };
    auto names = session.assets->shown_tech_names();
    const auto name_at = [&](std::size_t first, std::size_t n) {
        return names && first + n < (*names)->size() ? (**names)[first + n] : std::string{};
    };
    const std::string tech = name_at(kFirstApplicationName, deed->tech);
    OPENMOO2_LOG_INFO("app", "spy report {} for empire {}: {} {}", deed->record, session.viewer,
                      deed->own ? "own" : "foreign", deed->sabotage ? "sabotage" : "theft");
    if (!mark_report_read(session, Read::spies, deed->record)) {
        return skip(kWhat, std::format("record {}", deed->record));
    }
    const std::string culprit = race(deed->other);
    if (deed->own && !deed->sabotage) {
        // A theft of the viewer's own spy is told in the laboratory scene, with the race of the victim.
        auto art =
            ui::load_science_art(*session.assets, player_byte(session, session.viewer, kRaceByte), 0, {deed->tech},
                                 {.message = kScienceCaptionTheft, .technology = tech, .race = culprit, .spy = true});
        if (art) {
            return ui::Transition::push(std::make_unique<ui::ScienceScreen>(*art, session.options.animations));
        }
        OPENMOO2_LOG_WARN("app", "{}: scene not shown: {}", kWhat, art.error());
    }
    auto r = session.assets->r_strings();
    auto notice = ui::load_notice_box_art(*session.assets);
    auto fonts = session.assets->fonts();
    if (!r || !notice || !fonts) {
        return lost(session, kWhat, !r ? r.error() : !notice ? notice.error() : fonts.error());
    }
    const auto text = [&](std::size_t n, std::initializer_list<std::string_view> words) {
        auto format = (*r)->at(n);
        const std::vector<FormatArg> args(words.begin(), words.end());
        return format_game_text(format ? std::string{*format} : std::string{}, args);
    };
    const std::string building = name_at(kFirstBuildingName, deed->building);
    const std::uint16_t planet_star =
        deed->planet < session.save->planets.size() ? session.save->planets[deed->planet].star : 0;
    const std::string planet = printed_planet_name(session, planet_star, deed->planet);
    std::string line;
    if (deed->own) {
        line = deed->sabotage ? text(kRStringOwnSabotage, {culprit, building, planet})
                              : text(kRStringOwnTheft, {tech, culprit});
        if (deed->framed >= 0) {
            line += text(kRStringFramed, {race(static_cast<std::size_t>(deed->framed))});
        }
    } else {
        line =
            deed->sabotage ? text(kRStringSabotage, {culprit, building, planet}) : text(kRStringTheft, {culprit, tech});
    }
    return ui::Transition::push(std::make_unique<ui::NoticeBoxScreen>(*notice, *fonts, std::move(line),
                                                                      ui::kNoticeTextBaseMap, ui::kNoticeMapShift));
}

Window idle_colony_window(Session& session) {
    auto state = open_reports(session);
    while (state) {
        const auto colony = sim::next_idle_colony(*state, session.viewer);
        if (!colony) {
            break;
        }
        // Leaving the colony screen fills an empty queue; a colony that is still empty would come again for ever.
        if (session.idle_colony_shown == *colony) {
            return skip("colony without a project", std::format("the queue of colony {} stays empty", *colony));
        }
        if (!session.idle_left_out.contains(*colony)) {
            auto screen = open_colony_screen(session, *colony);
            if (screen) {
                session.idle_colony_shown = *colony;
                return ui::Transition::push(std::move(*screen));
            }
            if (!session.program_is_remake()) {
                // Classic: the player has not seen it: it comes when the file is there again.
                if (hold_question(session, screen.error())) {
                    return std::nullopt;
                }
                session.idle_colony_shown = *colony;
                return skip("colony without a project", screen.error());
            }
            // Remake: a colony that builds nothing does not hold the turn (#1803). One whose conquered people wait is
            // not told here: conquered_window holds the turn and speaks of it.
            session.idle_left_out.insert(*colony);
            if (sim::next_conquered_colony(*state, session.viewer) != colony) {
                tell_idle_colony(session, *colony, screen.error());
            }
        }
        state->colonies.w16(*colony, kColonyQueueAt, kQueueSeen);  // in this copy only: the next one is asked
    }
    return std::nullopt;
}

// Check 14: the colony screen asks what to do with the conquered people (it opens with the question, #264). A colony
// whose question stays open when its screen was left is not shown again (as with an empty queue above). One whose
// screen cannot be shown keeps nobody from asking about the next.
Window conquered_window(Session& session) {
    constexpr const char* kWhat = "colony with conquered people";
    constexpr int kFate = 0x12F, kCitizens = 3;
    auto state = open_reports(session);
    bool lost_one = false;
    while (const auto colony = state ? sim::next_conquered_colony(*state, session.viewer) : std::nullopt) {
        if (session.idle_colony_shown == *colony) {
            return skip(kWhat, std::format("colony {} was shown", *colony));
        }
        auto screen = open_colony_screen(session, *colony);
        if (screen) {
            session.idle_colony_shown = *colony;
            return ui::Transition::push(std::move(*screen));
        }
        if (hold_question(session, screen.error())) {
            return std::nullopt;
        }
        (void)skip(kWhat, screen.error());
        lost_one = true;
        state->colonies.w8(*colony, kFate, kCitizens);  // in this copy only: the next one is asked
    }
    if (lost_one) {
        session.undo.answered_again();  // it cannot be asked: TURN does not wait for it for ever
    }
    return std::nullopt;
}

bool research_choice_waits(const Session& session) {
    if (needs_first_field(session)) {
        return true;
    }
    const auto state = open_reports(session);
    return state && sim::next_breakthrough(*state, play_rules(session)->research, session.viewer).has_value();
}

bool conquered_answer_taken_back(const Session& session) {
    if (!session.undo.conquered_back()) {
        return false;
    }
    const auto state = open_reports(session);
    return state && sim::next_conquered_colony(*state, session.viewer).has_value();
}

bool answer_taken_back(const Session& session) {
    return (session.undo.research_back() && research_choice_waits(session)) || conquered_answer_taken_back(session);
}

void close_answered_reports(Session& session) {
    if ((!session.undo.research_back() && !session.undo.conquered_back()) || session.windows_held ||
        needs_first_field(session)) {
        return;
    }
    const auto state = open_reports(session);
    if (state && sim::turn_window_waits(*state, session.viewer)) {
        return;
    }
    session.undo.answered_again();  // before the mark: it is made once
    if (state) {
        OPENMOO2_LOG_DEBUG("app", "the answer that was taken back is given again: reports marked read");
        (void)mark_report_read(session, Read::all);
    }
}

bool turn_windows_wait(const Session& session) {
    return needs_first_field(session) || open_reports(session).has_value();
}

std::vector<Session::NewShipsCount::Leaving> new_ships_leaving(int viewer, const sim::RecordTable& before,
                                                               const sim::RecordTable& after) {
    constexpr int kOwner = 0x63, kMode = 0x64, kStar = 0x65, kNew = 0x80;
    std::vector<Session::NewShipsCount::Leaving> out;
    for (int s = 0; s < std::min(before.count(), after.count()); ++s) {
        const bool fresh = before.u8(s, kOwner) == viewer && before.u8(s, kNew) != 0 && before.u8(s, kMode) == 0;
        if (fresh && after.u8(s, kMode) != 0 && after.u8(s, kOwner) == viewer) {
            out.push_back({.ship = static_cast<std::uint16_t>(s),
                           .star = static_cast<std::uint16_t>(before.u16(s, kStar)),
                           .order = static_cast<std::uint16_t>(after.u16(s, kStar))});
        }
    }
    return out;
}

Expected<sim::GameState, save::SaveError> map_game_state(const Session& session, const save::SaveFile& stored,
                                                         std::string_view name) {
    std::optional<save::SaveFile> held;
    const save::SaveFile& game = save::with_held_turns(stored, session.viewer, held);
    const auto& leaving = session.new_ships_unread.leaving;
    if (leaving.empty()) {
        return save::to_game_state(game, name);
    }
    save::SaveFile shown = game;
    for (const auto& l : leaving) {
        // Another order since then stands.
        if (l.ship < shown.ships.size() && shown.ships[l.ship].star_or_trip == l.order) {
            save::Ship& ship = shown.ships[l.ship];
            ship.mode = 0;
            ship.star_or_trip = l.star;
            ship.trip_turns_left = 0;
        }
    }
    return save::to_game_state(shown, name);
}

std::optional<std::uint16_t> ship_of_shown_fleet(const Session& session, const sim::FleetSight& fleet) {
    std::optional<std::uint16_t> found;
    sim::FleetSight one;
    for (const std::uint16_t member : fleet.members) {
        one.members = {member};
        const auto slot = save::slot_of_fleet(*session.save, one);
        const bool leaves = slot && std::ranges::any_of(session.new_ships_unread.leaving,
                                                        [&](const auto& l) { return l.ship == *slot; });
        if (slot && !leaves) {
            return slot;
        }
        found = found ? found : slot;
    }
    return found;
}

void show_ships_leaving(Session& session) {
    if (!session.new_ships_unread.leaving.empty()) {
        OPENMOO2_LOG_DEBUG("app", "{} new ships of player {} leave on the map", session.new_ships_unread.leaving.size(),
                           session.viewer);
        session.new_ships_unread.leaving.clear();
        ++session.revision;
    }
    release_held_map(session);
}

// The slots of the ships of others that the viewer sees in a turn that is being worked out; nullopt: the state could
// not be read (the log says why).
static std::optional<std::vector<std::uint16_t>> foreign_ships_in_sight(const Session& session,
                                                                        const sim::TurnState& now) {
    const auto game = std::make_unique<save::SaveFile>(*session.save);  // not on the turn thread's small stack
    if (const auto err = save::apply_turn_state(*game, now, session.save_name)) {
        OPENMOO2_LOG_WARN("app", "the map behind the windows of the turn is not held: {}", err->message);
        return std::nullopt;
    }
    const auto state = save::to_game_state(*game, session.save_name);
    if (!state) {
        OPENMOO2_LOG_WARN("app", "the map behind the windows of the turn is not held: {}", state.error().message);
        return std::nullopt;
    }
    std::vector<std::uint16_t> out;
    for (const sim::FleetSight& f : sim::galaxy_view(*state, session.viewer, session_view_options(session)).fleets) {
        for (const std::uint16_t member : f.members) {
            if (f.owner != session.viewer) {
                out.push_back(state->ships.at(member).slot);
            }
        }
    }
    std::ranges::sort(out);
    return out;
}

std::shared_ptr<sim::HeldMap> watch_held_map(const Session& session, sim::TurnHooks& hooks) {
    if (!session.program_is_classic() || !session.save || hotseat_game(session)) {
        return nullptr;
    }
    auto held = std::make_shared<sim::HeldMap>();
    // The original lists the fleets of the map anew at the end of step 29, and once more when an empire joins another
    // one in the council (docs/re/galaxy-map.md "Behind the windows of a turn").
    hooks.after_step = [&session, held, inner = hooks.after_step](sim::TurnState& now, const sim::StepRun& run) {
        if (inner) {
            inner(now, run);
        }
        const auto joins = [&run](const sim::TurnEffect& e) {
            return e.step == run.step && e.source == "council" && !e.v.empty() &&
                   e.v.front() == static_cast<std::int64_t>(sim::CouncilEffectKind::absorb);
        };
        if (run.step == sim::kStepSupplyRecallPass ||
            (run.step == sim::kStepCouncilTrigger && std::ranges::any_of(now.effects, joins))) {
            held->ships = foreign_ships_in_sight(session, now);
        }
    };
    return held;
}

void release_held_map(Session& session) {
    if (session.new_ships_unread.map) {
        OPENMOO2_LOG_DEBUG("app", "the map shows the owners of the stars and all fleets in sight again");
        session.new_ships_unread.map.reset();
        ++session.revision;
    }
}

sim::ViewOptions map_view_options(const Session& session) {
    sim::ViewOptions out = session_view_options(session);
    out.held = session.new_ships_unread.map;
    return out;
}

void hold_new_ships(Session& session, const ShipsAndEmpires& before, const ShipsAndEmpires& after) {
    constexpr int kCommandPoints = 0x3A, kCommandUsed = 0x3C, kIncome = 0xB2;
    const int me = session.viewer;
    session.new_ships_unread = {};
    if (me >= before.players.count() || me >= after.players.count()) {
        return;
    }
    const auto change = [&](int offset) {
        return static_cast<std::int16_t>(after.players.i16(me, offset) - before.players.i16(me, offset));
    };
    session.new_ships_unread = {.command_points = change(kCommandPoints),
                                .command_used = change(kCommandUsed),
                                .income = change(kIncome),
                                .leaving = new_ships_leaving(me, before.ships, after.ships)};
    OPENMOO2_LOG_DEBUG("app",
                       "new ships of empire {} count after the windows: command {:+}, income {:+}, {} go to another "
                       "star",
                       me, session.new_ships_unread.command_used, session.new_ships_unread.income,
                       session.new_ships_unread.leaving.size());
}

void finish_turn_windows(Session& session) {
    session.idle_colony_shown.reset();
    session.idle_left_out.clear();
    if (open_reports(session)) {
        OPENMOO2_LOG_DEBUG("app", "turn windows of player {} done: reports marked read", session.viewer);
        (void)mark_report_read(session, Read::all);
    }
    show_ships_leaving(session);
    session.new_ships_unread = {};
}

// The game is the one of the battle step: the war stands in it already. The turn draws with the number of wordings.
Expected<std::unique_ptr<ui::Screen>, std::string> attack_speech_screen(Session& session, const BattleQuestion& q,
                                                                        const save::SaveFile& game,
                                                                        std::function<void(BattleAnswer)> reply) {
    if (!session.rules) {
        return Unexpected<std::string>{"speech before an attack: no rule tables are loaded"};
    }
    if (const auto text = ui::load_diplomacy_message(*session.assets, q.message); !text) {
        return Unexpected<std::string>{text.error()};
    }
    const std::uint8_t wordings = ui::audience_wordings(*session.assets, static_cast<std::size_t>(q.message));
    const auto state = save::to_turn_state(game, session.save_name);
    if (!state) {
        return Unexpected<std::string>{state.error().message};
    }
    // Through the eyes of the game's current player: with several people the defender's, in Classic as in the original.
    auto view = save::to_audience_view(game, static_cast<sim::PlayerId>(state->current_player),
                                       static_cast<std::size_t>(q.attacker), *play_rules(session), session.save_name,
                                       session_view_options(session));
    if (!view) {
        return Unexpected<std::string>{view.error().message};
    }
    show_names(session, *view);
    make_statement(*view, q.tables->rng, q.message, wordings);
    add_facts(session, *state, *view, q.message);
    auto art = ui::load_audience_art(*session.assets, *view);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    OPENMOO2_LOG_INFO("app", "empire {} attacks empire {} as planned and says why (message {:#x})", q.attacker,
                      q.defender, q.message);
    reply({wordings, -1});
    auto screen = std::make_unique<ui::AudienceScreen>(std::move(*view), std::move(*art));
    screen->set_own_pictures(own_pictures(session, OwnPicture::audience));
    return std::unique_ptr<ui::Screen>{std::move(screen)};
}

}  // namespace openmoo2::app
