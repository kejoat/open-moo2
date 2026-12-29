// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Colonists taken in hand and put down in the real windows, with clicks: beside the sale of a building (#1473), when
// only a part of them may leave (#1476), on a colony of another empire (#1479). And what the lists of colonies and
// planets tell about unknown stars (#1475, #1483) and keep of their order (#1480). What a screen of a colony leaves to
// the next ground combat (#2142, #2225). Data-gated: MOO2_LBX_DIR.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cctype>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../../src/app/src/battle_questions.hpp"
#include "../../src/app/src/planets_undo.hpp"
#include "../new_game_input.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/save/colony_panel.hpp"
#include "openmoo2/save/colony_state.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/sim/ground.hpp"
#include "openmoo2/sim/sees_all.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/ui/colonies_list_screen.hpp"
#include "openmoo2/ui/colony_panel.hpp"
#include "openmoo2/ui/colony_screen.hpp"
#include "openmoo2/ui/ground_screen.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/monster_demand_screen.hpp"
#include "openmoo2/ui/planets_list_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/titled_box.hpp"

using namespace openmoo2;

namespace {

constexpr std::uint32_t kFarmer = 0x200, kWorker = 0x280, kScientist = 0x300;
// Why the viewer may be told the name of a ship's goal.
enum class Knows : std::uint8_t { nothing, visited, sees_all, met_colony };

constexpr std::size_t kSoldBuilding = 15, kCapital = 9, kBuildings = 48;  // the building whose sale mixes the people

// A new game of five empires; the viewer's home colony is changed by the tests in the bytes of the save.
struct Game {
    app::Session session{};
    save::Bytes bytes{};
    std::uint16_t home = 0;         // the viewer's first colony
    std::uint16_t home_planet = 0;  // and its planet and star
    std::uint8_t home_star = 0;

    Game(const std::string& data, save::SidecarMode mode) {
        auto built = save::build_new_game_save(test::make_input(5, 1, 1, 0x13572468), "test");
        REQUIRE(built.has_value());
        const auto own =
            std::ranges::find_if(built->colonies, [](const save::Colony& c) { return c.used() && c.owner == 0; });
        REQUIRE(own != built->colonies.end());
        home = static_cast<std::uint16_t>(own - built->colonies.begin());
        home_planet = own->planet;
        home_star = built->planets[home_planet].star;
        auto written = save::serialize_save(*built);
        REQUIRE(written.has_value());
        bytes = std::move(*written);
        session.rules = std::make_shared<const content::GameRules>(test::rules());
        session.save_name = "test";
        session.game_mode = mode;
        session.program_mode = mode;
        session.comforts = ComfortFeatures{};
        session.files = std::make_unique<content::DataFiles>(content::from_utf8(data));
        app::open_assets(session);
    }

    [[nodiscard]] static std::size_t colony_at(std::size_t c) { return save::kColonyOffset + c * save::kColonySize; }
    [[nodiscard]] static std::size_t planet_at(std::size_t p) { return save::kPlanetOffset + p * save::kPlanetSize; }
    [[nodiscard]] static std::size_t star_at(std::size_t s) { return save::kStarOffset + s * save::kStarSize; }
    void put16(std::size_t at, int value) {
        bytes[at] = static_cast<std::uint8_t>(value & 0xFF);
        bytes[at + 1] = static_cast<std::uint8_t>((value >> 8) & 0xFF);
    }

    // The home colony's people, all of the first one's race.
    void live(const std::vector<std::uint32_t>& people) {
        const std::size_t at = colony_at(home);
        const std::uint8_t race = bytes[at + 0xC] & 0x7F;
        bytes[at + 0xA] = static_cast<std::uint8_t>(people.size());
        for (std::size_t k = 0; k < people.size(); ++k) {
            put16(at + 0xC + 4 * k, static_cast<int>(people[k] | race));
            put16(at + 0xE + 4 * k, 0);
        }
    }

    // A copy of the home colony for `owner` on another planet; its number.
    std::uint16_t second_colony(std::uint16_t planet, std::uint8_t owner) {
        std::uint16_t slot = 0;
        while (bytes[colony_at(slot)] != save::kColonyFreeOwner) {
            ++slot;
        }
        std::copy_n(bytes.begin() + static_cast<std::ptrdiff_t>(colony_at(home)), save::kColonySize,
                    bytes.begin() + static_cast<std::ptrdiff_t>(colony_at(slot)));
        bytes[colony_at(slot)] = owner;
        put16(colony_at(slot) + 2, planet);
        bytes[colony_at(slot) + 0xA] = 1;
        put16(planet_at(planet), slot);
        extra_colonies = std::max<int>(extra_colonies, slot + 1);
        return slot;
    }
    int extra_colonies = 0;  // the high-water mark the save needs

    // The game with these bytes and switches.
    void start(std::vector<std::string> switches = {}) {
        auto game = save::parse_save(bytes, "test");
        INFO((game ? std::string{} : game.error().message));
        REQUIRE(game.has_value());
        if (game->header.colony_slot_high_water < extra_colonies) {
            game->header.colony_slot_high_water =
                static_cast<decltype(game->header.colony_slot_high_water)>(extra_colonies);
        }
        session.save = std::make_shared<const save::SaveFile>(std::move(*game));
        ++session.revision;
        save::Sidecar chosen;
        chosen.mode = session.game_mode;
        chosen.options = std::move(switches);
        session.sidecar = std::move(chosen);
    }

    // How many of the home colony have each job.
    [[nodiscard]] std::vector<int> jobs() const {
        std::vector<int> out(3, 0);
        const auto& raw = session.save->colonies[home].raw;
        for (std::size_t k = 0; k < raw[0xA]; ++k) {
            ++out.at(static_cast<std::size_t>(((raw[0xC + 4 * k] | (raw[0xD + 4 * k] << 8)) >> 7) & 3));
        }
        return out;
    }

    // A text of the player's data.
    [[nodiscard]] std::string e_text(std::size_t number) const {
        const auto table = session.assets->e_strings();
        REQUIRE(table);
        const auto text = (*table)->at(number);
        REQUIRE(text);
        return std::string{*text};
    }
    [[nodiscard]] std::string h_text(std::size_t number) const {
        const auto table = session.assets->h_strings();
        REQUIRE(table);
        const auto text = (*table)->at(number);
        REQUIRE(text);
        return std::string{*text};
    }
};

// A window worked with the mouse, and the boxes that open over it.
struct Windows {
    ui::ScreenStack stack{};

    explicit Windows(Expected<std::unique_ptr<ui::Screen>, std::string> screen) {
        INFO((screen ? std::string{} : screen.error()));
        REQUIRE(screen.has_value());
        stack.set_fade_speed(0);
        stack.push(std::move(*screen));
        wait();
    }
    void wait() {
        for (int n = 0; n < 60; ++n) {
            stack.tick();
        }
    }
    void click(render::Point at) {
        ui::InputEvent e;
        e.pos = at;
        e.type = ui::InputEvent::Type::mouse_move;
        stack.handle(e);
        e.button = ui::MouseButton::left;
        e.type = ui::InputEvent::Type::mouse_down;
        stack.handle(e);
        e.type = ui::InputEvent::Type::mouse_up;
        stack.handle(e);
        wait();
    }
    void press(ui::Key key, char c = 0) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::key_down;
        e.key = key;
        e.character = c;
        stack.handle(e);
        wait();
    }
    [[nodiscard]] bool asks() { return dynamic_cast<const ui::ConfirmBoxScreen*>(stack.top()) != nullptr; }
    // YES to the question that is open.
    void yes() {
        REQUIRE(asks());
        press(ui::Key::enter);
    }
    template <typename Kind>
    [[nodiscard]] const Kind& top() {
        INFO("on top: " << stack.top()->name());
        const auto* screen = dynamic_cast<const Kind*>(stack.top());
        REQUIRE(screen != nullptr);
        return *screen;
    }
};

// The last number in a text, -1 without one.
int last_number(const std::string& text) {
    const auto digit = [&text](std::size_t i) { return std::isdigit(static_cast<unsigned char>(text[i])) != 0; };
    std::size_t end = text.size();
    while (end > 0 && !digit(end - 1)) {
        --end;
    }
    std::size_t begin = end;
    while (begin > 0 && digit(begin - 1)) {
        --begin;
    }
    return begin == end ? -1 : std::stoi(text.substr(begin, end - begin));
}

// The pictures of the home colony's screen, for the places of its fields.
std::shared_ptr<const ui::ColonyScreenArt> colony_art(Game& game) {
    const auto view = save::to_colony_view(*game.session.save, game.home, 0, {});
    REQUIRE(view);
    const auto panel = save::to_colony_panel_view(*game.session.save, app::play_rules(game.session)->economy, game.home,
                                                  0, "test", {});
    REQUIRE(panel);
    auto art = ui::load_colony_screen_art(*game.session.assets, *view, &*panel);
    INFO((art ? std::string{} : art.error()));
    REQUIRE(art.has_value());
    REQUIRE((*art)->panel);
    return *art;
}

// A planet without a colony that does not circle the home star.
std::uint16_t free_planet(const save::SaveFile& game, std::uint8_t home_star) {
    const auto at = std::ranges::find_if(game.planets, [&](const save::Planet& p) {
        return p.star != home_star && p.star < game.star_count && p.colony == 0xFFFF && p.kind == 3;
    });
    REQUIRE(at != game.planets.end());
    return static_cast<std::uint16_t>(at - game.planets.begin());
}

// The first colonist of a row of the colony screen: farmers, workers, scientists.
render::Point job_row(int job) {
    return {312, 70 + 30 * job};
}

// A long ground fight of the empires 1 and 0, as the turn hands it to the ground combat screen.
sim::InvasionResult long_fight() {
    sim::InvasionResult fight;
    fight.seed = 11;
    fight.screen_seed = 0x5A5B;
    const sim::ground::Troop troop{};
    for (sim::ground::Block* side : {&fight.attacker, &fight.defender}) {
        (*side)[0] = side == &fight.attacker ? 1 : 0;
        (*side)[0xC] = 40;  // infantry
        sim::ground::side_setup(*side, troop, &troop);
    }
    return fight;
}

// Whether the troops of two fights stand at the same places, a pass being drawn.
bool same_places(const ui::GroundModel& a, const ui::GroundModel& b) {
    return std::ranges::equal(a.picture(), b.picture(), [](const ui::GroundDraw& x, const ui::GroundDraw& y) {
        return x.kind == y.kind && x.side == y.side && x.at.x == y.at.x && x.at.y == y.at.y;
    });
}

// The folder with the game's data; the test is skipped without one.
std::string data_folder() {
    std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    return data;
}

}  // namespace

TEST_CASE("colonists in hand: a sale beside them moves nobody else (#1473, needs MOO2_LBX_DIR)",
          "[app][colony][data]") {
    const std::string data = data_folder();
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        bool mixed = false;
        // One farmer among workers and scientists, once at every place of the list.
        for (std::size_t place = 0; place < 6; ++place) {
            INFO("Remake " << (mode == save::SidecarMode::modern) << ", the farmer at place " << place);
            Game game(data, mode);
            std::vector<std::uint32_t> people{kWorker, kScientist, kWorker, kScientist, kWorker};
            people.insert(people.begin() + static_cast<std::ptrdiff_t>(place), kFarmer);
            game.live(people);
            for (std::size_t b = 1; b <= kBuildings; ++b) {
                game.bytes[Game::colony_at(game.home) + save::kColonyBuildingOffset + b] =
                    b == kSoldBuilding || b == kCapital ? 1 : 0;
            }
            game.start();
            REQUIRE(game.jobs() == std::vector<int>{1, 3, 2});
            // Where the building stands in the grid.
            const auto art = colony_art(game);
            render::Point building{-1, -1};
            for (std::int32_t y = 470; y > 180 && building.x < 0; y -= 4) {
                for (std::int32_t x = 4; x < 636 && building.x < 0; x += 4) {
                    const ui::ColonyHover under = ui::colony_hover_at(*art, {x, y});
                    if (under.kind == ui::ColonyHover::Kind::building &&
                        art->layout.cell[under.a][under.b] == kSoldBuilding) {
                        building = {x, y};
                    }
                }
            }
            REQUIRE(building.x > 0);
            Windows windows(app::open_colony_screen(game.session, game.home));
            windows.click(job_row(0));
            windows.click(building);
            windows.yes();
            const auto& raw = game.session.save->colonies[game.home].raw;
            REQUIRE(raw[save::kColonyBuildingOffset + kSoldBuilding] == 0);
            mixed = mixed || ((raw[0xC + 4 * place] | (raw[0xD + 4 * place] << 8)) & 0x180) != 0;
            windows.click(job_row(2));
            CHECK(game.jobs() == std::vector<int>{0, 3, 3});
        }
        CHECK(mixed);  // else this test says nothing
    }
}

TEST_CASE("colonists in hand: the report tells the journey of those who left (#1476, needs MOO2_LBX_DIR)",
          "[app][colony][data]") {
    const std::string data = data_folder();
    constexpr std::size_t kTargetBlockaded = 0x84, kFreighters = 0x36, kUnderWay = 0x40, kFirstUnderWay = 0x42;
    for (const bool repaired : {true, false}) {
        INFO("fix.ui.trip_report " << repaired);
        Game game(data, save::SidecarMode::classic);
        game.live({kFarmer, kFarmer, kWorker, kWorker});
        // A second own colony at another star, which an enemy blockades; freighters for one colonist.
        const auto before = save::parse_save(game.bytes, "test");
        REQUIRE(before.has_value());
        const std::uint16_t there = free_planet(*before, game.home_star);
        const std::uint16_t second = game.second_colony(there, 0);
        game.bytes[Game::star_at(before->planets[there].star) + 0x2A] = 1;
        game.put16(save::kPlayerOffset + kFreighters, 5);
        game.put16(save::kPlayerOffset + kUnderWay, 0);
        game.start(repaired ? std::vector<std::string>{"fix.ui.trip_report"} : std::vector<std::string>{});
        Windows windows(app::open_colonies_list(game.session));
        const auto& list = windows.top<ui::ColoniesListScreen>();
        // The middle of a colony's line.
        const auto line = [&list](std::uint16_t colony) {
            const auto& order = list.state().order;
            const auto at =
                std::ranges::find_if(order, [&](std::size_t row) { return list.view().rows[row].colony == colony; });
            REQUIRE(at != order.end());
            const auto row =
                static_cast<std::int32_t>(at - order.begin()) - static_cast<std::int32_t>(list.state().first);
            return ui::kListNameField.y + 31 * row + 15;
        };
        windows.click({list.layout().pop_x[0] + 6, line(game.home)});
        REQUIRE(list.state().carried);
        windows.click({ui::kListNameField.x + 20, line(second)});
        for (int asked = 0; asked < 3 && windows.asks(); ++asked) {
            windows.yes();
        }
        CHECK(windows.top<ui::TitledBoxScreen>().title() == game.e_text(0x1D6));  // the second one has no freighters
        windows.click({320, 240});
        const auto& report = windows.top<ui::TitledBoxScreen>();
        CHECK(report.title() == game.e_text(0x1D5));
        // One of them is on his way.
        const auto& me = game.session.save->players[0].raw;
        REQUIRE(me[kUnderWay] == 1);
        const int turns = (me[kFirstUnderWay + 2] >> 4) & 0xF;
        REQUIRE(turns > 0);
        INFO(report.text());
        const std::size_t told = report.text().find(game.e_text(kTargetBlockaded));
        CHECK((told != std::string::npos) == repaired);
        CHECK(last_number(report.text().substr(0, told)) == (repaired ? turns : 0));
    }
}

TEST_CASE("colonists in hand: a colony of another empire refuses with its own reason (#1479, needs MOO2_LBX_DIR)",
          "[app][colony][data]") {
    const std::string data = data_folder();
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        INFO("Remake " << (mode == save::SidecarMode::modern));
        Game game(data, mode);
        game.live({kFarmer, kFarmer, kWorker, kWorker});
        // Another empire's colony on another orbit of the home star: a planet from elsewhere is moved there.
        const auto before = save::parse_save(game.bytes, "test");
        REQUIRE(before.has_value());
        const std::uint16_t there = free_planet(*before, game.home_star);
        std::size_t orbit = 0;
        while (before->stars[game.home_star].orbit[orbit] == game.home_planet) {
            ++orbit;
        }
        const save::Planet& moved = before->planets[there];
        game.put16(Game::star_at(moved.star) + 0x4A + 2 * std::size_t{moved.orbit}, 0xFFFF);
        game.put16(Game::star_at(game.home_star) + 0x4A + 2 * orbit, there);
        game.bytes[Game::planet_at(there) + 2] = game.home_star;
        game.bytes[Game::planet_at(there) + 3] = static_cast<std::uint8_t>(orbit);
        (void)game.second_colony(there, 1);
        game.start();
        const render::Rect field = colony_art(game)->panel->planet_field[orbit];
        REQUIRE(field.w > 0);
        Windows windows(app::open_colony_screen(game.session, game.home));
        windows.click(job_row(0));
        const auto untouched = game.session.save;
        windows.click({field.x + field.w / 2, field.y + field.h / 2});
        const auto& box = windows.top<ui::TitledBoxScreen>();
        CHECK(box.title() == game.e_text(0x1D6));
        CHECK(box.text() == game.e_text(0x211));
        CHECK(game.session.save == untouched);  // nobody left, no freighter is taken
        // They are still in hand and can go somewhere else.
        windows.click({320, 240});
        windows.click(job_row(1));
        CHECK(game.jobs() == std::vector<int>{0, 4, 0});
    }
}

TEST_CASE(
    "colonists in hand: a refusal that follows a question tells the colonies list so (#2126, #2225, needs "
    "MOO2_LBX_DIR)",
    "[app][colony][data]") {
    const std::string data = data_folder();
    using Box = ui::ColoniesListState::Box;
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        INFO("Remake " << (mode == save::SidecarMode::modern));
        Game game(data, mode);
        game.live({kFarmer, kFarmer, kWorker, kWorker});
        // A second own colony at another star, and freighters for one of the two farmers.
        const auto before = save::parse_save(game.bytes, "test");
        REQUIRE(before.has_value());
        const std::uint16_t second = game.second_colony(free_planet(*before, game.home_star), 0);
        game.put16(save::kPlayerOffset + 0x36, 5);
        game.put16(save::kPlayerOffset + 0x40, 0);
        game.start();
        Windows windows(app::open_colonies_list(game.session));
        const auto& list = windows.top<ui::ColoniesListScreen>();
        // The middle of the place of a colony's farmers.
        const auto farmers = [&list](std::uint16_t colony) {
            const auto& order = list.state().order;
            const auto at =
                std::ranges::find_if(order, [&](std::size_t row) { return list.view().rows[row].colony == colony; });
            REQUIRE(at != order.end());
            return ui::list_job_field(static_cast<std::size_t>(at - order.begin()) - list.state().first, 0,
                                      list.layout());
        };
        const render::Rect from = farmers(game.home);
        windows.click({list.layout().pop_x[0] + 6, from.y + from.h / 2});
        REQUIRE(list.state().carried);
        const render::Rect to = farmers(second);
        windows.click({to.x + to.w / 2, to.y + to.h / 2});
        REQUIRE(windows.asks());
        CHECK(list.state().box == Box::question);  // they hang where they were put down
        for (int asked = 0; asked < 3 && windows.asks(); ++asked) {
            windows.yes();
        }
        REQUIRE(windows.top<ui::TitledBoxScreen>().title() == game.e_text(0x1D6));
        CHECK(list.state().box == Box::message);  // under the refusal nobody is drawn in hand
    }
}

TEST_CASE(
    "ground combat: the colony shown last holds the troops back, in Classic only (#2142, #2225, needs MOO2_LBX_DIR)",
    "[app][colony][ground][data]") {
    const std::string data = data_folder();
    enum class Shown : std::uint8_t { nothing, colony, build };
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        for (const Shown shown : {Shown::nothing, Shown::colony, Shown::build}) {
            const bool classic = mode == save::SidecarMode::classic;
            INFO("Remake " << !classic << ", shown before " << static_cast<int>(shown));
            Game game(data, mode);
            // So many buildings that some stand in the front cells.
            for (std::size_t b = 1; b <= kBuildings; ++b) {
                game.bytes[Game::colony_at(game.home) + save::kColonyBuildingOffset + b] = 1;
            }
            game.start();
            REQUIRE(ui::ground_horizon(colony_art(game)->layout) == 430);
            if (shown == Shown::colony) {
                const Windows windows(app::open_colony_screen(game.session, game.home));
            } else if (shown == Shown::build) {
                const Windows windows(app::open_build_screen(game.session, game.home));
            }
            CHECK(game.session.ground_horizon == (shown == Shown::nothing ? ui::kGroundHorizon : 430));

            auto tables = save::to_economy_state(*game.session.save, "test");
            REQUIRE(tables);
            sim::TurnState turn;
            app::BattleQuestion question;
            question.kind = app::BattleQuestion::Kind::invasion;
            question.turn = &turn;
            question.tables = &*tables;
            question.human = 0;
            question.colony = game.home;
            question.attacker = 1;
            question.defender = 0;
            question.replay = long_fight();
            Windows windows(app::battle_question_screen(game.session, question, game.session.save,
                                                        std::make_shared<app::ConfirmedAttacks>(),
                                                        [](app::BattleAnswer) {}));
            const auto& fight = windows.top<ui::GroundScreen>().model();
            // The same fight with either line, drawn pass for pass beside the one of the screen.
            ui::GroundModel back(question.replay, {.horizon = ui::kGroundHorizon});
            ui::GroundModel front(question.replay, {.horizon = 430});
            bool like_back = true;
            bool like_front = true;
            for (int n = 0; n < 30; ++n) {
                windows.wait();
                for (ui::GroundModel* model : {&back, &front}) {
                    while (model->counter() < fight.counter()) {
                        model->pass();
                    }
                }
                like_back = like_back && same_places(fight, back);
                like_front = like_front && same_places(fight, front);
            }
            const bool held = classic && shown != Shown::nothing;
            CHECK(like_front == held);
            CHECK(like_back == !held);
            // The colony of the combat itself leaves the front cells empty.
            CHECK(game.session.ground_horizon == ui::kGroundHorizon);
        }
    }
}

TEST_CASE(
    "lists of colonies and planets: what they tell of a star nobody has visited (#1475, #1483, needs MOO2_LBX_DIR)",
    "[app][colony][planets][data]") {
    const std::string data = data_folder();
    constexpr std::size_t kUnexplored = 0x94;
    constexpr std::uint8_t kBlackHole = 6;
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        for (const bool repaired : {true, false}) {
            INFO("Remake " << (mode == save::SidecarMode::modern) << ", fix.ui.unexplored_star_name " << repaired);
            Game game(data, mode);
            const auto before = save::parse_save(game.bytes, "test");
            REQUIRE(before.has_value());
            // Every star is known but one without a colony.
            std::size_t hidden = 0;
            const auto settled = [&](std::size_t s) {
                return std::ranges::any_of(before->stars[s].orbit, [&](std::uint16_t p) {
                    return p < before->planets.size() && before->planets[p].colony != 0xFFFF;
                });
            };
            while (settled(hidden) || before->stars[hidden].color == kBlackHole) {
                ++hidden;
            }
            for (std::size_t s = 0; s < before->star_count; ++s) {
                auto& known = game.bytes[Game::star_at(s) + save::kStarExploredOffset];
                known = static_cast<std::uint8_t>(s == hidden ? known & 0xFE : known | 1);
            }
            const std::string secret = before->stars[hidden].name;
            game.start(repaired ? std::vector<std::string>{"fix.ui.unexplored_star_name"} : std::vector<std::string>{});
            Windows colonies(app::open_colonies_list(game.session));
            const auto& stars = colonies.top<ui::ColoniesListScreen>().view().stars;
            CHECK(stars.at(hidden).name == game.h_text(kUnexplored));
            CHECK(stars.at(game.home_star).name == before->stars[game.home_star].name);

            Windows planets(app::open_planets_list(game.session));
            const auto& list = planets.top<ui::PlanetsListScreen>();
            const render::Rect field = ui::map_star_field(list.view(), hidden);
            planets.click({field.x + field.w / 2, field.y + field.h / 2});
            REQUIRE(list.state().scanned_star == static_cast<std::int32_t>(hidden));
            REQUIRE(list.state().warning_open);
            CHECK((list.state().warning.find(secret) == std::string::npos) == repaired);
            CHECK_FALSE(list.state().warning.empty());

            // The map of a monster that demands money (#1548).
            auto tables = save::to_economy_state(*game.session.save, "test");
            REQUIRE(tables);
            app::BattleQuestion question;
            question.human = 0;
            question.star = game.home_star;
            question.tables = &*tables;
            Windows demand(app::monster_demand_screen(game.session, question, *game.session.save, {}));
            const auto& goals = demand.top<ui::MonsterDemandScreen>().model().map.stars;
            CHECK(goals.at(hidden).name == (repaired ? game.h_text(kUnexplored) : secret));
            CHECK(goals.at(game.home_star).name == before->stars[game.home_star].name);
        }
    }
}

TEST_CASE("planets list: re-routing a ship tells no goal nobody has visited (#2023, needs MOO2_LBX_DIR)",
          "[app][planets][data]") {
    const std::string data = data_folder();
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        for (const bool repaired : {true, false}) {
            // Nobody has been there, or the viewer may know the name: visited, sees everything, a colony of a met
            // empire.
            for (const Knows knows : {Knows::nothing, Knows::visited, Knows::sees_all, Knows::met_colony}) {
                INFO("Remake " << (mode == save::SidecarMode::modern) << ", fix.ui.unexplored_star_name " << repaired
                               << ", goal known by " << static_cast<int>(knows));
                Game game(data, mode);
                const auto before = save::parse_save(game.bytes, "test");
                REQUIRE(before.has_value());
                // A colony ship of the viewer at home, and a star without a colony for it to fly to.
                const auto ship = std::ranges::find_if(
                    before->ships, [](const save::Ship& s) { return s.used() && s.owner == 0 && s.raw[0x11] == 1; });
                REQUIRE(ship != before->ships.end());
                const auto slot = static_cast<std::uint16_t>(ship - before->ships.begin());
                const std::vector<std::string> switches =
                    repaired ? std::vector<std::string>{"fix.ui.unexplored_star_name"} : std::vector<std::string>{};
                game.start(switches);
                std::size_t goal = before->star_count;
                for (std::size_t s = 0; s < before->star_count && goal == before->star_count; ++s) {
                    if (s == game.home_star || before->stars[s].color == 6 ||
                        std::ranges::all_of(before->stars[s].orbit, [](std::uint16_t p) { return p == 0xFFFF; })) {
                        continue;
                    }
                    const auto sent = app::issue_command(
                        game.session,
                        sim::Command{.player = 0,
                                     .order = sim::MoveShips{.ships = {slot}, .star = static_cast<std::uint8_t>(s)}});
                    if (sent.ok()) {
                        goal = s;
                    }
                }
                REQUIRE(goal < before->star_count);
                auto changed = std::make_shared<save::SaveFile>(*game.session.save);
                changed->stars[goal].name = "Zzyzx";
                auto& known = changed->stars[goal].raw[save::kStarExploredOffset];
                known = static_cast<std::uint8_t>(knows == Knows::visited ? known | 1 : known & 0xFE);
                if (knows == Knows::sees_all) {
                    changed->players[0].raw[sim::kSeesAllPickByte] = 1;
                }
                if (knows == Knows::met_colony) {
                    // The other empire's home colony moves to a planet of the goal.
                    changed->players[0].raw[save::kPlayerKnownOffset + 1] = 1;
                    const auto other = std::ranges::find_if(
                        changed->colonies, [](const save::Colony& c) { return c.used() && c.owner == 1; });
                    REQUIRE(other != changed->colonies.end());
                    const auto there =
                        *std::ranges::find_if(changed->stars[goal].orbit, [](std::uint16_t p) { return p != 0xFFFF; });
                    changed->planets[other->planet].colony = 0xFFFF;
                    changed->planets[there].colony = static_cast<std::uint16_t>(other - changed->colonies.begin());
                    other->planet = there;
                }
                game.session.save = std::move(changed);
                ++game.session.revision;

                Windows planets(app::open_planets_list(game.session));
                // The new star of the question is another one, so only the old goal can bring the name.
                const auto& list = planets.top<ui::PlanetsListScreen>();
                std::size_t row = 0;
                while (list.view().planets.at(list.state().list.order.at(row)).star == goal) {
                    ++row;
                }
                planets.click({200, 60 + ui::kPlanetRowDelta.at(row)});  // its nearest ship is the one on its way
                const std::string question = planets.top<ui::ConfirmBoxScreen>().text();
                CHECK((question.find("Zzyzx") != std::string::npos) == (knows != Knows::nothing || !repaired));
            }
        }
    }
}

TEST_CASE("planets list: taking an order back keeps the last destination (#2025, needs MOO2_LBX_DIR)",
          "[app][planets][data]") {
    Game game(data_folder(), save::SidecarMode::modern);
    game.start();
    const auto& ships = game.session.save->ships;
    const auto ship =
        std::ranges::find_if(ships, [](const save::Ship& s) { return s.used() && s.owner == 0 && s.raw[0x11] == 1; });
    REQUIRE(ship != ships.end());
    const auto slot = static_cast<std::uint16_t>(ship - ships.begin());
    const std::uint16_t stars = game.session.save->star_count;
    std::uint16_t goal = stars;
    for (std::uint16_t s = 0; s < stars && goal == stars; ++s) {
        if (s != game.home_star &&
            app::issue_command(
                game.session,
                sim::Command{.player = 0,
                             .order = sim::MoveShips{.ships = {slot}, .star = static_cast<std::uint8_t>(s)}})
                .ok()) {
            goal = s;
        }
    }
    REQUIRE(goal < stars);
    REQUIRE(game.session.last_destination == goal);
    REQUIRE(goal + 1 != game.home_star);  // else the order back would note the same number and prove nothing
    game.session.last_destination = static_cast<std::uint16_t>(goal + 1);  // where the player sent others since
    sim::PlanetsListShip flying;
    flying.slot = slot;
    flying.star = static_cast<std::int16_t>(game.home_star);
    flying.eta.assign(stars, 0);
    auto asked = app::undo_send_flow(game.session, flying, sim::PlanetsListPlanet{});
    Windows box{Expected<std::unique_ptr<ui::Screen>, std::string>{std::move(asked.next)}};
    const auto ordered = game.session.save;
    box.yes();
    REQUIRE(game.session.save != ordered);  // the order was taken back
    CHECK(game.session.last_destination == goal + 1);
}

TEST_CASE("colonies list: closed and opened again, it keeps an order of the Remake (#1480, needs MOO2_LBX_DIR)",
          "[app][colony][data]") {
    const std::string data = data_folder();
    Game game(data, save::SidecarMode::modern);
    game.start();
    {
        Windows list(app::open_colonies_list(game.session));
        list.press(ui::Key::character, 'g');
        CHECK(list.top<ui::ColoniesListScreen>().state().sort == ui::ColoniesSort::growth);
    }
    Windows again(app::open_colonies_list(game.session));
    CHECK(again.top<ui::ColoniesListScreen>().state().sort == ui::ColoniesSort::growth);
    CHECK(again.top<ui::ColoniesListScreen>().state().more_sorts);
}
