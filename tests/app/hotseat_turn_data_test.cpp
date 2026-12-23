// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated proof that a game of several humans at one computer goes on like the original's (#291,
// docs/re/hotseat.md "Verification"). Owner's PC only. Runs when MOO2_LBX_DIR names the data folder and
// OPENMOO2_HOTSEAT_TURN_CASES a local text file with one stretch of play per line:
//
//   <name> <start.GAM> <after.GAM> <step>[; <step>]...        (paths absolute or relative to the case file)
//
// `free:0xFROM[-0xTO]` before the steps leaves more bytes of the file out (the reason stands in the case file).
// Steps: `seat N` the human N sits down, `done` he ends his turn (the last one's `done` runs the turn), `skip N` the
// generator makes N steps (what the scene of a talk draws, docs/re/hotseat.md "Talks of two humans"), anything else is
// a command (sim::parse_command). Both saves were written by the original on the map of a human: every record, the
// seed, the date and every byte behind the ship table must be equal, but for the places listed in `kFree`.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/rng.hpp"
#include "openmoo2/ui/screen.hpp"

using namespace openmoo2;

namespace {

// A range of the save that may differ, and why.
struct Range {
    std::size_t from = 0, to = 0;
    const char* why = "";
};
// File offsets that are no state of the game.
constexpr Range kFree[] = {{0x04, 0x29, "name of the save"},
                           {0x2E, 0x257, "options of the player's program"},
                           {0x31B4C, 0x31BE2, "places of the map's boxes"},
                           {0x31BEF, 0x31C03, "nebulae, rewritten by a load"},
                           {0x32892, 0x32C80, "the map's view, then unused bytes"}};

// The original writes -2 instead of -1 into the first slot of an empty queue when the colony screen closes; both mean
// "nothing to build" (docs/re/build-queue.md).
bool same_empty_queue(std::size_t at, std::uint8_t ours, std::uint8_t theirs) {
    constexpr std::size_t kColonies = 0x25D, kColony = 0x169, kQueue = 0x115;
    return at >= kColonies && at < kColonies + 250 * kColony && (at - kColonies) % kColony == kQueue && ours == 0xFF &&
           theirs == 0xFE;
}

// True when the byte may differ.
bool is_free(std::size_t at, const std::vector<Range>& more) {
    const auto inside = [at](const Range& r) { return at >= r.from && at < r.to; };
    return std::ranges::any_of(kFree, inside) || std::ranges::any_of(more, inside);
}

// "ship 12+0x64" for a file offset.
std::string place(std::size_t at) {
    struct Table {
        const char* name;
        std::size_t from, size, count;
    };
    static constexpr Table kTables[] = {{"colony", 0x25D, 0x169, 250},  {"planet", 0x162E9, 0x11, 360},
                                        {"star", 0x17AD3, 0x71, 72},    {"leader", 0x19A9B, 0x3B, 67},
                                        {"player", 0x1AA0E, 0xEA9, 8},  {"ship", 0x21F58, 0x81, 500},
                                        {"message", 0x3211E, 0x12, 100}};
    for (const Table& t : kTables) {
        if (at >= t.from && at < t.from + t.size * t.count) {
            return std::format("{} {}+0x{:X}", t.name, (at - t.from) / t.size, (at - t.from) % t.size);
        }
    }
    return std::format("0x{:X}", at);
}

// Lists the first differing bytes outside the ranges that may differ.
std::string differences(const std::vector<std::uint8_t>& ours, const std::vector<std::uint8_t>& theirs,
                        const std::vector<Range>& left_out) {
    std::string out;
    int found = 0;
    for (std::size_t i = 0; i < ours.size() && i < theirs.size(); ++i) {
        if (ours[i] != theirs[i] && !is_free(i, left_out) && !same_empty_queue(i, ours[i], theirs[i]) &&
            ++found <= 40) {
            out += std::format("\n  {} {:02X}/{:02X}", place(i), ours[i], theirs[i]);
        }
    }
    return found == 0 ? out : std::format("{} bytes (ours/original):{}", found, out);
}

}  // namespace

TEST_CASE("hotseat: the turns of several humans equal the original's", "[app][hotseat][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_HOTSEAT_TURN_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_HOTSEAT_TURN_CASES is not set");
    }
    const std::filesystem::path cases_path = content::from_utf8(cases_file);
    std::ifstream cases(cases_path);
    REQUIRE(cases);
    auto rules = content::load_game_rules(std::filesystem::path{OPENMOO2_SOURCE_DIR} / "data" / "rules");
    REQUIRE(rules);
    const auto shared_rules = std::make_shared<const content::GameRules>(std::move(*rules));
    int checked = 0;
    for (std::string line; std::getline(cases, line);) {
        std::istringstream words(line);
        std::string name, start, after;
        words >> name >> start >> after;
        if (name.empty() || name[0] == '#') {
            continue;
        }
        INFO("case " << name);
        app::Options options;
        options.load = (cases_path.parent_path() / start).string();
        options.data_dir = dir;
        app::Session session;
        session.rules = shared_rules;
        session.game_mode = save::SidecarMode::classic;
        session.program_mode = save::SidecarMode::classic;
        auto first = app::open_galaxy_map(options, session);
        INFO((first ? std::string{} : first.error()));
        REQUIRE(first);
        std::vector<Range> left_out;
        for (std::string text; std::getline(words, text, ';');) {
            text.erase(0, text.find_first_not_of(' '));
            if (text.starts_with("free:")) {
                const std::size_t dash = text.find('-');
                const std::size_t from = std::stoul(text.substr(5), nullptr, 16);
                left_out.push_back(
                    {from, dash == std::string::npos ? from + 1 : std::stoul(text.substr(dash + 1), nullptr, 16)});
                continue;
            }
            INFO(text);
            if (text.starts_with("seat ")) {
                const auto map =
                    app::take_seat(session, static_cast<std::uint16_t>(std::stoi(text.substr(5))), session.save_name);
                INFO((map ? std::string{} : map.error()));
                REQUIRE(map);
            } else if (text.starts_with("skip ")) {
                auto next = std::make_shared<save::SaveFile>(*session.save);
                sim::Rng rng(next->header.rng_seed);
                for (int k = std::stoi(text.substr(5)); k > 0; --k) {
                    (void)rng.next_raw();
                }
                next->header.rng_seed = rng.seed();
                session.save = std::move(next);
            } else if (text == "done") {
                if (app::finish_seat(session)) {
                    const std::string err = app::end_turn(session);
                    INFO(err);
                    REQUIRE(err.empty());
                }
            } else if (!text.empty()) {
                const auto command = sim::parse_command(text);
                REQUIRE(command.has_value());
                const sim::CommandResult r = app::issue_command(session, *command);
                INFO(r.message);
                REQUIRE(r.ok());
            }
        }
        const auto want = save::read_save_file(cases_path.parent_path() / after);
        REQUIRE(want.has_value());
        const auto ours = save::serialize_save(*session.save);
        const auto theirs = save::serialize_save(*want);
        REQUIRE(ours.has_value());
        REQUIRE(theirs.has_value());
        CHECK(differences(*ours, *theirs, left_out) == "");
        ++checked;
    }
    CHECK(checked > 0);
}
