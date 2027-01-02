// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Between two maps of a campaign (#2103): leaving and going on at every kind of station, beginning again beside the old
// run, runs whose campaign was changed or is gone, old saves, damaged files, a wrong clock. Needs MOO2_LBX_DIR.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>
#if defined(_WIN32)
#include <share.h>

#include <cstdio>
#endif

#include "../../src/app/src/campaign_runs.hpp"
#include "../../src/app/src/campaign_start.hpp"
#include "../campaign/campaign_support.hpp"
#include "../held_file.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/open_windows.hpp"
#include "openmoo2/campaign/run_file.hpp"
#include "openmoo2/campaign/start.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/ui/campaign_list_screen.hpp"
#include "openmoo2/ui/campaign_stations_screen.hpp"
#include "story_program.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;
using test::StoryProgram;

namespace {

std::string data_folder() {
    return content::environment_variable("MOO2_LBX_DIR");
}

// A folder of its own that goes at the end.
struct Folder {
    fs::path root;
    explicit Folder(const std::string& name) : root(test::unique_root(name)) { fs::remove_all(root); }
    ~Folder() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
    Folder(const Folder&) = delete;
    Folder& operator=(const Folder&) = delete;
    Folder(Folder&&) = delete;
    Folder& operator=(Folder&&) = delete;
    [[nodiscard]] fs::path saves() const { return root / "saves"; }
};

std::vector<fs::path> run_files(const fs::path& saves) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (fs::directory_iterator it(saves, ec), end; !ec && it != end; it.increment(ec)) {
        if (it->path().extension() == campaign::kRunSuffix) {
            out.push_back(it->path());
        }
    }
    std::ranges::sort(out);
    return out;
}

std::string content_of(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

const ui::CampaignListScreen& list_of(StoryProgram& p) {
    auto list = app::open_campaign_list(p.options, p.session);
    INFO((list ? std::string{} : list.error()));
    REQUIRE(list.has_value());
    p.stack.request(ui::Transition::push(std::move(*list)));
    const auto* screen = dynamic_cast<const ui::CampaignListScreen*>(p.stack.top());
    REQUIRE(screen != nullptr);
    return *screen;
}

// Opens the window with the stations of the chosen campaign and takes the first line with this word, one to begin
// again.
void take_station(StoryProgram& p, std::string_view word) {
    p.press(ui::Key::character, 's');
    const auto* screen = dynamic_cast<const ui::CampaignStationsScreen*>(p.stack.top());
    INFO("looked for " << word << ", on top: " << p.top());
    REQUIRE(screen != nullptr);
    const auto& rows = screen->rows();
    const auto row = std::ranges::find_if(
        rows, [&](const ui::StationRow& r) { return !r.go_on && r.title.find(word) != std::string::npos; });
    REQUIRE(row != rows.end());
    for (auto n = row - rows.begin(); n > 0; --n) {
        p.press(ui::Key::down);
    }
    p.press(ui::Key::enter);
}

// The sample in the folder of the campaigns, so the list has it.
void install_sample(const Folder& folder) {
    fs::create_directories(folder.root / "campaigns");
    fs::copy(fs::path(OPENMOO2_SOURCE_DIR) / "docs/design/campaign-format/three-endings",
             folder.root / "campaigns" / "three-endings", fs::copy_options::recursive);
}

// Plays the sample to one of its endings. `stops`: at every station between two maps the program ends hard once, and
// another one goes on.
struct Way {
    std::string first;
    std::size_t option;
    std::string second, ending;
};
struct Played {
    std::vector<std::string> run{};  // the lines of the run at its end
    std::string last{};              // the last thing it told
    std::size_t stops = 0;
};
Played play(const std::string& dir, Language language, const Way& way, bool stops) {
    const Folder folder("campaign-runs-same");
    const auto package = test::sample_campaign();
    auto p = std::make_unique<StoryProgram>(dir, folder.saves(), language);
    Played out;
    std::set<std::string> stopped;
    const auto read = [&] {
        while (true) {
            if (const auto runs = app::stored_runs(p->session); stops && !runs.empty() && !runs.front().file.finished) {
                const campaign::RunFile& file = runs.front().file;
                const bool map = package->campaign.station(file.last().station)->kind == campaign::StationKind::map;
                if ((!map || file.result_unread) && p->top() != "main-menu" &&
                    stopped.insert(file.last().station + (file.result_unread ? " result" : "")).second) {
                    p = std::make_unique<StoryProgram>(dir, folder.saves(), language);
                    p->go_on();
                    INFO("stopped at " << file.last().station);
                    REQUIRE(p->top() != "galaxy-map");
                }
            }
            if (!p->tells()) {
                break;
            }
            out.last = p->box();
            p->read(1);
            for (int n = 0; n < 5 && p->top() == "galaxy-map"; ++n) {
                p->stack.tick();
            }
        }
        p->read();  // the name of the home star
    };
    const auto end_map = [&](const std::string& result, bool chest) {
        REQUIRE(app::write_auto_save(p->session).empty());
        test::make_older(folder.saves() / "SAVE10.omsave", std::chrono::minutes{2});
        p->end_map(result, chest);
    };
    p->start(package);
    p->read();
    end_map(way.first, way.option == 1);
    read();
    p->choose(way.option);
    read();
    if (!way.second.empty()) {
        REQUIRE(p->session.campaign);
        end_map(way.second, false);
        read();
    }
    CHECK(p->top() == "main-menu");
    const auto runs = app::stored_runs(p->session);
    REQUIRE(runs.size() == 1);
    CHECK(runs.front().file.finished);
    CHECK_FALSE(app::run_to_continue(p->session, {}).has_value());  // it is over
    out.run = campaign::run_lines(runs.front().file.last());
    out.stops = stopped.size();
    return out;
}

}  // namespace

TEST_CASE("campaign runs: stopping at every station and going on gives the same way (needs MOO2_LBX_DIR)",
          "[app][campaign][runs][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const Language language : {Language::english, Language::german}) {
        for (const Way& way :
             std::vector<Way>{{"won", 0, "", "harbour"}, {"lost", 1, "won", "tower"}, {"won", 2, "lost", "night"}}) {
            INFO((language == Language::german ? "de to " : "en to ") << way.ending);
            const Played whole = play(dir, language, way, false), parted = play(dir, language, way, true);
            CHECK(whole.stops == 0);
            CHECK(parted.stops >= 4);
            CHECK(whole.run == parted.run);
            CHECK(whole.last == parted.last);  // the sum of the campaign
            CHECK(std::ranges::find(whole.run, "station " + way.ending + " 1") != whole.run.end());
        }
    }
}

TEST_CASE("campaign runs: whoever leaves at a choice comes back to it, nothing is told twice (needs MOO2_LBX_DIR)",
          "[app][campaign][runs][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const bool by_window : {false, true}) {
        CAPTURE(by_window);
        const Folder folder("campaign-runs-leave");
        {
            StoryProgram p{dir, folder.saves()};
            p.start(test::sample_campaign());
            p.read();
            p.end_map("won", true);
            p.read();
            REQUIRE(p.top() == "choice-box");
            if (by_window) {
                CHECK(app::close_program(p.options, p.session, true) == nullptr);
            } else {
                p.press(ui::Key::escape);
                const auto* question = dynamic_cast<const ui::ConfirmBoxScreen*>(p.stack.top());
                REQUIRE(question != nullptr);
                CHECK(question->text().find("go on here later") != std::string::npos);
                p.press(ui::Key::character, 'y');
                REQUIRE(p.top() == "main-menu");
                p.go_on();  // also in the same program, over the game that is still in memory
                CHECK(p.top() == "choice-box");
            }
        }
        StoryProgram p{dir, folder.saves()};
        p.go_on();
        REQUIRE(p.top() == "choice-box");
        const auto* choice = dynamic_cast<const ui::ChoiceBoxScreen*>(p.stack.top());
        REQUIRE(choice != nullptr);
        CHECK(choice->options()[1].open);  // the chest of the map that was won
        p.choose(1);
        p.read();
        REQUIRE(p.session.campaign);
        CHECK(p.session.campaign->run.station == "storm");
        CHECK(p.session.campaign->run.variables == std::vector<std::int64_t>{0, 1, 3});
        CHECK(p.session.campaign->run.results.front().result == "won");
        // The map has begun and is saved: from here on the save goes on.
        StoryProgram next{dir, folder.saves()};
        next.go_on();
        CHECK(next.top() != "choice-box");
        next.read();
        // Seen once on a busy computer (#2904): which question it was, and what lies there.
        const auto* asked = dynamic_cast<const ui::ConfirmBoxScreen*>(next.stack.top());
        std::string there;
        for (const auto& entry : fs::recursive_directory_iterator(folder.root)) {
            if (entry.is_regular_file()) {
                there += content::to_utf8(entry.path().filename()) + " " +
                         std::to_string(entry.last_write_time().time_since_epoch().count()) + "\n";
            }
        }
        INFO("the question: " << (asked != nullptr ? asked->text() : std::string{"none"}) << "\n" << there);
        CHECK(next.top() == "galaxy-map");
        REQUIRE(next.session.campaign);
        CHECK(next.session.campaign->run == p.session.campaign->run);
    }
}

TEST_CASE("campaign runs: Continue waits for a file that is held for a moment (#2904, needs MOO2_LBX_DIR)",
          "[app][campaign][runs][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const Folder folder("campaign-runs-held");
    {
        StoryProgram p{dir, folder.saves()};
        p.start(test::sample_campaign());
        p.read();
        p.end_map("won", true);
        p.read();
        p.choose(1);
        p.read();
        REQUIRE(p.top() == "galaxy-map");
    }
    const std::vector<fs::path> runs = run_files(folder.saves());
    REQUIRE(runs.size() == 1);
    for (const fs::path& file : {folder.saves() / "SAVE10.omsave", runs.front()}) {
        CAPTURE(content::to_utf8(file.filename()));
        StoryProgram next{dir, folder.saves()};
        test::HeldFile held{file};
        if (std::ifstream{file}) {
            SKIP("this user reads every file");
        }
        std::thread other{[&held] {  // a virus scanner looks at it
            std::this_thread::sleep_for(std::chrono::milliseconds{150});
            held.release();
        }};
        next.stack.request(app::continue_game(next.options, next.session));
        other.join();
        next.read();
        const auto* asked = dynamic_cast<const ui::ConfirmBoxScreen*>(next.stack.top());
        INFO("on top: " << next.top() << ", the question: " << (asked != nullptr ? asked->text() : std::string{}));
        CHECK(next.top() == "galaxy-map");
        CHECK(next.session.campaign != nullptr);
    }
}

// The red run of #2904: Windows put the clock back by 1.8 seconds while the second map began.
TEST_CASE("campaign runs: a clock that is put back while a map begins brings no question (#2904, needs MOO2_LBX_DIR)",
          "[app][campaign][runs][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const Folder folder("campaign-runs-clock-back");
    {  // he leaves at the choice behind the first map, which saves it
        StoryProgram p{dir, folder.saves()};
        p.start(test::sample_campaign());
        p.read();
        p.end_map("won", true);
        p.read();
        p.press(ui::Key::escape);
        p.press(ui::Key::character, 'y');
        REQUIRE(p.top() == "main-menu");
    }
    const fs::path ten = folder.saves() / "SAVE10.omsave", before = folder.saves() / "KEPT1.omsave";
    const fs::path as_it_was = folder.root / "as-it-was";
    fs::copy(folder.saves(), as_it_was, fs::copy_options::recursive);
    for (const std::chrono::milliseconds back :
         {std::chrono::milliseconds{1791}, std::chrono::milliseconds{std::chrono::hours{1}}}) {
        CAPTURE(back.count());
        fs::remove_all(folder.saves());
        fs::copy(as_it_was, folder.saves(), fs::copy_options::recursive);
        {  // the second map begins behind a clock that was put back: its save takes slot 10, that of the first is kept
            StoryProgram p{dir, folder.saves()};
            p.go_on();
            REQUIRE(p.top() == "choice-box");
            fs::last_write_time(ten, fs::file_time_type::clock::now() + back);
            p.choose(1);
            p.read();
            REQUIRE(p.top() == "galaxy-map");
        }
        REQUIRE(fs::exists(before));
        REQUIRE(fs::last_write_time(before) > fs::last_write_time(ten));
        {
            StoryProgram next{dir, folder.saves()};
            next.go_on();
            next.read();
            const auto* asked = dynamic_cast<const ui::ConfirmBoxScreen*>(next.stack.top());
            INFO("on top: " << next.top() << ", the question: " << (asked != nullptr ? asked->text() : std::string{}));
            CHECK(next.top() == "galaxy-map");
            CHECK((next.session.campaign && next.session.campaign->run.station == "storm"));
        }
        // Slot 10 is another save now, and nobody knows any more which is the newer one: he is asked.
        fs::last_write_time(ten, fs::last_write_time(ten) - std::chrono::seconds{1});
        StoryProgram other{dir, folder.saves()};
        other.go_on();
        CHECK(other.top() == "confirm-box");
    }
}

// An older run whose file stays held costs one click one second, whatever looks at it (#2904).
TEST_CASE("campaign runs: a file of a run that stays held is waited for once in a click (#2904, needs MOO2_LBX_DIR)",
          "[app][campaign][runs][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const Folder folder("campaign-runs-one-second");
    {
        StoryProgram p{dir, folder.saves()};
        p.start(test::sample_campaign());
        p.read();
        const std::string error = app::end_turn(p.session);
        INFO(error);
        REQUIRE(error.empty());
        REQUIRE(app::write_auto_save(p.session).empty());
    }
    const std::vector<fs::path> runs = run_files(folder.saves());
    REQUIRE(runs.size() == 1);
    test::make_older(runs.front(), std::chrono::minutes{10});
    StoryProgram p{dir, folder.saves()};
    std::size_t waits = 0;
    {
        const HeldAtReading reading([&](const fs::path& file) { return file == runs.front(); });
        const InsteadOfWaiting wait([&waits] {
            ++waits;
            return false;
        });
        p.stack.request(app::continue_game(p.options, p.session));
    }
    p.read();
    CHECK(p.top() == "galaxy-map");
    CHECK(waits == 1);
}

// Another program holds one file of the folder at any one reading of a Continue (#2904): he comes to the same place.
TEST_CASE("campaign runs: a file held at any one reading changes nothing of Continue (#2904, needs MOO2_LBX_DIR)",
          "[app][campaign][runs][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const bool begun : {false, true}) {  // at the choice behind the first map, and on the second map
        const Folder folder("campaign-runs-readings");
        const auto restore = folder.root / "as-it-was";
        {
            StoryProgram p{dir, folder.saves()};
            p.start(test::sample_campaign());
            p.read();
            REQUIRE(app::write_auto_save(p.session).empty());
            p.end_map("won", true);
            p.read();
            REQUIRE(p.top() == "choice-box");
            if (begun) {
                p.choose(1);
                p.read();
                REQUIRE(app::end_turn(p.session).empty());
            }
        }
        fs::copy(folder.saves(), restore, fs::copy_options::recursive);
        // Where he stands after a Continue whose reading number `from` is held until the program waits; 0 = none.
        const auto go_on = [&](std::size_t from, std::size_t& readings) {
            fs::remove_all(folder.saves());
            fs::copy(restore, folder.saves(), fs::copy_options::recursive);
            for (const auto& entry : fs::directory_iterator(restore)) {  // a copy has the time of now
                fs::last_write_time(folder.saves() / entry.path().filename(), entry.last_write_time());
            }
            StoryProgram p{dir, folder.saves()};
            fs::path file;
            bool free = false;
            readings = 0;
            {
                const HeldAtReading reading([&](const fs::path& one) {
                    if (one.parent_path() != folder.saves() || one.extension() == ".ini") {
                        return false;
                    }
                    if (++readings == from) {
                        file = one;
                    }
                    return !free && one == file;
                });
                const InsteadOfWaiting wait([&free] { return !std::exchange(free, true); });
                p.stack.request(app::continue_game(p.options, p.session));
            }
            p.read();
            const auto* asked = dynamic_cast<const ui::ConfirmBoxScreen*>(p.stack.top());
            return p.top() + " " + (asked != nullptr ? asked->text() : std::string{}) + " " +
                   (p.session.campaign ? p.session.campaign->run.station : std::string{"no map"});
        };
        std::size_t count = 0, same = 0;
        const std::string calm = go_on(0, count);
        INFO("begun: " << begun << ", readings: " << count);
        CHECK(calm.starts_with(begun ? "galaxy-map  storm" : "choice-box "));
        REQUIRE(count > 0);
        for (std::size_t from = 1; from <= count; ++from) {
            CAPTURE(from);
            CHECK(go_on(from, same) == calm);
        }
    }
}

TEST_CASE("campaign runs: the next map gets the names of the run with other data in their letters (needs MOO2_LBX_DIR)",
          "[app][campaign][runs][names][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const auto languages = content::DataFiles(content::from_utf8(dir)).languages();
    if (std::ranges::find(languages, DataLanguage::german) == languages.end() ||
        std::ranges::find(languages, DataLanguage::english) == languages.end()) {
        SKIP("the data have not both languages");
    }
    for (const bool known : {true, false}) {
        CAPTURE(known);
        const Folder folder("campaign-runs-letters");
        {
            StoryProgram p{dir, folder.saves(), Language::english, DataLanguage::german};
            p.start(test::sample_campaign());
            p.read();
            p.end_map("won", true);
            p.read();
            REQUIRE(p.top() == "choice-box");
        }
        // The ruler is called so; an older version wrote no line about the letters.
        const fs::path file = run_files(folder.saves()).at(0);
        auto run = campaign::read_run_file(read_file_bytes(file, campaign::kMaxRunFile).value());
        REQUIRE(run.has_value());
        CHECK(run->letters == DataLanguage::german);
        run->ruler = "M#ll";
        if (!known) {
            run->letters.reset();
            for (campaign::Entrance& e : run->entrances) {
                e.behind.letters.reset();
            }
        }
        REQUIRE_FALSE(replace_file(file, campaign::write_run_file(*run)).has_value());
        StoryProgram p{dir, folder.saves(), Language::english, DataLanguage::english};
        auto fleet = *run;
        for (auto& entrance : fleet.entrances) {
            entrance.run.bag.ships = {{.design = {.name = "Bl#te"}}};
            entrance.run.bag.designs = {{.design = {.name = "Bl#te"}, .source = 0}};
        }
        REQUIRE_FALSE(replace_file(file, campaign::write_run_file(fleet)).has_value());
        const auto runs = app::stored_runs(p.session);
        REQUIRE(runs.size() == 1);
        REQUIRE(runs.front().file.entrances.size() == fleet.entrances.size());
        for (const auto& entrance : runs.front().file.entrances) {
            const auto& bag = entrance.run.bag;
            REQUIRE(bag.ships.size() == 1);
            REQUIRE(bag.designs.size() == 1);
            CHECK((bag.ships.front().design.name == "Bl#te") == !known);
            CHECK(bag.ships.front().design.name == bag.designs.front().design.name);
        }
        REQUIRE_FALSE(replace_file(file, campaign::write_run_file(*run)).has_value());
        p.go_on();
        REQUIRE(p.top() == "choice-box");
        p.choose(1);
        p.read();
        REQUIRE(p.session.campaign);
        CHECK(p.session.campaign->run.station == "storm");
        CHECK(app::data_name(p.session, p.session.save->players[0].leader) == (known ? "Müll" : "M#ll"));
        const save::Sidecar beside = app::make_sidecar(p.session);
        CHECK(beside.names_unknown == !known);
        CHECK(beside.names_language == (known ? std::optional{DataLanguage::english} : std::nullopt));
    }
}

TEST_CASE("campaign runs: again from a station is a new run, the old one stays (needs MOO2_LBX_DIR)",
          "[app][campaign][runs][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const Folder folder("campaign-runs-again");
    install_sample(folder);
    StoryProgram p{dir, folder.saves()};
    p.start(test::sample_campaign());
    p.read();
    const auto first_map = p.session.save;
    p.end_map("won", true);
    p.read();
    p.choose(1);
    p.read();
    REQUIRE(p.session.campaign);
    const auto old_storm = p.session.save;
    REQUIRE(app::write_closing_save(p.session).empty());
    const std::vector<fs::path> old = run_files(folder.saves());
    REQUIRE(old.size() == 1);
    const std::string before = content_of(old.front());

    // From the choice: another answer.
    StoryProgram q{dir, folder.saves()};
    {
        const auto& list = list_of(q);
        REQUIRE(list.rows().size() == 1);
        CHECK(list.rows().front().stands.starts_with("Map 2: "));
        CHECK(list.rows().front().stations);
    }
    take_station(q, "Choice");
    REQUIRE(q.top() == "choice-box");
    q.choose(0);
    q.read();
    CHECK(q.top() == "main-menu");  // the ending
    CHECK(run_files(folder.saves()).size() == 2);
    CHECK(content_of(old.front()) == before);
    const auto runs = app::stored_runs(q.session);
    REQUIRE_FALSE(runs.empty());
    CHECK(runs.front().file.finished);
    CHECK(runs.front().file.last().station == "harbour");
    CHECK(runs.front().file.last().again == 1);

    // From the first map: the same stars.
    (void)list_of(q);
    take_station(q, "Map 1");
    q.read();
    REQUIRE(q.top() == "galaxy-map");
    REQUIRE(q.session.campaign);
    CHECK(q.session.campaign->run.again == 2);
    CHECK(q.session.campaign->run.results.empty());
    CHECK(q.session.save->stars == first_map->stars);
    CHECK(run_files(folder.saves()).size() == 2);  // nothing was played there yet

    // The old run goes on where it stood: with the save of its map.
    StoryProgram r{dir, folder.saves()};
    (void)list_of(r);
    r.press(ui::Key::character, 'w');
    r.read();
    REQUIRE(r.top() == "galaxy-map");
    CHECK(r.session.campaign->run.station == "storm");
    CHECK(r.session.campaign->run.again == 0);
    CHECK(r.session.save->stars == old_storm->stars);
}

TEST_CASE("campaign runs: a run goes on when its campaign was changed or is gone (needs MOO2_LBX_DIR)",
          "[app][campaign][runs][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const Folder folder("campaign-runs-gone");
    install_sample(folder);
    {
        StoryProgram p{dir, folder.saves(), Language::german};
        p.start(test::sample_campaign());
        p.read();
        p.end_map("won");
        p.read();
        REQUIRE(p.top() == "choice-box");
    }
    const fs::path file = folder.root / "campaigns" / "three-endings" / "campaign.json";
    std::string json = content_of(file);
    json.replace(json.find("\"version\": \"1.0.0\""), 18, "\"version\": \"2.0.0\"");
    std::ofstream(file, std::ios::binary) << json;
    for (const bool gone : {false, true}) {
        CAPTURE(gone);
        if (gone) {
            fs::remove_all(folder.root / "campaigns");
        }
        StoryProgram p{dir, folder.saves(), Language::german};
        const auto& list = list_of(p);
        REQUIRE(list.rows().size() == 1);
        CHECK(list.rows().front().playable != gone);
        CHECK(list.rows().front().stands.starts_with("Entscheidung: "));
        p.press(ui::Key::character, 'w');
        REQUIRE(p.top() == "choice-box");
        CHECK(app::stored_runs(p.session).front().file.last().version == "1.0.0");
    }
}

TEST_CASE("campaign runs: a save of an older version begins a run, a mere look moves none (needs MOO2_LBX_DIR)",
          "[app][campaign][runs][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const Folder folder("campaign-runs-old-save");
    {
        StoryProgram p{dir, folder.saves()};
        p.start(test::sample_campaign());
        p.read();
        p.end_map("won", true);
        REQUIRE(app::save_to_slot(p.session, 1, "ended").empty());
    }
    for (const fs::path& file : run_files(folder.saves())) {
        fs::remove(file);  // an older version wrote none
    }
    const auto load_ended = [&](StoryProgram& p) {
        auto map = app::load_into_session(p.options, p.session, folder.saves() / "SAVE1.omsave");
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map.has_value());
        p.stack.reset(std::move(*map));
        p.read();
        REQUIRE(p.top() == "choice-box");
    };
    {
        StoryProgram p{dir, folder.saves()};
        load_ended(p);
        const auto runs = app::stored_runs(p.session);
        REQUIRE(runs.size() == 1);
        CHECK(runs.front().file.last().station == "crossing");
        CHECK(runs.front().file.entrances.size() == 2);  // the map of the save is the first station it knows
        p.choose(1);
        p.read();
        REQUIRE(p.session.campaign->run.station == "storm");
    }
    StoryProgram p{dir, folder.saves()};
    load_ended(p);
    CHECK(app::stored_runs(p.session).front().file.last().station == "storm");
    p.press(ui::Key::escape);
    p.press(ui::Key::character, 'y');
    REQUIRE(p.top() == "main-menu");
    p.go_on();
    p.read();
    REQUIRE(p.session.campaign);
    CHECK(p.session.campaign->run.station == "storm");
}

TEST_CASE("campaign runs: a damaged file is named and stays, Continue takes the save (needs MOO2_LBX_DIR)",
          "[app][campaign][runs][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const Folder folder("campaign-runs-damaged");
    {
        StoryProgram p{dir, folder.saves()};
        p.start(test::sample_campaign());
        p.read();
        REQUIRE(app::write_auto_save(p.session).empty());
        test::make_older(folder.saves() / "SAVE10.omsave", std::chrono::minutes{5});
        p.end_map("won");
        p.read();
    }
    const std::vector<fs::path> files = run_files(folder.saves());
    REQUIRE(files.size() == 1);
    std::string broken = content_of(files.front());
    broken.resize(broken.size() / 2);
    std::ofstream(files.front(), std::ios::binary | std::ios::trunc) << broken;
    StoryProgram p{dir, folder.saves()};
    {
        const auto& list = list_of(p);
        REQUIRE(list.rows().size() == 1);
        CHECK(list.rows().front().title == files.front().filename().string());
        CHECK(list.rows().front().summary.find("damaged") != std::string::npos);
        CHECK_FALSE(list.rows().front().playable);
    }
    p.press(ui::Key::escape);
    p.go_on();
    REQUIRE(p.top() == "confirm-box");  // it was written last: the older save is not opened without a word
    p.press(ui::Key::character, 'y');
    p.read();
    REQUIRE(p.top() == "galaxy-map");
    CHECK(content_of(files.front()) == broken);
    // Played on, the run has a file again, and the damaged one lies beside it.
    p.end_map("won");
    p.read();
    CHECK(app::stored_runs(p.session).size() == 1);
    CHECK(run_files(folder.saves()).size() == 2);
}

TEST_CASE("campaign runs: after a wrong clock Continue asks, NO opens the save (needs MOO2_LBX_DIR)",
          "[app][campaign][runs][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const Language language : {Language::english, Language::german}) {
        for (const bool yes : {true, false}) {
            CAPTURE(yes);
            const Folder folder("campaign-runs-clock");
            {
                StoryProgram p{dir, folder.saves(), language};
                p.start(test::sample_campaign());
                p.read();
                REQUIRE(app::write_auto_save(p.session).empty());
                p.end_map("won");
                p.read();
            }
            test::make_older(folder.saves() / "SAVE10.omsave", std::chrono::minutes{-60 * 24 * 30});  // a month ahead
            StoryProgram p{dir, folder.saves(), language};
            p.go_on();
            REQUIRE(p.top() == "confirm-box");
            if (yes) {
                p.press(ui::Key::character, 'j');
                if (p.top() == "confirm-box") {  // the letter of the player's data
                    p.press(ui::Key::character, 'y');
                }
            } else {
                p.press(ui::Key::escape);
            }
            p.read();
            CHECK(p.top() == (yes ? "choice-box" : "galaxy-map"));
        }
    }
}

TEST_CASE("campaign runs: a map whose save cannot be read does not begin anew without a word (needs MOO2_LBX_DIR)",
          "[app][campaign][runs][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const Language language : {Language::english, Language::german}) {
        const Folder folder("campaign-runs-no-save");
        {
            StoryProgram p{dir, folder.saves(), language};
            p.start(test::sample_campaign());
            p.read();
            const std::string error = app::end_turn(p.session);
            INFO(error);
            REQUIRE(error.empty());
        }
        std::ofstream(folder.saves() / "SAVE10.omsave", std::ios::binary | std::ios::trunc) << "damaged";
        for (const bool yes : {false, true}) {
            StoryProgram p{dir, folder.saves(), language};
            (void)list_of(p);
            p.press(ui::Key::character, 'w');
            const auto* question = dynamic_cast<const ui::ConfirmBoxScreen*>(p.stack.top());
            INFO("on top: " << p.top());
            REQUIRE(question != nullptr);
            CHECK(question->text().find(language == Language::german ? "Spielstand" : "no save") != std::string::npos);
            if (yes) {
                p.press(ui::Key::character, 'j');
                if (p.top() == "confirm-box") {  // the letter of the player's data
                    p.press(ui::Key::character, 'y');
                }
                p.read();
                CHECK(p.top() == "galaxy-map");
            } else {
                p.press(ui::Key::escape);
                CHECK(p.top() == "campaign-list");
            }
        }
    }
}

TEST_CASE("campaign runs: a NO after a wrong clock is not asked again once he has played on (needs MOO2_LBX_DIR)",
          "[app][campaign][runs][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const Folder folder("campaign-runs-no");
    {
        StoryProgram p{dir, folder.saves()};
        p.start(test::sample_campaign());
        p.read();
        REQUIRE(app::write_auto_save(p.session).empty());
        p.end_map("won");
        p.read();
    }
    const auto files = run_files(folder.saves());
    REQUIRE(files.size() == 1);
    test::make_older(files.front(), std::chrono::minutes{-60 * 24 * 365});  // the clock was a year ahead
    for (const bool first : {true, false}) {
        CAPTURE(first);
        StoryProgram p{dir, folder.saves()};
        p.go_on();
        REQUIRE((p.top() == "confirm-box") == first);
        if (first) {
            p.press(ui::Key::escape);
        }
        p.read();
        REQUIRE(p.top() == "galaxy-map");
        // Another game from here on, so the run stays as it is.
        p.session.campaign.reset();
        const std::string error = app::end_turn(p.session);
        INFO(error);
        REQUIRE(error.empty());
        CHECK_FALSE(p.session.options.declined_states.empty());
    }
}

TEST_CASE("campaign runs: a campaign with a mistake now is not called gone (needs MOO2_LBX_DIR)",
          "[app][campaign][runs][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const Folder folder("campaign-runs-mistake");
    install_sample(folder);
    {
        StoryProgram p{dir, folder.saves()};
        p.start(test::sample_campaign());
        p.read();
        p.end_map("won");
        p.read();
    }
    std::ofstream(folder.root / "campaigns" / "three-endings" / "campaign.json", std::ios::binary) << "{";
    StoryProgram p{dir, folder.saves()};
    const auto& list = list_of(p);
    REQUIRE(list.rows().size() == 2);
    CHECK(list.rows()[1].about == "cannot be started now");
    CHECK(list.rows()[1].stands.starts_with("Choice: "));
}

#if defined(_WIN32)
TEST_CASE("campaign runs: a save that is held for a moment goes on, its map does not begin anew (needs MOO2_LBX_DIR)",
          "[app][campaign][runs][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const Folder folder("campaign-runs-held-save");
    decltype(save::SaveFile{}.header.stardate_x10) saved_at{};
    {
        StoryProgram p{dir, folder.saves()};
        p.start(test::sample_campaign());
        p.read();
        for (int turn = 0; turn < 2; ++turn) {
            const std::string error = app::end_turn(p.session);
            INFO(error);
            REQUIRE(error.empty());
        }
        REQUIRE(app::write_auto_save(p.session).empty());
        saved_at = p.session.save->header.stardate_x10;
    }
    StoryProgram p{dir, folder.saves()};
    (void)list_of(p);
    std::FILE* held = _wfsopen((folder.saves() / "SAVE10.omsave").c_str(), L"rb", _SH_DENYRW);
    REQUIRE(held != nullptr);
    const InsteadOfWaiting wait([&held] {
        if (held != nullptr) {
            std::fclose(std::exchange(held, nullptr));
        }
        return true;
    });
    p.press(ui::Key::character, 'w');
    if (held != nullptr) {
        std::fclose(std::exchange(held, nullptr));
    }
    CHECK(p.top() != "confirm-box");
    REQUIRE(p.session.save);
    CHECK(p.session.save->header.stardate_x10 == saved_at);
}
#endif

#if defined(_WIN32)
TEST_CASE("campaign runs: Continue waits for the file of the run and says when it is held (needs MOO2_LBX_DIR)",
          "[app][campaign][runs][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const Folder folder("campaign-runs-unread");
    {
        StoryProgram p{dir, folder.saves()};
        p.start(test::sample_campaign());
        p.read();
        REQUIRE(app::write_auto_save(p.session).empty());
        test::make_older(folder.saves() / "SAVE10.omsave", std::chrono::minutes{5});
        p.end_map("won");
        p.read();
        REQUIRE(p.top() == "choice-box");
    }
    const auto files = run_files(folder.saves());
    REQUIRE(files.size() == 1);
    for (const bool lets_go : {true, false}) {  // a scanner lets go within the second, a program that stays does not
        CAPTURE(lets_go);
        StoryProgram p{dir, folder.saves()};
        std::FILE* held = _wfsopen(files.front().c_str(), L"rb", _SH_DENYRW);
        REQUIRE(held != nullptr);
        {
            const InsteadOfWaiting wait([&held, lets_go] {
                if (lets_go && held != nullptr) {
                    std::fclose(std::exchange(held, nullptr));
                }
                return lets_go;
            });
            p.go_on();
        }
        if (held != nullptr) {
            std::fclose(held);
        }
        CHECK(p.top() == (lets_go ? "choice-box" : "notice-box"));
        CHECK_FALSE(p.session.campaign);  // the map of before the victory is not opened
    }
}
#endif

TEST_CASE("campaign runs: after a wrong clock Go on asks which save of the map it is (needs MOO2_LBX_DIR)",
          "[app][campaign][runs][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const auto turn = [](StoryProgram& p) {
        const std::string error = app::end_turn(p.session);
        INFO(error);
        REQUIRE(error.empty());
    };
    for (const Language language : {Language::english, Language::german}) {
        const Folder folder("campaign-runs-which");
        const auto start = folder.saves() / "SAVE4.omsave", first = folder.saves() / "SAVE3.omsave",
                   second = folder.saves() / "SAVE10.omsave";
        decltype(save::SaveFile{}.header.stardate_x10) begins{};
        {
            StoryProgram p{dir, folder.saves(), language};
            p.start(test::sample_campaign("three-endings",
                                          {{"campaign.json", R"("title": "lamps.title",)",
                                            R"("title": "lamps.title", "date": 41200,)"}}));  // shown, never counted
            p.read();
            REQUIRE(app::save_to_slot(p.session, 4, "start").empty());
            begins = p.session.save->header.stardate_x10;
            turn(p);
            turn(p);
            REQUIRE(app::save_to_slot(p.session, 3, "one way").empty());
        }
        {  // another way from the same start, with other orders
            StoryProgram p{dir, folder.saves(), language};
            p.stack.request(app::open_saved_game(p.options, p.session, start));
            REQUIRE(p.session.save);
            REQUIRE(app::issue_command(p.session, {.player = 0, .order = sim::SetTaxRate{.percent = 20}}).ok());
            turn(p);
            REQUIRE(app::write_auto_save(p.session).empty());
        }
        test::make_older(start, std::chrono::minutes{30});
        test::make_older(first, std::chrono::minutes{20});
        const auto go_on = [&](int noes) {  // how the program stands after that many NOs and a YES
            auto p = std::make_unique<StoryProgram>(dir, folder.saves(), language);
            (void)list_of(*p);
            p->press(ui::Key::character, 'w');
            for (int i = 0; i <= noes && p->top() == "confirm-box"; ++i) {
                const auto* question = dynamic_cast<const ui::ConfirmBoxScreen*>(p->stack.top());
                REQUIRE(question != nullptr);
                CHECK(question->text().find(i == 0 ? "SAVE3" : "SAVE10") != std::string::npos);
                CHECK(question->text().find("4120") != std::string::npos);  // as in the list of the saves
                if (i < noes) {
                    p->press(ui::Key::escape);
                    continue;
                }
                p->press(ui::Key::character, 'j');
                if (p->top() == "confirm-box") {  // the letter of the player's data
                    p->press(ui::Key::character, 'y');
                }
            }
            return p;
        };
        {  // the clocks are right: the one written last, without a question, though the other one is further
            StoryProgram p{dir, folder.saves(), language};
            (void)list_of(p);
            p.press(ui::Key::character, 'w');
            REQUIRE(p.top() != "confirm-box");
            REQUIRE(p.session.save);
            CHECK(p.session.save->header.stardate_x10 == begins + 1);
        }
        test::make_older(second, std::chrono::minutes{60 * 24 * 365 * 26});  // an empty battery
        const auto yes = go_on(0);
        REQUIRE(yes->session.save);
        CHECK(yes->session.save->header.stardate_x10 == begins + 2);
        const auto other = go_on(1);
        REQUIRE(other->session.save);
        CHECK(other->session.save->header.stardate_x10 == begins + 1);
        // NO to both: he is in the list again, and nothing is loaded.
        const auto none = go_on(2);
        CHECK_FALSE(none->session.save);
        CHECK(none->top() == "campaign-list");
    }
}

TEST_CASE("campaign runs: a NO counts when Continue ends in another run (needs MOO2_LBX_DIR)",
          "[app][campaign][runs][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const Folder folder("campaign-runs-no-other");
    std::vector<fs::path> files;
    for (int run = 0; run < 2; ++run) {
        StoryProgram p{dir, folder.saves()};
        p.start(test::sample_campaign());
        p.read();
        REQUIRE(app::write_auto_save(p.session).empty());
        p.end_map("won");
        p.read();
        REQUIRE(p.top() == "choice-box");
        if (run == 0) {
            files = run_files(folder.saves());
        }
    }
    REQUIRE(files.size() == 1);
    REQUIRE(run_files(folder.saves()).size() == 2);
    test::make_older(files.front(), std::chrono::minutes{-60 * 24 * 365});  // the clock was a year ahead
    test::make_older(folder.saves() / "SAVE10.omsave", std::chrono::minutes{2});
    const std::string no = [&] {
        const StoryProgram p{dir, folder.saves()};
        const auto runs = app::stored_runs(p.session);
        const auto asked = std::ranges::find_if(runs, [](const app::StoredRun& r) { return r.file.last().again == 0; });
        REQUIRE(asked != runs.end());
        return app::no_to_run(*asked);
    }();
    for (const bool first : {true, false}) {
        CAPTURE(first);
        StoryProgram p{dir, folder.saves()};
        p.go_on();
        REQUIRE((p.top() == "confirm-box") == first);
        if (first) {
            p.press(ui::Key::escape);
        }
        CHECK(p.top() == "choice-box");
        CHECK(p.session.options.declined_states.find(no) != std::string::npos);
        REQUIRE(p.session.campaign_way);
        CHECK(p.session.campaign_way->file.last().again == 1);
    }
}

TEST_CASE("campaign runs: the story behind a map has its date, also when it goes on from the file (needs MOO2_LBX_DIR)",
          "[app][campaign][runs][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const auto package = test::sample_campaign(
        "three-endings", {{"campaign.json", R"("title": "lamps.title",)", R"("title": "lamps.title", "date": 41200,)"},
                          {"text/en.json", R"("retreat.text": ")", R"("retreat.text": "Day {date}. )"},
                          {"text/de.json", R"("retreat.text": ")", R"("retreat.text": "Tag {date}. )"}});
    for (const Language language : {Language::english, Language::german}) {
        const Folder folder("campaign-runs-date");
        const std::string day = language == Language::german ? "Tag 4120" : "Day 4120";
        std::string told;
        {
            StoryProgram p{dir, folder.saves(), language};
            p.start(package);
            p.read();
            for (int n = 0; n < 2; ++n) {
                const std::string error = app::end_turn(p.session);
                INFO(error);
                REQUIRE(error.empty());
            }
            p.session.pending_reports.clear();
            p.session.pending_news.clear();
            p.end_map("lost");
            while (p.tells() && p.box().find(day) == std::string::npos) {
                p.read(1);
            }
            told = p.box();
            CHECK(told.find(day) != std::string::npos);
        }
        StoryProgram p{dir, folder.saves(), language};
        p.go_on();
        CHECK(p.box() == told);
    }
}

namespace {

// The sample with talks, which begins with a choice before its map; the story behind it asks twice.
std::shared_ptr<const campaign::Package> talks_first() {
    return test::sample_campaign(
        "the-visitors",
        {{"campaign.json", R"("start": "evening")", R"("start": "door")"},
         {"campaign.json", R"("nodes": [)",
          R"("nodes": [{"id": "door", "kind": "choice", "title": "evening.title", "at": [0, 0], "text": "guest.one",
              "options": [{"id": "in", "text": "guest.why", "to": "morning"},
                          {"id": "out", "text": "guest.out", "to": "evening"}]},)"},
         {"campaign.json", R"("steps": [{ "show": "scene", "scene": "farewell" }])",
          R"("steps": [{ "show": "scene", "scene": "farewell" }, { "show": "scene", "scene": "adviser" }])"}});
}

}  // namespace

TEST_CASE("campaign runs: who leaves a story after an answer reads that he can go on (needs MOO2_LBX_DIR)",
          "[app][campaign][runs][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const Folder folder("campaign-runs-leave-talk");
    StoryProgram p{dir, folder.saves()};
    p.start(talks_first());
    p.read();
    p.choose(0);
    p.read();
    p.choose(0);  // the lamp stays: a variable of the story changes
    p.read();
    REQUIRE(p.top() == "choice-box");
    p.press(ui::Key::escape);
    const auto* question = dynamic_cast<const ui::ConfirmBoxScreen*>(p.stack.top());
    INFO("on top: " << p.top());
    REQUIRE(question != nullptr);
    CHECK(question->text().find("later") != std::string::npos);
    CHECK(question->text().find("Nothing is saved") == std::string::npos);
    p.press(ui::Key::character, 'y');
    REQUIRE(p.top() == "main-menu");
    p.go_on();
    REQUIRE(p.session.campaign_way);
    CHECK(p.session.campaign_way->file.last().station == "morning");
}

TEST_CASE("campaign runs: another answer in the story behind an old save leads the run there (needs MOO2_LBX_DIR)",
          "[app][campaign][runs][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const Folder folder("campaign-runs-other-answer");
    const auto lamp_stays = [](const StoryProgram& p) {
        const auto runs = app::stored_runs(p.session);
        REQUIRE(runs.size() == 1);
        CHECK(runs.front().file.last().station == "end");
        return runs.front().file.last().variables.back() != 0;
    };
    {
        StoryProgram p{dir, folder.saves()};
        p.start(test::sample_campaign("the-visitors"));
        p.read();
        p.choose(1);  // no question before the map
        p.read();
        REQUIRE(p.top() == "galaxy-map");
        const std::string error = app::end_turn(p.session);
        INFO(error);
        REQUIRE(error.empty());
        p.session.pending_reports.clear();
        p.end_map_as([](sim::MissionState& state) {
            state.scenes.clear();
            state.result = "won";
        });
        REQUIRE(app::save_to_slot(p.session, 3, "won").empty());
        p.read();
        p.choose(0);
        p.read(1);
        CHECK(lamp_stays(p));
    }
    test::make_older(folder.saves() / "SAVE3.omsave", std::chrono::minutes{5});
    for (const std::size_t answer : {std::size_t{1}, std::size_t{0}}) {
        CAPTURE(answer);
        StoryProgram p{dir, folder.saves()};
        p.stack.request(app::open_saved_game(p.options, p.session, folder.saves() / "SAVE3.omsave"));
        for (int n = 0; n < 10 && p.top() == "galaxy-map"; ++n) {
            p.stack.tick();
        }
        p.read();
        REQUIRE(p.top() == "choice-box");
        p.choose(answer);
        p.read(1);
        CHECK(lamp_stays(p) == (answer == 0));
        p.read();
        CHECK(app::stored_runs(p.session).front().file.finished);
    }
}

namespace {
// A campaign with two sequences without a word that lead to each other and that no way from the start reaches.
std::shared_ptr<const campaign::Package> with_ring() {
    const auto silent = [](const std::string& id, const std::string& to) {
        return R"({ "id": ")" + id + R"(", "kind": "sequence", "title": "first.title",
"steps": [{ "show": "text", "when": { "is": "flag", "variable": "met" }, "text": "title" }], "links": [{ "to": ")" +
               to + "\" }] },\n";
    };
    const auto package = campaign::open_package(
        test::small_files(test::with(test::small_campaign(), "{ \"id\": \"good\"",
                                     silent("one", "two") + silent("two", "one") + "{ \"id\": \"good\"")));
    INFO((package ? std::string{} : campaign::sentences_of(package.error())));
    REQUIRE(package.has_value());
    return *package;
}

// The box on top without its line breaks, which stand where the letters of the data want them.
std::string said(StoryProgram& p) {
    std::string out = p.box();
    std::ranges::replace(out, '\n', ' ');
    return out;
}
}  // namespace

TEST_CASE("campaign runs: a run beside the story is refused with a reason, not an empty window (needs MOO2_LBX_DIR)",
          "[app][campaign][runs][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const auto package = with_ring();
    for (const Language language : {Language::english, Language::german}) {
        const bool german = language == Language::german;
        INFO((german ? "de" : "en"));
        const std::string reason = german ? "kann die Kampagne dieses Laufs nicht mehr" : "cannot play the campaign";
        const Folder folder("campaign-runs-beside");
        campaign::Run run = campaign::start_run(*package, campaign::Level::normal, 7);
        run.station = "one";
        const campaign::RunFile file{
            .ruler = "Somebody", .entrances = {{.run = run}}, .files = campaign::pack_files(package->files)};
        const auto bytes = campaign::write_run_file(file);
        fs::create_directories(folder.saves());
        std::ofstream(folder.saves() / "RUN-0000000000000001.omrun", std::ios::binary)
            .write(reinterpret_cast<const char*>(bytes.data()),  // NOLINT(*-reinterpret-cast)
                   static_cast<std::streamsize>(bytes.size()));

        StoryProgram p{dir, folder.saves(), language};
        REQUIRE(list_of(p).rows().size() == 1);
        const std::string list = p.top();
        p.press(ui::Key::character, 's');
        INFO(p.box());
        REQUIRE(p.top() == "titled-box");
        CHECK(said(p).find(reason) != std::string::npos);
        p.press(ui::Key::enter);
        CHECK(p.top() == list);            // the list stays below
        p.press(ui::Key::character, 'w');  // Go on
        CHECK(said(p).find(reason) != std::string::npos);

        // Past the checks: the guard against a story that goes round.
        StoryProgram q{dir, folder.root / "other", language};
        q.stack.request(app::enter_campaign_station(q.options, q.session, package, run, {}));
        INFO(q.box());
        CHECK(q.top() == "titled-box");
        CHECK(said(q).find(german ? "im Kreis" : "goes round in a circle") != std::string::npos);
    }
}

TEST_CASE("campaign runs: the names of a map outlive a restart at every station behind it (#2361, needs MOO2_LBX_DIR)",
          "[app][campaign][runs][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const std::string named = "<{player_race}|{empire:neighbour}|{place:pier}> ";
    // The way: the map is lost, then come a story, a choice and an ending.
    std::vector<test::Replaced> changes{
        {"campaign.json", R"("briefing": { "pages": [{ "text": "lamps.briefing" }] },)",
         R"("places": [{ "id": "pier", "star": 2 }], "briefing": { "pages": [{ "text": "lamps.briefing" }] },)"},
        {"campaign.json", R"("seed": "random")", R"("seed": 7)"},  // a place names a star, so the stars stay
        {"campaign.json", R"("to": "dawn")", R"("to": "harbour")"}};
    for (const std::string file : {"text/en.json", "text/de.json"}) {
        for (const std::string text : {"retreat.text", "crossing.text", "harbour.text"}) {
            changes.push_back({file, "\"" + text + "\": \"", "\"" + text + "\": \"" + named});
        }
    }
    const auto package = test::sample_campaign("three-endings", changes);
    // The names in the box on top, after the boxes before it are read.
    const auto names = [](StoryProgram& p) {
        for (int n = 0; n < 20; ++n) {
            const auto* choice = dynamic_cast<const ui::ChoiceBoxScreen*>(p.stack.top());
            // In plain words: the fonts of some languages have letters at the codes of these signs (#2849).
            std::string text = app::data_name(p.session, choice != nullptr ? choice->words().text : p.box());
            if (const std::size_t from = text.find('<'); from != std::string::npos) {
                std::ranges::replace(text, '\n', ' ');
                return text.substr(from, text.find('>') - from);
            }
            p.read(1);
        }
        return std::string{"no names were told"};
    };
    for (const Language language : {Language::english, Language::german}) {
        std::vector<std::string> whole, parted;
        for (const bool stops : {false, true}) {
            const Folder folder("campaign-runs-names");
            auto p = std::make_unique<StoryProgram>(dir, folder.saves(), language);
            std::vector<std::string>& told = stops ? parted : whole;
            const auto tell = [&] {
                told.push_back(names(*p));
                REQUIRE(told.back() != "no names were told");  // else it has read past the end of the campaign
                if (stops) {                                   // ends hard here, and another one goes on
                    p = std::make_unique<StoryProgram>(dir, folder.saves(), language);
                    p->go_on();
                    CHECK(names(*p) == told.back());
                }
            };
            p->start(package);
            p->read();
            p->end_map("lost");
            tell();
            p->read();
            REQUIRE(p->top() == "choice-box");
            tell();
            p->choose(0);
            tell();
        }
        CHECK(whole == parted);
        REQUIRE(whole.size() == 3);
        INFO(whole[2]);
        CHECK(whole[0] == whole[2]);
        CHECK_FALSE(whole[2].ends_with("|2"));             // the star has its name
        CHECK_FALSE(whole[2].starts_with("<|"));           // the player a people
        CHECK(whole[2].find("|1|") == std::string::npos);  // and so has the other empire
    }
}

TEST_CASE("campaign runs: a message open before the first turn comes again after a load (#2362, needs MOO2_LBX_DIR)",
          "[app][campaign][saves][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const Folder folder("campaign-runs-first-message");
    // Reads up to the next box of the program over the map.
    const auto next_notice = [](StoryProgram& p) {
        for (int n = 0; n < 40 && p.top() != "notice-box"; ++n) {
            if (p.top() == "galaxy-map") {
                p.stack.tick();
            } else {
                p.read(1);
            }
        }
        INFO(p.top());
        const auto* box = dynamic_cast<const ui::NoticeBoxScreen*>(p.stack.top());
        REQUIRE(box != nullptr);
        return box->text();
    };
    // A press that comes in the moment the box opens does nothing.
    const auto close = [](StoryProgram& p) {
        const ui::Screen* const box = p.stack.top();
        for (int n = 0; n < 3 && p.stack.top() == box; ++n) {
            p.press(ui::Key::enter);
        }
        CHECK(p.stack.top() != box);
    };
    const auto waiting = [](const StoryProgram& p) {
        const auto windows = app::parse_waiting_windows(app::waiting_window_lines(p.session));
        return windows.empty() ? std::vector<std::string>{} : windows.front().reports;
    };
    const std::vector<std::string> both{"the first message", "the second message"};
    StoryProgram p{dir, folder.saves()};
    p.start(test::sample_campaign("one-map"));
    REQUIRE(p.session.campaign);
    p.session.pending_reports = both;  // as an answer before the briefing leaves them
    CHECK(next_notice(p) == both[0]);
    CHECK(waiting(p) == both);
    REQUIRE(app::save_to_slot(p.session, 3, "open").empty());

    StoryProgram q{dir, folder.saves()};
    auto map = app::load_into_session(q.options, q.session, app::game_save_path(q.session, folder.saves(), "SAVE3"));
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map.has_value());
    q.stack.reset(std::move(*map));
    CHECK(next_notice(q) == both[0]);
    close(q);
    CHECK(next_notice(q) == both[1]);
    CHECK(waiting(q) == std::vector<std::string>{both[1]});
    close(q);
    for (int n = 0; n < 5 && q.top() == "galaxy-map"; ++n) {
        q.stack.tick();
    }
    CHECK(waiting(q).empty());
}

TEST_CASE("campaign runs: two players at one computer see whose run it is (#2367, needs MOO2_LBX_DIR)",
          "[app][campaign][runs][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const Folder folder("campaign-runs-two");
    StoryProgram p{dir, folder.saves()};
    p.start(test::sample_campaign());
    p.read();
    p.end_map("won", true);
    p.read();
    std::vector<app::StoredRun> runs = app::stored_runs(p.session);
    REQUIRE(runs.size() == 1);
    runs.push_back(runs.front());
    const auto titles = [&] {
        p.stack.request(app::open_stations(p.options, p.session, runs));
        const auto* screen = dynamic_cast<const ui::CampaignStationsScreen*>(p.stack.top());
        REQUIRE(screen != nullptr);
        std::vector<std::string> out;
        for (const ui::StationRow& row : screen->rows()) {
            out.push_back(row.title);
        }
        p.press(ui::Key::escape);
        return out;
    };
    const std::vector<std::string> alone = titles();
    runs[0].file.ruler = "Ada";
    runs[1].file.ruler = "Bo";
    const std::vector<std::string> named = titles();
    REQUIRE(named.size() == alone.size());
    REQUIRE(named.size() % 2 == 0);
    for (std::size_t i = 0; i < named.size(); ++i) {
        CHECK(named[i] == (i < named.size() / 2 ? "Ada, " : "Bo, ") + alone[i]);
    }
}

TEST_CASE("campaign runs: a run that is refused is not promised an end in the list (#2429, needs MOO2_LBX_DIR)",
          "[app][campaign][runs][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const Folder folder("campaign-runs-refused");
    {
        StoryProgram p{dir, folder.saves()};
        p.start(test::sample_campaign());  // not in the folder of the campaigns
        p.read();
        p.end_map("won");
        p.read();
    }
    const std::vector<fs::path> files = run_files(folder.saves());
    REQUIRE(files.size() == 1);
    const auto summary = [&](Language language) {
        StoryProgram p{dir, folder.saves(), language};
        const auto& rows = list_of(p).rows();
        REQUIRE(rows.size() == 1);
        return rows.front().summary;
    };
    CHECK(summary(Language::english).find("to its end") != std::string::npos);
    CHECK(summary(Language::german).find("zu Ende spielen") != std::string::npos);
    // The same run with files that are no campaign.
    const std::string bytes = content_of(files.front());
    auto run = campaign::read_run_file(std::vector<std::uint8_t>(bytes.begin(), bytes.end()));
    REQUIRE(run.has_value());
    run->files = {1, 2, 3};
    const std::vector<std::uint8_t> refused = campaign::write_run_file(*run);
    std::ofstream(files.front(), std::ios::binary) << std::string(refused.begin(), refused.end());
    CHECK(summary(Language::english).find("cannot play the campaign of this run") != std::string::npos);
    CHECK(summary(Language::german).find("nicht mehr spielen") != std::string::npos);
    // Beside another run of it that can go on the promise is right, whichever was played last.
    const fs::path other = folder.saves() / "RUN-OTHER.omrun";
    std::ofstream(other, std::ios::binary) << bytes;
    CHECK(summary(Language::english).find("to its end") != std::string::npos);
    test::make_older(other, std::chrono::minutes{5});
    CHECK(summary(Language::english).find("to its end") != std::string::npos);
    {  // and Go on keeps it
        StoryProgram p{dir, folder.saves()};
        CHECK(list_of(p).rows().front().stands.starts_with("Choice: "));
        p.press(ui::Key::character, 'w');
        CHECK(p.top() == "choice-box");
    }
    // Played to its end there is nothing to go on with.
    fs::remove(files.front());
    auto over = campaign::read_run_file(std::vector<std::uint8_t>(bytes.begin(), bytes.end()));
    REQUIRE(over.has_value());
    over->finished = true;
    const std::vector<std::uint8_t> ended = campaign::write_run_file(*over);
    std::ofstream(other, std::ios::binary) << std::string(ended.begin(), ended.end());
    CHECK(summary(Language::english).find("You have played it to its end") != std::string::npos);
    CHECK(summary(Language::german).find("Du hast sie zu Ende gespielt") != std::string::npos);
    CHECK(summary(Language::english).find("What else you have begun") == std::string::npos);
    // Beside it one that is not at its end and does not open: "Go on" is offered for it, so the text names it (#2476).
    std::ofstream(files.front(), std::ios::binary) << std::string(refused.begin(), refused.end());
    CHECK(summary(Language::english).find("You have played it to its end") != std::string::npos);
    CHECK(summary(Language::english).find("What else you have begun cannot be played any more") != std::string::npos);
    CHECK(summary(Language::german).find("Was du sonst noch begonnen hast, kann diese Version") != std::string::npos);
    {
        StoryProgram p{dir, folder.saves()};
        CHECK_FALSE(list_of(p).rows().front().stands.empty());
    }
}

TEST_CASE("campaign runs: whether a won map offers to stay is what its author says (#2444, needs MOO2_LBX_DIR)",
          "[app][campaign][runs][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const test::Replaced soon{"campaign.json", R"("when": { "is": "owns_systems", "who": "you", "count": 3 },)",
                              R"("when": { "is": "turn_reached", "turn": 1 },)"};
    const test::Replaced campaign{"campaign.json", R"("start": "letter",)", R"("start": "letter", "play_on": false,)"};
    const test::Replaced map{"campaign.json", R"("title": "lamps.title",)",
                             R"("title": "lamps.title", "play_on": true,)"};
    struct Case {
        std::vector<test::Replaced> changes;
        bool asks;
    };
    for (const Case& c : std::vector<Case>{{{soon}, true}, {{soon, campaign}, false}, {{soon, campaign, map}, true}}) {
        for (const Language language : {Language::english, Language::german}) {
            CAPTURE(c.asks, c.changes.size(), language == Language::german);
            const Folder folder("campaign-runs-stay");
            // The question after the victory, or the choice of the story behind the map.
            const auto title = [](StoryProgram& p) {
                p.read();
                const auto* box = dynamic_cast<const ui::ChoiceBoxScreen*>(p.stack.top());
                INFO(p.top());
                REQUIRE(box != nullptr);
                return box->words().title;
            };
            const std::string victory = language == Language::german ? "Sieg" : "Victory";
            {
                StoryProgram p{dir, folder.saves(), language};
                p.start(test::sample_campaign("three-endings", c.changes));
                p.read();
                const std::string error = app::end_turn(p.session);
                INFO(error);
                REQUIRE(error.empty());
                REQUIRE(app::campaign_map_ended(p.session));
                p.show_end();
                CHECK((title(p) == victory) == c.asks);
            }
            // It ends hard there; another program goes on.
            StoryProgram p{dir, folder.saves(), language};
            p.go_on();
            CHECK((title(p) == victory) == c.asks);
        }
    }
}

TEST_CASE("campaign runs: Continue asks nothing of a campaign that was read to its end (#2445, needs MOO2_LBX_DIR)",
          "[app][campaign][runs][data]") {
    const std::string dir = data_folder();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    // Slot 10 holds the map in the middle, or the question behind its end.
    for (const bool asked : {false, true}) {
        CAPTURE(asked);
        const Folder folder("campaign-runs-over");
        const auto question = [](StoryProgram& p) {
            REQUIRE(p.top() == "main-menu");
            REQUIRE(app::main_menu_saves(p.session).can_continue);
            p.stack.request(app::continue_game(p.options, p.session));
            const auto* box = dynamic_cast<const ui::ConfirmBoxScreen*>(p.stack.top());
            INFO(p.top());
            REQUIRE(box != nullptr);
            return box->text();
        };
        StoryProgram p{dir, folder.saves()};
        p.start(test::sample_campaign());
        p.read();
        REQUIRE(app::write_auto_save(p.session).empty());
        test::make_older(folder.saves() / "SAVE10.omsave", std::chrono::minutes{2});
        p.end_map_as([asked](sim::MissionState& state) {
            state.result = "won";
            state.goals[0].state = sim::GoalState::reached;
            state.play_on = asked ? sim::PlayOn::offered : sim::PlayOn::none;
        });
        p.read();
        if (asked) {
            p.choose(0);  // on with the story
            p.read();
        }
        p.choose(0);
        p.read();
        REQUIRE(p.top() == "main-menu");
        REQUIRE(app::stored_runs(p.session).front().file.finished);
        // In the same program, and a NO leads back to the menu.
        CHECK(question(p).find("to its end") != std::string::npos);
        p.press(ui::Key::character, 'n');
        CHECK(p.top() == "main-menu");
        // In a new one, in German; a YES loads the map.
        StoryProgram q{dir, folder.saves(), Language::german};
        CHECK(question(q).find("zu Ende") != std::string::npos);
        q.press(ui::Key::character, 'y');
        REQUIRE(q.session.campaign);
        CHECK(q.session.campaign->run.station == "lamps");
        // Played on there the run is not over any more, and nothing is asked.
        if (!asked) {
            q.read();
            const std::string error = app::end_turn(q.session);
            INFO(error);
            REQUIRE(error.empty());
            REQUIRE(app::write_closing_save(q.session).empty());
            StoryProgram r{dir, folder.saves()};
            r.go_on();
            CHECK(r.top() != "confirm-box");
            CHECK(r.session.campaign);
        }
    }
}
