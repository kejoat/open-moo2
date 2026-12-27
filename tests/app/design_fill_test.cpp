// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The key that fills the free design slots (#700) in a running game: which slots are free, that a design of the player
// stays byte for byte whatever is pressed, taking it back, hot seat, the setting and Classic. The last case needs real
// saves (MOO2_SAVE_DIR).
#include "openmoo2/app/design_fill.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <format>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "../save/synthetic_save.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/research_state.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/design_editor.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;
using Stop = app::DesignFillReport::Stop;

namespace {

constexpr int kDesigns = 0x326, kRecord = 99, kHumanMark = 0x28, kTheme = 0x205, kTechState = 0x117;

std::shared_ptr<const content::GameRules> load_rules() {
    static const auto rules = [] {
        auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(loaded.has_value());
        return std::make_shared<const content::GameRules>(std::move(*loaded));
    }();
    return rules;
}

// The 99 bytes of a design slot.
std::vector<int> slot_bytes(const app::Session& s, int player, int slot) {
    const auto state = save::to_turn_state(*s.save, "s.gam");
    INFO((state ? std::string{} : state.error().message));
    REQUIRE(state.has_value());
    std::vector<int> out;
    for (int k = 0; k < kRecord; ++k) {
        out.push_back(state->players.u8(player, kDesigns + kRecord * slot + k));
    }
    return out;
}

// Changes the game behind the session's back, as a new game or a turn does.
template <class Change>
void change(app::Session& s, Change&& what) {
    auto state = save::to_turn_state(*s.save, "s.gam");
    INFO((state ? std::string{} : state.error().message));
    REQUIRE(state.has_value());
    what(*state);
    auto next = std::make_shared<save::SaveFile>(*s.save);
    REQUIRE_FALSE(save::apply_turn_state(*next, *state, "s.gam").has_value());
    s.save = std::move(next);
}

// A new game of the Remake with designs of the program in every slot of two humans, Tactical Combat on.
void new_game(app::Session& s) {
    auto parsed = save::parse_save(test::synthetic_galaxy_save_bytes(), "s.gam");
    REQUIRE(parsed.has_value());
    REQUIRE(parsed->player_count >= 2);
    // The made-up save has random bytes: no colony may keep an owner, no switch a wrong value.
    parsed->header.header_u32_0 = save::kFormatVersion;
    for (save::Colony& c : parsed->colonies) {
        c.owner = save::kColonyFreeOwner;
        c.raw[0] = save::kColonyFreeOwner;
    }
    parsed->header.colony_slot_high_water = 10;
    parsed->header.raw[save::kGameModeOffset] = 0;
    parsed->header.raw[save::kDifficultyOffset] = 2;
    parsed->header.raw[save::kTacticalOffOffset] = 0;
    parsed->header.stardate_x10 = 35000;
    parsed->header.raw[save::kStardateHighOffset] = 0;
    parsed->header.raw[save::kStardateHighOffset + 1] = 0;
    s.save = std::make_shared<const save::SaveFile>(std::move(*parsed));
    s.rules = load_rules();
    s.comforts = ComfortFeatures{};
    s.origin = std::string{save::kOriginNewGame};
    change(s, [](sim::TurnState& ts) {
        for (int p = 0; p < 2; ++p) {
            ts.players.w8(p, 0x24, 0);
            ts.players.w8(p, kHumanMark, 100);
            ts.players.w8(p, kTheme, 100);
            ts.players.w8(p, kTheme + 1, 100);
            for (const int tech : {static_cast<int>(load_rules()->design.weapon[3][0]),
                                   static_cast<int>(load_rules()->design.computer[1][0])}) {
                ts.players.w8(p, kTechState + tech, 3);
            }
            for (int k = 0; k < sim::kDesignScreenSlots; ++k) {
                for (int b = 0; b < kRecord; ++b) {
                    ts.players.w8(p, kDesigns + kRecord * k + b, 0);
                }
                ts.players.w8(p, kDesigns + kRecord * k, 'A' + k);
            }
        }
    });
}

// BUILD of the design screen: an unarmed hull, a design that could be mistaken for an empty one.
void build(app::Session& s, int slot, int hull = 1, std::uint16_t player = 0) {
    sim::DesignSpec spec;
    spec.name = "Qown " + std::to_string(slot);
    spec.hull = static_cast<std::uint8_t>(hull);
    spec.picture = static_cast<std::uint8_t>(8 * hull);
    const auto r = app::issue_command(
        s, {.player = player, .order = sim::StoreDesign{.slot = static_cast<std::uint8_t>(slot), .design = spec}});
    INFO(r.message);
    REQUIRE(r.ok());
}

// The game written as a Remake save and loaded into a new session.
app::Session saved_and_loaded(const app::Session& s, const std::string& name) {
    const fs::path file = test::unique_root("design-fill-" + name) / "a.omsave";
    fs::create_directories(file.parent_path());
    const std::string error = app::write_game_save(s, *s.save, file);
    INFO(error);
    REQUIRE(error.empty());
    auto back = save::load_save_with_sidecar(file);
    REQUIRE(back.has_value());
    REQUIRE(back->sidecar.has_value());
    REQUIRE(back->remake.has_value());
    app::Session out;
    out.save = std::make_shared<const save::SaveFile>(std::move(back->save));
    out.rules = load_rules();
    out.comforts = ComfortFeatures{};
    out.journal = back->sidecar->journal;
    out.origin = back->remake->origin;
    return out;
}

// Adds so many orders of a long game.
void play_on(app::Session& s, int orders) {
    for (int k = 0; k < orders; ++k) {
        s.journal.push_back(std::format("{} move 0 12 -1 {}", 35001 + k, k % 500));
    }
}

int design_lines(const app::Session& s) {
    return static_cast<int>(std::ranges::count_if(
        s.journal, [](const std::string& line) { return line.find(" design") != std::string::npos; }));
}

std::vector<std::vector<int>> all_slots(const app::Session& s) {
    std::vector<std::vector<int>> out;
    for (int k = 0; k < sim::kDesignScreenSlots; ++k) {
        out.push_back(slot_bytes(s, 0, k));
    }
    return out;
}

std::vector<std::uint8_t> bytes_of(const app::Session& s) {
    auto b = save::serialize_save(*s.save, "s.gam");
    REQUIRE(b.has_value());
    return {b->begin(), b->end()};
}

}  // namespace

TEST_CASE("fill designs: a slot the player stored a design in is never touched, however many are free",
          "[app][design_fill]") {
    // Every mix of own and free slots, from none to all five.
    for (unsigned mix = 0; mix < 32; ++mix) {
        INFO("own slots, one bit each: " << mix);
        app::Session s;
        new_game(s);
        for (int k = 0; k < sim::kDesignScreenSlots; ++k) {
            if ((mix >> k & 1U) != 0) {
                build(s, k, k % 4);
            }
        }
        std::vector<std::vector<int>> before;
        for (int k = 0; k < 6; ++k) {
            before.push_back(slot_bytes(s, 0, k));
        }
        const std::vector<int> other = slot_bytes(s, 1, 2);
        const auto r = app::fill_free_designs(s);
        CHECK(r.stop == Stop::none);
        CHECK(r.filled == r.free);
        for (int k = 0; k < sim::kDesignScreenSlots; ++k) {
            const bool own = (mix >> k & 1U) != 0;
            INFO("slot " << k);
            CHECK(app::free_design_slots(s)[static_cast<std::size_t>(k)] == !own);
            CHECK((slot_bytes(s, 0, k) == before[static_cast<std::size_t>(k)]) == own);
        }
        CHECK(slot_bytes(s, 0, 5) == before[5]);  // the working slot of the refits
        CHECK(slot_bytes(s, 1, 2) == other);
        // Pressed again nothing happens at all.
        const auto save = s.save;
        CHECK(app::fill_free_designs(s).filled == 0);
        CHECK(s.save == save);
    }
}

TEST_CASE("fill designs: what the key made is renewed with new technology, until the player stores it",
          "[app][design_fill]") {
    app::Session s;
    new_game(s);
    REQUIRE(app::fill_free_designs(s).filled == 5);
    build(s, 2);
    const auto own = slot_bytes(s, 0, 2);
    change(s, [](sim::TurnState& ts) { ts.players.w8(0, kTechState + load_rules()->design.computer[2][0], 3); });
    const auto r = app::fill_free_designs(s);
    CHECK(r.free == 4);
    CHECK(r.filled == 4);
    CHECK(slot_bytes(s, 0, 2) == own);
}

TEST_CASE("fill designs: one key press is one step to take back, and draws no number", "[app][design_fill][undo]") {
    app::Session s;
    new_game(s);
    build(s, 1);
    s.undo.reset();
    s.undo.observe(s);
    const auto before = bytes_of(s);
    const auto journal = s.journal;
    const std::uint32_t seed = s.save->header.rng_seed;
    REQUIRE(app::fill_free_designs(s).filled == 4);
    s.undo.observe(s);
    CHECK(s.save->header.rng_seed == seed);
    CHECK(s.journal.size() == journal.size() + 4);
    CHECK(s.undo.size() == 1);
    CHECK(s.undo.take_back(s) == app::UndoWhat::design);
    CHECK(bytes_of(s) == before);
    CHECK(s.journal == journal);
}

TEST_CASE("fill designs: several players at one computer, only the one whose turn it is", "[app][design_fill]") {
    app::Session s;
    new_game(s);
    build(s, 0, 1, 0);
    build(s, 4, 1, 1);
    const auto first = slot_bytes(s, 0, 3);
    s.viewer = 1;
    CHECK(app::free_design_slots(s) == sim::DesignSlots{true, true, true, true, false});
    REQUIRE(app::fill_free_designs(s).filled == 4);
    CHECK(slot_bytes(s, 0, 3) == first);
    s.viewer = 0;
    CHECK(app::free_design_slots(s) == sim::DesignSlots{false, true, true, true, true});
}

TEST_CASE("fill designs: in a game from an original save every design counts as the player's", "[app][design_fill]") {
    app::Session s;
    new_game(s);
    s.origin = std::string{save::kOriginOriginal131};
    const auto before = bytes_of(s);
    CHECK(app::fill_free_designs(s).free == 0);
    CHECK(bytes_of(s) == before);
    // An empty slot is free there too, and so it stays once it is filled.
    change(s, [](sim::TurnState& ts) { ts.players.w8(0, kDesigns + 3 * kRecord, 0); });
    REQUIRE(app::fill_free_designs(s).filled == 1);
    CHECK(app::free_design_slots(s) == sim::DesignSlots{false, false, false, true, false});
}

TEST_CASE("fill designs: a save that lost the oldest orders keeps the player's designs (#670)", "[app][design_fill]") {
    app::Session s;
    new_game(s);
    build(s, 1);  // the first order of the game
    play_on(s, 60000);
    app::Session later = saved_and_loaded(s, "long");
    REQUIRE(later.journal.size() < s.journal.size());
    REQUIRE(design_lines(later) == 0);  // nothing tells any more who made the design
    const auto before = all_slots(later);
    CHECK(app::fill_free_designs(later).free == 0);
    CHECK(all_slots(later) == before);
    // Before the save, too: the answer must not change by saving.
    CHECK(app::free_design_slots(s) == app::free_design_slots(later));

    // An empty slot is free all the same, and what the key puts there stays the program's as long as the order is
    // known.
    change(later, [](sim::TurnState& ts) { ts.players.w8(0, kDesigns + 3 * kRecord, 0); });
    REQUIRE(app::fill_free_designs(later).filled == 1);
    play_on(later, 100);
    app::Session again = saved_and_loaded(later, "long-again");
    CHECK(app::free_design_slots(again) == sim::DesignSlots{false, false, false, true, false});
    play_on(again, 60000);
    CHECK(app::free_design_slots(saved_and_loaded(again, "long-end")) == sim::DesignSlots{});
}

TEST_CASE("fill designs: a save already shortened by an older version is known by its size", "[app][design_fill]") {
    // The emptiest journal the shortening can leave: the order that found no room was the longest there is.
    app::Session s;
    new_game(s);
    build(s, 1);
    s.journal.clear();
    std::size_t bytes = 0;
    for (int k = 0; bytes < save::kRemakeMaxTextSection - save::kRemakeMaxLine - 64; ++k) {
        s.journal.push_back(std::format("{} move 0 12 -1 {}", 35001 + k, k % 500));
        bytes += s.journal.back().size() + 1;
    }
    REQUIRE(bytes < save::kRemakeMaxTextSection - save::kRemakeMaxLine);
    app::Session old = saved_and_loaded(s, "shortened");
    REQUIRE(old.journal.size() == s.journal.size());
    const auto before = all_slots(old);
    CHECK(app::fill_free_designs(old).free == 0);
    CHECK(all_slots(old) == before);
    // It stays so, however the game goes on.
    play_on(old, 500);
    CHECK(app::free_design_slots(saved_and_loaded(old, "shortened-later")) == sim::DesignSlots{});
}

TEST_CASE("fill designs: the save of an ordinary game of an older version tells whose the designs are",
          "[app][design_fill]") {
    // The journal has been in the format from its first version on, before designs could be stored.
    app::Session s;
    new_game(s);
    build(s, 1);
    play_on(s, 20000);  // more than a long game has
    app::Session old = saved_and_loaded(s, "ordinary");
    REQUIRE(old.journal == s.journal);
    CHECK(app::free_design_slots(old) == sim::DesignSlots{true, false, true, true, true});
    // A game without any order has no journal in its file.
    app::Session fresh;
    new_game(fresh);
    CHECK(app::free_design_slots(saved_and_loaded(fresh, "fresh")) == sim::DesignSlots{true, true, true, true, true});
}

TEST_CASE("fill designs: nothing happens without the setting, in Classic or when the game designs the ships",
          "[app][design_fill]") {
    const auto untouched = [](app::Session& s, Stop why) {
        const auto before = bytes_of(s);
        const auto journal = s.journal;
        CHECK(app::fill_free_designs(s).stop == why);
        CHECK(bytes_of(s) == before);
        CHECK(s.journal == journal);
    };
    app::Session s;
    new_game(s);
    s.comforts.design_fill = false;
    untouched(s, Stop::off);
    s.comforts = effective_comfort_settings(ComfortSettings{}, true).comforts;  // Classic
    untouched(s, Stop::off);
    s.comforts = ComfortFeatures{};
    s.game_mode = save::SidecarMode::classic;
    untouched(s, Stop::off);
    s.game_mode = save::SidecarMode::modern;
    auto off = std::make_shared<save::SaveFile>(*s.save);
    off->header.raw[save::kTacticalOffOffset] = 1;
    s.save = std::move(off);
    untouched(s, Stop::game_designs);
}

TEST_CASE("fill designs: real games of every age get legal ships (needs MOO2_SAVE_DIR)", "[app][design_fill][data]") {
    const std::string dir = content::environment_variable("MOO2_SAVE_DIR");
    if (dir.empty()) {
        SKIP("MOO2_SAVE_DIR is not set");
    }
    int empires = 0;
    int ships = 0;
    for (const auto& entry : fs::directory_iterator(content::from_utf8(dir))) {
        auto parsed = save::read_save_file(entry.path());
        if (!parsed) {
            continue;
        }
        const auto state = save::to_turn_state(*parsed, "s.gam");
        REQUIRE(state.has_value());
        sim::DesignState d;
        d.players = state->players;
        d.ships = state->ships;
        d.num_players = state->num_players;
        d.tactical_off = 0;
        for (int p = 0; p < state->num_players; ++p) {
            if (state->players.u8(p, 0x24) != 0) {
                continue;
            }
            INFO(entry.path().filename().string() << ", empire " << p);
            const auto& rules = *load_rules();
            // Into blank slots, so that every slot must get a ship.
            for (int k = 0; k < sim::kDesignScreenSlots * kRecord; ++k) {
                d.players.w8(p, kDesigns + k, 0);
            }
            const auto fills = sim::plan_design_fill(rules.design, rules.combat, d, p, {true, true, true, true, true});
            CHECK(fills.size() == 5);
            for (const sim::DesignFill& f : fills) {
                const auto why = sim::check_design(rules.design, d, p, f.slot, f.design);
                INFO(sim::design_to_text(f.design) << ": " << why.value_or("legal"));
                CHECK_FALSE(why.has_value());
                ++ships;
            }
            ++empires;
        }
    }
    WARN("empires " << empires << ", ships " << ships);
    CHECK(empires > 0);
}

TEST_CASE("fill designs: a ship may cost what the best colony builds in twenty turns (#1053)", "[app][design_fill]") {
    sim::ColoniesListView view;
    CHECK(app::best_production(view) == 0);
    view.rows.resize(3);
    view.rows[0].industry = 12;
    view.rows[1].industry = 31;
    view.rows[2].industry = -4;
    CHECK(app::best_production(view) == 31);
    view.rows[1].view.production[1].spent = 5;  // the industry upkeep is taken off first (#1706)
    CHECK(app::best_production(view) == 26);
    CHECK(app::kFillTurns == 20);
}

TEST_CASE("fill designs: the player is told what was added and why space is left (#1053)", "[app][design_fill]") {
    const auto words = [](int weapons, int systems, bool money, bool room) {
        return app::ship_fill_words({.weapons = weapons, .systems = systems, .money = money}, 620, 600, room);
    };
    CHECK(words(1, 2, false, false).english == "Ship filled: 1 weapon, 2 systems");
    CHECK(words(3, 1, false, false).german == "Schiff gefüllt: 3 Waffen, 1 System");
    CHECK(words(3, 1, true, false).english == "Ship filled: 3 weapons, 1 system");  // full all the same
    CHECK(words(3, 1, true, true).english.find("20 turns (620)") != std::string::npos);
    CHECK(words(3, 1, true, true).german.find("20 Spielzügen baut (620)") != std::string::npos);
    // A dear hull may cost more than that: the number is still what the colony builds.
    const auto dear = app::ship_fill_words({.weapons = 2, .systems = 0, .money = true}, 160, 969, true);
    CHECK(dear.english.find("builds only 160 in 20 turns") != std::string::npos);
    CHECK(dear.german.find("in 20 Spielzügen nur 160") != std::string::npos);
    CHECK(words(0, 0, false, false).english == "Nothing more fits into this ship");
    CHECK(words(0, 0, true, true).german.starts_with("Nichts dazu"));
    const auto rows = [](bool room) { return app::ship_fill_words({.rows_full = true}, 620, 600, room); };
    CHECK(rows(true).english == "All weapon rows are taken: use the plus buttons");
    CHECK(rows(true).german.starts_with("Alle Waffenzeilen"));
    CHECK(rows(false).english == "Nothing more fits into this ship");  // the plus buttons are dull, too
}

TEST_CASE("fill designs: in a new game of every race every filled ship can fire at ships (#1607, needs MOO2_LBX_DIR)",
          "[app][design_fill][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    std::vector<std::string> unarmed;
    int ships = 0;
    for (const std::uint8_t level : {std::uint8_t{1}, std::uint8_t{2}}) {  // average and advanced
        for (std::uint8_t race = 0; race < 13; ++race) {
            INFO("technology level " << int{level} << ", race " << int{race});
            app::Options options;
            options.headless = true;
            options.data_dir = dir;
            options.seed = 1607U + race;
            app::Session s;
            s.program_mode = s.game_mode = save::SidecarMode::modern;
            s.rules = load_rules();
            s.comforts = ComfortFeatures{};
            s.language_chosen = true;
            REQUIRE(app::open_main_menu(options, s).has_value());
            sim::NewGameSettings settings;
            settings.players = 2;
            settings.galaxy_size = 0;
            settings.tech_level = level;
            settings.tactical_combat = true;  // without it the game keeps its own designs and nothing is filled
            const app::NewGameChoices human{.race = race, .ruler_name = "Ada", .banner = 2};
            REQUIRE(app::start_new_game(options, s, settings, std::span{&human, 1}).has_value());
            change(s, [](sim::TurnState& ts) {  // all five slots free, also those the game began with
                for (int b = 0; b < sim::kDesignScreenSlots * kRecord; ++b) {
                    ts.players.w8(0, kDesigns + b, 0);
                }
            });
            const auto r = app::fill_free_designs(s);
            REQUIRE(r.stop == Stop::none);
            REQUIRE(r.filled == sim::kDesignScreenSlots);
            const auto state = save::to_turn_state(*s.save, "s.gam");
            REQUIRE(state.has_value());
            for (int k = 0; k < sim::kDesignScreenSlots; ++k) {
                sim::DesignState designs;
                designs.players = state->players;
                designs.num_players = state->num_players;
                designs.stardate = static_cast<int>(state->stardate);
                const auto rules = app::play_rules(s);
                sim::DesignEditor ship(rules->design, rules->combat, designs, 0, k);
                bool armed = false;
                for (int j = 0; j < sim::kDesignPartSlots; ++j) {
                    const int w = ship.weapon_at(j);
                    const auto& row = rules->design.weapon[static_cast<std::size_t>(w)];
                    armed = armed || (w != 0 && row[1] != 3 && (row[1] <= 2 || row[1] == 4 || row[5] > 0));
                }
                ++ships;
                if (!armed) {
                    unarmed.push_back(std::format("level {} race {} slot {}", int{level}, int{race}, k));
                }
            }
        }
    }
    INFO(ships << " ships, " << unarmed.size() << " without a weapon against ships, the first: "
               << (unarmed.empty() ? std::string{} : unarmed.front()));
    CHECK(unarmed.empty());
}
