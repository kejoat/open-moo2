// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The panels of mods in a running game (#2846) without the player's data: off until the player switches them on, filled
// once for each change of the game and never for a picture, one sum of work over all of them, the same facts as the
// page, and nothing at all in Classic, in a campaign, for several people or without a mod.
#include "../../src/app/src/mod_panels.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../../src/app/src/mod_windows.hpp"
#include "mod_script_game.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/replay_player.hpp"
#include "openmoo2/app/turn_record.hpp"
#include "openmoo2/core/config_file.hpp"

using namespace openmoo2;
using namespace mod_script_game;

namespace {

constexpr std::string_view kQuiet = "on('turn_end', function() end)";
constexpr std::string_view kMoney =
    "on('panel', function(e) page.text('a') page.number(game.own('treasury')) page.text('on_' .. e.screen) end)";

test::ModFiles with_panel(const std::string& window, const std::string& id, const std::string& main = {},
                          const std::string& screens = R"("map", "colony", "colonies", "fleets")") {
    test::ModFiles files = test::mod_files(id, "", std::format(R"("shown": ["sum"], "panels": [{}])", screens));
    std::erase_if(files, [](const auto& f) { return f.first == "rules/numbers.json"; });
    for (auto& [name, text] : files) {
        if (name.starts_with("text/")) {
            text = std::format(R"({{"title": "Title of {}", "a": "A {{1}}", "on_map": "map", "on_colony": "colony",
"on_colonies": "colonies", "on_fleets": "fleets"}})",
                               id);
        }
    }
    files.emplace_back("script/main.lua", main.empty() ? std::string{kQuiet} : main);
    files.emplace_back("script/window.lua", window);
    return files;
}

// A screen with a name of the game's, or a box over it.
class Named final : public ui::Screen {
public:
    explicit Named(std::string name, bool box = false) : name_(std::move(name)), box_(box) {}
    [[nodiscard]] std::string_view name() const noexcept override { return name_; }
    [[nodiscard]] bool opaque() const noexcept override { return !box_; }
    [[nodiscard]] bool wide() const noexcept override { return true; }
    ui::Transition handle(const ui::InputEvent& /*event*/) override { return ui::Transition::stay(); }
    void draw(ui::Surface& /*surface*/) override {}

private:
    std::string name_;
    bool box_;
};

// The game behind the map, and what the main loop does with the panels for each picture.
struct OnScreen {
    Game& g;
    ui::ScreenStack stack{};
    app::PanelsBeside beside;
    render::Size size{1280, 540};

    explicit OnScreen(Game& game, std::string screen = "galaxy-map") : g(game), beside(game.session, stack) {
        g.session.in_game = true;
        stack.push(std::make_unique<Named>(std::move(screen)));
        g.session.assets.reset();  // the pictures of the panel are not needed here
        beside.panels().set_art(std::make_shared<const ui::MetalArt>());
    }
    void picture() {
        beside.look(size, 1);
        beside.fill();
        ui::Surface surface;
        beside.panels().draw_over_picture(surface);
        render::Rgba32Image stage{
            size, std::vector<std::uint8_t>(static_cast<std::size_t>(size.w) * static_cast<std::size_t>(size.h) * 4)};
        beside.panels().draw_strip(stage, 10);
    }
    // The words of the panels that are seen: the lines of each, and whose it is.
    [[nodiscard]] std::string words() const {
        std::string out;
        for (const ui::ModPanelBlock& block : beside.panels().blocks()) {
            out += block.whose + ":";
            for (const ui::ModPanelBlock::Line& line : block.lines) {
                for (const ui::ModPageRow::Piece& piece : line.row.pieces) {
                    out += " " + piece.text;
                }
            }
            out += "|";
        }
        return out;
    }
};

void switch_on(Game& g, std::size_t script, std::size_t screen, bool on = true) {
    app::switch_panel(g.session, *g.session.mod_scripts->at(script).mod, screen, on);
}

}  // namespace

TEST_CASE("mod panels: each is off until the player switches it on", "[app][mods][script][window][panel]") {
    Game g("openmoo2-panel-off");
    g.add(with_panel(std::string{kMoney}, "test.one"), "test.one");
    g.add(with_panel(std::string{kMoney}, "test.two", {}, R"("fleets")"), "test.two");
    (void)g.begin();
    int kept = 0;
    g.session.remember_options = [&kept](const GameOptions&) { ++kept; };
    OnScreen on(g);
    on.picture();
    CHECK(on.beside.beside() == 0);
    CHECK(on.beside.panels().strip() == 0);
    CHECK_FALSE(on.beside.panels().tab());
    CHECK(on.beside.runs() == 0);
    CHECK(app::game_has_panels(g.session));
    switch_on(g, 0, 0);
    CHECK(kept == 1);
    CHECK(g.session.options.mod_panels == "test.one:map");
    on.picture();
    CHECK(on.beside.beside() == 1);
    CHECK(on.beside.panels().strip() == ui::kModPanelWidth);
    CHECK(on.beside.runs() == 1);
    CHECK(on.words() == std::format("Mod \"Title of test.one\": A {} map|", g.money()));
    // Only beside that screen, only this mod; the other one has none beside the map.
    switch_on(g, 1, 0);
    switch_on(g, 1, 3);
    CHECK(g.session.options.mod_panels == "test.one:map test.two:map test.two:fleets");
    on.picture();
    CHECK(on.beside.panels().blocks().size() == 1);
    for (const auto& [screen, whose] : {std::pair{"fleets", "Mod \"Title of test.two\""}, {"colony", ""}}) {
        OnScreen other(g, screen);
        other.picture();
        CHECK((other.words().find(whose) == 0 && other.words().empty() == std::string_view{whose}.empty()));
    }
    // The rows of the list say what there is and what is on.
    const auto rows = app::game_script_rows(g.session);
    REQUIRE(rows.size() == 2);
    CHECK(rows[0].panels == std::array<std::optional<bool>, 4>{true, false, false, false});
    CHECK(rows[1].panels == std::array<std::optional<bool>, 4>{std::nullopt, std::nullopt, std::nullopt, true});
    switch_on(g, 0, 0, false);
    on.picture();
    CHECK(on.beside.beside() == 0);
    CHECK(on.words().empty());
}

TEST_CASE("mod panels: filled once for each change, never for a picture, never unseen",
          "[app][mods][script][window][panel]") {
    Game g("openmoo2-panel-once");
    g.add(with_panel(std::string{kMoney}, "test.one"), "test.one");
    (void)g.begin();
    switch_on(g, 0, 0);
    OnScreen on(g);
    const auto before = g.bytes();
    for (int n = 0; n < 50; ++n) {
        on.picture();
    }
    CHECK(on.beside.runs() == 1);
    CHECK(on.beside.panels().drawings() == 1);
    // An order of the player: once more.
    save::SaveFile richer = *g.session.save;
    richer.players[0].treasury_bc += 5;
    g.session.save = std::make_shared<const save::SaveFile>(std::move(richer));
    on.picture();
    on.picture();
    CHECK(on.beside.runs() == 2);
    CHECK(on.words() == std::format("Mod \"Title of test.one\": A {} map|", g.session.save->players[0].treasury_bc));
    g.session.language = Language::german;
    on.picture();
    CHECK(on.beside.runs() == 3);
    // Under a box nobody sees it, so no script runs; behind it the panel is the one of before or a new one.
    on.stack.push(std::make_unique<Named>("star-system-popup", true));
    on.picture();
    save::SaveFile again = *g.session.save;
    again.players[0].treasury_bc -= 5;
    g.session.save = std::make_shared<const save::SaveFile>(std::move(again));
    on.picture();
    CHECK(on.beside.runs() == 3);
    CHECK(on.beside.panels().strip() == ui::kModPanelWidth);  // the map under the box stays where it was
    on.stack.request(ui::Transition::pop());
    on.picture();
    CHECK(on.beside.runs() == 4);
    // Folded away or as a tab it costs nothing.
    CHECK(on.beside.next());
    g.session.language = Language::english;
    on.picture();
    CHECK(on.beside.runs() == 4);
    CHECK(g.bytes() == before);
}

TEST_CASE("mod panels: one sum of work over all of them", "[app][mods][script][window][panel][security]") {
    Game g("openmoo2-panel-work");
    for (int n = 0; n < 8; ++n) {
        const std::string id = std::format("test.m{}", n);
        // Every second one works without end.
        g.add(with_panel(n % 2 == 0 ? "on('panel', function() while true do end end)" : std::string{kMoney}, id), id);
    }
    (void)g.begin();
    REQUIRE(g.session.mod_scripts->size() == 8);
    for (std::size_t s = 0; s < 8; ++s) {
        switch_on(g, s, 0);
    }
    OnScreen on(g);
    on.picture();
    CHECK(on.beside.runs() == 8);
    CHECK(on.beside.work() <= scripting::kModLimits.instructions_per_turn);
    CHECK(on.beside.work() >= 4 * scripting::kPanelLimits.instructions);
    // The honest ones are there whatever the others do, and the others have their sentence and run no more.
    CHECK(on.beside.panels().blocks().size() == 8);
    for (std::size_t s = 0; s < 8; ++s) {
        const ui::ModPanelBlock& block = on.beside.panels().blocks()[s];
        REQUIRE_FALSE(block.lines.empty());
        CHECK(app::window_failed(g.session, g.session.mod_scripts->at(s)) == (s % 2 == 0));
    }
    g.session.language = Language::german;
    on.picture();
    CHECK(on.beside.runs() == 12);
    CHECK(on.beside.work() < scripting::kPanelLimits.instructions);
}

TEST_CASE("mod panels: a fault switches off the windows of this mod alone, in the program's words",
          "[app][mods][script][window][panel][security]") {
    Game g("openmoo2-panel-fault");
    g.add(with_panel("on('page', function() page.text('a') end) on('panel', function() error('Read me: urgent') end)",
                     "test.bad", "on('turn_end', function() act.show(1, 'sum', 1) end)"),
          "test.bad");
    g.add(with_panel(std::string{kMoney}, "test.good"), "test.good");
    (void)g.begin();
    switch_on(g, 0, 0);
    switch_on(g, 1, 0);
    REQUIRE(app::has_mod_page(g.session, 0));
    for (const Language language : {Language::english, Language::german}) {
        g.session.language = language;
        OnScreen on(g);
        on.picture();
        CHECK(on.words().find(language == Language::german ? "ein Fehler" : "a mistake") != std::string::npos);
        CHECK(on.words().find("Read me") == std::string::npos);
        CHECK(on.words().find("A ") != std::string::npos);
    }
    // Its switches are still there, so the player can be rid of the sentence.
    CHECK(app::game_script_rows(g.session)[0].panels[0] == true);
    switch_on(g, 0, 0, false);
    {
        OnScreen on(g);
        on.picture();
        CHECK(on.beside.panels().blocks().size() == 1);
        CHECK(on.words().find("test.bad") == std::string::npos);
    }
    CHECK_FALSE(app::has_mod_page(g.session, 0));  // its page, too
    CHECK(g.session.mod_scripts->at(0).runs());    // and its script runs on
    g.turn();
    CHECK(g.session.mod_scripts->at(0).shown.size() == 1);
    CHECK_FALSE(app::window_failed(g.session, g.session.mod_scripts->at(1)));
}

TEST_CASE("mod panels: nothing of them in Classic, in a campaign, in a turn, without a yes, in the main menu",
          "[app][mods][script][window][panel][security][classic]") {
    Game g("openmoo2-panel-closed");
    g.add(with_panel(std::string{kMoney}, "test.one"), "test.one");
    (void)g.begin();
    switch_on(g, 0, 0);
    OnScreen on(g);
    on.picture();
    REQUIRE(on.beside.runs() == 1);
    const auto silent = [&on, &g] {
        g.session.language = Language::german;  // it would be filled anew
        on.picture();
        return on.beside.runs() == 1 && !on.beside.panels().wants_pages() && !on.beside.panels().tab() &&
               !on.beside.panels().next();
    };
    SECTION("Classic") {
        g.session.program_mode = save::SidecarMode::classic;
        CHECK(silent());
        CHECK(on.beside.panels().strip() == 0);
    }
    SECTION("a campaign") {
        g.session.campaign = std::make_shared<app::CampaignGame>();
        CHECK(silent());
        CHECK(on.beside.panels().strip() == 0);
    }
    SECTION("a game for several people") {
        g.session.far_people.insert(0);  // the person of this seat plays at another computer
        REQUIRE(app::played_by_seats(g.session));
        CHECK(silent());
        CHECK(on.beside.panels().strip() == 0);
    }
    SECTION("the main menu") {
        g.session.in_game = false;
        CHECK(silent());
        CHECK(on.beside.panels().strip() == 0);
    }
    SECTION("no scripts") {
        g.session.mod_scripts.reset();
        CHECK(silent());
        CHECK(on.beside.panels().strip() == 0);
    }
    SECTION("its script has ended") {
        app::end_mod_script(g.session, 0);
        CHECK(silent());
        CHECK(on.beside.panels().strip() == 0);
    }
    SECTION("a turn in the middle: its words go, the map stays where it is") {
        g.session.turn = std::make_shared<app::TurnRecord>();
        CHECK(silent());
        CHECK(on.beside.panels().strip() == ui::kModPanelWidth);
    }
    SECTION("the question about the script is not answered") {
        g.session.scripts_allowed.clear();
        CHECK(silent());
    }
    SECTION("another screen") {
        OnScreen other(g, "tactical");
        other.picture();
        CHECK(other.beside.beside() == 0);
        CHECK(other.beside.runs() == 0);
    }
}

// The panel gets the facts of the page and nothing else, and looking at it changes nothing.
// The questions of a turn stand over a map of its own: beside it the strip stays, or the map would jump aside and back
// (#2927). As under every other box no word of a mod is seen.
TEST_CASE("mod panels: the strip stays while a turn asks something", "[app][mods][script][window][panel]") {
    Game g("openmoo2-panel-turn");
    g.add(with_panel(std::string{kMoney}, "test.one"), "test.one");
    (void)g.begin();
    switch_on(g, 0, 0);
    OnScreen on(g);
    on.picture();
    REQUIRE(on.beside.panels().strip() == ui::kModPanelWidth);
    const std::size_t shape = on.beside.shape();
    const std::uint32_t runs = on.beside.runs();
    on.stack.reset(std::make_unique<Named>("turn-battles"));
    on.stack.push(std::make_unique<Named>("colony-popup", true));
    on.picture();
    CHECK(on.beside.panels().strip() == ui::kModPanelWidth);
    CHECK(on.beside.shape() == shape);  // the same size for the screen
    CHECK_FALSE(on.beside.panels().wants_pages());
    CHECK(on.beside.runs() == runs);
    on.stack.reset(std::make_unique<Named>("galaxy-map"));
    on.picture();
    CHECK(on.beside.shape() == shape);
    // A screen that fills the window in a turn has none.
    on.stack.reset(std::make_unique<Named>("tactical"));
    on.picture();
    CHECK(on.beside.panels().strip() == 0);
}

TEST_CASE("mod panels: the same game with and without them", "[app][mods][script][window][panel]") {
    const auto play = [](const std::string& name, bool looks) {
        Game g(name);
        g.add(with_panel(std::string{kMoney}, "test.one", "on('turn_end', function(e) act.give_money(1, 7) end)"),
              "test.one");
        (void)g.begin();
        if (looks) {
            switch_on(g, 0, 0);
        }
        OnScreen on(g);
        for (int n = 0; n < 3; ++n) {
            on.picture();
            g.turn();
        }
        CHECK(on.beside.runs() == (looks ? 3U : 0U));
        return std::pair{g.bytes(), mods::script_lines(*g.session.mod_scripts)};
    };
    CHECK(play("openmoo2-panel-with", true) == play("openmoo2-panel-never", false));
}

// A button let go while a scene fades is let go for the panels, too: the next click on the tab counts.
TEST_CASE("mod panels: a click that ends in a fade takes no click away", "[app][mods][script][window][panel]") {
    Game g("openmoo2-panel-fade");
    g.add(with_panel(std::string{kMoney}, "test.one"), "test.one");
    (void)g.begin();
    switch_on(g, 0, 0);
    OnScreen on(g);
    on.size = {640, 480};
    on.picture();
    const auto send = [&on](ui::InputEvent::Type type, render::Point at) {
        ui::InputEvent e;
        e.type = type;
        e.pos = at;
        return on.beside.mouse(e, at, at);
    };
    CHECK_FALSE(send(ui::InputEvent::Type::mouse_down, {400, 300}));
    on.stack.request(ui::Transition::replace(std::make_unique<Named>("galaxy-map")).fading(true, true));
    REQUIRE(on.stack.fading());
    CHECK_FALSE(send(ui::InputEvent::Type::mouse_up, {400, 300}));
    for (int n = 0; n < 120 && on.stack.fading(); ++n) {
        on.stack.tick();
    }
    REQUIRE_FALSE(on.stack.fading());
    on.picture();
    const render::Rect tab = *on.beside.panels().tab();
    CHECK(send(ui::InputEvent::Type::mouse_down, {tab.x + 3, tab.y + 9}));
    CHECK(send(ui::InputEvent::Type::mouse_up, {tab.x + 3, tab.y + 9}));
    CHECK(on.beside.panels().open());
}

// A recording holds the orders, not where somebody has clicked: one made with a strip is the one made without, and it
// plays to the same game where none is switched on.
TEST_CASE("mod panels: a game recorded beside a strip plays without one", "[app][mods][script][window][panel][saves]") {
    const auto record = [](const std::string& name, bool looks) {
        Game g(name);
        g.session.comforts.replays = true;
        g.add(with_panel(std::string{kMoney}, "test.one", "on('turn_end', function(e) act.give_money(1, 7) end)"),
              "test.one");
        (void)g.begin();
        if (looks) {
            switch_on(g, 0, 0);
        }
        OnScreen on(g);
        for (int n = 0; n < 3; ++n) {
            on.picture();
            const auto taxed = app::issue_command(
                g.session, sim::Command{.player = g.session.viewer,
                                        .order = sim::SetTaxRate{.percent = static_cast<std::uint8_t>(10 * (n + 1))}});
            INFO(taxed.message);
            REQUIRE(taxed.ok());
            on.picture();
            g.turn();
        }
        CHECK((on.beside.runs() > 0) == looks);
        g.session.options.mod_panels.clear();
        const app::ReplayBytes image = app::replay_image(*g.session.save);
        auto player = app::ReplayPlayer::open(g.session);
        INFO((player ? std::string{} : player.error()));
        REQUIRE(player.has_value());
        while ((*player)->step()) {
        }
        CHECK((*player)->problem().empty());
        CHECK((*player)->at_end());
        CHECK(app::replay_image(*(*player)->session().save) == image);
        return std::pair{image, (*player)->record().entries.size()};
    };
    CHECK(record("openmoo2-panel-record", true) == record("openmoo2-panel-plain", false));
}

TEST_CASE("mod panels: the setting keeps each name once and not without end", "[app][mods][script][window][panel]") {
    Game g("openmoo2-panel-setting");
    g.add(with_panel(std::string{kMoney}, "test.one"), "test.one");
    (void)g.begin();
    for (int n = 0; n < 150; ++n) {
        g.session.options.mod_panels += std::format("{}other.m{}:map", n == 0 ? "" : " ", n);
    }
    const mods::Mod& mod = *g.session.mod_scripts->front().mod;
    CHECK_FALSE(app::panel_switched_on(g.session, mod, 1));
    switch_on(g, 0, 1);
    switch_on(g, 0, 1);
    const std::string& all = g.session.options.mod_panels;
    CHECK(std::ranges::count(all, ':') == 100);
    CHECK(all.ends_with(" test.one:colony"));
    CHECK(all.find("test.one:colony") == all.rfind("test.one:colony"));
    CHECK(app::panel_switched_on(g.session, mod, 1));
    CHECK_FALSE(app::panel_switched_on(g.session, mod, 2));  // not the colonies list by half a name
    // The longest there can be is read again as it was written.
    std::string longest;
    for (int n = 0; n < 100; ++n) {
        longest += std::format("{}{}.{:03}:colonies", n == 0 ? "" : " ", std::string(package::kLongestId - 4, 'm'), n);
    }
    PlayerConfig config;
    config.comfort.game.mod_panels = longest;
    const ConfigParse read = parse_config(format_config(config));
    CHECK(read.mistakes.empty());
    CHECK(read.config.comfort.game.mod_panels == longest);
}
