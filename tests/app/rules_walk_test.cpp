// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The Rules and the Galaxy window in every order of the player's steps (#1686, #1687, #1690, #1691): change a rule or
// the galaxy, switch the window, presets, "Custom", the places (store, load, empty), Original, Accept (taken, refused,
// the question answered with yes and no), Cancel, Escape, F10 on top. After every step the windows, the settings in
// force, the settings file, the running and the new game are compared with a simple model of what is to be kept. Real
// windows, settings page, keeper and file; no game data.
#include <algorithm>
#include <array>
#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/settings_keeper.hpp"
#include "openmoo2/app/settings_store.hpp"
#include "openmoo2/sim/galaxy_settings.hpp"
#include "openmoo2/sim/remembered_rules.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/running_rules.hpp"
#include "openmoo2/ui/galaxy_settings_screen.hpp"
#include "openmoo2/ui/rules_change_screen.hpp"
#include "openmoo2/ui/rules_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/settings_screen.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;
using sim::RuleMode;
using sim::RulePreset;
using ui::Key;
using Ids = std::vector<std::string>;
using Type = ui::InputEvent::Type;

namespace {

constexpr std::size_t kPlaces = kOwnRulePlaces;
constexpr std::string_view kRule = "fix.ui.score_icons";          // can change in a running game
constexpr std::string_view kPlanets = "opt.galaxy.more_planets";  // cannot

std::span<const sim::RuleOptionDef> registry() {
    return sim::rule_option_registry();
}
// Asked thousands of times, so every answer is kept.
const Ids& preset(RulePreset which) {
    static std::map<RulePreset, Ids> known;
    const auto at = known.find(which);
    return at != known.end()
               ? at->second
               : known.emplace(which, sim::preset_options(registry(), RuleMode::remake, which)).first->second;
}
Ids turned(Ids ids, std::string_view id) {
    if (std::erase(ids, id) == 0) {
        ids.emplace_back(id);
        std::ranges::sort(ids);
    }
    return ids;
}
bool own_kind(const Ids& ids) {
    return ids != preset(RulePreset::none) && ids != preset(RulePreset::recommended);
}
// What words of the settings file mean.
const Ids& meaning_of(const Ids& remembered) {
    static std::map<Ids, Ids> known;
    const auto at = known.find(remembered);
    return at != known.end()
               ? at->second
               : known.emplace(remembered, sim::read_remembered(registry(), RuleMode::remake, remembered).enabled)
                     .first->second;
}
Ids words(const Ids& ids) {
    return sim::remembered_form(registry(), RuleMode::remake, ids);
}

// One step of the player. What it means depends on the window on top; there it may mean nothing.
enum class Step : std::uint8_t {
    new_game,     // at home: the windows before a new game
    campaign,     // at home: those before a campaign, which may refuse
    page,         // F10: the settings
    game_page,    // at home: the settings over a running game
    rules,        // on the page: the Rules window
    galaxy,       // on the page: the Galaxy window
    change,       // another rule, or another step of the galaxy
    other,        // switches the window
    recommended,  //
    custom,
    original,
    place_1,
    empty_1,
    place_2,
    accept,   // Accept, or yes
    refused,  // Accept of a campaign that has no room
    leave,    // Escape, or no
    cancel,   // the left button
};
constexpr std::array kSteps{Step::new_game, Step::campaign, Step::page,       Step::game_page, Step::rules,
                            Step::galaxy,   Step::change,   Step::other,      Step::custom,    Step::original,
                            Step::place_1,  Step::empty_1,  Step::place_2,    Step::accept,    Step::refused,
                            Step::leave,    Step::cancel,   Step::recommended};
constexpr std::string_view kLetters = "NKPMRGcwuo102AXEbr";  // for a message: one per step of kSteps

// ---- the model ----

enum class Use : std::uint8_t { new_game, campaign, settings, running };
enum class Top : std::uint8_t { home, page, rules, galaxy, question, box, race };

// What the settings know.
struct Kept {
    Ids last{};
    bool custom_known = false;  // a file of an older version does not say
    std::optional<Ids> custom{};
    std::array<std::optional<Ids>, kPlaces> places{};
    bool operator==(const Kept&) const = default;
};

struct Model {
    // One of the two windows, or whatever lies over them.
    struct Window {
        Top top = Top::home;
        Use use = Use::new_game;
        Ids on{};
        std::optional<Ids> opened{};  // "Custom" as long as nobody says another
        std::optional<Ids> made{};    // by the player, here
        std::array<bool, kPlaces> touched{};
        std::array<std::optional<Ids>, kPlaces> places{};  // the touched ones
    };
    Kept now;
    std::optional<Kept> before_page{};
    std::vector<Window> stack{Window{}};
    Ids game = preset(RulePreset::recommended);
    std::optional<Ids> started{};
    bool in_game = false;

    [[nodiscard]] const Window& top() const { return stack.back(); }
    [[nodiscard]] bool in_window() const { return top().top == Top::rules || top().top == Top::galaxy; }
    [[nodiscard]] std::optional<Ids> place(std::size_t n) const {
        return top().touched.at(n) ? top().places.at(n) : now.places.at(n);
    }
    [[nodiscard]] std::optional<Ids> custom() const {
        const Window& w = top();
        const bool remembers = w.use == Use::new_game || w.use == Use::settings;
        if (w.made) {
            return w.made;
        }
        if (remembers) {
            return now.custom_known ? now.custom : w.opened;
        }
        return w.opened ? w.opened : now.custom;
    }
    // What a click on a set gives here: a running game keeps what is locked.
    [[nodiscard]] Ids reached(const Ids& wanted) const {
        return top().use == Use::running ? sim::with_open_ones(registry(), top().on, wanted) : wanted;
    }
    void open(Use use, Ids on, Top which) {
        Window w{.top = which, .use = use, .on = std::move(on)};
        const bool remembers = use == Use::new_game || use == Use::settings;
        const bool from_place = std::ranges::any_of(now.places, [&](const auto& p) { return p == w.on; });
        if (own_kind(w.on) && !(remembers && from_place)) {
            w.opened = w.on;
        }
        stack.push_back(std::move(w));
    }
    void switched(Ids on) {
        Window& w = stack.back();
        if (on != w.on && own_kind(on)) {
            w.made = on;
        }
        w.on = std::move(on);
    }
    // An Accept that was taken: only what was changed here.
    void keep() {
        Window& w = stack.back();
        if (w.use == Use::new_game || w.use == Use::settings) {
            if (w.made || (!now.custom_known && (w.opened || own_kind(w.on)))) {
                now.custom = w.made ? w.made : w.opened;
                now.custom_known = true;
            }
        }
        for (std::size_t n = 0; n < kPlaces; ++n) {
            if (w.touched[n]) {
                now.places[n] = w.places[n];
            }
        }
    }
    [[nodiscard]] bool can(Step step) const;
    void take(Step step);
    void take_in_window(Step step);
    [[nodiscard]] std::string key() const;
};

bool Model::can(Step step) const {
    switch (top().top) {
        case Top::home:
            return step == Step::new_game || step == Step::campaign || step == Step::page || step == Step::game_page;
        case Top::page:
            return step == Step::rules || (step == Step::galaxy && !in_game) || step == Step::accept ||
                   step == Step::leave;
        case Top::question:
            return step == Step::accept || step == Step::leave;
        case Top::box:
        case Top::race:
            return step == Step::leave;
        case Top::rules:
        case Top::galaxy:
            break;
    }
    switch (step) {
        case Step::change:
        case Step::original:
        case Step::accept:
        case Step::leave:
        case Step::cancel:
            return true;
        case Step::other:
            return top().use != Use::running;
        case Step::refused:
            return top().use == Use::campaign;
        case Step::page:
            return top().use == Use::new_game || top().use == Use::campaign;
        case Step::custom:
        case Step::recommended:
        case Step::place_1:
        case Step::empty_1:
        case Step::place_2:
            return top().top == Top::rules;
        default:
            return false;
    }
}

// The campaign's own rules: something no preset is.
Ids campaign_rules() {
    return turned(preset(RulePreset::recommended), "opt.galaxy.no_wormholes");
}

// The next step of the planets, as Space goes through them.
Ids next_planets(Ids on) {
    const sim::GalaxySetting& setting = *sim::galaxy_setting_of(kPlanets);
    sim::set_galaxy_setting(on, setting, (sim::galaxy_setting_step(setting, on) + 1) % setting.count);
    return on;
}

void Model::take(Step step) {
    if (in_window() && step != Step::page) {
        take_in_window(step);
        return;
    }
    switch (step) {
        case Step::new_game:
            open(Use::new_game, now.last, Top::rules);
            break;
        case Step::campaign:
            open(Use::campaign, campaign_rules(), Top::rules);
            break;
        case Step::page:
        case Step::game_page:
            in_game = step == Step::game_page;
            before_page = now;
            stack.push_back({.top = Top::page});
            break;
        case Step::rules:
        case Step::galaxy:
            open(in_game ? Use::running : Use::settings, in_game ? game : now.last,
                 step == Step::rules ? Top::rules : Top::galaxy);
            break;
        case Step::accept:
        case Step::leave: {
            const Top closed = top().top;
            stack.pop_back();
            if (closed == Top::page) {
                now = step == Step::leave ? *before_page : now;
                before_page.reset();
                in_game = false;
            } else if (closed == Top::question && step == Step::accept) {
                game = top().on;
                keep();
                stack.pop_back();
            }
            break;
        }
        default:
            break;
    }
}

void Model::take_in_window(Step step) {
    Window& w = stack.back();
    const auto click = [&](std::size_t n) {
        if (const auto held = place(n)) {
            w.on = reached(*held);
        } else {
            w.touched.at(n) = true;
            w.places.at(n) = w.on;
        }
    };
    switch (step) {
        case Step::change:
            switched(w.top == Top::rules ? turned(w.on, kRule) : next_planets(w.on));
            break;
        case Step::other:
            w.top = w.top == Top::rules ? Top::galaxy : Top::rules;
            break;
        case Step::original:
            if (w.top == Top::rules) {
                w.on = reached({});
            } else {
                Ids on = w.on;
                for (const sim::GalaxySetting& setting : sim::galaxy_settings()) {
                    sim::set_galaxy_setting(on, setting, setting.original());
                }
                switched(std::move(on));
            }
            break;
        case Step::recommended:
            w.on = reached(preset(RulePreset::recommended));
            break;
        case Step::custom:
            if (const auto own = custom()) {
                w.on = reached(*own);
            }
            break;
        case Step::place_1:
            click(0);
            break;
        case Step::place_2:
            click(1);
            break;
        case Step::empty_1:
            if (place(0)) {
                w.touched[0] = true;
                w.places[0].reset();
            }
            break;
        case Step::refused:
            stack.push_back({.top = Top::box});
            break;
        case Step::accept: {
            if (w.use == Use::running && w.on != game) {
                stack.push_back({.top = Top::question});
                break;
            }
            const Use use = w.use;
            if (use == Use::new_game || use == Use::settings) {
                now.last = w.on;
            }
            if (use == Use::new_game || use == Use::campaign) {
                started = w.on;
            }
            keep();
            stack.pop_back();
            if (use == Use::new_game || use == Use::campaign) {
                stack.push_back({.top = Top::race});
            }
            break;
        }
        default:
            stack.pop_back();
            break;
    }
}

// Two walks with the same key go on in the same way.
std::string Model::key() const {
    static std::map<Ids, int> numbers;
    std::string out;
    const auto put = [&out](const std::optional<Ids>& ids) {
        out += (ids ? std::to_string(numbers.try_emplace(*ids, static_cast<int>(numbers.size())).first->second) : "-") +
               ' ';
    };
    const auto put_kept = [&](const Kept& kept) {
        put(kept.last);
        out += kept.custom_known ? 'k' : 'u';
        put(kept.custom);
        std::ranges::for_each(kept.places, put);
    };
    put_kept(now);
    if (before_page) {
        put_kept(*before_page);
    }
    put(game);
    for (const Window& w : stack) {
        out += '/' + std::to_string(static_cast<int>(w.top)) + std::to_string(static_cast<int>(w.use)) + ' ';
        put(w.on);
        put(w.opened);
        put(w.made);
        for (std::size_t n = 0; n < kPlaces; ++n) {
            out += w.touched[n] ? 't' : 'f';
            put(w.places[n]);
        }
    }
    return out;
}

// ---- the program ----

// What lies under, over or behind the windows; Escape closes it.
class Plain final : public ui::Screen {
public:
    explicit Plain(std::string name) : name_(std::move(name)) {}
    [[nodiscard]] std::string_view name() const noexcept override { return name_; }
    ui::Transition handle(const ui::InputEvent& event) override {
        const bool closes = event.type == Type::key_down && event.key == Key::escape && name_ != "home";
        return closes ? ui::Transition::pop() : ui::Transition::stay();
    }
    void draw(ui::Surface& /*surface*/) override {}

private:
    std::string name_;
};

ui::Surface surface;  // nobody looks at it

struct Program {
    app::SettingsFile file;
    ComfortSettings stored;
    ComfortSettings comfort;
    app::Session session;
    app::Options options;
    app::SettingsKeeper keeper;
    ui::ScreenStack stack;
    Ids game = preset(RulePreset::recommended);
    std::optional<Ids> started{};
    bool refuses = false;

    Program(const fs::path& ini, const ComfortSettings& begin)
        : file(ini),
          stored(begin),
          comfort(begin),
          keeper({.file = file,
                  .stored = stored,
                  .comfort = comfort,
                  .session = session,
                  .options = options,
                  .act = [this] { app::apply_settings(session, comfort); }}) {
        app::apply_settings(session, comfort);
        session.moved_settings = stored.moved_settings = comfort.moved_settings = kMovedSettings;
        session.remember_rules = [this](bool classic, const Ids& ids) {
            app::note_rules(session, stored, comfort, classic, ids);
            save();
        };
        session.remember_own_rules = [this](const OwnRuleSets& sets) {
            app::note_own_rules(session, stored, comfort, sets);
            save();
        };
        save();
        stack.push(std::make_unique<Plain>("home"));
    }
    void save() {
        if (!file.path().empty()) {
            REQUIRE(file.save(stored).empty());
        }
    }
    // app/new_game.cpp and app/campaign_start.cpp: Accept goes on to the race; a campaign may have no room.
    void open_before_game(bool campaign) {
        auto window = std::make_unique<ui::RulesScreen>(
            nullptr, registry(), RuleMode::remake,
            campaign ? campaign_rules() : app::remembered_choice(session, RuleMode::remake).enabled,
            [this, campaign](const Ids& ids) {
                if (refuses) {
                    return ui::Transition::push(std::make_unique<Plain>("box"));
                }
                started = ids;
                if (!campaign) {
                    session.remember_rules(false, words(ids));
                }
                return ui::Transition::replace(std::make_unique<Plain>("race"));
            });
        if (campaign) {
            window->set_open([](std::string_view) { return true; });
        }
        window->offer_galaxy_settings();
        window->offer_own_sets([this] { return &session.own_rules; }, !campaign, app::keep_own_rules(session));
        stack.push(std::move(window));
    }
    void open_page() {
        auto page = std::make_unique<ui::SettingsScreen>(
            nullptr, stored, [this](const ComfortSettings& v, bool accepted) { keeper.take(v, accepted); },
            ui::SettingsList{});
        page->set_cancel(keeper.remember());
        stack.push(std::move(page));
    }
    // app/settings_host.cpp: open_window and open_rules_of_settings.
    void open_from_page(bool running, bool galaxy) {
        auto& page = dynamic_cast<ui::SettingsScreen&>(*stack.top());
        const auto changed = std::make_shared<bool>(false);
        auto window = std::make_unique<ui::RulesScreen>(
            nullptr, registry(), RuleMode::remake,
            running ? game : app::remembered_choice(session, RuleMode::remake).enabled,
            [this, &page, running, changed](const Ids& ids) {
                if (!running) {
                    page.change([&ids](ComfortSettings& v) { v.last_rules_remake = words(ids); });
                    return ui::Transition::pop();
                }
                const sim::RuleChanges changes = sim::rule_changes(game, ids);
                if (changes.empty()) {
                    return ui::Transition::pop();
                }
                return ui::Transition::push(std::make_unique<ui::RulesChangeScreen>(
                    nullptr, registry(), changes, ui::RulesChangeFacts{},
                    [this, ids, changed] {
                        game = ids;
                        *changed = true;
                        return std::string{};
                    },
                    Language::english));
            });
        if (running) {
            window->set_running([changed] { return *changed; });
        } else {
            window->set_use(ui::RulesUse::settings);
            window->offer_galaxy_settings();
        }
        window->offer_own_sets(
            [this] { return &session.own_rules; }, !running,
            [&page](const OwnRuleSets& sets) { page.change([&sets](ComfortSettings& v) { v.own_rules = sets; }); });
        std::unique_ptr<ui::Screen> first = galaxy ? window->as_galaxy() : nullptr;
        stack.push(first ? std::move(first) : std::move(window));
    }

    void press(Key which, char c = 0) {
        ui::InputEvent e;
        e.key = which;
        e.character = c;
        stack.next_key_counts();
        stack.handle(e);
    }
    void click(render::Rect r, ui::MouseButton button = ui::MouseButton::left) {
        for (int n = 0; n < 60; ++n) {
            stack.tick();  // a window that has just opened has rested
        }
        for (const Type type : {Type::mouse_move, Type::mouse_down, Type::mouse_up}) {
            ui::InputEvent e;
            e.type = type;
            e.pos = {r.x + r.w / 2, r.y + r.h / 2};
            e.button = button;
            stack.handle(e);
        }
    }
    void change() {
        if (auto* rules = dynamic_cast<ui::RulesScreen*>(stack.top())) {
            rules->toggle(*sim::find_rule_option(registry(), kRule));
            return;
        }
        const auto& galaxy = dynamic_cast<const ui::GalaxySettingsScreen&>(*stack.top());
        const auto row = static_cast<std::size_t>(sim::galaxy_setting_of(kPlanets) - sim::galaxy_settings().data());
        while (galaxy.cursor() != row) {
            press(galaxy.cursor() < row ? Key::down : Key::up);
        }
        press(Key::space);
    }
    void take(Step step, bool running) {
        const bool rules = stack.top()->name() == "rules";
        const bool page_before = stack.has("settings");
        switch (step) {
            case Step::new_game:
            case Step::campaign:
                open_before_game(step == Step::campaign);
                break;
            case Step::page:
            case Step::game_page:
                open_page();
                break;
            case Step::rules:
            case Step::galaxy:
                open_from_page(running, step == Step::galaxy);
                break;
            case Step::change:
                change();
                break;
            case Step::other:
                press(Key::character, rules ? 'g' : 'r');
                break;
            case Step::original:
                click(rules ? ui::rules_button_rect(ui::kRulesOriginal) : ui::galaxy_button_rect(1));
                break;
            case Step::recommended:
                click(ui::rules_preset_rect(2, RuleMode::remake));
                break;
            case Step::custom:
                click(ui::rules_preset_rect(3, RuleMode::remake));
                break;
            case Step::place_1:
                click(ui::rules_place_rect(0));
                break;
            case Step::empty_1:
                click(ui::rules_place_rect(0), ui::MouseButton::right);
                break;
            case Step::place_2:
                click(ui::rules_place_rect(1));
                break;
            case Step::accept:
            case Step::refused:
                refuses = step == Step::refused;
                press(Key::enter);
                refuses = false;
                break;
            case Step::leave:
                press(Key::escape);
                break;
            case Step::cancel:
                click(ui::rules_button_rect(ui::kRulesLeave));
                break;
        }
        stack.tick();                                // a window that waits for the answer to a question sees it
        if (page_before || stack.has("settings")) {  // the windows below the page are seen, too
            stack.draw(surface);
        }
    }
};

// ---- both beside each other ----

// The settings as the model speaks of them.
Kept read(const ComfortSettings& settings) {
    const auto meaning = [](const std::optional<Ids>& ids) {
        return ids ? std::optional{meaning_of(*ids)} : std::nullopt;
    };
    Kept out;
    out.last = meaning(settings.last_rules_remake).value_or(preset(RulePreset::recommended));
    out.custom_known = settings.own_rules.custom.has_value();
    out.custom = meaning(settings.own_rules.custom);
    if (out.custom && !own_kind(*out.custom)) {
        out.custom.reset();
    }
    for (std::size_t n = 0; n < kPlaces; ++n) {
        out.places[n] = meaning(settings.own_rules.places[n]);
    }
    return out;
}

// The first thing that is not as the model says; empty = everything is.
std::string difference(const Model& model, Program& program, bool look_at_file) {
    constexpr std::array<std::string_view, 7> kNames{"home",         "settings", "rules", "galaxy-settings",
                                                     "rules-change", "box",      "race"};
    const Model::Window& w = model.top();
    if (program.stack.top()->name() != kNames.at(static_cast<std::size_t>(w.top))) {
        return "the window is " + std::string{program.stack.top()->name()};
    }
    if (w.top == Top::galaxy && dynamic_cast<const ui::GalaxySettingsScreen&>(*program.stack.top()).enabled() != w.on) {
        return "the settings of the galaxy";
    }
    if (w.top == Top::rules) {
        const auto& window = dynamic_cast<const ui::RulesScreen&>(*program.stack.top());
        const auto meaning = [](const auto& own) { return own ? std::optional{own->rules.enabled} : std::nullopt; };
        if (window.state().enabled != w.on) {
            return "the rules";
        }
        const auto custom = model.custom();
        if (meaning(window.custom()) != custom) {
            return "Custom";
        }
        if (window.preset_lit(RulePreset::custom) != (own_kind(w.on) && custom && model.reached(*custom) == w.on)) {
            return "the lamp of Custom";
        }
        for (std::size_t n = 0; n < kPlaces; ++n) {
            const auto place = model.place(n);
            if (meaning(window.own_place(n)) != place) {
                return "place " + std::to_string(n + 1);
            }
            if (window.place_lit(n) != (place && model.reached(*place) == w.on)) {
                return "the lamp of place " + std::to_string(n + 1);
            }
        }
    }
    if (program.game != model.game) {
        return "the running game";
    }
    if (program.started != model.started) {
        return "the new game";
    }
    ComfortSettings in_force;
    in_force.last_rules_remake = program.session.last_rules_remake;
    in_force.own_rules = program.session.own_rules;
    if (read(in_force) != model.now) {
        return "the settings in force";
    }
    if (read(program.stored) != model.now) {
        return "the settings that are written next";
    }
    if (look_at_file && !program.file.path().empty() &&
        read(app::SettingsFile(program.file.path()).load().config.comfort) != model.before_page.value_or(model.now)) {
        return "the settings file";
    }
    return {};
}

// What the player's file may say at the beginning.
std::vector<ComfortSettings> beginnings() {
    const Ids own = turned(preset(RulePreset::recommended), kRule);
    std::vector<ComfortSettings> out(3);    // nothing at all
    out[1].last_rules_remake = words(own);  // an older version with an own choice
    out[2].own_rules.custom = words(own);
    out[2].own_rules.places[0] = words(next_planets(preset(RulePreset::recommended)));
    return out;
}

std::string letters(const std::vector<std::size_t>& walk) {
    std::string out;
    for (const std::size_t step : walk) {
        out += kLetters.at(step);
    }
    return out;
}

// Goes the whole way again; what is wrong after the last step (or, `every` step).
std::string go(const ComfortSettings& begin, const fs::path& ini, const std::vector<std::size_t>& walk, Model& model,
               bool every) {
    model = Model{.now = read(begin)};
    Program program(ini, begin);
    for (std::size_t n = 0; n < walk.size(); ++n) {
        program.take(kSteps.at(walk[n]), model.in_game);
        model.take(kSteps.at(walk[n]));
        if (every || n + 1 == walk.size()) {
            const Step step = kSteps.at(walk[n]);  // the others write nothing; what they wrote is seen at the next one
            const bool writes = step == Step::accept || step == Step::refused || step == Step::leave;
            if (std::string wrong = difference(model, program, writes); !wrong.empty()) {
                return wrong + " after step " + std::to_string(n + 1);
            }
        }
    }
    return {};
}

// Every order up to so many steps; two that lead to the same state count as one from there on. The first length with
// `most_states` or more is the last one. `part` of `parts`: the model finds all the orders, and only each `parts`th of
// them goes through the program, so that several test cases share them.
void every_order(std::size_t most_states, std::size_t at_least, std::size_t part = 0, std::size_t parts = 1) {
    const std::vector<ComfortSettings> begins = beginnings();
    std::size_t order = 0;
    for (std::size_t b = 0; b < begins.size(); ++b) {
        std::set<std::string> known;
        std::vector<std::vector<std::size_t>> edge{{}};
        std::size_t depth = 0;
        for (; known.size() < most_states; ++depth) {
            std::vector<std::vector<std::size_t>> next;
            for (const std::vector<std::size_t>& walk : edge) {
                Model here{.now = read(begins[b])};
                for (const std::size_t step : walk) {
                    here.take(kSteps.at(step));
                }
                for (std::size_t step = 0; step < kSteps.size(); ++step) {
                    if (!here.can(kSteps[step])) {
                        continue;
                    }
                    std::vector<std::size_t> longer = walk;
                    longer.push_back(step);
                    if (order++ % parts == part) {
                        Model walked;
                        const std::string wrong = go(begins[b], {}, longer, walked, false);
                        INFO("beginning " << b << ", steps " << letters(longer) << ": " << wrong);
                        REQUIRE(wrong.empty());
                    }
                    Model model = here;  // the model alone says which state this order leads to
                    model.take(kSteps[step]);
                    if (known.insert(model.key()).second) {
                        next.push_back(std::move(longer));
                    }
                }
            }
            edge = std::move(next);
        }
        std::printf("rules walk: beginning %zu, %zu states, every order of %zu steps\n", b, known.size(), depth);
        CHECK(depth >= at_least);
    }
}

}  // namespace

// In ten cases (#2337), so that ctest walks the orders side by side.
TEMPLATE_TEST_CASE_SIG(
    "rules walk: every order of the player's steps keeps what it should and nothing else (#1686, #1687, #1690)",
    "[app][rules][settings]", ((int Part), Part), 0, 1, 2, 3, 4, 5, 6, 7, 8, 9) {
    every_order(300, 4, Part, 10);
}

// The same further, some minutes: after a change of what the windows keep.
TEST_CASE("rules walk: every order, further (#1686, #1687, #1690)", "[.rules-walk]") {
    every_order(4000, 5);
}

TEST_CASE("rules walk: the ways on which a place or Custom was once lost (#1686, #1687)", "[app][rules][settings]") {
    const std::vector<ComfortSettings> begins = beginnings();
    for (const auto& [begin, way] : {
             std::pair<std::size_t, std::string_view>{0, "K1XEEN"},  // refused, then left
             {0, "MRc1AEEEN"},                                       // the question answered with no
             {0, "NPR1AA2AEN"},                                      // the settings over the window
             {2, "N1AEN0AEN"},                                       // a place loaded, accepted, emptied
             {0, "MRc1AAAN1AEN0AEN"},                                // the same without any own choice
             {0, "MRc1AAAMRrb"},                                     // "Custom" of a game that has what a place holds
         }) {
        std::vector<std::size_t> walk;
        Model ahead{.now = read(begins[begin])};
        for (const char letter : way) {
            walk.push_back(kLetters.find(letter));
            INFO("beginning " << begin << ", steps " << way << ", " << walk.size());
            REQUIRE(walk.back() < kSteps.size());
            REQUIRE(ahead.can(kSteps[walk.back()]));
            ahead.take(kSteps[walk.back()]);
        }
        Model model;
        const std::string wrong = go(begins[begin], {}, walk, model, true);
        INFO("beginning " << begin << ", steps " << way << ": " << wrong);
        CHECK(wrong.empty());
    }
}

TEST_CASE("rules walk: long ways of steps by lot, with the file on the disk (#1686, #1687, #1690)",
          "[app][rules][settings]") {
    const fs::path ini = test::unique_root("rules-walk") / "openmoo2.ini";
    fs::create_directories(ini.parent_path());
    const std::vector<ComfortSettings> begins = beginnings();
    std::minstd_rand lot(1690);  // NOLINT(cert-msc32-c,cert-msc51-cpp): the same ways every time
    std::array<int, kSteps.size()> taken{};
    for (std::size_t way = 0; way < 90; ++way) {
        const ComfortSettings& begin = begins[way % begins.size()];
        std::vector<std::size_t> walk;
        Model ahead{.now = read(begin)};
        while (walk.size() < 40) {
            const std::size_t step = lot() % kSteps.size();
            // Most ways out of a window come after some steps in it.
            const bool out = kSteps[step] == Step::leave || kSteps[step] == Step::cancel;
            if (!ahead.can(kSteps[step]) || (out && ahead.in_window() && lot() % 4 != 0)) {
                continue;
            }
            ahead.take(kSteps[step]);
            walk.push_back(step);
            ++taken[step];
        }
        fs::remove(ini);
        Model model;
        const std::string wrong = go(begin, ini, walk, model, true);
        INFO("way " << way << ", steps " << letters(walk) << ": " << wrong);
        REQUIRE(wrong.empty());
    }
    CHECK(std::ranges::count(taken, 0) == 0);  // no step was left out
    std::error_code ec;
    fs::remove_all(ini.parent_path(), ec);
}
