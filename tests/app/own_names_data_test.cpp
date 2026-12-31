// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The own names of a mod on the windows of a real game (#2490, #2503, needs MOO2_LBX_DIR): each window shows them, the
// same window without the mod is the one of before dot for dot, and turns, save and recording are the same with and
// without them. The names are made up here, as long as a mod may write them. OPENMOO2_SCREEN_DUMP=<folder>
// keeps the pictures.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "../../src/app/src/shown_names.hpp"
#include "../mods/mod_support.hpp"
#include "../test_tmp.hpp"
#include "keep_picture.hpp"
#include "new_game_walk.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/encyclopedia.hpp"
#include "openmoo2/app/mod_choice.hpp"
#include "openmoo2/app/own_names.hpp"
#include "openmoo2/app/replay_player.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/turn_reports.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/font_letters.hpp"
#include "openmoo2/formats/own_name.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/building_rules.hpp"
#include "openmoo2/ui/fleets_screen.hpp"
#include "openmoo2/ui/help_window.hpp"
#include "openmoo2/ui/surface.hpp"

using namespace openmoo2;
using namespace new_game_walk;
namespace fs = std::filesystem;

namespace {

constexpr render::Point kAcceptOptions{480, 403}, kRacePicture{400, 158}, kBanner{140, 180};

// "Building 7 xxxx...": as long as its kind allows, with blanks as real names have them.
std::string name_of(const formats::NamedThing& thing) {
    std::string out = std::string{thing.kind->name} + " " + std::to_string(thing.number);
    while (out.size() < thing.kind->longest) {
        out += out.size() % 8 == 7 ? ' ' : 'n';
    }
    out.resize(thing.kind->longest);
    out.back() = 'z';
    return out;
}
// A folder with a mod that names everything it can.
void write_names(const fs::path& mods) {
    std::string all;
    for (const formats::NameKind& kind : formats::name_kinds()) {
        for (int n = kind.lowest; n <= kind.highest; ++n) {
            const formats::NamedThing thing{&kind, n};
            all += (all.empty() ? "" : ",\n") + ("\"" + thing.written() + "\": \"" + name_of(thing) + "\"");
        }
    }
    test::ModFiles files = test::mod_files("test.all-names", "");
    files.emplace_back("names/en.json", "{" + all + "}");
    test::write_mod(mods / "all.ommod", files);
}
void switch_on(app::Options& options, app::Session& session, const fs::path& mods) {
    options.mods_dir = mods.string();
    for (const app::ModFile& f : app::look_at_mods(options, session).files) {
        REQUIRE(f.read.mod);
        session.mods.push_back(f.id() + ":" + f.digits());
    }
    CHECK_FALSE(app::use_own_names(options, session));
    CHECK_FALSE(session.assets->own_names().empty());
}

// From the main menu into a new game for one.
void begin(Menu& game) {
    press(game.stack, ui::Key::character, 'n');
    click(game.stack, kAcceptOptions);
    press(game.stack, ui::Key::enter);
    REQUIRE(game.stack.top()->name() == "race-select");
    click(game.stack, kRacePicture);
    press(game.stack, ui::Key::enter);
    click(game.stack, kBanner);
    REQUIRE(game.session.save != nullptr);
}

std::string bytes_of_file(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

using Opened = Expected<std::unique_ptr<ui::Screen>, std::string>;

// The dots of a window over nothing, after its fades; `then` = what is pressed on it before.
std::vector<std::uint8_t> picture(app::Session& session, const std::string& name,
                                  const std::function<Opened(app::Session&)>& open,
                                  const std::function<void(ui::ScreenStack&)>& then) {
    Opened screen = open(session);
    INFO(name << ": " << (screen ? std::string{} : screen.error()));
    REQUIRE(screen);
    ui::ScreenStack stack;
    stack.push(std::move(*screen));
    settle(stack);
    if (then) {
        then(stack);
    }
    ui::Surface surface;
    stack.draw(surface);
    if (const std::string folder = content::environment_variable("OPENMOO2_SCREEN_DUMP"); !folder.empty()) {
        fs::create_directories(folder);
        test::keep_picture(fs::path(folder) / (name + ".ppm"), surface.pixels(), surface.palette());
    }
    const auto dots = surface.pixels().pixels();
    return {dots.begin(), dots.end()};
}

struct Window {
    std::string name;
    std::function<Opened(app::Session&)> open;
    std::function<void(ui::ScreenStack&)> then{};
    bool moves = false;  // no two pictures of it are the same
};
// The viewer's colony with the most in its record, for that is where the buildings stand.
std::uint16_t largest_colony(const app::Session& s) {
    std::optional<std::uint16_t> best;
    std::ptrdiff_t most = -1;
    for (std::size_t n = 0; n < s.save->colonies.size(); ++n) {
        const save::Colony& c = s.save->colonies[n];
        const std::ptrdiff_t full = std::ranges::count_if(c.raw, [](std::uint8_t b) { return b != 0; });
        if (c.owner == s.viewer && full > most) {
            best = static_cast<std::uint16_t>(n);
            most = full;
        }
    }
    REQUIRE(best);
    return *best;
}
// The windows a player can open at any time. In that of the leaders planets turn.
std::vector<Window> windows_of(app::Session& s) {
    const std::uint16_t colony = largest_colony(s);
    // The panel of the fleets shows the ship under the pointer.
    const auto on_first_ship = [](ui::ScreenStack& stack) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::mouse_move;
        e.pos = ui::fleets_cell_at(0);
        e.pos.x += 10;
        e.pos.y += 10;
        stack.handle(e);
        settle(stack);
    };
    // The help of a building and of a technology over a list, as a click with the right button opens it.
    const auto help = [&s](std::size_t record) {
        return [&s, record](ui::ScreenStack& stack) {
            stack.push(ui::open_help_window(*s.assets, record, ui::HelpLook{}, false));
            settle(stack);
        };
    };
    std::vector<Window> out{
        {"colony", [colony](app::Session& x) { return app::open_colony_screen(x, colony); }},
        {"build", [colony](app::Session& x) { return app::open_build_screen(x, colony); }},
        {"colonies", [](app::Session& x) { return app::open_colonies_list(x); }},
        {"research", [](app::Session& x) { return app::open_research_screen(x); }},
        {"fleets", [](app::Session& x) { return app::open_fleets_screen(x); }, on_first_ship},
        {"planets", [](app::Session& x) { return app::open_planets_list(x); }},
        {"races", [](app::Session& x) { return app::open_diplomacy_screen(x); }},
        {"leaders", [](app::Session& x) { return app::open_leaders_screen(x); }, {}, true},
        {"design", [](app::Session& x) { return app::open_ship_design_screen(x, 0, {}); }},
        {"encyclopedia", [](app::Session& x) { return app::open_encyclopedia(x); }},
        {"help-building", [](app::Session& x) { return app::open_planets_list(x); }, help(sim::kBuildingHelpRecord[7])},
        {"help-technology", [](app::Session& x) { return app::open_planets_list(x); }, help(40)},
    };
    for (int page = 0; page < 5; ++page) {
        out.push_back(
            {"info-" + std::to_string(page), [page](app::Session& x) { return app::open_info_screen(x, page); }});
    }
    // The first empire that can be talked to.
    for (std::size_t other = 0; other < s.save->players.size(); ++other) {
        if (other != s.viewer && app::open_report_screen(s, other)) {
            out.push_back({"report", [other](app::Session& x) { return app::open_report_screen(x, other); }});
            break;
        }
    }
    return out;
}
// Each window without the mod, with it and without it again: the last one is the first one dot for dot. Gives the names
// of the windows that look different with it.
std::set<std::string> compared(app::Options& options, app::Session& s, const fs::path& mods,
                               const std::string& prefix) {
    std::set<std::string> out;
    for (const Window& w : windows_of(s)) {
        const std::string name = prefix + w.name;
        INFO(name);
        s.assets->set_own_names({});
        const auto before = picture(s, name + "-without", w.open, w.then);
        s.mods.clear();
        switch_on(options, s, mods);
        if (picture(s, name + "-with", w.open, w.then) != before && !w.moves) {
            out.insert(w.name);
        }
        s.mods.clear();
        CHECK_FALSE(app::use_own_names(options, s));
        CHECK((w.moves || picture(s, name + "-again", w.open, w.then) == before));
    }
    return out;
}

}  // namespace

TEST_CASE("own names: every list and the colony show them, and nothing changes without a mod (needs MOO2_LBX_DIR)",
          "[app][mods][names][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("openmoo2-names-seen");
    write_names(root / "mods");
    Menu game(dir, save::SidecarMode::modern);
    begin(game);
    app::Session& s = game.session;
    // The colony builds the first building it can, so the lists have a name to show.
    bool ordered = false;
    for (std::int16_t building = 1; building <= 48 && !ordered; ++building) {
        ordered = app::issue_command(s, {.player = s.viewer,
                                         .order = sim::SetBuildQueue{.colony = largest_colony(s),
                                                                     .items = {building, -1, -1, -1, -1, -1, -1}}})
                      .ok();
    }
    REQUIRE(ordered);
    CHECK(compared(game.options, s, root / "mods", "") ==
          std::set<std::string>{"build", "colonies", "colony", "design", "encyclopedia", "fleets", "help-building",
                                "help-technology", "info-0", "info-1", "info-2", "report", "research"});
    fs::remove_all(root);
}

TEST_CASE("own names: the same in games that were played (needs MOO2_LBX_DIR and MOO2_SAVE_DIR)",
          "[app][mods][names][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string saves = content::environment_variable("MOO2_SAVE_DIR");
    if (dir.empty() || saves.empty()) {
        SKIP("MOO2_LBX_DIR or MOO2_SAVE_DIR is not set");
    }
    std::vector<fs::path> files;
    for (const auto& entry : fs::directory_iterator(content::from_utf8(saves))) {
        if (entry.path().extension() == ".GAM") {
            files.push_back(entry.path());
        }
    }
    std::ranges::sort(files);
    const fs::path root = test::unique_root("openmoo2-names-late");
    write_names(root / "mods");
    std::set<std::string> seen;
    constexpr std::size_t kGames = 9;  // of a large collection, from its beginning to its end
    for (std::size_t n = 0; n < files.size(); n += std::max<std::size_t>(files.size() / kGames, 1)) {
        INFO(files[n].filename().string());
        Menu game(dir, save::SidecarMode::modern);
        game.options.load = content::to_utf8(files[n]);
        const auto map = app::open_galaxy_map(game.options, game.session);
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map.has_value());
        seen.merge(compared(game.options, game.session, root / "mods", files[n].stem().string() + "-"));
    }
    // The history has races only where games had several, so it is not asked for here.
    for (const char* name : {"build", "colonies", "colony", "design", "encyclopedia", "fleets", "help-building",
                             "help-technology", "info-1", "report", "research"}) {
        INFO(name);
        CHECK(seen.contains(name));
    }
    fs::remove_all(root);
}

TEST_CASE(
    "own names: news and boxes behind a turn are stored with the names of the data and shown with the own ones "
    "(#2503, needs MOO2_LBX_DIR)",
    "[app][mods][names][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("openmoo2-names-news");
    write_names(root / "mods");
    Menu game(dir, save::SidecarMode::modern);
    begin(game);
    app::Session& s = game.session;
    const auto names = s.assets->tech_names();
    REQUIRE(names);
    std::string text = s.save->players[0].race + ": " + (**names)[83 + 40] + ", " + (**names)[295 + 7] + ".";
    std::erase(text, '\b');
    for (const bool news : {true, false}) {
        CAPTURE(news);
        const auto open = [&](app::Session& x) -> Opened {
            x.pending_news.clear();
            x.pending_reports.clear();
            if (news) {
                x.pending_news = {{.kind = 1, .intro = "", .text = text}};  // without its opening line it is a box
            } else {
                x.pending_reports = {text};
            }
            return std::move(app::next_turn_report(x).next);
        };
        const std::string name = news ? "news" : "box";
        s.assets->set_own_names({});
        // A box takes its colours from the window below.
        const auto over_list = [&](ui::ScreenStack& stack) {
            Opened box = open(s);
            REQUIRE(box);
            REQUIRE(*box != nullptr);
            stack.push(std::move(*box));
            settle(stack);
        };
        const auto list = [](app::Session& x) { return app::open_planets_list(x); };
        const auto before = picture(s, name + "-without", list, over_list);
        s.mods.clear();
        switch_on(game.options, s, root / "mods");
        CHECK((picture(s, name + "-with", list, over_list) != before));
        s.mods.clear();
        CHECK_FALSE(app::use_own_names(game.options, s));
        CHECK((picture(s, name + "-again", list, over_list) == before));
    }
    fs::remove_all(root);
}

namespace {

// All colonists of the first colony build the cheapest building it can; its number. A home world may have all of them
// already: then it sells the cheapest one and builds it again. Not the settlement base: that one asks where to settle
// when it is ready, and no line of the log tells of it.
int build_something(app::Session& s) {
    constexpr int kSettlementBase = 11;
    const std::uint16_t colony = largest_colony(s);
    for (std::uint8_t pop = 0; pop < 20; ++pop) {
        (void)app::issue_command(
            s, {.player = s.viewer, .order = sim::MoveColonists{.colony = colony, .pop = pop, .job = 1}});
    }
    const auto& costs = test::shipped_rules().numbers->tables.at("economy.building_cost").values;
    std::vector<int> cheap_first;
    for (int building = 1; building <= 48; ++building) {
        if (building != kSettlementBase && costs.at(static_cast<std::size_t>(building)) > 0) {
            cheap_first.push_back(building);
        }
    }
    std::ranges::stable_sort(cheap_first, {}, [&](int b) { return costs.at(static_cast<std::size_t>(b)); });
    const auto builds = [&](int building) {
        const auto item = static_cast<std::int16_t>(building);
        return app::issue_command(
                   s, {.player = s.viewer,
                       .order = sim::SetBuildQueue{.colony = colony, .items = {item, -1, -1, -1, -1, -1, -1}}})
            .ok();
    };
    if (const auto one = std::ranges::find_if(cheap_first, builds); one != cheap_first.end()) {
        return *one;
    }
    const auto sold = std::ranges::find_if(cheap_first, [&](int building) {
        const auto id = static_cast<std::uint8_t>(building);
        return app::issue_command(s, {.player = s.viewer, .order = sim::SellBuilding{.colony = colony, .building = id}})
            .ok();
    });
    return sold != cheap_first.end() && builds(*sold) ? *sold : 0;
}
// The name of a building in the data, without the marks where it may be parted.
std::string building_name(const app::Session& s, int building) {
    const auto names = s.assets->tech_names();
    REQUIRE(names);
    std::string name = (**names)[295 + static_cast<std::size_t>(building)];
    std::erase(name, '\b');
    return app::data_name(s, name);
}
// Whether a mod may give this name of the data: letters with an accent are in no other language's fonts, so French and
// Spanish data have buildings whose names no mod can write (docs/modding/names.md "What a name may be").
bool mod_may_write(const app::Session& s, const std::string& name) {
    std::string missing;
    std::string turned;
    add_unshown_signs(name, missing, turned);
    // The same letters as the data has them, so that a line with it is found again.
    const bool plain = render::font_text_to_utf8(name, static_cast<DataLanguage>(s.assets->language())) == name;
    return !name.empty() && plain && missing.empty() && turned.empty();
}
// The lines of the log that have this name in them, as they are stored and as the window shows them.
std::pair<int, int> lines_with(const app::Session& s, const std::string& name) {
    std::pair<int, int> out{0, 0};
    for (const TurnEvent& e : s.log.events()) {
        out.first += e.text.find(name) != std::string::npos ? 1 : 0;
        out.second += app::shown_text(s, e.text).find(name) != std::string::npos ? 1 : 0;
    }
    return out;
}

}  // namespace

// Once without a mod, once with one that names everything, once with one that lets two buildings swap their names.
TEST_CASE("own names: turns, save and recording are the same with and without them (needs MOO2_LBX_DIR)",
          "[app][mods][names][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("openmoo2-names-save");
    write_names(root / "all");
    std::vector<std::string> games;
    int built = 0;
    for (const std::string mod : {"", "all", "swap"}) {
        CAPTURE(mod);
        Menu game(dir, save::SidecarMode::modern);
        app::Session& s = game.session;
        s.comforts.replays = true;
        s.comforts.message_log = true;
        int other = 0;  // whose name goes to the building that is built, and the other way round
        for (const int building : {7, 8, 6, 9, 20, 22, 26, 37, 39}) {
            if (other == 0 && building != built && mod_may_write(s, building_name(s, building))) {
                other = building;
            }
        }
        REQUIRE(other != 0);
        if (mod == "swap") {
            const auto& techs = test::shipped_rules().numbers->tables.at("ai.building_tech").values;
            REQUIRE(mod_may_write(s, building_name(s, built)));
            std::string names;
            for (const auto& [from, to] : {std::pair{built, other}, std::pair{other, built}}) {
                for (const std::string& thing :
                     {"building:" + std::to_string(from),
                      "technology:" + std::to_string(techs.at(static_cast<std::size_t>(from)))}) {
                    names += (names.empty() ? "" : ", ") + ("\"" + thing + "\": \"" + building_name(s, to) + "\"");
                }
            }
            test::ModFiles files = test::mod_files("test.swap", "");
            files.emplace_back("names/en.json", "{" + names + "}");
            test::write_mod(root / "swap" / "swap.ommod", files);
        }
        if (!mod.empty()) {
            switch_on(game.options, s, root / mod);
        }
        begin(game);
        const int now = build_something(s);
        REQUIRE(now != 0);
        built = now;
        for (int n = 0; n < 16; ++n) {
            const std::string error = app::end_turn(s);
            INFO(error);
            REQUIRE(error.empty());
        }
        // The building is ready, and a line of the log says so with the name of the data.
        const std::string name = building_name(s, built);
        INFO(name);
        CHECK(lines_with(s, name).first > 0);
        if (mod == "swap") {
            CHECK(lines_with(s, name).second == 0);
            CHECK(lines_with(s, building_name(s, other)) == std::pair{0, lines_with(s, name).first});
        }
        REQUIRE(app::write_game_save(s, *s.save, root / "SAVE1.omsave").empty());
        games.push_back(bytes_of_file(root / "SAVE1.omsave"));
        // The recording plays, and its windows have the names, too.
        const auto watched = app::ReplayPlayer::open(s);
        INFO((watched ? std::string{} : watched.error()));
        REQUIRE(watched.has_value());
        CHECK((*watched)->session().assets->own_names() == s.assets->own_names());
        CHECK((*watched)->go_to((*watched)->turns() - 1));
        INFO((*watched)->problem());
        CHECK((*watched)->problem().empty());
        // A list of saves calls the race as the mod does and the ruler as he is.
        const app::SaveSlot slot = app::read_save_slot(root / "SAVE1.omsave", 1, app::names_shown(s));
        const save::Player& me = s.save->players[s.viewer];
        CHECK(slot.owner == me.leader + ", " + me.race);
        CHECK(app::shown_owner(s, slot) == me.leader + ", " + app::shown_race(s, me));
        CHECK((app::shown_race(s, me) != me.race) == (mod == "all"));
        // Switched off, the log is the one of the data again.
        s.mods.clear();
        CHECK_FALSE(app::use_own_names(game.options, s));
        CHECK(lines_with(s, name).second == lines_with(s, name).first);
    }
    CHECK_FALSE(games[0].empty());
    CHECK((games[1] == games[0]));
    CHECK((games[2] == games[0]));
    fs::remove_all(root);
}
