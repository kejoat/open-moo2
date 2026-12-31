// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Whole games through the real windows, recorded and watched (#300, #1120, #1121; docs/design/replay.md "Tests"): a
// player that clicks by lot, but always the same with the same seed, gives orders, fights battles by hand, saves and
// loads in this program or in a fresh one. Then the recording is watched turn by turn, and once more on its screen with
// every view and speed. Hidden (tag [.replay-games]): MOO2_LBX_DIR, OPENMOO2_REPLAY_GAMES = the turns of each game
// (unset = 40), OPENMOO2_REPLAY_GAMES_SEED = the seed, OPENMOO2_REPLAY_GAMES_KEEP = a folder for the played games.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/comforts.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/replay_player.hpp"
#include "openmoo2/app/replay_screen.hpp"
#include "openmoo2/app/running_rules.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/research_state.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/research.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/running_rules.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/hotseat_screens.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/tactical_screen.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

using Ids = std::vector<std::string>;

constexpr render::Point kTurnButton{576, 455};

int number_from(const char* variable, int otherwise) {
    const std::string text = content::environment_variable(variable);
    return text.empty() ? otherwise : std::stoi(text);
}

std::shared_ptr<const content::GameRules> tables() {
    static const auto kRules = [] {
        auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(rules.has_value());
        return std::make_shared<const content::GameRules>(std::move(*rules));
    }();
    return kRules;
}

// The running program without its window.
struct Running {
    Running(const std::string& data, const fs::path& folder) {
        options.headless = true;
        options.data_dir = data;
        session.rules = tables();
        session.program_mode = session.game_mode = save::SidecarMode::modern;
        session.language_chosen = true;
        session.save_dir = folder;
        settings.comforts.turn_warning = false;  // its question would only cost clicks
        session.comforts = settings.comforts;
        stack.set_fade_speed(0);
        session.main_menu = [this]() -> ui::Transition {
            auto menu = app::open_main_menu(options, session);
            REQUIRE(menu.has_value());
            return ui::Transition::restart(std::move(*menu));
        };
        app::install_campaigns(options, session);
        comforts = std::make_unique<app::Comforts>(options, session, stack, settings);
    }
    app::Options options;
    app::Session session;
    ComfortSettings settings{};
    ui::ScreenStack stack;
    std::unique_ptr<app::Comforts> comforts;
};

ui::InputEvent key_event(ui::Key which, char c = 0, bool ctrl = false) {
    ui::InputEvent e;
    e.key = which;
    e.character = c;
    e.ctrl = ctrl;
    return e;
}

// Who plays.
class Player {
public:
    explicit Player(std::uint32_t seed) : lot_(seed) {}

    int battles = 0;

    int below(int n) { return static_cast<int>(lot_() % static_cast<std::uint32_t>(n)); }

    static void ticks(Running& r, int n) {
        for (; n > 0 && !r.stack.finished(); --n) {
            r.stack.tick();
            r.comforts->tick();
        }
    }
    static void key(Running& r, ui::Key which, char c = 0, bool ctrl = false) {
        const ui::InputEvent e = key_event(which, c, ctrl);
        if (!r.comforts->interrupt_run(e) && !r.comforts->key(e) && !r.stack.finished()) {
            r.stack.handle(e);
            r.session.undo.observe(r.session);
        }
        ticks(r, 3);
    }
    static void click(Running& r, render::Point at, ui::MouseButton button = ui::MouseButton::left) {
        ui::InputEvent e;
        e.pos = at;
        e.button = button;
        for (const auto type :
             {ui::InputEvent::Type::mouse_move, ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            e.type = type;
            if (!r.stack.finished()) {
                r.stack.handle(e);
            }
        }
        r.session.undo.observe(r.session);
        ticks(r, 3);
    }
    static std::string shown(Running& r) {
        return r.stack.finished() ? std::string{} : std::string{r.stack.top()->name()};
    }

    // Reads and answers every window until a player has his map; false = the game is over or nothing helps.
    bool to_map(Running& r) {
        int same = 0;
        std::string before;
        for (int n = 0; n < 4000; ++n) {
            if (r.stack.finished() || r.session.replay.finished() || !r.session.in_game ||
                app::campaign_map_ended(r.session)) {
                return false;
            }
            const std::string name = shown(r);
            same = name == before ? same + 1 : 0;
            before = name;
            if (name == "galaxy-map") {
                const auto* map = dynamic_cast<ui::GalaxyMapScreen*>(r.stack.top());
                if (map != nullptr && !map->has_start_prompt() && !r.session.run.active && same > 0) {
                    return true;
                }
                ticks(r, 5);
            } else if (name == "tactical") {
                fight(r);
            } else if (const auto* seats = dynamic_cast<const ui::NextPlayerScreen*>(r.stack.top())) {
                const auto rows = seats->rows();
                const auto row = std::ranges::find(rows, false, &ui::SeatRow::done);
                REQUIRE(row != rows.end());
                const auto top = (480 - 81 - 36 * static_cast<int>(rows.size()) - 38) / 2;
                ticks(r, 90);
                click(r, {250, top + 78 + 36 * static_cast<int>(row - rows.begin())});
                ticks(r, 90);
            } else {
                answer(r, same);
            }
        }
        FAIL_CHECK("the player is stuck in the window " << shown(r));
        return false;
    }

    // One turn of everybody at the computer; false = the game is over.
    bool turn(Running& r) {
        const std::uint32_t date = r.session.save->header.stardate_x10;
        for (int n = 0; n < 20 && r.session.save->header.stardate_x10 == date; ++n) {
            if (!to_map(r)) {
                return false;
            }
            orders(r);
            if (!to_map(r)) {
                return false;
            }
            click(r, kTurnButton);
        }
        return to_map(r);
    }

private:
    static constexpr std::size_t kResearchField = 0x321;

    // A question is answered by lot, a scene closed; what does not close gets clicks everywhere.
    void answer(Running& r, int same) {
        switch (same % 6) {
            case 0:
                click(r, {below(640), below(480)});
                break;
            case 1:
                key(r, below(2) == 0 ? ui::Key::enter : ui::Key::escape);
                break;
            case 2:
                ticks(r, 90);
                click(r, {320, 300});
                break;
            case 3:
                key(r, ui::Key::escape);
                break;
            default:
                key(r, ui::Key::enter);
                break;
        }
    }

    // Some orders by hand, then the computer fights on.
    void fight(Running& r) {
        ++battles;
        for (int n = 0; n < 40 && shown(r) == "tactical"; ++n) {
            click(r, {below(640), below(480)}, below(6) == 0 ? ui::MouseButton::right : ui::MouseButton::left);
            ticks(r, 10);
        }
        for (int n = 0; n < 400 && shown(r) == "tactical"; ++n) {
            const auto* battle = dynamic_cast<const ui::TacticalScreen*>(r.stack.top());
            if (battle->box_waiting()) {
                key(r, ui::Key::enter);
            } else if (battle->ended()) {
                click(r, {320, 200});
            } else if (!battle->auto_on()) {
                key(r, ui::Key::character, 'a');
            }
            ticks(r, 60);
        }
    }

    // What somebody does in a turn: the orders the windows give, and clicks and keys anywhere.
    void orders(Running& r) {
        app::Session& s = r.session;
        const std::uint16_t me = s.viewer;
        const auto give = [&](const auto& order) {
            return app::issue_command(s, sim::Command{.player = me, .order = order}).ok();
        };
        (void)give(sim::SetTaxRate{.percent = static_cast<std::uint8_t>(10 * below(4))});
        if (auto research = save::to_research_state(*s.save, "game")) {
            const auto choices = sim::Research(*research, app::play_rules(s)->research).human_choices(me);
            if (choices && !choices->empty() && (below(8) == 0 || s.save->players[me].raw[kResearchField] == 0)) {
                const auto& pick = (*choices)[static_cast<std::size_t>(below(static_cast<int>(choices->size())))];
                (void)give(sim::ChooseResearch{.field = static_cast<std::uint8_t>(pick.field),
                                               .app = static_cast<std::uint16_t>(pick.apps.front())});
            }
        }
        for (std::uint16_t c = 0; c < s.save->header.colony_slot_high_water; ++c) {
            if (s.save->colonies[c].owner == me && below(3) == 0) {
                colony_orders(give, c);
            }
        }
        for (std::size_t i = 0; i < s.save->ship_count; ++i) {
            if (s.save->ships[i].owner != me || s.save->ships[i].mode != 0 || below(4) != 0) {
                continue;
            }
            for (int n = 0; n < 6; ++n) {
                if (give(sim::MoveShips{.ships = {static_cast<std::uint16_t>(i)},
                                        .star = static_cast<std::uint8_t>(below(s.save->star_count))})) {
                    break;
                }
            }
        }
        if (const auto other = static_cast<std::uint8_t>(below(s.save->player_count)); other != me) {
            switch (below(8)) {
                case 0:
                    (void)give(sim::DeclareWar{.other = other, .at_once = below(2) == 0});
                    break;
                case 1:
                    (void)give(sim::ProposeTreaty{.other = other, .kind = static_cast<std::uint8_t>(below(8) + 1)});
                    break;
                case 2:
                    (void)give(sim::SetSpyMode{.other = other, .mode = static_cast<std::uint8_t>(below(3))});
                    break;
                default:
                    break;
            }
        }
        for (int n = below(6); n > 0 && to_map(r); --n) {
            wander(r);
        }
    }

    template <class Give>
    void colony_orders(const Give& give, std::uint16_t colony) {
        for (int n = 0; n < 12; ++n) {
            sim::SetBuildQueue queue{.colony = colony};
            queue.items.fill(-1);
            queue.items[0] = static_cast<std::int16_t>(below(3) == 0 ? -10 - below(12) : below(48) + 1);
            if (give(queue)) {
                break;
            }
        }
        if (below(4) == 0) {
            (void)give(sim::BuyProduction{.colony = colony});
        }
        if (below(4) == 0) {
            (void)give(sim::MoveColonists{.colony = colony,
                                          .pop = static_cast<std::uint8_t>(below(4)),
                                          .job = static_cast<std::uint8_t>(below(3))});
        }
        if (below(30) == 0) {
            (void)give(sim::SellBuilding{.colony = colony, .building = static_cast<std::uint8_t>(below(48) + 1)});
        }
    }

    // Opens something from the map and clicks in it.
    void wander(Running& r) {
        if (below(3) == 0) {
            constexpr std::string_view kLetters = "abcdefghijklmnopqrsuwxyz";  // neither the turn nor the replay
            key(r, ui::Key::character, kLetters[static_cast<std::size_t>(below(static_cast<int>(kLetters.size())))]);
        } else if (below(6) == 0) {
            key(r, ui::Key::character, 'z', true);  // takes an order back
        } else {
            click(r, {below(640), 30 + below(400)});
        }
        for (int n = 0; n < 6 && !r.stack.finished(); ++n) {
            const std::string name = shown(r);
            if (name == "galaxy-map" || name == "tactical") {
                return;
            }
            // Not into other games, nor to a switch that ends the recording.
            if (name == "game-menu" || name == "settings" || name == "options" || name == "rules" ||
                name == "load-list") {
                key(r, ui::Key::escape);
            } else {
                click(r, {below(640), below(480)});
            }
        }
    }

    std::mt19937 lot_;
};

// The game goes on after a load: in a fresh program, or in this one.
std::unique_ptr<Running> save_and_load(std::unique_ptr<Running> r, const std::string& data, const fs::path& folder,
                                       bool fresh) {
    const fs::path file = folder / "GAME.omsave";
    const std::string error = app::write_game_save(r->session, *r->session.save, file);
    INFO(error);
    REQUIRE(error.empty());
    if (fresh) {
        auto next = std::make_unique<Running>(data, folder);
        next->options.load = content::to_utf8(file);
        auto map = app::open_galaxy_map(next->options, next->session);
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map.has_value());
        next->stack.push(std::move(*map));
        return next;
    }
    auto map = app::load_into_session(r->options, r->session, file);
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map.has_value());
    r->stack.reset(std::move(*map));
    return r;
}

// Where two images of a game differ, for a report.
std::string differences(const app::ReplayBytes& a, const app::ReplayBytes& b) {
    std::string out = std::format("{} and {} bytes, differing at", a.size(), b.size());
    int told = 0;
    for (std::size_t i = 0; i < std::min(a.size(), b.size()) && told < 24; ++i) {
        if (a[i] != b[i]) {
            out += std::format(" {:X}:{:02X}/{:02X}", i, a[i], b[i]);
            ++told;
        }
    }
    return out;
}

// Turn by turn, every entry; gives the game at every turn. A stop is told with its entry.
std::vector<app::ReplayBytes> watch_all(const std::string& name, const app::Session& s) {
    std::vector<app::ReplayBytes> out;
    auto opened = app::ReplayPlayer::open(s);
    INFO(name << ": " << (opened ? std::string{} : opened.error()));
    REQUIRE(opened.has_value());
    app::ReplayPlayer& p = **opened;
    out.push_back(app::replay_image(*p.session().save));
    std::size_t entry = 0;
    while (p.step()) {
        ++entry;
        if (p.turn() == out.size()) {
            out.push_back(app::replay_image(*p.session().save));
        }
    }
    if (!p.problem().empty()) {
        const auto& entries = s.replay.record()->entries;
        FAIL_CHECK(name << ": " << p.problem() << " (entry " << entry << " of " << entries.size() << ", kind "
                        << static_cast<int>(entries[entry].kind) << ", the one before "
                        << (entry > 0 ? static_cast<int>(entries[entry - 1].kind) : -1) << ")");
        return {};
    }
    const app::ReplayBytes end = app::replay_image(*s.save);
    INFO(differences(end, app::replay_image(*p.session().save)));
    CHECK(app::replay_image(*p.session().save) == end);
    return out;
}

// On the screen, as if the game were over: all views and speeds, forward, back and by leaps, and views changed on the
// way.
void watch_on_screen(const std::string& name, app::Session& s, const std::vector<app::ReplayBytes>& turns, Player& by) {
    if (turns.size() < 2) {
        return;
    }
    auto written = app::parse_replay(s.replay.encode(s, *s.save));
    REQUIRE(written.has_value());
    auto& entries = written->record.entries;
    const auto last = std::find_if(entries.rbegin(), entries.rend(), [](const app::ReplayEntry& e) {
        return e.kind == app::ReplayEntry::Kind::turn || e.kind == app::ReplayEntry::Kind::taken;
    });
    REQUIRE(last != entries.rend());
    last->over = true;
    const app::ReplayRecorder kept = s.replay;
    s.replay.load(s, app::encode_replay(written->record, written->end));
    auto opened = app::ReplayScreen::open(s);
    s.replay = kept;
    INFO(name << ": " << (opened ? std::string{} : opened.error()));
    REQUIRE(opened.has_value());
    app::ReplayScreen& screen = **opened;
    const auto good = [&](const std::string& what) {
        const app::ReplayPlayer& p = screen.player();
        INFO(name << ", " << what << ", view " << screen.view() << ", turn " << p.turn() << ": " << p.problem());
        CHECK(p.problem().empty());
        if (p.turn() == p.target() && p.turn() + 1 < p.turns()) {  // the last turn goes on to the end of the recording
            CHECK(app::replay_image(*screen.player().session().save) == turns[p.turn()]);
        }
        return p.problem().empty();
    };
    const auto press = [&](ui::Key key, char c = 0) { (void)screen.handle(key_event(key, c)); };
    // Every view from the start to the end, each with the next speed.
    for (int view = 0; view <= s.save->player_count; ++view) {
        screen.player().go_to(0);
        press(ui::Key::space);
        const int most = static_cast<int>(turns.size()) * 95 + 1000;
        for (int n = 0;
             n < most && screen.player().turn() + 1 < screen.player().turns() && screen.player().problem().empty();
             ++n) {
            (void)screen.tick();
        }
        CHECK(screen.player().turn() + 1 == screen.player().turns());
        if (!good("from start to end")) {
            return;
        }
        press(ui::Key::character, 'v');
        press(ui::Key::character, '+');
    }
    // By lot.
    for (int n = 0; n < 120; ++n) {
        constexpr std::array kWays{ui::Key::left,      ui::Key::right,     ui::Key::page_up,
                                   ui::Key::page_down, ui::Key::page_down, ui::Key::space};
        press(kWays[static_cast<std::size_t>(by.below(static_cast<int>(kWays.size())))]);
        for (int k = by.below(30); k > 0; --k) {
            (void)screen.tick();
        }
        if (by.below(2) == 0) {
            press(ui::Key::character, by.below(3) == 0 ? '+' : 'v');
        }
        for (int k = by.below(2) * 100'000;
             k > 0 && screen.player().turn() != screen.player().target() && screen.player().problem().empty(); --k) {
            (void)screen.tick();
        }
        if (!good("by lot")) {
            return;
        }
    }
}

// A game of so many turns with a save and a load every few of them, then watched. `between` may change something.
void play_and_watch(const std::string& name, std::unique_ptr<Running> r, const std::string& data,
                    const fs::path& folder, int turns, std::uint32_t seed,
                    const std::function<void(Running&, int)>& between = {}) {
    Player player(seed);
    int played = 0;
    int loads = 0;
    for (; played < turns; ++played) {
        if (!player.turn(*r)) {
            break;
        }
        if (between) {
            between(*r, played);
        }
        if (played % 7 == 6 && !app::campaign_forbids_saving(r->session)) {
            r = save_and_load(std::move(r), data, folder, loads++ % 3 != 2);
            if (played % 14 == 13) {  // watched in the middle, too
                r->session.replay.catch_up(r->session);
                (void)watch_all(name + " (in the middle)", r->session);
            }
            if (!player.to_map(*r)) {
                break;
            }
        }
    }
    r->session.replay.catch_up(r->session);
    REQUIRE(r->session.replay.record() != nullptr);
    std::array<std::size_t, 6> kinds{};
    for (const app::ReplayEntry& e : r->session.replay.record()->entries) {
        ++kinds[static_cast<std::size_t>(e.kind)];
    }
    WARN(name << ", seed " << seed << ": " << played << " turns, over " << r->session.replay.finished() << ", "
              << player.battles << " battles by hand, " << loads << " loads; entries: " << kinds[0] << " orders, "
              << kinds[1] << " turns, " << kinds[2] << " taken, " << kinds[3] << " changes, " << kinds[4]
              << " job values, " << kinds[5] << " programs");
    if (const std::string keep = content::environment_variable("OPENMOO2_REPLAY_GAMES_KEEP");
        !keep.empty() && !app::campaign_forbids_saving(r->session)) {
        const fs::path file = content::from_utf8(keep) / (name + "-" + std::to_string(seed) + ".omsave");
        CHECK(app::write_game_save(r->session, *r->session.save, file).empty());
    }
    watch_on_screen(name, r->session, watch_all(name, r->session), player);
}

// A new game with these settings and rules, `humans` of them at this computer.
std::unique_ptr<Running> new_game(const std::string& data, const fs::path& folder, const sim::NewGameSettings& settings,
                                  std::size_t humans, const Ids& rules, std::uint32_t seed) {
    auto r = std::make_unique<Running>(data, folder);
    r->options.seed = seed;
    const std::array<app::NewGameChoices, 3> people{{{.race = 3, .ruler_name = "ADA", .banner = 2},
                                                     {.race = 5, .ruler_name = "BEN", .banner = 4},
                                                     {.race = 8, .ruler_name = "CEM", .banner = 1}}};
    REQUIRE(app::open_main_menu(r->options, r->session).has_value());
    r->session.new_game_rule_options = rules;
    auto map = app::start_new_game(r->options, r->session, settings, std::span{people}.first(humans));
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map.has_value());
    r->stack.push(std::move(*map));
    return r;
}

// About every sixth switch that may change in a running game (#1094), the other way round.
void change_rules(Running& r, std::mt19937& lot) {
    REQUIRE(r.session.sidecar.has_value());
    Ids wanted = r.session.sidecar->options;
    std::erase_if(wanted, [](const std::string& id) { return id.starts_with('-'); });
    for (const sim::RuleOptionDef& d : sim::rule_option_registry()) {
        if (lot() % 6 != 0 || sim::running_mark(d.id) != sim::RunningMark::open) {
            continue;
        }
        const std::string id{d.id};
        if (std::erase(wanted, id) == 0 &&
            std::ranges::none_of(wanted, [&](const std::string& on) { return sim::exclude_each_other(on, d.id); })) {
            wanted.push_back(id);
        }
    }
    std::ranges::sort(wanted);
    const std::string why = app::change_running_rules(r.session, wanted);
    INFO(why);
    CHECK(why.empty());
}

}  // namespace

TEST_CASE("replay games: played through the windows and watched to the end", "[.replay-games]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const int turns = number_from("OPENMOO2_REPLAY_GAMES", 40);
    const auto seed = static_cast<std::uint32_t>(number_from("OPENMOO2_REPLAY_GAMES_SEED", 1120));
    const fs::path folder = test::unique_root("replay-games", fs::path(OPENMOO2_SOURCE_DIR) / "local" / "tmp");
    fs::create_directories(folder);
    const Ids recommended =
        sim::preset_options(sim::rule_option_registry(), sim::RuleMode::remake, sim::RulePreset::recommended);
    // A small galaxy in which everybody has ships early, and battles are fought on their screen.
    const sim::NewGameSettings crowded{
        .difficulty = 4, .galaxy_size = 0, .players = 5, .tech_level = 2, .tactical_combat = true};

    SECTION("several empires") {
        const sim::NewGameSettings settings{.difficulty = 3, .galaxy_size = 2, .players = 8};
        play_and_watch("empires", new_game(data, folder, settings, 1, recommended, seed), data, folder, turns, seed);
    }
    SECTION("thirteen empires") {
        const sim::NewGameSettings settings{.difficulty = 2, .galaxy_size = 3, .players = 13};
        play_and_watch("thirteen", new_game(data, folder, settings, 1, recommended, seed), data, folder, turns, seed);
    }
    SECTION("battles by hand") {
        play_and_watch("battles", new_game(data, folder, crowded, 1, recommended, seed), data, folder, turns, seed);
    }
    SECTION("several people at one computer") {
        play_and_watch("hotseat", new_game(data, folder, crowded, 3, recommended, seed), data, folder, turns, seed);
    }
    SECTION("the rules of the original") {
        play_and_watch("original-rules", new_game(data, folder, crowded, 1, {}, seed), data, folder, turns, seed);
    }
    SECTION("saves of the original, with rules chosen after loading") {
        const std::string saves = content::environment_variable("MOO2_SAVE_DIR");
        if (saves.empty()) {
            SKIP("MOO2_SAVE_DIR is not set");
        }
        std::vector<fs::path> files;
        for (const fs::directory_entry& entry : fs::directory_iterator(content::from_utf8(saves))) {
            files.push_back(entry.path());
        }
        std::ranges::sort(files);
        int played = 0;
        for (std::size_t k = 0; k < files.size() && played < 4; ++k) {
            const std::size_t n = (seed + 11 * k) % files.size();
            const fs::path copy = folder / files[n].filename();
            fs::copy_file(files[n], copy, fs::copy_options::overwrite_existing);
            auto r = std::make_unique<Running>(data, folder);
            r->options.load = content::to_utf8(copy);
            auto map = app::open_galaxy_map(r->options, r->session);
            if (!map || !r->session.replay.recording()) {
                continue;  // no save of a game that goes on in the Remake
            }
            REQUIRE(app::store_import_rules(r->session, played % 2 == 0 ? recommended : Ids{}));
            r->session.rules_choice_pending = false;
            r->stack.push(std::move(*map));
            ++played;
            play_and_watch("import-" + files[n].stem().string(), std::move(r), data, folder, turns, seed);
        }
        CHECK(played > 0);
    }
    SECTION("rules changed in a loaded game") {
        std::mt19937 lot(seed);
        for (const bool none : {false, true}) {
            // Loaded first: a game begun without any rule has no place for them before that (#1508).
            int changes = 0;
            play_and_watch(
                none ? "changed-none" : "changed",
                save_and_load(new_game(data, folder, crowded, 1, none ? Ids{} : recommended, seed), data, folder, true),
                data, folder, turns, seed, [&](Running& r, int turn) {
                    if (turn % 5 == 3 && !r.session.game_end) {
                        change_rules(r, lot);
                        ++changes;
                    }
                });
            CHECK((turns < 4 || changes > 0));
        }
    }
    SECTION("campaigns") {
        for (const std::string_view which : {"data/campaigns/tutorial", "docs/design/campaign-format/the-watch",
                                             "docs/design/campaign-format/one-map"}) {
            auto r = std::make_unique<Running>(data, folder);
            r->options.campaign = content::to_utf8(fs::path(OPENMOO2_SOURCE_DIR) / which);
            auto menu = app::open_main_menu(r->options, r->session);  // it closes a running game
            REQUIRE(menu.has_value());
            r->stack.push(std::move(*menu));
            auto started = app::start_campaign_folder(r->options, r->session);
            INFO(which << ": " << (started ? std::string{} : started.error()));
            REQUIRE(started.has_value());
            r->stack.request(std::move(*started));
            // The tutorial goes through the windows of a new game first.
            Player beginner(seed);
            for (int n = 0; n < 400 && !r->session.in_game && !r->stack.finished(); ++n) {
                const std::string window = Player::shown(*r);
                if (window == "new-game-options") {
                    Player::click(*r, {480, 403});
                } else if (window == "rules") {
                    Player::click(*r, {530, 451});
                } else if (window == "race-select" || window == "banner-select") {
                    Player::click(*r, {beginner.below(640), beginner.below(480)});
                } else {
                    Player::key(*r, ui::Key::enter);
                }
            }
            INFO("the window " << Player::shown(*r));
            REQUIRE(r->session.in_game);
            play_and_watch("campaign-" + fs::path(which).filename().string(), std::move(r), data, folder, turns, seed);
        }
    }
}
