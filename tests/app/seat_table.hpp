// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The running program without its window for a game of several humans at one computer, and the games the tests make
// from the save in OPENMOO2_HOTSEAT_BATTLE_SAVE (seats_data_test.cpp, seat_windows_data_test.cpp).
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/replay_screen.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/ui/hotseat_screens.hpp"
#include "openmoo2/ui/screen_stack.hpp"

namespace seat_test {

using namespace openmoo2;
namespace fs = std::filesystem;

// Longer than every fade and the moment after it in which a call takes no click (ui::kCallDeafTicks).
inline constexpr int kScreenTicks = 90;
inline constexpr render::Point kTurn{576, 455};
using Edit = std::function<void(save::SaveFile&)>;

// The running program without its window.
struct Table {
    app::Options options;
    app::Session session;
    ui::ScreenStack stack;

    [[nodiscard]] std::string shown() { return std::string{stack.top()->name()}; }
    [[nodiscard]] std::optional<std::uint16_t> here() const { return app::human_at_computer(session); }
    void click(render::Point at) {
        ui::InputEvent e;
        e.pos = at;
        e.button = ui::MouseButton::left;
        for (const auto type :
             {ui::InputEvent::Type::mouse_move, ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            e.type = type;
            stack.handle(e);
        }
        for (int n = 0; n < kScreenTicks; ++n) {
            stack.tick();
        }
    }
    // The row of a human on the "next player" screen.
    void sit(std::uint16_t empire) {
        REQUIRE(shown() == "next-player");
        const std::vector<ui::SeatRow> rows = dynamic_cast<const ui::NextPlayerScreen&>(*stack.top()).rows();
        const auto row = std::ranges::find(rows, empire, &ui::SeatRow::empire);
        REQUIRE(row != rows.end());
        const auto top = (480 - 81 - 36 * static_cast<int>(rows.size()) - 38) / 2;
        click({250, top + 78 + 36 * static_cast<int>(row - rows.begin())});
        REQUIRE(here() == empire);
    }
    void end_turn() {
        // The windows that wait for him are read away first.
        for (int n = 0; n < 20 && shown() != "galaxy-map"; ++n) {
            ui::InputEvent e;
            e.type = ui::InputEvent::Type::key_down;
            e.key = ui::Key::escape;
            stack.handle(e);
            for (int k = 0; k < kScreenTicks; ++k) {
                stack.tick();
            }
        }
        REQUIRE(shown() == "galaxy-map");
        click(kTurn);
    }
    [[nodiscard]] std::string line() {
        const auto* call = dynamic_cast<const ui::HandOverScreen*>(stack.top());
        return call != nullptr ? call->line() : std::string{};
    }
    // Whose game the replay shows from here; none = a box that refuses.
    [[nodiscard]] std::optional<int> replay() {
        const ui::Transition t = app::open_replay(session);
        REQUIRE(t.next);
        const auto* screen = dynamic_cast<const app::ReplayScreen*>(t.next.get());
        return screen != nullptr ? std::optional{screen->view()} : std::nullopt;
    }
};

// What the tests need; empty paths = skip.
struct Given {
    std::string dir = content::environment_variable("MOO2_LBX_DIR");
    std::string save = content::environment_variable("OPENMOO2_HOTSEAT_BATTLE_SAVE");
    fs::path folder = test::unique_root("seats", fs::path(OPENMOO2_SOURCE_DIR) / "local" / "tmp");
    std::shared_ptr<const content::GameRules> rules;

    Given() {
        if (dir.empty() || save.empty()) {
            SKIP("MOO2_LBX_DIR or OPENMOO2_HOTSEAT_BATTLE_SAVE is not set");
        }
        auto read = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(read.has_value());
        rules = std::make_shared<const content::GameRules>(std::move(*read));
        fs::create_directories(folder);
    }
    // The game after `edit`, as a file.
    [[nodiscard]] fs::path made(const Edit& edit) const {
        auto game = save::read_save_file(content::from_utf8(save));
        REQUIRE(game.has_value());
        edit(*game);
        const fs::path file = folder / "made.GAM";
        REQUIRE(save::write_original_save_file(file, *game).has_value());
        return file;
    }
    // As after a first order, so that leaving writes the game (nothing_played).
    [[nodiscard]] std::unique_ptr<Table> open(const fs::path& file, save::SidecarMode mode = save::SidecarMode::modern,
                                              Language language = Language::english, const fs::path& data = {}) const {
        auto t = just_loaded(file, mode, language, data);
        if (t) {
            t->session.own_files->loaded_game.reset();
        }
        return t;
    }
    // `data`: another data folder, in which a file may be missing; null when the game does not open with it.
    [[nodiscard]] std::unique_ptr<Table> just_loaded(const fs::path& file,
                                                     save::SidecarMode mode = save::SidecarMode::modern,
                                                     Language language = Language::english,
                                                     const fs::path& data = {}) const {
        auto t = std::make_unique<Table>();
        t->options.data_dir = data.empty() ? dir : content::to_utf8(data);
        t->options.load = content::to_utf8(file);
        t->session.rules = rules;
        t->session.game_mode = mode;
        t->session.program_mode = mode;
        t->session.language = language;
        t->session.language_chosen = true;
        t->session.save_dir = folder / "saves";
        if (mode == save::SidecarMode::modern) {
            t->session.comforts = ComfortFeatures{};
            t->session.comforts.turn_warning = false;
        }
        auto screen = app::open_galaxy_map(t->options, t->session);
        INFO((screen ? std::string{} : screen.error()));
        if (!screen && !data.empty()) {
            return nullptr;
        }
        REQUIRE(screen.has_value());
        t->stack.push(std::move(*screen));
        for (int n = 0; n < kScreenTicks; ++n) {
            t->stack.tick();
        }
        return t;
    }
};

// Computer player 2 becomes a third human.
inline void third_human(save::SaveFile& game) {
    game.players[2].raw[save::kSeatControlOffset] = save::kHumanControl;
}
// The empire has no ships any more.
inline void take_ships(save::SaveFile& game, std::uint8_t empire) {
    constexpr std::size_t kMode = 0x64;
    for (save::Ship& s : game.ships) {
        if (s.owner == empire) {
            s.mode = save::kShipFreeMode;
            s.raw[kMode] = save::kShipFreeMode;
        }
    }
}
// The empire loses everything: its colonies belong to computer player 3, its ships are gone.
inline void take_all(save::SaveFile& game, std::uint8_t empire) {
    for (save::Colony& c : game.colonies) {
        if (c.used() && c.owner == empire) {
            c.owner = 3;
            c.raw[0] = 3;
        }
    }
    take_ships(game, empire);
    take_ships(game, 0);  // no battle: nobody is called for a question
}

}  // namespace seat_test
