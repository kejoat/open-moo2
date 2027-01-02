// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Every window with a binding question (Screen::binding_question), every button of it: two and three clicks and a key
// that goes on count once (#2334, docs/design/turn-moments.md). Classic keeps every click. Without game data.
// A new window with such a question fails the last test here until it has its own line in windows().
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <memory>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "../../src/app/src/campaign_leaders.hpp"
#include "../editor/made_up_galaxy.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/ui/audience_screen.hpp"
#include "openmoo2/ui/battle_dialogs.hpp"
#include "openmoo2/ui/build_lists_screen.hpp"
#include "openmoo2/ui/choice_box.hpp"
#include "openmoo2/ui/council_screen.hpp"
#include "openmoo2/ui/delete_box.hpp"
#include "openmoo2/ui/editor_chart.hpp"
#include "openmoo2/ui/editor_check.hpp"
#include "openmoo2/ui/editor_screen.hpp"
#include "openmoo2/ui/editor_texts.hpp"
#include "openmoo2/ui/human_answer_screen.hpp"
#include "openmoo2/ui/leader_offer_screen.hpp"
#include "openmoo2/ui/leaders_screen.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/mod_orders_screen.hpp"
#include "openmoo2/ui/monster_demand_screen.hpp"
#include "openmoo2/ui/picks_again_screen.hpp"
#include "openmoo2/ui/research_screen.hpp"
#include "openmoo2/ui/rules_change_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/star_system_popup.hpp"
#include "openmoo2/ui/tactical_panel.hpp"
#include "research_fixture.hpp"
#include "wait_battle.hpp"

using namespace openmoo2;
using ui::Key;

namespace {

using Log = std::shared_ptr<std::vector<std::string>>;

// One window, fresh, at a moment at which it asks.
struct Made {
    std::unique_ptr<ui::Screen> screen{};
    std::function<std::string()> more{};     // beside the log: what it has done for good
    std::function<std::string()> touched{};  // and anything else a click has changed in it
    std::vector<render::Point> points{};     // its buttons, where it names none itself
    std::vector<int> spots{};                // the same as places the keys go to with Tab (the campaign editor)
};

// A window of the list: its class, the moment, how it is made and on how many of its buttons a click does something.
struct Window {
    std::string type;
    std::string moment;
    std::function<Made(const Log&, bool classic)> make;
    std::size_t live;
};

render::Point middle(const render::Rect& r) {
    return {r.x + (r.w / 2), r.y + (r.h / 2)};
}

ui::InputEvent mouse_event(ui::InputEvent::Type type, render::Point at, int clicks = 1) {
    ui::InputEvent e;
    e.type = type;
    e.pos = at;
    e.button = ui::MouseButton::left;
    e.clicks = clicks;
    return e;
}

ui::InputEvent key_event(Key key, char character = 0) {
    ui::InputEvent e;
    e.key = key;
    e.character = character;
    return e;
}

void ticks(ui::Screen& screen, int count) {
    for (int n = 0; n < count; ++n) {
        (void)screen.tick();
    }
}

// A click given to the window itself, to bring it to the moment that is tested.
void direct(ui::Screen& screen, render::Point at) {
    (void)screen.handle(mouse_event(ui::InputEvent::Type::mouse_down, at));
    (void)screen.handle(mouse_event(ui::InputEvent::Type::mouse_up, at));
}

// What lies under the window; with `next` it is what a click or Enter there opens.
class Opener final : public ui::Screen {
public:
    explicit Opener(std::unique_ptr<ui::Screen> next = nullptr) : next_(std::move(next)) {}
    [[nodiscard]] std::string_view name() const noexcept override { return "opener"; }
    ui::Transition handle(const ui::InputEvent& event) override {
        const bool opens = event.type == ui::InputEvent::Type::mouse_down ||
                           (event.type == ui::InputEvent::Type::key_down && ui::mark_presses(event));
        return opens && next_ ? ui::Transition::push(std::move(next_)) : ui::Transition::stay();
    }
    void draw(ui::Surface& /*surface*/) override {}

private:
    std::unique_ptr<ui::Screen> next_;
};

// --- The windows -----------------------------------------------------------------------------------------------------

// An audience: its menu of demands, a page of the list of technologies, or a request of the other empire.
enum class Talk : std::uint8_t { menu, demand, first_page, second_page, request, exchange };

Made audience(const Log& log, bool classic, Talk moment) {
    sim::AudienceView v;
    v.viewer = 0;
    v.empire = 2;
    v.enabled = {true, false, true, true, false, true, true, true};
    v.offers.demand.fill(true);
    v.messages = {31, 32, 33, 34, 35, 36, 37, 38};
    for (std::uint16_t k = 0; k < 13; ++k) {
        v.offers.demand_techs.push_back(static_cast<std::uint16_t>(k + 1));
    }
    if (moment == Talk::request) {
        v.request = {.message = 0x61};
    } else if (moment == Talk::exchange) {
        v.request = {.message = 0x65, .techs = {1, 2, 3, 4, 5, 6, 7, 8, 9}};
    }
    auto art = std::make_shared<ui::AudienceArt>();
    art->message = "hello";
    art->request_text = "give me";
    art->request_menu = {"well?", {"yes", "no"}};
    if (moment == Talk::exchange) {
        art->request_menu.entries.assign(9, "tech");
    }
    art->demand_menu = {"what?", {"0", "1", "2", "3", "4", "5", "tech", "system", "8", "cancel"}};
    art->cancel = "cancel";
    art->next_page = "next";
    art->previous_page = "previous";
    art->replies[0x25] = {"pity"};
    auto made = std::make_unique<ui::AudienceScreen>(std::move(v), art);
    made->set_escape_leaves(!classic);
    ui::AudienceHandlers handlers;
    handlers.send = [log](const sim::Command& c, bool preview) {
        if (!preview) {
            log->push_back(sim::to_text(c));
        }
        return sim::CommandResult{};
    };
    made->set_handlers(std::move(handlers));
    ui::AudienceScreen& screen = *made;
    const auto line = [&screen](std::size_t entry) {
        direct(screen, middle(screen.held_buttons().at(entry).field));
        ticks(screen, 60);
    };
    ticks(screen, 1);
    direct(screen, {320, 240});  // the entrance
    ticks(screen, ui::AudienceScreen::kTicksPerFrame + 60);
    if (moment == Talk::request || moment == Talk::exchange) {
        direct(screen, {60, 143});  // behind the greeting comes the question
        ticks(screen, 60);
    }
    if (moment == Talk::demand || moment == Talk::first_page || moment == Talk::second_page) {
        line(1);  // demand
    }
    if (moment == Talk::first_page || moment == Talk::second_page) {
        line(6);  // a technology
    }
    if (moment == Talk::second_page) {
        line(11);  // the next page
    }
    return {.screen = std::move(made),
            .touched = [&screen] { return std::format("level {}", static_cast<int>(screen.state().level)); }};
}

Made target(const Log& log, bool /*classic*/) {
    auto art = std::make_shared<ui::StarSystemPopupArt>();
    for (const auto& [orbit, corner] :
         {std::pair{std::uint8_t{3}, render::Point{60, 100}}, std::pair{std::uint8_t{0}, render::Point{200, 110}}}) {
        ui::PopupPlanet p;
        p.orbit = orbit;
        p.dim = 20;
        p.corner = corner;
        art->planets.push_back(p);
    }
    ui::PopupIcon fleet;
    fleet.owner = 4;
    fleet.field = {40, 240, 16, 16};
    art->ships.push_back(fleet);
    return {.screen = std::make_unique<ui::TargetDialog>(art, [log](const ui::TargetPick& p) {
                log->push_back(std::format("target {} {}", static_cast<int>(p.kind), p.value));
                return ui::Transition::pop();
            })};
}

Made planet_choice(const Log& log, bool classic) {
    auto art = std::make_shared<ui::StarSystemPopupArt>();
    for (const auto& [orbit, corner] :
         {std::pair{std::uint8_t{3}, render::Point{60, 100}}, std::pair{std::uint8_t{0}, render::Point{200, 110}}}) {
        ui::PopupPlanet p;
        p.orbit = orbit;
        p.dim = 20;
        p.corner = corner;
        art->planets.push_back(p);
    }
    auto made = std::make_unique<ui::PlanetChoiceScreen>(
        art, ui::kArrivalReportOrigin,
        [log](ui::PlanetChoiceScreen& self, std::uint8_t orbit) {
            log->push_back(std::format("planet {}", orbit));
            self.finish(ui::Transition::pop());
            return ui::Transition::stay();
        },
        [log] {
            log->push_back("closed");
            return ui::Transition::pop();
        });
    made->set_original(classic);
    return {.screen = std::move(made)};
}

// The beaten colony: while the bombs fall, or with none left.
Made colony(const Log& log, bool /*classic*/, int bombs) {
    auto left = std::make_shared<int>(bombs);
    auto made = std::make_unique<ui::ColonyPopup>(
        std::make_shared<ui::ColonyPopupArt>(),
        ui::ColonyPopup::Model{.view =
                                   [left] {
                                       sim::ColonyPopupView v;
                                       v.population = 5;
                                       v.bombs = *left;
                                       v.attacker.counts[1] = 4;
                                       v.mind_pick = true;
                                       v.mind_control = sim::MindControlRefusal::none;
                                       v.converter = true;
                                       return v;
                                   },
                               .drop = [left] { return --*left; },
                               .answer = [log](int a) { log->push_back(std::format("colony {}", a)); }});
    const ui::ColonyPopup& popup = *made;
    ticks(*made, 1);
    return {.screen = std::move(made),
            .more = [left] { return std::format("bombs {}", *left); },
            .touched = [&popup] { return std::format("{}", static_cast<int>(popup.bombing())); }};
}

Made raid_or_capture(const Log& log, bool /*classic*/) {
    return {.screen = std::make_unique<ui::TacticalBoardScreen>(
                std::make_shared<ui::TacticalPanelArt>(), 9,
                [log](bool capture, int marines) { log->push_back(std::format("board {} {}", capture, marines)); })};
}

// The options panel of a battle by hand: what a click does for good there is what it does to the ships.
Made battle_options(const Log& /*log*/, bool classic) {
    test::WaitBattle p;
    ui::TacticalScreen& screen = *p.screen;
    const sim::TacticalState* const state = p.state;
    screen.set_remake_input(!classic);
    const auto& hit = ui::kTacticalButtons.at(static_cast<std::size_t>(ui::TacticalButton::options)).hit;
    direct(screen, {(hit.x1 + hit.x2) / 2, (hit.y1 + hit.y2) / 2});
    ticks(screen, 200);
    return {.screen = std::move(p.screen),
            .more =
                [state] {
                    std::string out = std::format("ship {}", state->current);
                    for (int i = 1; i < state->combat.count; ++i) {
                        out += std::format(" {},{}", state->combat.ships.u8(i, test::sf::grid_x),
                                           state->combat.ships.u8(i, test::sf::grid_y));
                    }
                    return out;
                },
            .touched =
                [state, &screen] {
                    return std::format("panel {} {} {} {}", screen.binding_question().has_value(), state->super_fast,
                                       state->impact_test, state->saved_cc);
                }};
}

// The council: the vote, or the answer to its ruling.
Made council(const Log& log, bool classic, bool ruling) {
    sim::CouncilView v;
    v.candidate = {1, 2};
    v.candidate_votes = {5, 3};
    v.candidate_leader = {"A", "B"};
    v.human = 0;
    auto art = std::make_shared<ui::CouncilArt>();
    art->text.assign(0x1C - 0x0B + 1, "x");
    auto made = std::make_unique<ui::CouncilScreen>(
        v, art,
        [ruling](int /*vote*/) {
            sim::CouncilOutcome out;
            out.winner = ruling ? 1 : -1;
            return out;
        },
        [log](int vote, int answer) {
            log->push_back(std::format("vote {} answer {}", vote, answer));
            return ui::Transition::pop();
        });
    made->set_remake(!classic);
    const ui::CouncilScreen& screen = *made;
    const auto wanted = ruling ? ui::CouncilStage::answer_menu : ui::CouncilStage::vote_menu;
    for (int n = 0; n < 20 && screen.state().stage != wanted; ++n) {
        if (screen.state().stage == ui::CouncilStage::vote_menu) {
            (void)made->handle(key_event(Key::character, '1'));
        } else {
            direct(*made, {5, 5});
        }
        ticks(*made, 60);
    }
    return {.screen = std::move(made)};
}

Made other_person(const Log& log, bool /*classic*/, bool picker) {
    auto art = std::make_shared<ui::AudienceArt>();
    art->counter_menu = {"well?", {"accept", "reject", "more"}};
    if (picker) {
        art->counter_menu.entries.assign(15, "item");
        art->counter_menu.entries.push_back("cancel");
    }
    art->next_page = "next";
    art->previous_page = "previous";
    auto made = std::make_unique<ui::HumanAnswerScreen>(
        sim::AudienceView{}, art, "words", render::Point{500, 300},
        [log](int entry, render::Point) { log->push_back(std::format("answer {}", entry)); }, picker);
    ticks(*made, 1);
    return {.screen = std::move(made)};
}

Made leader_offer(const Log& log, bool /*classic*/) {
    sim::LeaderRow row;
    row.cost = 30;
    return {.screen = std::make_unique<ui::LeaderOfferScreen>(
                std::make_shared<ui::LeaderOfferArt>(), row, 1, ui::LeaderOfferMode::after_turn, 100, "",
                [log](bool hired) { log->push_back(std::format("hired {}", hired)); })};
}

Made monster(const Log& log, bool classic, bool star) {
    ui::MonsterDemandScreen::Model m;
    m.can_pay = true;
    m.star = 0;
    m.map.map_scale = 10;
    m.map.stars = {
        {.name = "a", .x = 100, .y = 100}, {.name = "b", .x = 300, .y = 200}, {.name = "c", .x = 200, .y = 300}};
    m.answer = [log](int chosen) { log->push_back(std::format("monster {}", chosen)); };
    auto made = std::make_unique<ui::MonsterDemandScreen>(std::make_shared<ui::MonsterDemandArt>(), std::move(m));
    made->set_remake_input(!classic);
    const ui::MonsterDemandScreen& screen = *made;
    ticks(*made, 1);
    if (star) {
        direct(*made, middle(ui::kMonsterDemandButtons[1]));  // ACCEPT
        ticks(*made, 60);
        REQUIRE(screen.state() == ui::MonsterDemandScreen::State::choose_star);
    }
    return {.screen = std::move(made),
            .touched = [&screen] { return std::format("{}", static_cast<int>(screen.state())); }};
}

std::shared_ptr<const render::Sprite> block(std::int32_t w, std::int32_t h) {
    auto s = std::make_shared<render::Sprite>();
    s->size = {w, h};
    s->coding = render::Sprite::Coding::raw;
    s->bytes.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), 9);
    return s;
}

Made picks_again(const Log& log, bool /*classic*/) {
    auto sheet = std::make_shared<ui::CustomRaceArt>();
    auto fonts = std::make_shared<render::FontSet>();
    fonts->faces[4].advance.fill(8);
    sheet->fonts = fonts;
    sheet->name_bar = block(378, 40);
    sheet->buttons = {block(98, 28), block(98, 28)};
    sheet->pressed_buttons = {block(98, 28), block(98, 28)};
    sheet->refusals = {"food", "limit", "picks"};
    sheet->rules.ability_cost.fill(0);
    auto art = std::make_shared<ui::PicksAgainArt>();
    art->sheet = sheet;
    art->notice = std::make_shared<ui::NoticeBoxArt>();
    auto made = std::make_unique<ui::PicksAgainScreen>(art, sim::CustomRace{}, [log](const auto&) {
        log->push_back("accepted");
        return ui::Transition::pop();
    });
    (void)made->handle(key_event(Key::escape));  // the introduction
    ticks(*made, 1);
    return {.screen = std::move(made)};
}

// The advisor's research dialog, with the slots or with the list of a branch.
Made advisor(const Log& log, bool /*classic*/, bool list) {
    static content::DataFiles files{test::make_research_data("binding-advisor")};
    static ui::Assets assets(files);
    sim::ResearchBoxView view;
    view.columns = {3, 2, 1, 4, 5, 6, 7, 8};
    for (std::uint8_t i = 0; i < 6; ++i) {
        sim::ResearchListGroup group;
        group.field = static_cast<std::uint8_t>(10 + i);
        group.state = i == 0 ? sim::ResearchListState::target : sim::ResearchListState::open;
        for (std::uint16_t k = 0; k < 4; ++k) {
            group.entries.push_back({static_cast<std::uint16_t>(group.field + k), group.state});
        }
        view.lists[0].push_back(group);
    }
    view.slots[0].present = true;
    view.slots[0].field = 10;
    view.slots[0].lines = {{10, false, false}};
    const auto art = ui::load_research_advisor_art(assets, view, 0);
    REQUIRE(art);
    auto made = std::make_unique<ui::ResearchBoxScreen>(*art, view);
    made->set_pick_handler([log](std::uint8_t field, std::uint16_t app) {
        log->push_back(std::format("research {} {}", field, app));
        return ui::Transition::pop();
    });
    ticks(*made, 1);
    if (list) {
        direct(*made, {102 + 81, 31});  // the head of the first branch
        ticks(*made, 60);
        REQUIRE(made->state().list.has_value());
    }
    const ui::ResearchBoxScreen& screen = *made;
    return {.screen = std::move(made), .touched = [&screen] {
                return std::format("list {}",
                                   screen.state().list ? static_cast<int>(screen.state().list->page) + 1 : 0);
            }};
}

Made yes_or_no(const Log& log, bool /*classic*/, bool weighs) {
    auto made = std::make_unique<ui::ConfirmBoxScreen>(nullptr, nullptr, "?",
                                                       [log](bool yes) { log->push_back(yes ? "yes" : "no"); });
    if (weighs) {
        made->set_weighs();
    }
    return {.screen = std::move(made)};
}

Made choice(const Log& log, bool /*classic*/) {
    auto fonts = std::make_shared<render::FontSet>();
    for (render::FontFace& face : fonts->faces) {
        face.height = 13;
        face.advance.fill(4);
    }
    return {.screen = std::make_unique<ui::ChoiceBoxScreen>(
                nullptr, fonts,
                ui::ChoiceBoxScreen::Words{.title = "T", .text = "TEXT", .back = "BACK", .next = "NEXT"},
                std::vector<ui::ChoiceOption>{{.text = "ONE"}, {.text = "TWO"}, {.text = "THREE"}},
                ui::ChoiceBoxScreen::Hooks{.choose =
                                               [log](std::size_t option) {
                                                   log->push_back(std::format("option {}", option));
                                                   return ui::Transition::pop();
                                               },
                                           .leave =
                                               [log] {
                                                   log->push_back("left");
                                                   return ui::Transition::stay();
                                               }})};
}

// The note behind the orders of a mod (#2847), when it has been read long enough.
Made mod_orders(const Log& log, bool /*classic*/) {
    ui::ModOrdersNote note{.lines = {{.text = "one", .given = true}}, .can_go_back = true, .can_stop = true};
    auto made = std::make_unique<ui::ModOrdersScreen>(nullptr, note, Language::english,
                                                      ui::ModOrdersScreen::Hooks{.back =
                                                                                     [log, note] {
                                                                                         log->push_back("back");
                                                                                         return note;
                                                                                     },
                                                                                 .stop =
                                                                                     [log, note] {
                                                                                         log->push_back("stop");
                                                                                         return note;
                                                                                     }});
    const ui::ModOrdersScreen& screen = *made;
    std::vector<render::Point> points;
    for (std::size_t b = 0; b < ui::kModOrdersButtons; ++b) {
        points.push_back(middle(screen.button(static_cast<ui::ModOrdersButton>(b))));
    }
    return {.screen = std::move(made),
            .touched = [&screen] { return std::string{screen.shows_list() ? "list" : ""}; },
            .points = std::move(points)};
}

// The question before a save goes: CANCEL and DELETE.
Made delete_box(const Log& log, bool /*classic*/) {
    auto made = std::make_unique<ui::DeleteBoxScreen>(
        nullptr, ui::DeleteQuestion{.question = "?"},
        [log] {
            log->push_back("deleted");
            return ui::Transition::pop();
        },
        Language::english);
    const ui::DeleteBoxScreen& screen = *made;
    std::vector<render::Point> points{middle(screen.button(false)), middle(screen.button(true))};
    return {
        .screen = std::move(made), .touched = [] { return std::string{"still asks"}; }, .points = std::move(points)};
}

Made rules_change(const Log& log, bool /*classic*/) {
    return {.screen = std::make_unique<ui::RulesChangeScreen>(
                nullptr, std::span<const sim::RuleOptionDef>{}, sim::RuleChanges{}, ui::RulesChangeFacts{},
                [log] {
                    log->push_back("changed");
                    return std::string{};
                },
                Language::english),
            .points = {middle(ui::rules_change_button(false)), middle(ui::rules_change_button(true))}};
}

// The build lists after DELETE has been pressed once.
Made delete_list(const Log& /*log*/, bool /*classic*/) {
    auto made = std::make_unique<ui::BuildListsScreen>(
        ui::BuildListsArt{},
        std::vector<BuildList>{{"one", BuildListStart::none, {1}}, {"two", BuildListStart::none, {2}}},
        ui::BuildListsScreen::Place{}, ui::BuildListsScreen::Hooks{});
    const ui::BuildListsScreen& screen = *made;
    ticks(*made, 1);
    direct(*made, middle(ui::build_lists_button_rect(3)));
    ticks(*made, 60);
    Made out{.more = [&screen] { return std::format("lists {}", screen.lists().size()); }};
    for (std::size_t b = 0; b < 4; ++b) {
        out.points.push_back(middle(ui::build_lists_button_rect(b)));
    }
    out.screen = std::move(made);
    return out;
}

// The campaign editor (its guide, its chart, its list of mistakes or its texts) with work that cannot be saved, after
// BACK or after PLAY.
template <class Editor>
Made unsaved_editor(const Log& log, bool /*classic*/, int warned) {
    auto desk = std::make_shared<ui::EditorDesk>();
    auto work = editor::Work::begin("en", std::filesystem::path{std::string(4000, 'x')}, 1, test::made_up_look());
    REQUIRE(work.has_value());
    desk->work = std::move(*work);
    constexpr bool kList = std::is_same_v<Editor, ui::CheckScreen>, kTexts = std::is_same_v<Editor, ui::TextsScreen>;
    if constexpr (std::is_same_v<Editor, ui::ChartScreen>) {
        desk->place.page = ui::EditorPage::chart;
    } else if constexpr (kList || kTexts) {  // nothing to type in at once: the title gets its words here
        desk->place.page = kList ? ui::EditorPage::check : ui::EditorPage::texts;
        REQUIRE(desk->work->type(editor::Work::Text::title, "title", "Mine").empty());
    }
    ui::EditorHost host;
    host.play = [log] {
        log->push_back("played");
        return ui::Transition::push(std::make_unique<Opener>());  // the test game comes over the editor
    };
    host.leave = [log] {
        log->push_back("left");
        return ui::Transition::pop();
    };
    host.show_box = [](const std::string&, const std::string&) { return ui::Transition::stay(); };
    host.new_seed = [] { return 1000U; };
    auto made = std::make_unique<Editor>(nullptr, nullptr, desk, Language::english, std::move(host));
    ticks(*made, 1);
    if constexpr (!kList && !kTexts) {
        for (const char c : std::string_view{"Mine"}) {
            (void)made->handle(key_event(Key::character, c));
        }
    }
    Made out;
    for (const auto& spot : made->spots()) {
        if (spot.id == ui::editor_spot::kBack || spot.id == ui::editor_spot::kPlay) {
            out.points.push_back(middle(spot.rect));
            out.spots.push_back(spot.id);
        }
    }
    for (const auto& spot : made->spots()) {
        if (spot.id == warned) {
            direct(*made, middle(spot.rect));
        }
    }
    ticks(*made, 60);
    out.screen = std::move(made);
    return out;
}

// The Start button on the choice before a campaign map.
Made leader_choice(const Log& log, bool /*classic*/) {
    static const auto session = [] {
        auto rules = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(rules.has_value());
        auto s = std::make_unique<app::Session>();
        s->rules = std::make_shared<content::GameRules>(std::move(*rules));
        return s;
    }();
    auto fonts = std::make_shared<render::FontSet>();
    auto& face = fonts->faces[ui::kNoticeFont];
    face.height = 13;
    face.vspace = 2;
    face.advance.fill(6);
    campaign::LeaderChoice choice{.limit = 1, .places = {4, 4}};
    choice.rows = {{{0, 60}, 0, true, true}, {{1, 50}, 0, true, false}};
    auto screen = std::make_unique<app::LeaderBox>(
        *session, nullptr, fonts, ui::LeadersTexts{}, choice, sim::EconomyState{}, 0, ui::BoxPlace::screen,
        [log](std::vector<int>) {
            log->push_back("start");
            return ui::Transition::pop();
        },
        [] { return ui::Transition::pop(); });
    const auto& box = screen->layout();
    const render::Point start{box.at.x + ui::kNoticeBoxWidth / 2, box.at.y + 42 + box.body_height - 3};
    return {.screen = std::move(screen), .points = {start}};
}

// Every window with a binding question, at each moment at which it asks something of its own.
#define WINDOW(Class, moment, live, ...)                                         \
    Window {                                                                     \
        #Class, moment,                                                          \
            [](const Log& log, bool classic) {                                   \
                Made made = __VA_ARGS__;                                         \
                REQUIRE(dynamic_cast<ui::Class*>(made.screen.get()) != nullptr); \
                REQUIRE(made.screen->binding_question().has_value());            \
                return made;                                                     \
            },                                                                   \
            live                                                                 \
    }

const std::vector<Window>& windows() {
    static const std::vector<Window> list{
        {"LeaderBox", "start with the marked leaders", leader_choice, 1},
        WINDOW(AudienceScreen, "the first menu", 6, audience(log, classic, Talk::menu)),
        WINDOW(AudienceScreen, "the demands", 10, audience(log, classic, Talk::demand)),
        WINDOW(AudienceScreen, "a list", 12, audience(log, classic, Talk::first_page)),
        WINDOW(AudienceScreen, "the second page of a list", 3, audience(log, classic, Talk::second_page)),
        WINDOW(AudienceScreen, "a request", 2, audience(log, classic, Talk::request)),
        WINDOW(AudienceScreen, "a request for one of nine", 9, audience(log, classic, Talk::exchange)),
        WINDOW(TargetDialog, "the target of an attack", 4, target(log, classic)),
        WINDOW(PlanetChoiceScreen, "the planet to settle", 3, planet_choice(log, classic)),
        WINDOW(ColonyPopup, "while the bombs fall", 6, colony(log, classic, 1000)),
        WINDOW(ColonyPopup, "without bombs", 4, colony(log, classic, 0)),
        WINDOW(TacticalBoardScreen, "raid or capture", 2, raid_or_capture(log, classic)),
        WINDOW(TacticalScreen, "the options panel", 3, battle_options(log, classic)),
        WINDOW(CouncilScreen, "the vote", 3, council(log, classic, false)),
        WINDOW(CouncilScreen, "the ruling", 2, council(log, classic, true)),
        WINDOW(HumanAnswerScreen, "an answer", 3, other_person(log, classic, false)),
        WINDOW(HumanAnswerScreen, "a list to answer with", 12, other_person(log, classic, true)),
        WINDOW(LeaderOfferScreen, "the offer", 2, leader_offer(log, classic)),
        WINDOW(MonsterDemandScreen, "pay or not", 2, monster(log, classic, false)),
        WINDOW(MonsterDemandScreen, "the star", 3, monster(log, classic, true)),
        WINDOW(PicksAgainScreen, "the picks", 1, picks_again(log, classic)),
        WINDOW(ResearchBoxScreen, "the advisor", 9, advisor(log, classic, false)),
        WINDOW(ResearchBoxScreen, "the advisor's list", 1, advisor(log, classic, true)),
        WINDOW(ConfirmBoxScreen, "a question", 2, yes_or_no(log, classic, false)),
        WINDOW(ConfirmBoxScreen, "a question that weighs", 2, yes_or_no(log, classic, true)),
        WINDOW(ChoiceBoxScreen, "a choice", 3, choice(log, classic)),
        WINDOW(DeleteBoxScreen, "the question before a deletion", 2, delete_box(log, classic)),
        WINDOW(ModOrdersScreen, "the note of a mod's orders", 4, mod_orders(log, classic)),
        WINDOW(RulesChangeScreen, "the rules of a running game", 1, rules_change(log, classic)),
        WINDOW(BuildListsScreen, "DELETE once more", 2, delete_list(log, classic)),
        WINDOW(EditorScreen, "once more leaves", 1,
               unsaved_editor<ui::EditorScreen>(log, classic, ui::editor_spot::kBack)),
        WINDOW(EditorScreen, "once more plays", 1,
               unsaved_editor<ui::EditorScreen>(log, classic, ui::editor_spot::kPlay)),
        WINDOW(ChartScreen, "once more leaves", 1,
               unsaved_editor<ui::ChartScreen>(log, classic, ui::editor_spot::kBack)),
        WINDOW(ChartScreen, "once more plays", 1,
               unsaved_editor<ui::ChartScreen>(log, classic, ui::editor_spot::kPlay)),
        WINDOW(CheckScreen, "once more plays", 1,
               unsaved_editor<ui::CheckScreen>(log, classic, ui::editor_spot::kPlay)),
        WINDOW(TextsScreen, "once more plays", 1,
               unsaved_editor<ui::TextsScreen>(log, classic, ui::editor_spot::kPlay)),
    };
    return list;
}

// Classes that only pass the question of another window on.
const std::set<std::string> kPassOn{"ScreenChain"};

// --- The hands -------------------------------------------------------------------------------------------------------

// A window on the stack, above what opens it or just lies under it.
struct Play {
    Log log = std::make_shared<std::vector<std::string>>();
    Made made;
    ui::ScreenStack stack;
    const ui::Screen* screen = nullptr;

    Play(const Window& window, bool classic, bool opened) : made(window.make(log, classic)) {
        stack.set_original_keys([classic] { return classic; });
        stack.set_fade_speed(0);
        screen = made.screen.get();
        if (opened) {
            stack.push(std::make_unique<Opener>(std::move(made.screen)));
        } else {
            stack.push(std::make_unique<Opener>());
            stack.push(std::move(made.screen));
        }
        wait(60);
    }
    void wait(int count) {
        for (int n = 0; n < count && !stack.finished(); ++n) {
            stack.tick();
        }
    }
    void click(render::Point at, int clicks) {
        for (const auto type :
             {ui::InputEvent::Type::mouse_move, ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            if (!stack.finished()) {
                stack.handle(mouse_event(type, at, clicks));
            }
        }
    }
    void key(Key k) {
        if (!stack.finished()) {
            stack.handle(key_event(k));
        }
    }
    // Whether the window is still there (also with a box of its own over it).
    [[nodiscard]] bool alive() const { return !stack.finished() && stack.size() >= 2; }
    // Reads on until nothing more comes, then tells what was done for good.
    std::string outcome(bool with_touched) {
        wait(90);
        std::string out;
        if (alive() && with_touched && made.touched) {
            out += made.touched() + ";";
        }
        for (int n = 0; n < 6 && alive(); ++n) {
            click({1, 1}, 1);
            wait(60);
        }
        for (const std::string& entry : *log) {
            out += entry + ";";
        }
        if (made.more && alive()) {  // it may look into the window, which can be gone
            out += made.more();
        }
        return out;
    }
};

// The middles of the buttons of a window as it stands on the stack.
std::vector<render::Point> buttons_of(const Window& window) {
    Play play(window, false, false);
    if (!play.made.points.empty()) {
        return play.made.points;
    }
    std::vector<render::Point> out;
    const auto add = [&out](const render::Rect& field) {
        const render::Point at = middle(field);
        if (std::ranges::find(out, at) == out.end()) {
            out.push_back(at);
        }
    };
    for (const render::Rect& field : play.screen->mark_fields().places) {
        add(field);
    }
    if (out.empty()) {
        for (const ui::HeldButton& button : play.screen->held_buttons()) {
            add(button.field);
        }
    }
    return out;
}

// The clicks `series` at one button, one eighth of a second apart, as many waits whatever their number.
std::string clicked(const Window& window, bool classic, bool opened, render::Point at, std::vector<int> series,
                    bool then_a_click_of_its_own = false) {
    Play play(window, classic, opened);
    if (opened) {
        play.click(at, 1);  // on what opens the window
        REQUIRE(play.stack.top() == play.screen);
    }
    series.resize(3, 0);
    for (const int n : series) {
        play.wait(8);
        if (n > 0) {
            play.click(at, n);
        }
    }
    if (then_a_click_of_its_own) {
        play.wait(60);
        play.click(at, 1);
    }
    return play.outcome(opened);
}

// The spot of the campaign editor's page that the keys are at.
int focus_of(const ui::Screen& page) {
    if (const auto* guide = dynamic_cast<const ui::EditorScreen*>(&page)) {
        return guide->focus();
    }
    if (const auto* list = dynamic_cast<const ui::CheckScreen*>(&page)) {
        return list->focus();
    }
    if (const auto* texts = dynamic_cast<const ui::TextsScreen*>(&page)) {
        return texts->focus();
    }
    return dynamic_cast<const ui::ChartScreen&>(page).focus();
}

// Takes the mark to a place, or the editor's focus to a spot.
void go_to(Play& play, std::size_t place) {
    constexpr std::array<Key, 4> kWays{Key::tab, Key::right, Key::down, Key::left};
    const auto there = [&] {
        if (!play.made.spots.empty()) {
            return focus_of(*play.screen) == play.made.spots.at(place);
        }
        return play.stack.marked_place().has_value() && play.screen->marked() == place;
    };
    for (std::size_t n = 0; n < 400 && !there(); ++n) {
        play.key(kWays.at((n / 25) % kWays.size()));
        play.wait(1);
    }
    REQUIRE(there());
    play.wait(60);
}

// A key that goes on: again every third tick for two seconds.
void goes_on(Play& play, Key key, bool on) {
    for (int n = 0; n < 40; ++n) {
        play.wait(3);
        if (on) {
            play.key(key);
        }
    }
}

}  // namespace

TEST_CASE("binding windows: a double or triple click that opened one presses none of its buttons (#2334)",
          "[ui][clicks][binding]") {
    const bool classic = GENERATE(false, true);
    for (const Window& window : windows()) {
        CAPTURE(window.type, window.moment, classic);
        const std::vector<render::Point> buttons = buttons_of(window);
        CHECK_FALSE(buttons.empty());
        std::size_t live = 0;
        for (std::size_t b = 0; b < buttons.size(); ++b) {
            const render::Point at = buttons[b];
            CAPTURE(b, at.x, at.y);
            const std::string untouched = clicked(window, classic, true, at, {});
            for (const std::vector<int>& series : {std::vector<int>{2}, std::vector<int>{2, 3}}) {
                CAPTURE(series.size());
                if (classic) {  // every click counts, whatever its number
                    CHECK(clicked(window, true, true, at, series) ==
                          clicked(window, true, true, at, std::vector<int>(series.size(), 1)));
                } else {
                    CHECK(clicked(window, false, true, at, series) == untouched);
                }
            }
            // The button works: a click of its own does something there.
            live += clicked(window, classic, true, at, {}, true) != untouched ? 1U : 0U;
        }
        if (!classic) {
            CHECK(live == window.live);
        }
    }
}

TEST_CASE("binding windows: of two or three clicks on one button only the first counts (#2334)",
          "[ui][clicks][binding]") {
    const bool classic = GENERATE(false, true);
    for (const Window& window : windows()) {
        CAPTURE(window.type, window.moment, classic);
        const std::vector<render::Point> buttons = buttons_of(window);
        for (std::size_t b = 0; b < buttons.size(); ++b) {
            const render::Point at = buttons[b];
            CAPTURE(b, at.x, at.y);
            for (const std::vector<int>& series : {std::vector<int>{1, 2}, std::vector<int>{1, 2, 3}}) {
                CAPTURE(series.size());
                if (classic) {
                    CHECK(clicked(window, true, false, at, series) ==
                          clicked(window, true, false, at, std::vector<int>(series.size(), 1)));
                } else {
                    CHECK(clicked(window, false, false, at, series) == clicked(window, false, false, at, {1}));
                }
            }
        }
    }
}

TEST_CASE("binding windows: a key that goes on presses a button once (#2334)", "[ui][clicks][binding][mark]") {
    const Key key = GENERATE(Key::enter, Key::space);
    for (const Window& window : windows()) {
        CAPTURE(window.type, window.moment, static_cast<int>(key));
        const Play probe(window, false, false);
        const std::size_t places =
            probe.made.spots.empty() ? probe.screen->mark_fields().places.size() : probe.made.spots.size();
        for (std::size_t place = 0; place < places; ++place) {
            CAPTURE(place);
            const auto run = [&](bool on) {
                Play play(window, false, false);
                go_to(play, place);
                play.key(key);
                goes_on(play, key, on);
                return play.outcome(false);
            };
            CHECK(run(true) == run(false));
        }
    }
}

TEST_CASE("binding windows: a key that goes on from the window before answers nothing (#2334)",
          "[ui][clicks][binding][mark]") {
    const Key key = GENERATE(Key::enter, Key::space);
    for (const Window& window : windows()) {
        CAPTURE(window.type, window.moment, static_cast<int>(key));
        const auto run = [&](bool on) {
            Play play(window, false, true);
            play.key(key);  // opens the window
            REQUIRE(play.stack.top() == play.screen);
            goes_on(play, key, on);
            return play.outcome(false);
        };
        CHECK(run(true) == run(false));
    }
}

// The list above against the source: a window with a binding question that is not in it fails here.
TEST_CASE("binding windows: every window with a binding question is tried here (#2334)", "[ui][clicks][binding]") {
    std::set<std::string> in_source;
    for (const auto& entry :
         std::filesystem::recursive_directory_iterator(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "src")) {
        const auto extension = entry.path().extension();
        if (extension != ".hpp" && extension != ".cpp") {
            continue;
        }
        std::ifstream file(entry.path());
        std::string line;
        std::string type;
        while (std::getline(file, line)) {
            const std::string_view text{line};
            // A class at the left edge: the structs inside one name no window.
            if ((text.starts_with("class ") || text.starts_with("struct ")) && !text.ends_with(';')) {
                const std::string_view rest = text.substr(text.find(' ') + 1);
                type = std::string{rest.substr(0, rest.find_first_of(" :{<"))};
            }
            if (line.find("binding_question() const") != std::string::npos &&
                line.find("override") != std::string::npos) {
                INFO(entry.path().string());
                CHECK_FALSE(type.empty());
                in_source.insert(type);
            }
        }
    }
    std::set<std::string> tried = kPassOn;
    for (const Window& window : windows()) {
        tried.insert(window.type);
    }
    CHECK(in_source == tried);
}
