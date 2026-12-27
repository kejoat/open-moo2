// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The Rules and the Galaxy window as two views of one choice (#1690), "Custom" that is kept (#1686) and the player's
// own three places (#1687). No game data; every part has its half for Classic, which has nothing of it.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/sim/remembered_rules.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/running_rules.hpp"
#include "openmoo2/ui/empire_room.hpp"
#include "openmoo2/ui/galaxy_settings_screen.hpp"
#include "openmoo2/ui/rules_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;
using sim::RuleMode;
using sim::RulePreset;
using ui::Key;
using Ids = std::vector<std::string>;
using Type = ui::InputEvent::Type;

namespace {

constexpr std::string_view kFix = "fix.ui.score_icons";
constexpr std::string_view kPlanets = "opt.galaxy.more_planets";

ui::InputEvent mouse(Type type, render::Rect r, ui::MouseButton button = ui::MouseButton::left) {
    ui::InputEvent e;
    e.type = type;
    e.pos = {r.x + r.w / 2, r.y + r.h / 2};
    e.button = button;
    return e;
}
ui::InputEvent pressed(Key which, char c = 0) {
    ui::InputEvent e;
    e.key = which;
    e.character = c;
    return e;
}

// What the windows were opened from.
class Below final : public ui::Screen {
public:
    [[nodiscard]] std::string_view name() const noexcept override { return "below"; }
    ui::Transition handle(const ui::InputEvent& /*event*/) override { return ui::Transition::stay(); }
    void draw(ui::Surface& /*surface*/) override {}
};

// The Rules window over another one, and what was accepted.
struct Desk {
    ui::ScreenStack stack;
    std::vector<Ids> accepted{};
    std::vector<OwnRuleSets> kept{};
    std::shared_ptr<sim::EmpireRoom> room{};

    explicit Desk(Ids initial, const OwnRuleSets& own = {}, ui::RulesUse use = ui::RulesUse::settings,
                  RuleMode mode = RuleMode::remake, render::Size canvas = {640, 480}) {
        stack.set_canvas(canvas);
        stack.push(std::make_unique<Below>());
        auto window = std::make_unique<ui::RulesScreen>(nullptr, sim::rule_option_registry(), mode, std::move(initial),
                                                        [this](const Ids& ids) {
                                                            accepted.push_back(ids);
                                                            return ui::Transition::pop();
                                                        });
        if (use == ui::RulesUse::running) {
            window->set_running({});
        } else {
            window->set_use(use);
        }
        if (use == ui::RulesUse::new_game) {
            room = std::make_shared<sim::EmpireRoom>();
            room->wanted = 6;
            window->offer_galaxy_settings(room, 3);
        } else if (use == ui::RulesUse::settings) {
            window->offer_galaxy_settings();
        }
        window->offer_own_sets(own, use != ui::RulesUse::running,
                               [this](const OwnRuleSets& sets) { kept.push_back(sets); });
        stack.push(std::move(window));
    }
    // No player: a window that has just opened has rested.
    void rest() {
        for (int n = 0; n < 60; ++n) {
            stack.tick();
        }
    }
    void press(Key which, char c = 0) {
        stack.next_key_counts();
        stack.handle(pressed(which, c));
    }
    void point(render::Rect r) { stack.handle(mouse(Type::mouse_move, r)); }
    void click(render::Rect r, ui::MouseButton button = ui::MouseButton::left) {
        rest();
        stack.handle(mouse(Type::mouse_move, r, button));
        stack.handle(mouse(Type::mouse_down, r, button));
        stack.handle(mouse(Type::mouse_up, r, button));
    }
    [[nodiscard]] std::string top() { return std::string{stack.top()->name()}; }
    [[nodiscard]] const ui::RulesScreen& rules() {
        REQUIRE(top() == "rules");
        return dynamic_cast<const ui::RulesScreen&>(*stack.top());
    }
    [[nodiscard]] const ui::GalaxySettingsScreen& galaxy() {
        REQUIRE(top() == "galaxy-settings");
        return dynamic_cast<const ui::GalaxySettingsScreen&>(*stack.top());
    }
};

// The line of a preset in the Remake.
render::Rect line_of(RulePreset preset) {
    const std::array order{RulePreset::none, RulePreset::all, RulePreset::recommended, RulePreset::custom};
    return ui::rules_preset_rect(static_cast<std::size_t>(std::ranges::find(order, preset) - order.begin()),
                                 RuleMode::remake);
}

Ids recommended() {
    return sim::preset_options(sim::rule_option_registry(), RuleMode::remake, RulePreset::recommended);
}

// Recommended with one more rule: a choice of the player's own.
Ids own_choice(std::string_view more = kPlanets) {
    Ids out = recommended();
    out.emplace_back(more);
    std::ranges::sort(out);
    return out;
}

Ids words(const Ids& enabled) {
    return sim::remembered_form(sim::rule_option_registry(), RuleMode::remake, enabled);
}

// Places with something in the first one only.
OwnRuleSets first_place(Ids of, std::optional<Ids> custom = {}) {
    OwnRuleSets out;
    out.custom = std::move(custom);
    out.places[0] = std::move(of);
    return out;
}

}  // namespace

// ---- #1690 ----

TEST_CASE("rules windows: both have the same buttons at the same places, also in a wide window (#1690)",
          "[ui][rules][wide]") {
    for (const render::Size canvas : {render::Size{640, 480}, {854, 480}, {960, 540}, {1280, 720}}) {
        CAPTURE(canvas.w, canvas.h);
        Desk desk({}, {}, ui::RulesUse::settings, RuleMode::remake, canvas);
        const auto places = desk.rules().button_places();
        REQUIRE(places.size() == 4);
        // The Galaxy window is 640 columns wide and stands in the middle, its buttons at the lower end.
        const render::Point shift{(canvas.w - 640) / 2, canvas.h - 480};
        constexpr std::array<std::size_t, 4> kThere{0, 2, 3, 1};  // left, accept, the other window, original
        for (std::size_t i = 0; i < places.size(); ++i) {
            CAPTURE(i);
            render::Rect galaxy = ui::galaxy_button_rect(kThere.at(i));
            galaxy.x += shift.x;
            galaxy.y += shift.y;
            CHECK(places[i] == galaxy);
        }
        // Left, Original, Galaxy, Accept: none touches the next one.
        CHECK(places[0].x + places[0].w < places[3].x);
        CHECK(places[3].x + places[3].w < places[2].x);
        CHECK(places[2].x + places[2].w < places[1].x);
    }
}

TEST_CASE("rules windows: switching keeps every change both ways (#1690)", "[ui][rules]") {
    Desk desk({}, {}, ui::RulesUse::new_game);
    desk.press(Key::tab);
    desk.press(Key::down);
    desk.press(Key::down);
    desk.press(Key::space);
    const Ids first = desk.rules().state().enabled;
    REQUIRE(first.size() == 1);
    const auto page = desk.rules().state().page;
    const auto cursor = desk.rules().state().cursor;
    for (int round = 0; round < 3; ++round) {
        desk.click(ui::rules_button_rect(ui::kRulesGalaxy));
        CHECK(desk.galaxy().enabled() == first);
        desk.click(ui::galaxy_button_rect(3));
        CHECK(desk.rules().state().enabled == first);
        CHECK(desk.rules().state().page == page);
        CHECK(desk.rules().state().cursor == cursor);
    }
    // One empire fewer and another setting: both stand there after a look at the rules.
    desk.press(Key::character, 'g');
    const auto players = desk.galaxy().empires()->players();
    desk.click(ui::galaxy_arrow_rect(0));
    for (int n = 0; n < 20; ++n) {
        desk.press(Key::up);
    }
    desk.press(Key::home);
    desk.press(Key::right);
    const Ids with_galaxy = desk.galaxy().enabled();
    CHECK(with_galaxy != first);
    desk.press(Key::character, 'r');
    CHECK(desk.rules().state().enabled == with_galaxy);
    desk.press(Key::character, 'g');
    CHECK(desk.galaxy().empires()->players() == players - 1);
    CHECK(desk.galaxy().enabled() == with_galaxy);
    CHECK(desk.accepted.empty());
    desk.press(Key::escape);
    CHECK(desk.top() == "below");  // one Cancel for both
    CHECK(desk.accepted.empty());
    CHECK(desk.kept.empty());
}

TEST_CASE("rules windows: Accept and Cancel count for both, from either (#1690)", "[ui][rules]") {
    enum class Way : std::uint8_t { by_key, by_button, by_right_click };
    for (const bool from_galaxy : {false, true}) {
        for (const bool accept : {false, true}) {
            for (const Way way : {Way::by_key, Way::by_button, Way::by_right_click}) {
                if (accept && way == Way::by_right_click) {
                    continue;
                }
                CAPTURE(from_galaxy, accept, static_cast<int>(way));
                Desk desk({std::string{kFix}});
                desk.press(Key::character, 'g');
                desk.press(Key::right);
                desk.press(Key::character, 'r');
                desk.click(ui::rules_place_rect(0));
                if (from_galaxy) {
                    desk.press(Key::character, 'g');
                }
                if (way == Way::by_key) {
                    desk.press(accept ? Key::enter : Key::escape);
                } else if (way == Way::by_button) {
                    desk.click(from_galaxy ? ui::galaxy_button_rect(accept ? 2 : 0)
                                           : ui::rules_button_rect(accept ? ui::kRulesAccept : ui::kRulesLeave));
                } else {
                    desk.click({100, 475, 2, 2}, ui::MouseButton::right);
                }
                CHECK(desk.top() == "below");
                REQUIRE(desk.accepted.size() == (accept ? 1U : 0U));
                REQUIRE(desk.kept.size() == (accept ? 1U : 0U));
                if (accept) {
                    CHECK(desk.accepted.front().size() == 2);
                    CHECK(desk.kept.front().places[0] == words(desk.accepted.front()));
                    CHECK(desk.kept.front().custom == words(desk.accepted.front()));
                }
            }
        }
    }
}

TEST_CASE("rules windows: Original is None in the rules, and only the galaxy in the galaxy (#1690)", "[ui][rules]") {
    Desk desk(own_choice());
    desk.press(Key::character, 'g');
    desk.click(ui::galaxy_button_rect(1));
    CHECK(desk.galaxy().enabled() == recommended());
    desk.press(Key::character, 'r');
    CHECK(desk.rules().preset_lit(RulePreset::recommended));
    desk.click(ui::rules_button_rect(ui::kRulesOriginal));
    CHECK(desk.rules().state().enabled.empty());
    CHECK(desk.rules().preset_lit(RulePreset::none));
    // "Custom" still has what there was at the beginning.
    desk.click(line_of(RulePreset::custom));
    CHECK(desk.rules().state().enabled == own_choice());
    desk.press(Key::character, 'o');
    CHECK(desk.rules().state().enabled.empty());
}

TEST_CASE("rules windows: in a running game Galaxy is dark and says why (#1690)", "[ui][rules][running]") {
    for (const ui::RulesUse use : {ui::RulesUse::running, ui::RulesUse::reading}) {
        CAPTURE(static_cast<int>(use));
        Desk desk(recommended(), {}, use);
        desk.click(ui::rules_button_rect(ui::kRulesGalaxy));
        CHECK(desk.rules().bottom_line() == ui::kGalaxyMade.en);
        desk.press(Key::down);
        desk.press(Key::character, 'g');
        CHECK(desk.rules().bottom_line() == ui::kGalaxyMade.en);
        // Original changes what is open, and nothing in a window to read.
        desk.click(ui::rules_button_rect(ui::kRulesOriginal));
        const Ids none = sim::with_open_ones(sim::rule_option_registry(), recommended(), {});
        REQUIRE(none != recommended());
        CHECK(desk.rules().state().enabled == (use == ui::RulesUse::running ? none : recommended()));
    }
}

TEST_CASE("rules windows: Classic has two buttons, no places and no Custom to pick (#1686, #1687, #1690)",
          "[ui][rules][classic]") {
    Desk desk({std::string{kFix}}, first_place({"recommended"}, Ids{"none"}), ui::RulesUse::new_game,
              RuleMode::classic);
    CHECK(desk.rules().button_places().size() == 2);
    CHECK_FALSE(desk.rules().custom());
    CHECK_FALSE(desk.rules().own_place(0));
    const Ids before = desk.rules().state().enabled;
    desk.press(Key::character, 'g');
    desk.press(Key::character, 'o');
    desk.press(Key::left);
    CHECK_FALSE(desk.rules().state().in_choices);
    const auto line = [](std::size_t n) { return ui::rules_preset_rect(n, RuleMode::classic); };
    desk.click(line(3));  // Custom
    CHECK(desk.rules().state().enabled == before);
    CHECK(desk.rules().state().note.empty());
    desk.click(line(0));
    CHECK(desk.rules().state().enabled.empty());
    desk.click(line(3));
    CHECK(desk.rules().state().enabled.empty());
    CHECK(ui::rules_page_rect(0, RuleMode::classic).y == 179);  // where it always was
    for (std::size_t place = 0; place < kOwnRulePlaces; ++place) {
        desk.click(ui::rules_place_rect(place));
        CHECK_FALSE(desk.rules().own_place(place));
        CHECK_FALSE(desk.rules().state().at_place);
    }
    desk.press(Key::enter);
    CHECK(desk.accepted.size() == 1);
    CHECK(desk.kept.empty());
}

// ---- #1686 ----

TEST_CASE("rules screen: Custom brings the last own choice back (#1686)", "[ui][rules]") {
    Desk desk(own_choice());
    for (const RulePreset other : {RulePreset::recommended, RulePreset::none}) {
        desk.click(line_of(other));
        CHECK(desk.rules().preset_lit(other));
        CHECK_FALSE(desk.rules().preset_lit(RulePreset::custom));
        desk.click(line_of(RulePreset::custom));
        CHECK(desk.rules().state().enabled == own_choice());
        CHECK(desk.rules().preset_lit(RulePreset::custom));
    }
    // A switch after a preset makes a new one, which takes the place of the old one.
    desk.click(line_of(RulePreset::none));
    desk.press(Key::down);
    desk.press(Key::space);
    const Ids made = desk.rules().state().enabled;
    REQUIRE(made.size() == 1);
    desk.click(line_of(RulePreset::recommended));
    desk.click(line_of(RulePreset::custom));
    CHECK(desk.rules().state().enabled == made);
    // Kept with Accept, also while another preset is chosen.
    desk.click(line_of(RulePreset::recommended));
    desk.press(Key::enter);
    CHECK(desk.accepted == std::vector<Ids>{recommended()});
    REQUIRE(desk.kept.size() == 1);
    CHECK(desk.kept.front().custom == words(made));

    // The next window has it, and changes nothing by itself.
    Desk next(recommended(), desk.kept.front());
    CHECK(next.rules().preset_lit(RulePreset::recommended));
    next.click(line_of(RulePreset::custom));
    CHECK(next.rules().state().enabled == made);
    next.press(Key::enter);
    CHECK(next.kept.empty());
}

TEST_CASE("rules screen: without an own choice Custom says how to get one (#1686)", "[ui][rules]") {
    Desk desk(recommended());
    CHECK_FALSE(desk.rules().custom());
    desk.click(line_of(RulePreset::custom));
    CHECK(desk.rules().state().enabled == recommended());
    CHECK(desk.rules().bottom_line().find("no own choice yet") != std::string::npos);
}

TEST_CASE("rules screen: rules that came later are new in an own choice too, and stay so in the file (#1686, #1027)",
          "[ui][rules]") {
    // The words of a version that did not know one of the recommended rules and had one that is gone now.
    Ids chosen = own_choice();
    REQUIRE(std::erase(chosen, "fix.ai.secret_attacks") == 1);  // left out on purpose: the words name it
    Ids old = words(chosen);
    const std::string later = "opt.combat.special_destroys_with_initiative";
    REQUIRE(std::erase(old, later) == 1);
    old.emplace_back("opt.gone.rule");
    const auto read = sim::read_remembered(sim::rule_option_registry(), RuleMode::remake, old);
    REQUIRE(read.newer == Ids{later});
    for (const bool place : {false, true}) {
        CAPTURE(place);
        Desk desk(recommended(), first_place(old, old));
        CHECK(desk.rules().newer_note().empty());
        desk.click(place ? ui::rules_place_rect(0) : line_of(RulePreset::custom));
        CHECK(desk.rules().state().enabled == read.enabled);
        CHECK(desk.rules().newer_note().starts_with("1 entry is new"));
        desk.press(Key::enter);
        CHECK(desk.kept.empty());  // nothing was changed: a newer program finds its rule again
    }
}

// ---- #1687 ----

TEST_CASE("rules screen: the player's own places store, load and empty (#1687)", "[ui][rules]") {
    Desk desk(own_choice());
    const auto place = [](std::size_t n) { return ui::rules_place_rect(n); };
    for (std::size_t n = 0; n < kOwnRulePlaces; ++n) {
        CHECK_FALSE(desk.rules().own_place(n));
        CHECK_FALSE(desk.rules().place_lit(n));
    }
    desk.point(place(0));
    CHECK(desk.rules().bottom_line().starts_with("Empty. A click stores"));
    // An empty one takes what is set.
    desk.click(place(0));
    REQUIRE(desk.rules().own_place(0));
    CHECK(desk.rules().place_lit(0));
    CHECK(desk.rules().bottom_line().starts_with("Stored as Preset 1"));
    desk.click(line_of(RulePreset::recommended));
    CHECK_FALSE(desk.rules().place_lit(0));
    desk.click(place(1));
    desk.click(line_of(RulePreset::none));
    desk.point(place(0));
    CHECK(desk.rules().bottom_line().find("right click empties") != std::string::npos);
    // A filled one gives it back; the rules it was filled with stay.
    desk.click(place(1));
    CHECK(desk.rules().state().enabled == recommended());
    desk.click(place(0));
    CHECK(desk.rules().state().enabled == own_choice());
    // A right click empties a filled one and changes no rule.
    desk.click(place(1), ui::MouseButton::right);
    CHECK_FALSE(desk.rules().own_place(1));
    CHECK(desk.rules().state().enabled == own_choice());
    CHECK(desk.rules().bottom_line().starts_with("Preset 2 is empty again"));
    desk.click(place(1), ui::MouseButton::right);
    CHECK(desk.top() == "rules");  // an empty one has nothing to lose, and the window stays
    desk.press(Key::enter);
    REQUIRE(desk.kept.size() == 1);
    CHECK(desk.kept.front().places[0] == words(own_choice()));
    CHECK_FALSE(desk.kept.front().places[1]);

    // Over a restart, and emptied there.
    Desk next(recommended(), desk.kept.front());
    CHECK_FALSE(next.rules().place_lit(0));
    next.click(place(0));
    CHECK(next.rules().state().enabled == own_choice());
    next.click(place(0), ui::MouseButton::right);
    next.press(Key::enter);
    REQUIRE(next.kept.size() == 1);
    CHECK_FALSE(next.kept.front().places[0]);
    CHECK(next.kept.front().custom == desk.kept.front().custom);
}

TEST_CASE("rules screen: loading a place leaves Custom alone, a switch after it makes a new one (#1687, #1686)",
          "[ui][rules]") {
    const Ids stored = own_choice("opt.galaxy.fewer_planets");
    Desk desk(own_choice(), first_place(words(stored)));
    desk.click(ui::rules_place_rect(0));
    CHECK(desk.rules().state().enabled == stored);
    CHECK(desk.rules().place_lit(0));
    CHECK_FALSE(desk.rules().preset_lit(RulePreset::custom));  // it would bring something else
    desk.click(line_of(RulePreset::custom));
    CHECK(desk.rules().state().enabled == own_choice());
    CHECK_FALSE(desk.rules().place_lit(0));
    desk.click(ui::rules_place_rect(0));
    desk.press(Key::down);
    desk.press(Key::space);
    const Ids changed = desk.rules().state().enabled;
    CHECK(changed != stored);
    CHECK_FALSE(desk.rules().place_lit(0));
    CHECK(desk.rules().preset_lit(RulePreset::custom));
    desk.click(ui::rules_place_rect(0));
    CHECK(desk.rules().state().enabled == stored);
    desk.click(line_of(RulePreset::custom));
    CHECK(desk.rules().state().enabled == changed);

    // The next window opens with the place that was accepted: "Custom" is still the other one.
    Desk next(stored, first_place(words(stored), words(own_choice())));
    CHECK(next.rules().place_lit(0));
    CHECK_FALSE(next.rules().preset_lit(RulePreset::custom));
    next.click(line_of(RulePreset::custom));
    CHECK(next.rules().state().enabled == own_choice());
}

TEST_CASE("rules screen: the presets and places with the keys alone (#1687)", "[ui][rules]") {
    for (const render::Size canvas : {render::Size{640, 480}, {960, 540}}) {
        CAPTURE(canvas.w);
        Desk desk(recommended(), {}, ui::RulesUse::settings, RuleMode::remake, canvas);
        const auto times = [&desk](int n, Key which) {
            for (int i = 0; i < n; ++i) {
                desk.press(which);
            }
        };
        desk.press(Key::down);
        const auto rule = desk.rules().state().cursor;
        desk.press(Key::left);
        REQUIRE(desk.rules().state().in_choices);
        CHECK(desk.rules().state().at_preset == RulePreset::recommended);  // begins at what is lit
        desk.press(Key::down);
        CHECK(desk.rules().state().at_preset == RulePreset::custom);
        desk.press(Key::down);
        CHECK(desk.rules().state().at_place == 0U);
        CHECK(desk.rules().bottom_line().starts_with("Empty. Space stores"));
        desk.press(Key::space);
        CHECK(desk.rules().own_place(0));
        times(4, Key::up);  // the first one is the end
        CHECK(desk.rules().state().at_preset == RulePreset::none);
        desk.press(Key::space);
        CHECK(desk.rules().state().enabled.empty());
        times(3, Key::down);
        CHECK(desk.rules().bottom_line().find("Delete empties") != std::string::npos);
        desk.press(Key::space);
        CHECK(desk.rules().state().enabled == recommended());
        desk.press(Key::del);
        CHECK_FALSE(desk.rules().own_place(0));
        // Down to the pages, where Space shows them.
        times(9, Key::down);
        CHECK(desk.rules().state().at_page == ui::RulesPage::changes);
        desk.press(Key::up);
        CHECK(desk.rules().state().at_page == ui::RulesPage::fixes);
        // Back to the rule that was marked.
        desk.press(Key::right);
        CHECK_FALSE(desk.rules().state().in_choices);
        CHECK(desk.rules().state().cursor == rule);
        desk.press(Key::left);
        times(9, Key::down);
        desk.press(Key::space);
        CHECK(desk.rules().state().page == ui::RulesPage::changes);
        desk.press(Key::enter);
        CHECK(desk.accepted.size() == 1);
    }
}

TEST_CASE("rules screen: own sets in a running game change the open rules only and store all (#1687, #1094)",
          "[ui][rules][running]") {
    const OwnRuleSets own = first_place({"none"}, words(own_choice()));
    Desk desk(own_choice("opt.galaxy.fewer_planets"), own, ui::RulesUse::running);
    const Ids game = desk.rules().state().enabled;
    desk.click(ui::rules_place_rect(0));
    CHECK(desk.rules().state().enabled == sim::with_open_ones(sim::rule_option_registry(), game, {}));
    CHECK(desk.rules().bottom_line().find("stay as they are") != std::string::npos);
    CHECK(desk.rules().place_lit(0));  // as far as it can be
    // "Custom" is what this game had, not that of the next new game.
    desk.click(line_of(RulePreset::custom));
    CHECK(desk.rules().state().enabled == game);
    desk.click(ui::rules_place_rect(1));
    desk.press(Key::enter);
    REQUIRE(desk.kept.size() == 1);
    CHECK(desk.kept.front().places[1] == words(game));
    CHECK(desk.kept.front().custom == own.custom);  // the one of the next new game stays
}

TEST_CASE("rules screen: own sets keep off what a campaign has set, and off a window to read (#1687, #994)",
          "[ui][rules][campaign]") {
    ui::RulesScreen campaign(nullptr, sim::rule_option_registry(), RuleMode::remake, {std::string{kFix}}, nullptr);
    campaign.set_open([](std::string_view id) { return id == kPlanets; });
    campaign.offer_own_sets(first_place(words(own_choice())), false, {});
    campaign.use_place(0);
    CHECK(campaign.state().enabled == Ids{std::string{kFix}, std::string{kPlanets}});
    campaign.set_preset(RulePreset::custom);
    CHECK(campaign.state().enabled == Ids{std::string{kFix}});
    CHECK(campaign.as_galaxy() == nullptr);
    campaign.handle(pressed(Key::character, 'g'));
    CHECK(campaign.bottom_line().find("author of this campaign") != std::string::npos);

    Desk reading(recommended(), first_place({"none"}), ui::RulesUse::reading);
    reading.click(ui::rules_place_rect(0));
    reading.click(ui::rules_place_rect(1));
    CHECK_FALSE(reading.rules().own_place(1));
    reading.click(ui::rules_place_rect(0), ui::MouseButton::right);
    CHECK(reading.rules().own_place(0));
    CHECK(reading.rules().state().enabled == recommended());
    CHECK(reading.rules().bottom_line() == "A running game keeps its rules.");
    reading.press(Key::enter);
    CHECK(reading.kept.empty());
}

TEST_CASE("rules screen: the mods of a new game are named in the Remake's window (#158)", "[ui][rules][mods]") {
    ui::RulesScreen screen(nullptr, sim::rule_option_registry(), RuleMode::remake, own_choice(), nullptr);
    CHECK(screen.side_notes().empty());
    screen.set_mods("Busy Yards 1.0.0");
    CHECK(screen.side_notes() == Ids{"Mods: Busy Yards 1.0.0"});
}
