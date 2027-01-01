// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// libFuzzer target for the files of a campaign (#620): arbitrary bytes must never crash or hit undefined behaviour.
// Every input is read as a file of texts, as the lines and the packed files of a save, and as campaign.json. An
// accepted campaign is played: 50 turn ends on a made-up game whose records are filled with bytes of the input.
// Seeds: the committed example campaigns (tests/fuzz/campaign-seeds).
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/campaign/bag.hpp"
#include "openmoo2/campaign/card.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/campaign/run.hpp"
#include "openmoo2/campaign/run_file.hpp"
#include "openmoo2/campaign/script.hpp"
#include "openmoo2/campaign/start.hpp"
#include "openmoo2/campaign/texts.hpp"
#include "openmoo2/sim/map_counts.hpp"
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

// What a turn might have reported for the counts of a map (#1814), true or not: any numbers, short and long lists.
void report(sim::TurnState& game, std::span<const std::uint8_t> data, std::size_t& at) {
    const auto draw = [&] { return static_cast<std::int64_t>(data[at++ % data.size()]); };
    game.effects.clear();
    for (int n = 0; n < 4; ++n) {
        const std::int64_t of = draw();
        const char* const source = of % 3 == 0 ? sim::kMapCountEffect : of % 3 == 1 ? "espionage" : "message";
        std::vector<std::int64_t> v;
        for (std::int64_t k = of % 3 == 0 ? 4 : draw() % 12; k > 0; --k) {
            v.push_back(draw() % 32 - (k == 1 ? 1 : 0));
        }
        if (of % 3 == 0) {
            v[0] = v[0] % static_cast<std::int64_t>(sim::kMapCountKinds);  // the turn reports no other
        }
        game.effects.push_back({25, source, std::move(v)});
    }
}

// The player answers whatever is asked: by lot, and with the answer that ends the talk when that one is closed. A talk
// only goes on, so this ends.
void answer_all(sim::TurnState& game, const sim::Mission& mission, sim::MissionState& state,
                std::span<const std::uint8_t> data) {
    std::size_t left = 2 * campaign::kMaxScenes * campaign::kMaxAnswers;
    while (sim::question_waits(mission, state)) {
        if (left-- == 0) {
            __builtin_trap();
        }
        const auto asks = std::find_if(state.scenes.begin(), state.scenes.end(), [&](const sim::WaitingScene& s) {
            return sim::question_of(mission, s.scene) != nullptr;
        });
        std::rotate(state.scenes.begin(), asks, asks + 1);
        const sim::WaitingScene first = state.scenes.front();
        if (first.reply < 0) {
            sim::MissionStep step;
            const int drawn = data[left % data.size()] % static_cast<int>(campaign::kMaxAnswers);
            if (!sim::answer_scene(game, mission, state, first.scene, drawn, step, nullptr).empty() &&
                !sim::answer_scene(game, mission, state, first.scene,
                                   sim::answer_by_itself(game, mission, state, first.scene), step, nullptr)
                     .empty()) {
                __builtin_trap();  // one answer is always possible
            }
        }
        if (!state.scenes.empty() && state.scenes.front().scene == first.scene) {
            sim::scene_heard(mission, state);
        }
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
        const campaign::Run here{.station = station.id};
        sim::MissionState state = sim::start_mission(mission, start);
        (void)sim::begin_mission(game, mission, state);
        for (const campaign::Scene& s : c.scenes) {
            (void)campaign::shown_now(c, s.talk, state.variables, level);
        }
        std::size_t at = 0;
        for (int turn = 0; turn < 50; ++turn) {
            ++game.stardate;
            report(game, data, at);
            (void)sim::evaluate_mission(game, mission, state);
            if (data[static_cast<std::size_t>(turn) % data.size()] % 3 == 0) {
                sim::scene_heard(mission, state);  // somebody listens now and then
            }
            answer_all(game, mission, state, data);
            auto back = campaign::parse_mission(campaign::mission_lines(state));
            if (back) {  // what the briefing was told with has a section of its own
                back->briefed = campaign::parse_briefing(campaign::briefing_lines(here, state), here);
            }
            if (!sim::fits_mission(mission, state) || !back || !(*back == state)) {
                __builtin_trap();
            }
        }
        (void)campaign::next_station(c, station, state.result, state.variables, level);
        // What a map of any numbers leaves in the bag is one that a save gives back (#2488).
        const campaign::Bag bag = campaign::bag_after({}, {}, game, 0);
        const campaign::Bag more = campaign::bag_after(bag, bag, game, 0);
        for (const campaign::Bag& b : {bag, more}) {
            const auto back = campaign::parse_along(campaign::bag_lines(campaign::kAlongWord, b));
            if (!back || !(*back == b)) {
                __builtin_trap();
            }
        }
    }
}

// A bag of the input's numbers, for a campaign that has one.
campaign::Bag made_up_bag(const campaign::Campaign& c, std::span<const std::uint8_t> data, std::size_t& at) {
    campaign::Bag out;
    if (!campaign::fills_bag(c)) {
        return out;
    }
    const auto draw = [&] { return int{data[at++ % data.size()]}; };
    out.money = std::int64_t{draw()} * draw() * draw();
    for (int t = 1 + draw() % 8; t < sim::kResearchApps; t += 1 + draw()) {
        out.technologies.push_back(t);
    }
    for (int f = 1 + draw() % 8; f < sim::kUnreachableField; f += 1 + draw()) {
        out.fields.push_back(f);
    }
    for (int f = sim::kFirstRepeatField + draw() % 8; f < sim::kResearchFields; f += 1 + draw()) {
        out.levels.push_back({.field = f, .count = 1 + draw() % 255});
    }
    for (int l = draw() % 8; l < sim::kLeaderSlotCount; l += 1 + draw()) {
        out.leaders.push_back({.number = l, .experience = 100 * draw()});
    }
    return out;
}

// What the list of the campaigns, a start and a load do with the files: every check of the texts and the names in them.
// Each text names a place and an empire of the first map, so the way of the names through the chart is gone, too.
void open_all(const campaign::Campaign& c, std::string_view json) {
    std::string names, words;
    for (const campaign::Station& s : c.stations) {
        for (const campaign::Place& p : s.map.places) {
            names = names.empty() ? "{place:" + p.id + "}" : names;
        }
    }
    for (const campaign::TextUse& use : campaign::used_texts(c)) {
        words += (words.empty() ? "{\"" : ",\"") + use.key + "\":\"" + names + " {empire:x}\"";
    }
    words += words.empty() ? "{}" : "}";
    for (const auto from : {campaign::FilesFrom::author, campaign::FilesFrom::save}) {
        campaign::PackageFiles files;
        files.files.emplace_back("campaign.json", std::string{json});
        for (const std::string& language : c.languages) {
            if (const std::string name = campaign::text_file_name(language); !name.empty()) {
                files.files.emplace_back(name, words);
            }
        }
        (void)campaign::open_package(std::move(files), from);
    }
    (void)campaign::set_by_the_way(c);
    for (const campaign::Station& s : c.stations) {
        (void)campaign::first_maps(c, s.id);
    }
}

// Goes through the story with random choices and results of the maps, to an ending: it never stops on the way, and
// after every station the run is one a save gives back. `c` is settled; `package` has the campaign of the file.
void tell(const campaign::Package& package, const campaign::Campaign& c, campaign::Run run,
          std::span<const std::uint8_t> data) {
    std::size_t at = 0;
    const auto draw = [&](std::size_t below) { return std::size_t{data[at++ % data.size()]} % below; };
    for (std::size_t steps = 0; steps <= 3 * c.stations.size(); ++steps) {
        const auto back = campaign::parse_run(campaign::run_lines(run));
        const campaign::Station* const station = c.station(run.station);
        if (station == nullptr || !back || !(*back == run) || !campaign::check_run(package, run).empty()) {
            __builtin_trap();
        }
        switch (station->kind) {
            case campaign::StationKind::ending:
                (void)campaign::pages_now(c, run, station->ending.epilogue);
                (void)campaign::score_of(run, station->ending);
                (void)campaign::rank_of(c, run, station->ending);
                (void)campaign::turns_with_failed(run);
                (void)campaign::leaders_all_the_way(run);
                (void)campaign::lines_now(c, station->ending.card_lines, run.variables, run.level, "won");
                if (campaign::way_through(c, run, {}).stops.size() != run.results.size() + 1) {
                    __builtin_trap();  // every map he has played, and the ending
                }
                return;
            case campaign::StationKind::sequence:
                (void)campaign::pages_now(c, run, station->sequence.steps);
                for (const std::size_t scene : campaign::scenes_of(c, *station)) {
                    for (const campaign::SceneAnswer& answer : c.scenes[scene].answers) {
                        run = draw(2) == 0 ? campaign::after_answer(c, run, answer) : run;
                    }
                }
                run = campaign::after_sequence(c, run);
                break;
            case campaign::StationKind::fork: {
                // The one that is drawn, else the next that is open: there is always one.
                const auto& options = station->fork.options;
                const std::size_t first = draw(options.size());
                std::size_t tried = 0;
                const auto open = [&](std::size_t n) {
                    return campaign::holds(c, options[n].needs, run.variables, run.level);
                };
                while (tried < options.size() && !open((first + tried) % options.size())) {
                    ++tried;
                }
                if (tried == options.size()) {
                    __builtin_trap();
                }
                const std::size_t before = run.decisions.size();
                run = campaign::after_fork(c, run, (first + tried) % options.size());
                if (run.decisions.size() != before + 1) {
                    __builtin_trap();
                }
                break;
            }
            case campaign::StationKind::map: {
                (void)campaign::pages_now(c, run, station->map.briefing);
                sim::MissionState state;
                for (std::size_t v = 0; v < c.variables.size(); ++v) {
                    const auto spread = static_cast<std::uint64_t>(c.variables[v].max - c.variables[v].min) + 1;
                    state.variables.push_back(c.variables[v].min +
                                              static_cast<std::int64_t>(std::uint64_t{draw(256)} % spread));
                }
                // A defeat may mean another attempt; the second one is a victory.
                state.result = run.attempts > 1 ? "won" : draw(3) == 0 ? "lost" : "won";
                if (const std::size_t link = draw(station->links.size() + 1);
                    link < station->links.size() && !station->links[link].on.empty() && run.attempts == 1) {
                    state.result = station->links[link].on;
                }
                const bool may_repeat = state.result == "lost";
                const std::string here = run.station;
                (void)campaign::lines_now(c, station->map.result_lines, state.variables, run.level, state.result);
                run = campaign::after_map(
                    c, run, *station, state,
                    {.station = station->id, .result = state.result, .turns = 5, .level = run.level},
                    made_up_bag(c, data, at));
                if (run.station == here && !may_repeat) {
                    __builtin_trap();
                }
                break;
            }
        }
    }
    __builtin_trap();  // it went round
}

// Whether the ways from the station lead round in a circle.
bool goes_round(const campaign::Campaign& c, const std::string& from) {
    std::set<std::string> done, open;
    const auto walk = [&](const auto& self, const std::string& id) -> bool {
        if (open.contains(id)) {
            return true;
        }
        if (!done.insert(id).second) {
            return false;
        }
        open.insert(id);
        bool round = false;
        if (const campaign::Station* const station = c.station(id)) {
            for (const campaign::Way& way : campaign::ways_of(*station)) {
                round = round || self(self, std::string{way.to});
            }
        }
        open.erase(id);
        return round;
    };
    return walk(walk, from);
}

// A run of somebody else may stand at any station: from every one that is let through the story comes to an end.
void stand_anywhere(const campaign::Package& package, campaign::Run run) {
    for (const campaign::Station& s : package.campaign.stations) {
        run.station = s.id;
        if (campaign::check_run(package, run).empty() && goes_round(package.campaign, s.id)) {
            __builtin_trap();
        }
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
    // The file of a run (#2103), without its check number: what is read is written and read back.
    if (const auto file = campaign::read_run_file(bytes, false)) {
        const auto again = campaign::read_run_file(campaign::write_run_file(*file));
        const campaign::RunFile beside = campaign::begin_again(*file, file->current, 1);
        if (!again || !(*again == *file) || beside.entrances.empty()) {
            __builtin_trap();
        }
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
    if (const auto along = campaign::parse_along(lines)) {
        const auto again = campaign::parse_along(campaign::bag_lines(campaign::kAlongWord, *along));
        if (!again || !(*again == *along)) {
            __builtin_trap();
        }
    }
    if (const auto map = campaign::parse_mission(lines)) {
        const auto again = campaign::parse_mission(campaign::mission_lines(*map));
        if (!again || !(*again == *map)) {
            __builtin_trap();
        }
    }
    // "map <station> <attempt> <maps behind>", then the values: what is read is written the same way.
    const campaign::Run here{.station = "harbour"};
    const sim::MissionState told{.briefed = campaign::parse_briefing(lines, here)};
    if (campaign::parse_briefing(campaign::briefing_lines(here, told), here) != told.briefed) {
        __builtin_trap();
    }
    // The same for who was hired and the messages of the start.
    const campaign::MapMore more = campaign::parse_more(lines, here);
    std::vector<std::uint32_t> hired(static_cast<std::size_t>(sim::kHiredMarks));
    hired.insert(hired.end(), more.hired.begin(), more.hired.end());
    const auto once_more =
        campaign::parse_more(campaign::more_lines(here, hired, more.opening ? &*more.opening : nullptr), here);
    if (once_more.hired != more.hired || once_more.opening != more.opening) {
        __builtin_trap();
    }
    // What the card tells of a map, in a save and in the file of a run: the same again (#2929).
    campaign::Run carded{
        .station = "harbour",
        .attempts = 2,
        .results = {{.station = "harbour", .result = "won", .turns = 9, .points = 10}, {.station = "b", .turns = 4}}};
    campaign::Run* const one = &carded;
    campaign::read_card(lines, std::span{&one, 1});
    campaign::Run carded_again = carded;
    carded_again.numbers.clear();
    carded_again.tried.reset();
    campaign::Run* const two = &carded_again;
    campaign::read_card(campaign::card_lines(carded, campaign::Playing{.turn = 3, .seconds = 4}), std::span{&two, 1});
    if (!(carded_again == carded) || campaign::seconds_played(lines, carded, 3) < campaign::kNotKnown) {
        __builtin_trap();
    }
    (void)campaign::turns_with_failed(carded);
    (void)campaign::leaders_all_the_way(carded);
    // And for the ships that came along.
    const std::vector<int> came = campaign::parse_came(lines, here);
    std::vector<std::uint32_t> ships;
    for (const int slot : came) {
        ships.resize(static_cast<std::size_t>(slot) + 1);
        ships.back() = sim::kShipBroughtBit;
    }
    if (campaign::parse_came(campaign::came_lines(here, ships), here) != came) {
        __builtin_trap();
    }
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
    campaign::ScriptRun script = campaign::parse_script(lines, scripted);
    script.ended_now = false;  // not in a save
    if (!(campaign::parse_script(campaign::script_lines(script), scripted) == script)) {
        __builtin_trap();
    }
    const campaign::ReadResult read = campaign::read_campaign(text);
    if (read.campaign.has_value() && size > 0) {
        open_all(*read.campaign, text);
        play_all(*read.campaign, bytes);
        if (!read.campaign->unsettled) {
            campaign::Package package;
            package.campaign = *read.campaign;
            package.sha256 = "0";
            tell(package, *read.campaign, campaign::start_run(package, campaign::Level::normal, data[0]), bytes);
            stand_anywhere(package, campaign::start_run(package, campaign::Level::normal, data[0]));
        }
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
            tell(package, now, run, bytes);
            tell(package, now, run, bytes.subspan(size / 2));  // other choices
            stand_anywhere(package, run);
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
