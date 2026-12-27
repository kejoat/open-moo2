// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// When a state lies on the way to another one (docs/design/kept-games.md "On the way"): branches and attempts of a
// campaign (#1575), and players who save, load, branch and change games at random. Synthetic games only.
#include <algorithm>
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

// A folder of saves and a program that plays any moment.
struct Player {
    Game g;
    std::shared_ptr<const campaign::Package> package{};
    Moment now{};
    fs::file_time_type clock = fs::file_time_type::clock::now() - std::chrono::hours(5000);
    std::set<fs::file_time_type> times{};   // that the clock has given
    std::map<std::string, Moment> known{};  // by the bytes of a file, so none is read twice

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
        g.session.campaign.reset();
        if (now.run) {
            auto campaign = std::make_shared<app::CampaignGame>();
            campaign->package = package;
            campaign->run = *now.run;
            g.session.campaign = campaign;
        }
    }
    // Another game or map in the program, or one that was loaded from `file`.
    void enter(Moment moment, const fs::path& file = {}) {
        now = std::move(moment);
        g.session.own_files = std::make_shared<app::OwnFiles>();
        if (!file.empty()) {
            g.session.own_files->loaded_at = fs::last_write_time(file);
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

}  // namespace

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

TEST_CASE("kept games: whatever a player does, no end of a way is lost beyond the limit (#1575)",
          "[app][saves][kept][campaign]") {
    std::size_t at_the_limit = 0, kept_in_all = 0;
    for (unsigned seed = 1; seed <= 4; ++seed) {
        std::mt19937 random(seed);
        const auto draw = [&random](unsigned below) { return static_cast<int>(random() % below); };
        Player p("openmoo2-kept-random");
        // Game 0 is a campaign, 1 and 2 are ordinary ones.
        const auto fresh = [](int game) {
            Moment out{.game = game};
            if (game == 0) {
                out.run = run_at("map", 1);
            }
            return out;
        };
        p.enter(fresh(draw(3)));
        for (int step = 0; step < 45; ++step) {
            // Something is played, a map ends, or another state is opened.
            switch (draw(8)) {
                case 0:
                    p.enter(fresh(draw(3)));
                    break;
                case 1:
                case 2: {
                    const auto files = p.files();
                    if (!files.empty()) {
                        const auto chosen = std::next(files.begin(), draw(static_cast<unsigned>(files.size())));
                        p.enter(chosen->second, chosen->first);
                    }
                    break;
                }
                case 3:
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
                    for (int turns = draw(12); turns >= 0; --turns) {
                        if (draw(2) == 0) {
                            p.order(std::string(1, static_cast<char>('a' + draw(3))));
                        }
                        if (turns > 0) {
                            p.turn();
                        }
                    }
            }
            const auto old = p.files();
            const std::vector<int> slots{10, 10, 10, 3, 4};
            const int slot = slots[static_cast<std::size_t>(draw(5))];
            p.save_in(slot);
            const auto left = p.files();
            INFO("seed " << seed << ", step " << step << ", slot " << slot << ", game " << p.now.game << ", turn "
                         << p.now.turns());
            for (const auto& [file, moment] : old) {
                if (std::ranges::any_of(left, [&](const auto& f) { return passed(moment, f.second); })) {
                    continue;
                }
                // Only the limit may take the end of a way: five of its game stay, and one of them is as far.
                INFO("lost: " << file.filename().string() << ", game " << moment.game << ", map " << moment.maps()
                              << ", turn " << moment.turns());
                std::vector<const Moment*> kept;
                for (const auto& [other, state] : left) {
                    if (app::is_kept_game(other) && state.game == moment.game) {
                        kept.push_back(&state);
                    }
                }
                CHECK(kept.size() == app::kStatesOfGame);
                CHECK(std::ranges::any_of(kept, [&](const Moment* k) {
                    return std::pair{k->maps(), k->turns()} >= std::pair{moment.maps(), moment.turns()};
                }));
                ++at_the_limit;
            }
            kept_in_all += app::kept_files(p.g.root).size();
        }
    }
    // The players did what is asked about.
    CHECK(at_the_limit > 0);
    CHECK(kept_in_all > 200);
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
    // The next map of the same way, and the same map at a later turn.
    CHECK(question(later_b, b, Language::english).find("another way") == std::string::npos);
    CHECK(question(at(*b.run, 40, "b"), b, Language::english).find("another way") == std::string::npos);
}
