// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// libFuzzer target for the files of a campaign (#620): arbitrary bytes must never crash or hit undefined behaviour.
// Every input is read as a file of texts, as the lines and the packed files of a save, and as campaign.json. An
// accepted campaign is played: 50 turn ends on a made-up game whose records are filled with bytes of the input.
// Seeds: the committed example campaigns (tests/fuzz/campaign-seeds).
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/campaign/package.hpp"
#include "openmoo2/campaign/run.hpp"
#include "openmoo2/campaign/script.hpp"
#include "openmoo2/campaign/start.hpp"
#include "openmoo2/campaign/texts.hpp"
#include "openmoo2/sim/mission.hpp"
#include "openmoo2/sim/rule_options.hpp"

namespace {

using namespace openmoo2;

// Fills a table with the bytes of the input, again and again.
void fill(sim::RecordTable& table, std::span<const std::uint8_t> data) {
    std::size_t at = 0;
    for (std::uint8_t& b : table.bytes()) {
        b = data[at++ % data.size()];
    }
}

// Evaluates a map for 50 turns; the state must stay one the map accepts and survive a save.
void play(const campaign::Campaign& c, const campaign::Station& station, std::span<const std::uint8_t> data) {
    const campaign::Texts texts;
    for (const auto level : {campaign::Level::easy, campaign::Level::normal, campaign::Level::hard}) {
        const sim::Mission mission = campaign::make_mission(c, station.map, level);
        const campaign::TextContext context{.campaign = &c, .map = &station.map, .language = "de", .level = level};
        for (const campaign::Goal& g : station.map.goals) {
            (void)campaign::goal_sentence(texts, g, context);
        }
        sim::TurnState game;
        fill(game.players, data);
        fill(game.colonies, data);
        fill(game.planets, data);
        fill(game.stars, data);
        fill(game.ships, data);
        fill(game.leaders, data);
        game.num_players = static_cast<int>(station.map.empires.size());
        game.num_colonies = 20;
        game.num_ships = 20;
        game.num_stars = 20;
        std::vector<std::int64_t> start;
        for (const campaign::Variable& v : c.variables) {
            start.push_back(v.start);
        }
        sim::MissionState state = sim::start_mission(mission, start);
        (void)sim::begin_mission(game, mission, state);
        for (int turn = 0; turn < 50; ++turn) {
            ++game.stardate;
            (void)sim::evaluate_mission(game, mission, state);
            const auto back = campaign::parse_mission(campaign::mission_lines(state));
            if (!sim::fits_mission(mission, state) || !back || !(*back == state)) {
                __builtin_trap();
            }
        }
        (void)campaign::next_station(station, state.result);
    }
}

void play_all(const campaign::Campaign& c, std::span<const std::uint8_t> data) {
    for (const campaign::Station& s : c.stations) {
        if (s.kind == campaign::StationKind::map) {
            play(c, s, data);
        }
    }
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> bytes(data, size);
    const std::string_view text(reinterpret_cast<const char*>(data), size);
    std::vector<campaign::Problem> problems;
    campaign::Texts texts;
    texts.read("en", text, "text/en.json", problems);
    for (const std::string& name : campaign::unknown_placeholders(text)) {
        (void)name;
    }
    if (const auto files = campaign::unpack_files(bytes); files && campaign::pack_files(*files).size() != size) {
        __builtin_trap();
    }
    std::vector<std::string> lines;
    for (std::string_view rest = text; !rest.empty();) {
        const std::size_t end = std::min(rest.find('\n'), rest.size());
        lines.emplace_back(rest.substr(0, end));
        rest.remove_prefix(std::min(end + 1, rest.size()));
    }
    if (const auto run = campaign::parse_run(lines)) {
        const auto again = campaign::parse_run(campaign::run_lines(*run));
        if (!again || !(*again == *run)) {
            __builtin_trap();
        }
    }
    (void)campaign::parse_mission(lines);
    if (const auto marks = campaign::parse_marks(lines, 3)) {
        const auto again = campaign::parse_marks(campaign::mark_lines(*marks), 3);
        if (!again || !(*again == *marks)) {
            __builtin_trap();
        }
    }
    // The state of a script: what is read comes back, whether the script goes on or has ended.
    static const campaign::Package scripted = [] {
        campaign::Package out;
        out.campaign.script = campaign::kScriptFile;
        out.files.files.emplace_back(campaign::kScriptFile, "");  // SHA-256 of nothing is in the seed
        return out;
    }();
    if (auto script = campaign::parse_script(lines, scripted)) {
        script->ended_now = false;  // not in a save
        const auto again = campaign::parse_script(campaign::script_lines(*script), scripted);
        if (!again || !(*again == *script)) {
            __builtin_trap();
        }
    }
    const campaign::ReadResult read = campaign::read_campaign(text);
    if (read.campaign.has_value() && size > 0) {
        (void)campaign::used_texts(*read.campaign);
        play_all(*read.campaign, bytes);
        // What is open at the start (#994): the first answers and, for every option, another one of its values.
        campaign::Choices choices = campaign::first_choices(*read.campaign);
        for (std::size_t round = 0; read.campaign->unsettled && round < 2; ++round) {
            campaign::Package package;
            package.campaign = *read.campaign;
            package.sha256 = "0";
            const campaign::Run run = campaign::start_run(package, campaign::Level::normal, data[0], choices);
            const auto again = campaign::parse_choices(*read.campaign, "", campaign::Level::normal);
            const auto back = campaign::parse_run(campaign::run_lines(run));
            if (!campaign::check_new_run(package, run).empty() || !again || !back ||
                !campaign::check_run(package, *back).empty()) {
                __builtin_trap();  // the reader has let a campaign through that cannot begin, or not be loaded
            }
            const campaign::Campaign now = campaign::settled(*read.campaign, run.choices, run.level);
            (void)campaign::lost_map(now, run.level);
            play_all(now, bytes);
            for (std::size_t k = 0; k < campaign::kStartOptions; ++k) {
                const auto& values = read.campaign->open.options[k].values;
                const auto option = static_cast<campaign::StartOption>(k);
                if (choices.at(option) >= 0 && option != campaign::StartOption::race && !values.empty()) {
                    choices.set(option, values[data[k % size] % values.size()]);
                }
            }
            // A rule the player may switch, as the command line takes it.
            const auto registry = sim::rule_option_registry();
            const std::string rule{registry[(std::size_t{data[size / 2]} + size) % registry.size()].id};
            if (const auto taken = campaign::parse_choices(*read.campaign, "rule=+" + rule, campaign::Level::normal)) {
                choices.rules_on = taken->rules_on;
                choices.rules_off = taken->rules_off;
            }
        }
    }
    return 0;
}
