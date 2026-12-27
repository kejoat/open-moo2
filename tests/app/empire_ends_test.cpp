// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Several empires leave the game in one turn (#1437): whole turns of made-up games, played with app::end_turn. The
// Remake's news and message log name every one of them, Classic the one its event slot keeps, as the original does. And
// a hero whom an empire finds in the turn in which it falls (#1438).
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "../formats/lbx_builder.hpp"
#include "../formats/text_builder.hpp"
#include "../new_game_input.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/open_windows.hpp"
#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/sidecar.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/diplomacy.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;
namespace dip = openmoo2::sim::dip;

namespace {

constexpr std::array<const char*, 6> kNames{"Ambers", "Blues", "Creams", "Dovers", "Emeralds", "Fawns"};
constexpr std::uint8_t kWar = 4;

// The program's own rule tables, read once.
const std::shared_ptr<const content::GameRules>& tables() {
    static const auto kRules = std::make_shared<const content::GameRules>(test::rules());
    return kRules;
}

// Made-up data whose stories are "beaten N: RACE" (entries 124 to 127) and "handed N: RACE to RACE" (144 to 147).
fs::path data_with_stories(const std::string& name) {
    const fs::path dir = test::make_galaxy_data(name);
    std::vector<formats::Bytes> entries;
    for (int k = 0; k < 160; ++k) {
        const std::string text = k >= 124 && k < 128   ? "beaten " + std::to_string(k - 124) + ": \x85."
                                 : k >= 144 && k < 148 ? "handed " + std::to_string(k - 144) + ": \x85 to \x8A."
                                                       : "story " + std::to_string(k);
        entries.push_back(test::make_table(1, 200, text));
    }
    for (const char* file : {"EVENTMSE.LBX", "EVENTMSG.LBX"}) {
        test::write_galaxy_file(dir / file, test::make_lbx(entries));
    }
    return dir;
}

// A game of six empires, the first `humans` of them people.
save::SaveFile game(std::size_t humans) {
    constexpr std::array<sim::HumanSetup, 2> kSeats{{{5, 0}, {2, 3}}};
    sim::NewGameSettings settings;
    settings.players = static_cast<std::uint8_t>(kNames.size());
    settings.galaxy_size = 0;
    auto built = save::build_new_game_save(
        test::make_input(settings, 0x1437, test::plain_picks(), std::span{kSeats}.first(humans)), "ends");
    REQUIRE(built.has_value());
    for (std::size_t e = 0; e < kNames.size(); ++e) {
        built->players[e].race = kNames[e];
    }
    return std::move(*built);
}

// The last colonies of an empire go to another one: at the end of the turn it is out of the game. It has no ships left
// that could found a new colony before.
void lose_all(save::SaveFile& g, std::uint8_t empire, std::uint8_t to = 1) {
    constexpr std::size_t kShipKind = 0x11, kShipMode = 0x64;
    constexpr std::uint8_t kFreeSlot = 5;
    for (save::Colony& c : g.colonies) {
        if (c.owner == empire) {
            c.owner = to;
            c.raw[0] = to;
        }
    }
    for (save::Ship& s : g.ships) {
        if (s.used() && s.owner == empire && s.raw[kShipKind] != 0) {
            s.mode = kFreeSlot;
            s.raw[kShipMode] = kFreeSlot;
        }
    }
}

void put16(save::Player& p, int at, int value) {
    p.raw[static_cast<std::size_t>(at)] = static_cast<std::uint8_t>(value);
    p.raw[static_cast<std::size_t>(at) + 1] = static_cast<std::uint8_t>(value >> 8);
}

// Two computer empires tired of their long war against each other, with a third one both live in peace with: each gives
// itself up to it when the computer players talk.
void tire_of_war(save::SaveFile& g, std::size_t a, std::size_t b, std::size_t friendly) {
    constexpr std::uint16_t kLate = 35300;
    constexpr std::size_t kStardate = 0x29;
    g.header.stardate_x10 = kLate;
    g.header.raw[kStardate] = kLate & 0xFF;
    g.header.raw[kStardate + 1] = kLate >> 8;
    for (const auto& [one, other] : {std::pair{a, b}, std::pair{b, a}}) {
        auto& raw = g.players[one].raw;
        for (const std::size_t who : {other, friendly}) {
            raw[static_cast<std::size_t>(dip::kContact) + who] = 1;
            g.players[who].raw[static_cast<std::size_t>(dip::kContact) + one] = 1;
        }
        raw[static_cast<std::size_t>(dip::kTreaty) + other] = kWar;
        raw[static_cast<std::size_t>(dip::kV717) + other] = 250;                // turns of war
        put16(g.players[one], dip::kV6FF + 2 * static_cast<int>(other), 4000);  // what the war has cost
    }
}

// A program that plays such a game.
struct Program {
    Program(const fs::path& data, save::SaveFile start, bool classic, const std::vector<std::string>& fixes = {}) {
        s.rules = tables();
        s.files = std::make_unique<content::DataFiles>(data);
        REQUIRE(s.files->error().empty());
        app::open_assets(s);
        s.game_mode = classic ? save::SidecarMode::classic : save::SidecarMode::modern;
        s.program_mode = s.game_mode;
        s.sidecar = save::Sidecar{};
        s.sidecar->mode = s.game_mode;
        s.sidecar->options = fixes;
        s.comforts = classic ? ComfortFeatures::none() : ComfortFeatures{};
        s.save = std::make_shared<const save::SaveFile>(std::move(start));
        s.save_name = "ends";
        s.in_game = true;
        s.first_of_april = false;
    }
    void end_turn() {
        const std::string error = app::end_turn(s, sim::TurnHooks{});
        INFO(error);
        REQUIRE(error.empty());
    }
    void sit(std::uint16_t empire) {
        const auto map = app::take_seat(s, empire, "ends");
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map.has_value());
    }
    // The stories of one kind that wait to be shown.
    [[nodiscard]] std::vector<std::string> stories(const std::string& word) const {
        std::vector<std::string> out;
        for (const ui::NewsStory& story : s.pending_news) {
            if (story.text.starts_with(word)) {
                out.push_back(story.text);
            }
        }
        return out;
    }
    // How many lines of the message log say "RACE." at the end or "RACE to".
    [[nodiscard]] int logged(const std::string& words) const {
        return static_cast<int>(std::ranges::count_if(
            s.log.events(), [&words](const TurnEvent& e) { return e.text.find(words) != std::string::npos; }));
    }
    app::Session s{};
};

bool names(const std::vector<std::string>& stories, const std::string& words) {
    return std::ranges::any_of(stories, [&words](const std::string& s) { return s.find(words) != std::string::npos; });
}

}  // namespace

TEST_CASE("empires that fall in one turn: the Remake names all, Classic one (#1437)", "[app][reports][log]") {
    const fs::path data = data_with_stories("openmoo2-empire-ends");
    for (const bool classic : {false, true}) {
        for (const bool shown : {true, false}) {
            CAPTURE(classic, shown);
            save::SaveFile start = game(1);
            for (const std::uint8_t e : {std::uint8_t{2}, std::uint8_t{3}, std::uint8_t{4}}) {
                lose_all(start, e);
            }
            Program p(data, std::move(start), classic);
            p.s.options.event_news = shown;
            p.end_turn();
            for (const std::size_t e : {2U, 3U, 4U}) {
                REQUIRE(p.s.save->players[e].raw[static_cast<std::size_t>(dip::kElim)] != 0);
            }
            const auto told = p.stories("beaten");
            REQUIRE(told.size() == (classic ? 1 : 3));
            CHECK(names(told, "Creams."));  // the last one the turn throws out, whom the event slot keeps
            CHECK(names(told, "Dovers.") == !classic);
            CHECK(names(told, "Emeralds.") == !classic);
            if (!classic) {
                CHECK(told[0].substr(0, 8) != told[1].substr(0, 8));  // each in other words
                CHECK(p.logged("Creams.") == 1);
                CHECK(p.logged("Dovers.") == 1);
                CHECK(p.logged("Emeralds.") == 1);
            }
            // The next turn has nothing more to tell of them.
            p.end_turn();
            CHECK(p.stories("beaten").empty());
        }
    }
}

TEST_CASE("empires that fall in one turn: naming them all changes nothing in the game (#1437)", "[app][reports]") {
    const fs::path data = data_with_stories("openmoo2-empire-ends-same");
    // Without the news of the others the generator stands where it stood: the draws of the one slot are the only ones.
    const auto seed_after = [&data](bool all) {
        save::SaveFile start = game(1);
        lose_all(start, 2);
        lose_all(start, 3);
        Program p(data, std::move(start), false);
        if (!all) {
            p.s.program_mode = save::SidecarMode::classic;  // the same game in the other program: only one story
        }
        p.end_turn();
        CHECK(p.stories("beaten").size() == (all ? 2 : 1));
        return p.s.save->header.rng_seed;
    };
    CHECK(seed_after(true) == seed_after(false));
}

TEST_CASE("empires that give themselves up in one turn: the Remake names all, Classic one (#1437)",
          "[app][reports][log]") {
    const fs::path data = data_with_stories("openmoo2-empire-surrender");
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        save::SaveFile start = game(1);
        tire_of_war(start, 3, 4, 5);
        Program p(data, std::move(start), classic);
        // They say so at the end of one turn; in the next one they are handed over and the news tell it.
        for (int turn = 0; turn < 2 && p.stories("handed").empty(); ++turn) {
            p.end_turn();
        }
        REQUIRE(p.s.save->players[3].raw[static_cast<std::size_t>(dip::kElim)] != 0);
        REQUIRE(p.s.save->players[4].raw[static_cast<std::size_t>(dip::kElim)] != 0);
        const auto told = p.stories("handed");
        REQUIRE(told.size() == (classic ? 1 : 2));
        CHECK(names(told, "Emeralds to"));
        CHECK(names(told, "Dovers to") == !classic);
        CHECK(p.stories("beaten").empty());
        if (!classic) {
            CHECK(names(told, "Dovers to Fawns."));
            CHECK(names(told, "Emeralds to Fawns."));
            CHECK(p.logged("Dovers to Fawns.") == 1);
            CHECK(p.logged("Emeralds to Fawns.") == 1);
        }
    }
}

TEST_CASE("empires that fall in one turn: everybody at one computer hears of all, also after loading (#1437)",
          "[app][reports][log][hotseat]") {
    const fs::path data = data_with_stories("openmoo2-empire-ends-seats");
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        save::SaveFile start = game(2);
        lose_all(start, 2);
        lose_all(start, 3);
        Program p(data, std::move(start), classic);
        REQUIRE(app::hotseat_game(p.s));
        p.end_turn();
        CHECK(p.s.pending_news.empty());  // nobody sits there
        const std::size_t all = classic ? 1 : 2;
        p.sit(0);
        CHECK(p.stories("beaten").size() == all);
        // The game is saved before the other one sat down, and goes on in a new program.
        const std::vector<std::string> lines = app::waiting_window_lines(p.s);
        Program again(data, save::SaveFile(*p.s.save), classic);
        again.s.loaded_windows = app::parse_waiting_windows(lines);
        again.sit(1);
        const auto told = again.stories("beaten");
        CHECK(told.size() == all);
        CHECK(names(told, "Dovers.") == !classic);
        CHECK(again.logged("Dovers.") == (classic ? 0 : 1));
        // Who has heard them does not hear them once more.
        again.s.pending_news.clear();
        again.sit(0);
        again.s.pending_news.clear();
        again.sit(1);
        CHECK(again.stories("beaten").empty());
    }
}

TEST_CASE("a hero found by an empire that is beaten in the same turn is not lost (#1438)", "[app][leaders][fixes]") {
    const fs::path data = data_with_stories("openmoo2-empire-ends-hero");
    constexpr int kHero = 30, kPlace = 0x35, kStatus = 0x39, kEmployer = 0x3A, kWaits = 5, kFree = 0xFF, kNobody = 0xFF;
    constexpr int kSpecial = 0x28, kHeroThere = 8, kShipOwner = 0x63, kShipMode = 0x64, kShipStar = 0x65;
    // The finder: a computer empire, or one of two people at one computer.
    for (const bool person : {false, true}) {
        for (const bool fixed : {false, true}) {
            CAPTURE(person, fixed);
            const int finder = person ? 1 : 2;
            save::SaveFile start = game(person ? 2 : 1);
            lose_all(start, static_cast<std::uint8_t>(finder), 3);
            auto state = save::to_turn_state(start, "ends");
            REQUIRE(state.has_value());
            int star = -1;
            for (int i = 0; i < state->num_ships && star < 0; ++i) {
                if (state->ships.u8(i, kShipOwner) == finder && state->ships.u8(i, kShipMode) == 0) {
                    star = state->ships.u16(i, kShipStar);
                }
            }
            REQUIRE(star >= 0);
            state->stars.w8(star, kSpecial, kHeroThere);
            state->leaders.w8(kHero, kStatus, kWaits);
            state->leaders.w16(kHero, kPlace, star);
            state->leaders.w8(kHero, kEmployer, kNobody);
            REQUIRE_FALSE(save::apply_turn_state(start, *state, "ends").has_value());
            const std::vector<std::string> fixes =
                fixed ? std::vector<std::string>{"fix.leaders.no_offers_to_fallen"} : std::vector<std::string>{};
            Program p(data, std::move(start), false, fixes);
            const auto hero = [&p] {
                const auto now = save::to_turn_state(*p.s.save, "ends");
                REQUIRE(now.has_value());
                return std::pair{int{now->leaders.u8(kHero, kStatus)}, int{now->leaders.u8(kHero, kEmployer)}};
            };
            p.end_turn();
            REQUIRE(p.s.save->players[static_cast<std::size_t>(finder)].raw[static_cast<std::size_t>(dip::kElim)] != 0);
            REQUIRE(hero() == std::pair{kWaits, kNobody});
            p.end_turn();
            if (fixed) {
                CHECK(hero().first != kWaits);
                CHECK(hero().second != finder);
                continue;
            }
            // As in the original: with the beaten computer empire, or waiting where nobody finds him any more.
            CHECK(hero() == (person ? std::pair{kWaits, kNobody} : std::pair{0, finder}));
            // The switch in a running game frees him, also from an old save, though the mark at his star is gone.
            const auto before = save::to_turn_state(*p.s.save, "ends");
            REQUIRE(before.has_value());
            REQUIRE(before->stars.u8(star, kSpecial) == 0);
            Program later(data, save::SaveFile(*p.s.save), false, {"fix.leaders.no_offers_to_fallen"});
            later.end_turn();
            const auto now = save::to_turn_state(*later.s.save, "ends");
            REQUIRE(now.has_value());
            CHECK(now->leaders.u8(kHero, kEmployer) != finder);
            CHECK((now->leaders.u8(kHero, kStatus) == kFree || now->leaders.u8(kHero, kStatus) == 4));
        }
    }
}

TEST_CASE("leaders who only offered themselves do not die with a falling empire (#1447)", "[app][leaders][fixes]") {
    const fs::path data = data_with_stories("openmoo2-empire-ends-offers");
    constexpr int kOnList = 30, kAsked = 31, kInService = 32, kFalls = 2;
    constexpr int kStatus = 0x39, kEmployer = 0x3A, kPending = 0x5A1, kIdle = 0, kOffered = 4, kDead = 0xFE;
    for (const bool fixed : {false, true}) {
        CAPTURE(fixed);
        save::SaveFile start = game(1);
        lose_all(start, kFalls);
        auto state = save::to_turn_state(start, "ends");
        REQUIRE(state.has_value());
        for (const auto& [leader, status] :
             {std::pair{kOnList, kOffered}, std::pair{kAsked, 0xFF}, std::pair{kInService, kIdle}}) {
            state->leaders.w8(leader, kStatus, status);
            state->leaders.w8(leader, kEmployer, kFalls);
        }
        // The answer to the one just asked comes at the start of the turn; without money he stays on the list.
        state->players.w8(kFalls, kPending, kAsked);
        state->players.w32(kFalls, dip::kTreasury, 0);
        REQUIRE_FALSE(save::apply_turn_state(start, *state, "ends").has_value());
        Program p(data, std::move(start), false,
                  fixed ? std::vector<std::string>{"fix.leaders.no_offers_to_fallen"} : std::vector<std::string>{});
        p.end_turn();
        REQUIRE(p.s.save->players[kFalls].raw[static_cast<std::size_t>(dip::kElim)] != 0);
        const auto now = save::to_turn_state(*p.s.save, "ends");
        REQUIRE(now.has_value());
        CHECK(now->leaders.u8(kInService, kStatus) == kDead);
        for (const int leader : {kOnList, kAsked}) {
            CAPTURE(leader);
            CHECK((now->leaders.u8(leader, kStatus) == kDead) == !fixed);
            CHECK(now->leaders.u8(leader, kEmployer) != kFalls);
        }
    }
}

TEST_CASE("waiting windows: the empires that left the game keep their lines (#1437)", "[app][save]") {
    const std::vector<app::WaitingWindows> windows{
        {.empire = 1, .ended = {{.empire = 3}, {.empire = 12, .master = 5}}}};
    const auto lines = app::format_waiting_windows(windows);
    CHECK(lines == std::vector<std::string>{"empire 1", "ended 3 -", "ended 12 5"});
    const auto back = app::parse_waiting_windows(lines);
    REQUIRE(back.size() == 1);
    CHECK(back[0].ended == windows[0].ended);
    // Lines that are none are left out.
    CHECK(
        app::parse_waiting_windows(std::vector<std::string>{"empire 1", "ended 13 -", "ended 2", "ended x 1"}).empty());
}
