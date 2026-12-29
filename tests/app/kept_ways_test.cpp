// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// When a state lies on the way to another one (docs/design/kept-games.md "On the way"): branches and attempts of a
// campaign (#1575), and players who save, load, branch and change games at random. Synthetic games only.
#include <algorithm>
#include <array>
#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "../campaign/campaign_support.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/kept_games.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/campaign/run.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "running_game.hpp"

using namespace openmoo2;
using namespace openmoo2::test::saves;
namespace fs = std::filesystem;

namespace {

constexpr int kFirstDate = 35000;

// One moment of a game: what a save holds of it, as far as the ways go.
struct Moment {
    int game = 0;                        // where its first star stands
    std::optional<campaign::Run> run{};  // of a campaign
    int date = kFirstDate;
    std::vector<std::string> orders{};
    [[nodiscard]] std::size_t maps() const { return run ? run->results.size() : 0; }
    [[nodiscard]] int turns() const { return date - kFirstDate; }
    friend bool operator==(const Moment&, const Moment&) = default;
};

int date_of_order(const std::string& order) {
    return std::stoi(order);
}

// The moment just before this one on the same map, one order or one turn back; nothing at its start.
std::optional<Moment> before(Moment m) {
    if (!m.orders.empty() && date_of_order(m.orders.back()) == m.date) {
        m.orders.pop_back();
        return m;
    }
    if (m.date == kFirstDate) {
        return std::nullopt;
    }
    --m.date;
    return m;
}

// Whether `a` was passed when `b` was played, found by going back from `b` step by step.
bool passed(const Moment& a, const Moment& b) {
    if (a.game != b.game || a.run != b.run) {
        return false;
    }
    for (std::optional<Moment> m = b; m; m = before(*m)) {
        if (*m == a) {
            return true;
        }
    }
    return false;
}

campaign::Run run_at(std::string station, int attempt, std::vector<campaign::MapResult> results = {}) {
    campaign::Run run{
        .campaign = "story", .version = "1", .sha256 = std::string(64, 'a'), .seed = 5, .station = std::move(station)};
    run.attempts = attempt;
    run.results = std::move(results);
    return run;
}

const std::string kFiller = "35000 " + std::string(4000, 'x');

// A folder of saves and a program that plays any moment.
struct Player {
    Game g;
    std::shared_ptr<const campaign::Package> package{};
    Moment now{};
    fs::file_time_type clock = fs::file_time_type::clock::now() - std::chrono::hours(5000);
    std::set<fs::file_time_type> times{};   // that the clock has given
    std::map<std::string, Moment> known{};  // by the bytes of a file, so none is read twice
    fs::file_time_type entered{};           // when the running game was opened
    bool cut = false;                       // the journals lost their oldest orders, so nobody can compare them
    std::string map_result{};               // the map has ended so, and its box is still open

    explicit Player(const std::string& name) : g(running_game(name, save::SidecarMode::modern)) {
        auto opened = campaign::open_package(test::small_files(test::small_campaign()));
        REQUIRE(opened.has_value());
        package = *opened;
        fs::create_directories(g.root);
    }

    // The session stands at `now`.
    void show() {
        auto game = std::make_shared<save::SaveFile>(*g.session.save);
        game->header.stardate_x10 = static_cast<std::uint16_t>(now.date);
        game->header.description = "played";
        game->stars[0].x = static_cast<std::uint16_t>(1000 + now.game);
        g.session.save = game;
        g.session.journal = now.orders;
        if (cut) {  // longer than a save holds
            g.session.journal.insert(g.session.journal.begin(), 300, kFiller);
        }
        g.session.campaign.reset();
        if (now.run) {
            auto campaign = std::make_shared<app::CampaignGame>();
            campaign->package = package;
            campaign->run = *now.run;
            campaign->state.result = map_result;
            g.session.campaign = campaign;
        }
    }
    // Another game or map in the program, or one that was loaded from `file`.
    void enter(Moment moment, const fs::path& file = {}) {
        now = std::move(moment);
        entered = clock;
        g.session.own_files = std::make_shared<app::OwnFiles>();
        if (!file.empty()) {
            g.session.own_files->loaded_at = app::written_at(file);
        }
        show();
    }
    void order(const std::string& what) {
        now.orders.push_back(std::to_string(now.date) + " order " + what);
        show();
    }
    void turn() {
        ++now.date;
        show();
    }
    // After a saving: an hour later by a clock that no file system rounds.
    void tick() {
        clock += std::chrono::hours(1);
        times.insert(clock);
        for (const auto& e : fs::directory_iterator(g.root)) {
            if (!times.contains(fs::last_write_time(e.path()))) {
                fs::last_write_time(e.path(), clock);
            }
        }
    }
    void save_in(int slot) {
        const std::string error =
            slot == 10 ? app::write_auto_save(g.session) : app::save_to_slot(g.session, slot, "mine");
        INFO(error);
        REQUIRE(error.empty());
        tick();
    }
    Moment read(const fs::path& file) {
        std::string bytes = bytes_of(file);
        if (const auto found = known.find(bytes); found != known.end()) {
            return found->second;
        }
        const auto save = save::load_save_with_sidecar(file);
        INFO(file.string());
        REQUIRE(save.has_value());
        REQUIRE(save->sidecar.has_value());
        Moment out{.game = save->save.stars[0].x - 1000,
                   .date = save->save.header.stardate_x10,
                   .orders = save->sidecar->journal};
        if (!save->sidecar->campaign_run.empty()) {
            auto run = campaign::parse_run(save->sidecar->campaign_run);
            REQUIRE(run.has_value());
            out.run = *run;
        }
        std::erase(out.orders, kFiller);
        known.emplace(std::move(bytes), out);
        return out;
    }
    std::map<fs::path, Moment> files() {
        std::map<fs::path, Moment> out;
        for (const auto& e : fs::directory_iterator(g.root)) {
            out.emplace(e.path(), read(e.path()));
        }
        return out;
    }
    bool in_a_file(const Moment& m) {
        return std::ranges::any_of(files(), [&](const auto& f) { return f.second == m; });
    }
};

campaign::MapResult won(std::string station, int points) {
    return {.station = std::move(station), .result = "won", .turns = 40, .points = points};
}

// A moment of the running map with an order in every fifth turn.
Moment at(campaign::Run run, int turns, const std::string& way = "a") {
    Moment out{.run = std::move(run), .date = kFirstDate + turns};
    for (int k = 0; k < turns; k += 5) {
        out.orders.push_back(std::to_string(kFirstDate + k) + " order " + way);
    }
    return out;
}

// What is lost with a state when another one stays: the maps, then the turns since the two went different ways.
using Cost = std::pair<std::size_t, int>;
Cost cost_beside(const Moment& s, const Moment& other, bool cut) {
    Cost out{0, s.turns()};
    if (s.run && other.run) {
        std::size_t same = 0;
        while (same < std::min(s.maps(), other.maps()) && s.run->results[same] == other.run->results[same]) {
            ++same;
        }
        out.first = s.maps() - same;
    }
    if (!cut && s.run == other.run) {
        for (std::optional<Moment> m = s; m; m = before(*m)) {
            if (passed(*m, other)) {
                out.second = s.date - m->date;
                break;
            }
        }
    }
    return out;
}

// A state of a file and when it was written.
struct Written {
    Moment moment{};
    fs::file_time_type time{};
};

// Whether the attempt of `s` ended its map and the story went on from there to `other`.
bool went_on(const Moment& s, const Moment& other) {
    return s.run && other.run && other.maps() > s.maps() &&
           std::equal(s.run->results.begin(), s.run->results.end(), other.run->results.begin()) &&
           other.run->results[s.maps()].station == s.run->station &&
           other.run->results[s.maps()].attempts == s.run->attempts && other.run->results[s.maps()].turns >= s.turns();
}
// Whether a later attempt at the map got as far as `s`.
bool replaced(const Moment& s, const Moment& other) {
    if (!s.run || !other.run || s.run->attempts >= other.run->attempts || s.date > other.date) {
        return false;
    }
    campaign::Run same = *s.run;
    same.attempts = other.run->attempts;
    return same == *other.run;
}

// What it costs when `s` goes and `rest` stay; an attempt that others replaced is worth less than anything else.
std::pair<bool, Cost> cost_of(const Moment& s, const std::vector<Moment>& rest, bool cut) {
    std::optional<Cost> least;
    bool again = false, ended = false;
    for (const Moment& other : rest) {
        const Cost cost = cost_beside(s, other, cut);
        least = least ? std::min(*least, cost) : cost;
        again = again || replaced(s, other);
        ended = ended || went_on(s, other);
    }
    return {ended || !again, least.value_or(Cost{})};
}

// Whether the documented rule says that `a` lies on the way to `b`. Without orders only a state of the same date; the
// very same state is kept once, with the time of the file that was kept first.
bool covers(const Written& b, const Written& a, bool cut) {
    return cut ? a.moment.game == b.moment.game && a.moment.run == b.moment.run && a.moment.date == b.moment.date &&
                     (a.time <= b.time || a.moment == b.moment)
               : passed(a.moment, b.moment);
}

}  // namespace

TEST_CASE("kept games: without all orders a campaign's own automatic saves are no other ways (#2075)",
          "[app][saves][kept][campaign]") {
    Player p("openmoo2-kept-own-saves");
    p.cut = true;
    const fs::path ten = p.g.root / "SAVE10.omsave";
    // Two real ways of the map, and the one he goes on with.
    for (const int turns : {12, 15}) {
        p.enter(at(run_at("map-a", 1, {}), turns));
        p.save_in(turns == 12 ? 3 : 10);
        if (turns == 12) {
            fs::rename(p.g.root / "SAVE3.omsave", p.g.root / "KEPT1.omsave");
        }
    }
    p.enter(at(run_at("map-a", 1, {}), 40));
    p.save_in(10);
    const auto kept = [&] {
        std::vector<int> out;
        for (const auto& [file, moment] : p.files()) {
            if (app::is_kept_game(file)) {
                out.push_back(moment.turns());
            }
        }
        std::ranges::sort(out);
        return out;
    };
    p.enter(p.read(ten), ten);
    p.turn();
    p.save_in(10);
    const std::vector<int> first = kept();
    CHECK(first == std::vector<int>{12, 15, 40});  // nothing was loaded before 40, so 15 is no state of that session
    for (int save = 0; save < 6; ++save) {
        for (int turn = 0; turn < 4; ++turn) {
            p.turn();
        }
        p.save_in(10);
        CHECK(kept() == first);
    }
    // What another program puts there meanwhile is still another way: the file is known, its bytes are not.
    const auto memory = p.g.session.own_files;
    const Moment here = p.now;
    p.enter(at(run_at("map-a", 1, {}), 64), ten);  // the other program
    p.save_in(10);
    const std::size_t before = kept().size();
    p.g.session.own_files = memory;
    p.now = here;
    p.turn();
    p.save_in(10);
    CHECK(kept().size() == before + 1);
}

TEST_CASE("kept games: without all orders another program's state is kept, also when nothing was loaded (#2075)",
          "[app][saves][kept][campaign]") {
    for (const bool campaign : {true, false}) {
        INFO("campaign: " << campaign);
        Player p("openmoo2-kept-other-program");
        p.cut = true;
        const fs::path ten = p.g.root / "SAVE10.omsave";
        const auto after = [&](int turns) {
            return campaign ? at(run_at("map-a", 1, {}), turns) : Moment{.game = 1, .date = kFirstDate + turns};
        };
        const auto kept = [&](int turns) {
            return std::ranges::count_if(p.files(), [&](const auto& file) {
                return app::is_kept_game(file.first) && file.second.turns() == turns;
            });
        };
        p.enter(after(60));  // a new map: nothing was loaded
        p.save_in(10);
        const auto memory = p.g.session.own_files;
        p.enter(after(62), ten);  // the other program loads it and plays on
        p.save_in(10);
        p.enter(after(64));
        p.g.session.own_files = memory;
        p.save_in(10);
        CHECK(kept(62) == 1);
        p.enter(after(68));
        p.g.session.own_files = memory;
        p.save_in(10);
        CHECK(kept(62) == 1);
        CHECK(kept(64) == 0);  // its own
    }
}

TEST_CASE("kept games: another branch of a campaign is a way of its own (#1575)", "[app][saves][kept][campaign]") {
    Player p("openmoo2-kept-branch");
    const Moment c = at(run_at("map-c", 1, {won("map-a", 10)}), 60);
    SECTION("behind an attempt at the other branch") {
        p.enter(c);
        p.save_in(10);
        p.enter(at(run_at("map-b", 1, {won("map-a", 90)}), 1));
        p.save_in(10);
        const Moment again = at(run_at("map-b", 2, {won("map-a", 90)}), 20);
        p.enter(again);
        p.save_in(10);
        p.enter({.game = 7, .date = kFirstDate + 30});
        p.save_in(10);
        CHECK(p.in_a_file(c));
        CHECK(p.in_a_file(again));
    }
    SECTION("in a slot the player clicks") {
        p.enter(c);
        p.save_in(5);
        p.enter(at(run_at("map-b", 2, {won("map-a", 90)}), 70));
        p.save_in(5);
        CHECK(p.in_a_file(c));
    }
    SECTION("the same map, reached with other points or variables") {
        for (const bool points : {true, false}) {
            const Moment first = at(run_at("map-b", 1, {won("map-a", 10)}), 0);
            campaign::Run other = run_at("map-b", 1, {won("map-a", points ? 90 : 10)});
            if (!points) {
                other.variables = {1};
            }
            p.enter(first);
            p.save_in(5);
            p.enter(at(other, 12));
            p.save_in(5);
            CHECK(p.in_a_file(first));
        }
    }
    SECTION("the first attempt, played on from an older save after the second one had begun") {
        const Moment second = at(run_at("map-b", 2), 5);
        p.enter(second);
        p.save_in(3);
        const Moment first = at(run_at("map-b", 1), 90);
        p.enter(first);
        p.save_in(10);
        p.enter(second, p.g.root / "SAVE3.omsave");
        p.turn();
        p.save_in(10);
        CHECK(p.in_a_file(first));
    }
    SECTION("the same way and attempt played on: nothing to keep") {
        p.enter(c);
        p.save_in(10);
        p.turn();
        p.save_in(10);
        CHECK(app::kept_files(p.g.root).empty());
    }
}

TEST_CASE("kept games: of six ways a lost attempt goes first (#1575)", "[app][saves][kept][campaign]") {
    Player p("openmoo2-kept-attempts");
    const Moment end_of_first = at(run_at("map-a", 1), 30);
    p.enter(end_of_first);
    p.save_in(10);
    // Eight attempts at the second map, each lost a little later: the end of the first map stays all the same.
    for (int attempt = 1; attempt <= 8; ++attempt) {
        p.enter(at(run_at("map-b", attempt, {won("map-a", 10)}), 50 + attempt));
        p.save_in(10);
    }
    CHECK(app::kept_files(p.g.root).size() == app::kStatesOfGame);
    CHECK(p.in_a_file(end_of_first));
}

TEST_CASE("kept games: of six ways a whole branch does not go for its number of maps (#1575)",
          "[app][saves][kept][campaign]") {
    Player p("openmoo2-kept-whole-branch");
    const campaign::MapResult to_b = won("map-a", 90), to_c = won("map-a", 10);
    const Moment b = at(run_at("map-b", 1, {to_b}), 8);
    const Moment d_after_b = at(run_at("map-d", 1, {to_b, won("map-b", 5)}), 20);
    const std::vector<campaign::MapResult> over_c{to_c, won("map-c", 5)};
    for (const Moment& m : {at(run_at("map-a", 1), 60), b, d_after_b, at(run_at("map-c", 1, {to_c}), 50),
                            at(run_at("map-d", 1, over_c), 60, "a"), at(run_at("map-d", 1, over_c), 60, "b"),
                            at(run_at("map-d", 1, over_c), 60, "c"), Moment{.game = 7, .date = kFirstDate + 30}}) {
        p.enter(m);
        p.save_in(10);
    }
    CHECK(app::kept_files(p.g.root).size() == app::kStatesOfGame);
    CHECK(p.in_a_file(d_after_b));  // two maps of a story nobody else has
}

TEST_CASE("kept games: the end of a map that was won is no lost attempt (#1575)", "[app][saves][kept][campaign]") {
    for (const bool box : {false, true}) {
        INFO("the box of the result is open: " << box);
        Player p(box ? "openmoo2-kept-won-box" : "openmoo2-kept-won");
        const Moment end = at(run_at("map-a", 1), 38);
        p.map_result = box ? "won" : "";
        p.enter(end);
        p.save_in(10);
        p.map_result.clear();
        if (!box) {  // the story went on: a map in 40 turns, then five of the next one
            p.enter(at(run_at("map-b", 1, {won("map-a", 10)}), 5));
            p.save_in(10);
        }
        // Then he tries the first map again for more points, and loses it each time a little later.
        for (int attempt = 2; attempt <= 8; ++attempt) {
            p.enter(at(run_at("map-a", attempt), 40 + attempt));
            p.save_in(10);
        }
        CHECK(app::kept_files(p.g.root).size() == app::kStatesOfGame);
        CHECK(p.in_a_file(end));
    }
}

// A case for each of the five players (#2397): `Seed` also gives the random numbers.
TEMPLATE_TEST_CASE_SIG("kept games: whatever a player does, no end of a way is lost beyond the limit (#1575)",
                       "[app][saves][kept][campaign]", ((unsigned Seed), Seed), 1, 2, 3, 4, 5) {
    std::size_t at_the_limit = 0, kept_in_all = 0;
    {
        const unsigned seed = Seed;
        std::mt19937 random(seed);
        const auto draw = [&random](unsigned below) { return static_cast<int>(random() % below); };
        Player p("openmoo2-kept-random");
        p.cut = seed > 4;  // the last one plays without orders: the date and the time are all there is
        // Game 0 is a campaign, 1 and 2 are ordinary ones.
        const auto fresh = [](int game) {
            Moment out{.game = game};
            if (game == 0) {
                out.run = run_at("map", 1);
            }
            return out;
        };
        // Mostly one game, so that its five places are taken: the campaign, for every second player an ordinary one.
        const auto any_game = [&] { return draw(4) == 0 ? draw(3) : seed % 2 == 0 ? 1 : 0; };
        p.enter(fresh(any_game()));
        for (int step = 0; step < 45; ++step) {
            // Something is played, a map ends, or another state is opened.
            switch (draw(10)) {
                case 0:
                    p.enter(fresh(any_game()));
                    break;
                case 1:
                case 2:
                case 3:
                case 4: {
                    const auto files = p.files();
                    if (!files.empty()) {
                        const auto chosen = std::next(files.begin(), draw(static_cast<unsigned>(files.size())));
                        p.enter(chosen->second, chosen->first);
                    }
                    break;
                }
                case 5:
                case 6:
                    if (p.now.run && p.now.date > kFirstDate) {  // the map is over: on, or once more
                        Moment next{.game = 0, .run = p.now.run};
                        if (draw(2) == 0) {
                            ++next.run->attempts;
                        } else {
                            const int branch = draw(2);
                            campaign::MapResult result = won(next.run->station, draw(2));
                            result.turns = p.now.turns();
                            result.attempts = next.run->attempts;
                            next.run->results.push_back(result);
                            next.run->station += branch == 0 ? "l" : "r";
                            next.run->attempts = 1;
                        }
                        p.enter(next);
                    }
                    break;
                default:
                    for (int turns = draw(25); turns >= 0; --turns) {
                        if (draw(2) == 0) {
                            p.order(std::string(1, static_cast<char>('a' + draw(3))));
                        }
                        if (turns > 0) {
                            p.turn();
                        }
                    }
            }
            std::map<fs::path, Written> old;
            for (const auto& [file, moment] : p.files()) {
                old.emplace(file, Written{moment, fs::last_write_time(file)});
            }
            const std::vector<int> slots{10, 10, 10, 10, 3};
            const int slot = slots[static_cast<std::size_t>(draw(5))];
            const fs::path target = p.g.root / ("SAVE" + std::to_string(slot) + ".omsave");
            const auto loaded_at = p.g.session.own_files->loaded_at;
            p.save_in(slot);
            std::vector<Written> left;
            std::size_t kept = 0;
            for (const auto& [file, moment] : p.files()) {
                left.push_back({moment, fs::last_write_time(file)});
            }
            INFO("seed " << seed << ", step " << step << ", slot " << slot << ", game " << p.now.game << ", turn "
                         << p.now.turns());
            std::vector<Written> lost;
            for (const auto& [file, state] : old) {
                if (app::is_kept_game(file) || file == target) {
                    // Without orders the running game stands for what it had written there itself, or found older than
                    // the state it was loaded from.
                    const bool own = p.cut && file == target && state.moment.game == p.now.game &&
                                     state.moment.run == p.now.run && state.moment.date <= p.now.date &&
                                     ((loaded_at && state.time < loaded_at->time) || state.time > p.entered);
                    if (!own && std::ranges::none_of(left, [&](const Written& l) { return covers(l, state, p.cut); })) {
                        lost.push_back(state);
                    }
                }
            }
            if (!lost.empty()) {
                // Only the limit may take the end of a way, one at a time, and the one that costs least.
                REQUIRE(lost.size() == 1);
                const Moment& gone = lost.front().moment;
                std::vector<Written> ends;  // that wanted the five places
                for (const auto& [file, state] : old) {
                    if ((app::is_kept_game(file) || file == target) && state.moment.game == gone.game) {
                        ends.push_back(state);
                    }
                }
                std::ranges::sort(ends, std::ranges::greater{}, &Written::time);
                std::vector<Written> ways;
                for (std::size_t i = 0; i < ends.size(); ++i) {
                    bool passed_by = false;
                    for (std::size_t k = 0; k < ends.size(); ++k) {
                        const bool twice = ends[k].moment == ends[i].moment;
                        passed_by = passed_by || (k != i && covers(ends[k], ends[i], p.cut) && (!twice || k < i));
                    }
                    if (!passed_by) {
                        ways.push_back(ends[i]);
                    }
                }
                for (const auto& [file, moment] : p.files()) {
                    kept += app::is_kept_game(file) && moment.game == gone.game ? std::size_t{1} : std::size_t{0};
                }
                CHECK(kept == app::kStatesOfGame);
                CHECK(ways.size() == app::kStatesOfGame + 1);
                const auto cost = [&](const Moment& s) {
                    std::vector<Moment> rest;
                    for (const Written& w : ways) {
                        if (w.moment != s) {
                            rest.push_back(w.moment);
                        }
                    }
                    if (p.now.game == gone.game) {
                        rest.push_back(p.now);
                    }
                    return cost_of(s, rest, p.cut);
                };
                const auto least = cost(gone);
                INFO("lost: map " << gone.maps() << ", turn " << gone.turns() << ", costs " << least.first << " "
                                  << least.second.first << " maps, " << least.second.second << " turns");
                constexpr int kWorthIt = 4;
                for (std::size_t i = 0; i < ways.size(); ++i) {
                    const auto other = cost(ways[i].moment);
                    const bool last = i == 0 && other.second >= Cost{0, kWorthIt};  // the one written last stays
                    INFO("beside: map " << ways[i].moment.maps() << ", turn " << ways[i].moment.turns() << ", costs "
                                        << other.first << " " << other.second.first << " maps, " << other.second.second
                                        << " turns");
                    CHECK((ways[i].moment != gone || !last));
                    CHECK((last || least <= other));
                }
                ++at_the_limit;
            }
            kept_in_all += app::kept_files(p.g.root).size();
        }
    }
    // The player did what is asked about. Each has his share: together more than 8 times at the limit and 200 kept
    // states, as the one case of all five asked before. The fourth one, never comes to the limit.
    constexpr std::array<std::size_t, 5> kAtTheLimit{3, 1, 3, 0, 2};
    CHECK(at_the_limit >= kAtTheLimit[Seed - 1]);
    CHECK(kept_in_all > 40);
}

TEST_CASE("kept games: the page names the map of a campaign (#1688)", "[app][saves][kept][campaign]") {
    Player p("openmoo2-kept-page-map");
    for (const Language language : {Language::english, Language::german}) {
        p.g.session.language = language;
        const auto words = [&](const Moment& kept) {
            fs::remove_all(p.g.root);
            fs::create_directories(p.g.root);
            p.enter(kept);
            p.save_in(10);
            p.enter({.game = 7, .date = kFirstDate + 30});
            p.save_in(10);
            for (const app::SaveList& list : app::list_saves(p.g.session)) {
                if (list.kind == app::SaveListKind::kept) {
                    return list.slots[0].map_words;
                }
            }
            return std::string{"no page"};
        };
        const std::string map = language == Language::german ? "Karte" : "map";
        campaign::Run first = campaign::start_run(*p.package, campaign::Level::normal, 5);
        CHECK(words(at(first, 20)) == map + " 1, First");
        CHECK(words(at(run_at("gone", 1, {won("map-a", 10)}), 20)) == map + " 2");  // not in its files
        CHECK(words({.game = 5, .date = kFirstDate + 20}).empty());  // no campaign: ruler and race stand there
    }
}

TEST_CASE("kept games: Continue says that a further state is on another branch (#1577)",
          "[app][saves][kept][campaign]") {
    Player p("openmoo2-kept-branch-words");
    const auto question = [&](const Moment& later, const Moment& chosen, Language language) {
        fs::remove_all(p.g.root);
        fs::create_directories(p.g.root);
        p.enter(later);
        p.save_in(10);
        p.enter(chosen);
        p.save_in(10);
        p.g.session.language = language;
        const auto further = app::further_state(p.g.session, p.g.root / "SAVE10.omsave");
        REQUIRE(further);
        return app::further_state_question(p.g.session, *further);
    };
    const std::vector<campaign::MapResult> fled{{.station = "map-a", .result = "fled", .turns = 40}};
    const Moment b = at(run_at("map-b", 1, {won("map-a", 90)}), 20);
    const Moment c = at(run_at("map-c", 1, fled), 60);
    const Moment later_c = at(run_at("map-d", 1, {fled[0], won("map-c", 5)}), 3);
    const Moment later_b = at(run_at("map-d", 1, {won("map-a", 90), won("map-b", 5)}), 3);
    for (const Moment& other : {c, later_c}) {
        CHECK(question(other, b, Language::english).find("on another way through the campaign") != std::string::npos);
        CHECK(question(other, b, Language::german).find("auf einem anderen Weg der Kampagne") != std::string::npos);
    }
    // The same maps, the first one with other points.
    const Moment faster = at(run_at("map-b", 1, {won("map-a", 10)}), 60);
    CHECK(question(faster, b, Language::english).find("another way") == std::string::npos);
    // The next map of the same way, and the same map at a later turn.
    CHECK(question(later_b, b, Language::english).find("another way") == std::string::npos);
    CHECK(question(at(*b.run, 40, "b"), b, Language::english).find("another way") == std::string::npos);
    // The same maps, but another answer at a choice between them (#1778); one answer more is the same way.
    const auto answered = [&](const Moment& m, std::vector<campaign::Decision> decisions, int turn) {
        campaign::Run run = *m.run;
        run.decisions = std::move(decisions);
        return at(run, turn);
    };
    const Moment build = answered(b, {{"fork", "build"}}, 20), wait = answered(b, {{"fork", "wait"}}, 60);
    CHECK(question(wait, build, Language::english).find("on another way through the campaign") != std::string::npos);
    const Moment later = answered(later_b, {{"fork", "build"}, {"gate", "open"}}, 3);
    CHECK(question(later, build, Language::english).find("another way") == std::string::npos);
}
