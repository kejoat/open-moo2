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

#include "openmoo2/sim/mod_switches.hpp"
#include "openmoo2/sim/remembered_rules.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/running_rules.hpp"
#include "openmoo2/ui/campaign_note.hpp"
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
    OwnRuleSets settings{};  // the player's file
    std::shared_ptr<sim::EmpireRoom> room{};
    std::optional<ui::RulesWindowParts::ModsNow> other_mods{};  // chosen with F10 over the window

    explicit Desk(Ids initial, const OwnRuleSets& own = {}, ui::RulesUse use = ui::RulesUse::settings,
                  RuleMode mode = RuleMode::remake, render::Size canvas = {640, 480},
                  const std::shared_ptr<sim::ModSwitches>& by_mods = nullptr, const Ids& against = {}) {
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
        settings = own;
        window->offer_own_sets([this] { return &settings; }, use != ui::RulesUse::running,
                               [this](const OwnRuleSets& sets) {
                                   settings = sets;
                                   kept.push_back(sets);
                               });
        if (by_mods) {
            window->set_mods("Borders 1.0.0");
            window->set_mod_switches(by_mods, against);
            window->follow_mods([this] { return std::exchange(other_mods, std::nullopt); });
        }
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
        constexpr std::array<std::size_t, 4> kThere{0, 2, 3, 1};  // left, accept, the other window, original
        for (std::size_t i = 0; i < places.size(); ++i) {
            CAPTURE(i);
            CHECK(places[i] == ui::galaxy_button_rect(kThere.at(i), canvas));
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
    CHECK(desk.rules().bottom_line().find("no choice of your own yet") != std::string::npos);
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
        CHECK(desk.rules().newer_note().starts_with("1 new entry is off"));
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
    const OwnRuleSets own = first_place(words(own_choice()));
    campaign.offer_own_sets([&own] { return &own; }, false, {});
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

// ---- the switches of mods (#2942) ----

namespace {

constexpr std::string_view kHoles = "opt.galaxy.no_wormholes", k219 = "opt.galaxy.shape_21_9";

// A mod that wants no wormholes and a galaxy for 21:9.
std::shared_ptr<sim::ModSwitches> borders() {
    return std::make_shared<sim::ModSwitches>(
        std::vector<sim::ModLine>{{.id = std::string{kHoles}, .on = true, .mod = "test.borders", .name = "Borders"},
                                  {.id = std::string{k219}, .on = true, .mod = "test.borders", .name = "Borders"}});
}
bool on(const Ids& ids, std::string_view id) {
    return std::ranges::find(ids, id) != ids.end();
}
// The line of the switch on the open page, marked with the keys.
const sim::RuleOptionDef& mark(Desk& desk, std::string_view id) {
    while (desk.rules().state().cursor.value_or(1) != 0) {  // from the top of the list
        desk.press(Key::up);
    }
    for (int n = 0; n < 400; ++n) {
        const auto& state = desk.rules().state();
        if (state.cursor &&
            sim::ids_of_line(desk.rules().page_rows()[*state.cursor]->id).front() == sim::ids_of_line(id).front()) {
            return *desk.rules().page_rows()[*state.cursor];
        }
        desk.press(Key::down);
    }
    INFO("the line is not in the list: " << id);
    REQUIRE(false);
    return *desk.rules().page_rows().front();
}
bool says(const std::vector<std::string>& notes, std::string_view part) {
    return std::ranges::any_of(notes, [&](const std::string& n) { return n.find(part) != std::string::npos; });
}

}  // namespace

TEST_CASE("rules windows: a line says that a mod has set it, and the player has the last word (#2942)",
          "[ui][rules][mods]") {
    for (const render::Size canvas : {render::Size{640, 480}, {1280, 540}}) {
        CAPTURE(canvas.w);
        const auto mods = borders();
        Desk desk(recommended(), {}, ui::RulesUse::new_game, RuleMode::remake, canvas, mods);
        CHECK(on(desk.rules().state().enabled, kHoles));
        CHECK(on(desk.rules().state().enabled, k219));
        CHECK(desk.rules().preset_lit(RulePreset::recommended));  // his own choice is still that
        CHECK(says(desk.rules().side_notes(), "They set 2 entries"));
        desk.press(Key::tab);
        const auto& holes = mark(desk, kHoles);
        CHECK(desk.rules().remark(holes) == "Mod");
        CHECK(says(desk.rules().side_notes(), "Set by the mod \"Borders\"."));
        CHECK(desk.rules().explained_text().starts_with("Set by the mod \"Borders\"."));
        CHECK(desk.rules().remark(mark(desk, k219)) == "Mod: 21:9");
        // With the keys, then with the mouse back and off again.
        mark(desk, kHoles);
        desk.press(Key::up);
        desk.press(Key::down);
        REQUIRE(desk.rules().page_rows()[*desk.rules().state().cursor]->id == kHoles);
        desk.press(Key::space);
        CHECK_FALSE(on(desk.rules().state().enabled, kHoles));
        CHECK(desk.rules().remark(holes) == ui::kYourChoice.en);
        CHECK(says(desk.rules().side_notes(), "Your choice counts."));
        CHECK(desk.rules().preset_lit(RulePreset::recommended));
        for (const bool wanted : {true, false}) {
            for (std::size_t v = 0; v < desk.rules().scroller().visible(); ++v) {
                const ui::RulesLine* const at = desk.rules().line_at(v);
                if (at != nullptr && !at->heading && desk.rules().page_rows()[at->row]->id == kHoles) {
                    desk.click(ui::rules_line_rect(v, canvas));
                    break;
                }
            }
            CHECK(on(desk.rules().state().enabled, kHoles) == wanted);
        }
        desk.press(Key::enter);
        REQUIRE(desk.accepted.size() == 1);
        CHECK_FALSE(on(desk.accepted[0], kHoles));
        CHECK(on(desk.accepted[0], k219));
        CHECK(mods->own(desk.accepted[0]) == recommended());
        CHECK(mods->against(desk.accepted[0]) == Ids{"test.borders:-opt.galaxy.no_wormholes"});
        // The next new game begins as he left it, and nothing of the mod is in his own sets.
        for (const OwnRuleSets& sets : desk.kept) {
            CHECK_FALSE(sets.custom);
        }
        Desk next(recommended(), {}, ui::RulesUse::new_game, RuleMode::remake, canvas, borders(),
                  mods->against(desk.accepted[0]));
        CHECK_FALSE(on(next.rules().state().enabled, kHoles));
        CHECK(on(next.rules().state().enabled, k219));
    }
}

TEST_CASE("rules windows: a preset and a place are the ground below the mods (#2942)", "[ui][rules][mods]") {
    const auto mods = borders();
    Desk desk(own_choice(), {}, ui::RulesUse::new_game, RuleMode::remake, {640, 480}, mods,
              {"test.borders:-opt.galaxy.no_wormholes"});
    CHECK_FALSE(on(desk.rules().state().enabled, kHoles));
    CHECK(desk.rules().preset_lit(RulePreset::custom));
    // What is stored in a place has nothing of the mod.
    desk.click(ui::rules_place_rect(0));
    REQUIRE(desk.rules().own_place(0));
    CHECK(desk.rules().own_place(0)->rules.enabled == own_choice());
    CHECK(desk.rules().place_lit(0));
    desk.press(Key::character, 'o');
    CHECK(desk.rules().state().enabled == Ids{std::string{kHoles}, std::string{k219}});
    CHECK(desk.rules().preset_lit(RulePreset::none));
    CHECK_FALSE(desk.rules().place_lit(0));
    desk.click(line_of(RulePreset::custom));
    CHECK(mods->own(desk.rules().state().enabled) == own_choice());
    CHECK(on(desk.rules().state().enabled, kHoles));
    desk.press(Key::enter);
    REQUIRE(desk.kept.size() == 1);
    CHECK(desk.kept[0].places[0] == words(own_choice()));
    CHECK(desk.kept[0].custom == words(own_choice()));
}

TEST_CASE("rules windows: the Galaxy window knows the mods, too (#2942)", "[ui][rules][mods]") {
    const auto mods = borders();
    Desk desk(own_choice(), {}, ui::RulesUse::new_game, RuleMode::remake, {640, 480}, mods);
    desk.press(Key::character, 'g');
    std::size_t noted = 0;
    for (std::size_t row = 0; row < sim::galaxy_settings().size(); ++row) {
        noted += desk.galaxy().mod_note().empty() ? 0U : 1U;
        desk.press(Key::down);
    }
    CHECK(noted == 1);  // the wormholes are a switch of the other window
    desk.press(Key::character, 'o');
    CHECK(on(desk.galaxy().enabled(), kHoles));
    CHECK(on(desk.galaxy().enabled(), k219));
    CHECK_FALSE(on(desk.galaxy().enabled(), kPlanets));
    // One step there is his word as a click in the other window.
    for (std::size_t row = 0; row < sim::galaxy_settings().size(); ++row) {
        desk.press(Key::up);
    }
    for (std::size_t n = 0; n < sim::galaxy_settings().size() && desk.galaxy().mod_note().empty(); ++n) {
        desk.press(Key::down);
    }
    REQUIRE_FALSE(desk.galaxy().mod_note().empty());
    desk.press(Key::space);
    CHECK(desk.galaxy().mod_note().empty());
    desk.press(Key::character, 'r');
    CHECK(mods->against(desk.rules().state().enabled).size() == 1);
}

TEST_CASE("rules windows: no switch of a mod in Classic, and without one nothing changes (#2942)",
          "[ui][rules][mods][classic]") {
    const Ids classic = sim::preset_options(sim::rule_option_registry(), RuleMode::classic, RulePreset::recommended);
    Desk desk(classic, {}, ui::RulesUse::new_game, RuleMode::classic, {640, 480}, borders());
    CHECK(desk.rules().state().enabled == classic);
    Desk plain(recommended(), {}, ui::RulesUse::new_game);
    Desk empty(recommended(), {}, ui::RulesUse::new_game, RuleMode::remake, {640, 480},
               std::make_shared<sim::ModSwitches>());
    CHECK(empty.rules().state().enabled == plain.rules().state().enabled);
    for (const sim::RuleOptionDef* def : plain.rules().page_rows()) {
        CHECK(empty.rules().remark(*def) == plain.rules().remark(*def));
    }
}

TEST_CASE("rules windows: Original in the Galaxy window clears the player's own setting below a mod, too (#3026)",
          "[ui][rules][mods]") {
    for (const bool back : {false, true}) {
        CAPTURE(back);
        const auto mods = borders();
        Desk desk(own_choice("opt.galaxy.shape_16_9"), {}, ui::RulesUse::new_game, RuleMode::remake, {640, 480}, mods);
        CHECK(desk.rules().preset_lit(RulePreset::custom));
        desk.press(Key::character, 'g');
        desk.press(Key::character, 'o');
        CHECK(on(desk.galaxy().enabled(), k219));
        if (back) {
            desk.press(Key::character, 'r');
            CHECK(desk.rules().preset_lit(RulePreset::recommended));
        }
        desk.press(Key::enter);
        REQUIRE(desk.accepted.size() == 1);
        CHECK(mods->own(desk.accepted[0]) == recommended());
        CHECK(mods->against(desk.accepted[0]).empty());
    }
}

TEST_CASE("rules windows: mods that were switched with F10 count in the open window (#3026)", "[ui][rules][mods]") {
    for (const bool galaxy : {false, true}) {
        CAPTURE(galaxy);
        const auto mods = borders();
        Desk desk(recommended(), {}, ui::RulesUse::new_game, RuleMode::remake, {640, 480}, mods);
        // One line of his own, one against the mod.
        desk.press(Key::tab);
        mark(desk, kHoles);
        desk.press(Key::space);
        mark(desk, kPlanets);
        desk.press(Key::space);
        const Ids mine = mods->own(desk.rules().state().enabled);
        CHECK(mine != recommended());
        const auto now = [&desk, galaxy] { return galaxy ? desk.galaxy().enabled() : desk.rules().state().enabled; };
        if (galaxy) {
            desk.press(Key::character, 'g');
        }
        const std::vector<sim::ModLine> lines = mods->lines();
        // Switched off: nothing of it stays, and what he has chosen himself does.
        desk.other_mods = {.names = {}, .lines = {}, .dimensions = {}};
        desk.stack.tick();
        CHECK(now() == mine);
        // Another mod in its place.
        desk.other_mods = {.names = "Cores 1.0.0",
                           .lines = {{.id = "opt.galaxy.no_nebulae", .on = true, .mod = "test.cores", .name = "Cores"}},
                           .dimensions = {}};
        desk.stack.tick();
        CHECK(on(now(), "opt.galaxy.no_nebulae"));
        CHECK_FALSE(on(now(), k219));
        // The first one again: his decision against it still counts.
        desk.other_mods = {.names = "Borders 1.0.0", .lines = lines, .dimensions = {}};
        desk.stack.tick();
        CHECK(on(now(), k219));
        CHECK_FALSE(on(now(), kHoles));
        CHECK_FALSE(on(now(), "opt.galaxy.no_nebulae"));
        if (galaxy) {
            desk.press(Key::character, 'r');
        }
        CHECK(says(desk.rules().side_notes(), "Borders"));
        desk.press(Key::enter);
        REQUIRE(desk.accepted.size() == 1);
        CHECK(mods->own(desk.accepted[0]) == mine);
        CHECK(mods->against(desk.accepted[0]) == Ids{"test.borders:-opt.galaxy.no_wormholes"});
    }
}

TEST_CASE("rules windows: a dimmed line is not called set by a mod, and a long title is shortened (#3026)",
          "[ui][rules][mods]") {
    const std::string title(60, 'W');
    const auto mods = std::make_shared<sim::ModSwitches>(std::vector<sim::ModLine>{
        {.id = std::string{kHoles}, .on = true, .mod = "test.long", .name = title},
        {.id = "opt.galaxy.rare_space_monsters", .on = true, .mod = "test.long", .name = title}});
    Desk desk(recommended(), {}, ui::RulesUse::new_game, RuleMode::remake, {640, 480}, mods);
    CHECK(says(desk.rules().side_notes(), "They set 2 entries"));
    desk.press(Key::tab);
    mark(desk, "opt.galaxy.no_space_monsters");
    desk.press(Key::space);
    CHECK(says(desk.rules().side_notes(), "They set 1 entry"));
    const auto& monsters = mark(desk, "opt.galaxy.rare_space_monsters");
    CHECK(desk.rules().remark(monsters).find("Mod") == std::string::npos);
    CHECK_FALSE(says(desk.rules().side_notes(), "Set by the mod"));
    mark(desk, kHoles);
    desk.press(Key::space);
    CHECK(says(desk.rules().side_notes(), "wants it otherwise"));
    CHECK_FALSE(says(desk.rules().side_notes(), title));
    desk.press(Key::character, 'g');
    for (std::size_t row = 0; row < sim::galaxy_settings().size(); ++row) {
        CHECK(desk.galaxy().mod_note().empty());
        desk.press(Key::down);
    }
}

TEST_CASE("rules windows: Original in the Galaxy window is no choice when it changes nothing (#2942)", "[ui][rules]") {
    // "Custom" is one set, the first place another one without a setting of the galaxy; no mod anywhere.
    const Ids custom = own_choice(), place = own_choice("opt.combat.ship_initiative");
    REQUIRE(words(custom) != words(place));
    for (const ui::RulesUse use : {ui::RulesUse::settings, ui::RulesUse::new_game}) {
        CAPTURE(static_cast<int>(use));
        Desk desk(recommended(), first_place(words(place), words(custom)), use);
        desk.click(ui::rules_place_rect(0));
        desk.press(Key::character, 'g');
        desk.press(Key::character, 'o');
        desk.press(Key::enter);
        REQUIRE(desk.accepted.size() == 1);
        CHECK(desk.accepted[0] == place);
        CHECK(desk.settings.custom == words(custom));
    }
}

TEST_CASE("rules windows: a decision against a mod is kept when the mod is switched off before Accept (#2942)",
          "[ui][rules][mods]") {
    const Ids against{"test.borders:-opt.galaxy.no_wormholes"};
    for (const bool taken_back : {false, true}) {
        CAPTURE(taken_back);
        const auto mods = borders();
        Desk desk(recommended(), {}, ui::RulesUse::new_game, RuleMode::remake, {640, 480}, mods,
                  taken_back ? against : Ids{});
        desk.press(Key::tab);
        mark(desk, kHoles);
        desk.press(Key::space);
        desk.other_mods = {.names = {}, .lines = {}, .dimensions = {}};
        desk.stack.tick();
        desk.press(Key::enter);
        REQUIRE(desk.accepted.size() == 1);
        CHECK(mods->against(desk.accepted[0], mods->remembered()) == (taken_back ? Ids{} : against));
    }
}
