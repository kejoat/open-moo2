// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A walk through every break between two messages of a network game (#2715): the table "Who knows what, and in which
// order" in docs/design/network-step-5.md, section 2. One program, no network, made-up data, a clock of its own.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstdint>
#include <deque>
#include <format>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "../../src/app/src/battle_questions.hpp"
#include "net_computers.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/content/paths.hpp"

using namespace net_computers;
using Kind = app::BattleQuestion::Kind;

namespace {

constexpr std::size_t kTaxRate = 0x31, kControl = 0x28;  // of a player's record

const Net::Thinks kLeavesOpen = [](const app::TurnQuestion&) { return std::nullopt; };

// The host with person 0, who is always through, and the program and the person of empire 1 at another computer. The
// turns of the host are only their windows and questions: what the rules do in them is no matter here.
class Walk {
public:
    Walk(const std::string& folder, std::uint32_t seed)
        : luck_(seed),
          net_({.least = 1, .most = 12}, seed),
          t_(test::make_galaxy_data(folder), 2, {}),
          own_(app::make_game_list(*program(t_.data, std::nullopt), {}, false)),
          player_(program(t_.data, std::nullopt)),
          asked_(t_) {
        net_.comes_back = false;
        net_.open(t_);
        host().guests = net_.host;
        first_is_done_at(host());
        saves_.push_back(host().save);
        seat_is_free();
        net_.each_step = [this] { host_goes_on(); };
    }

    // So many turns with a line that breaks, then some quiet time in which everything has to come to an end.
    void goes(int turns) {
        cut_ = 120;
        net_.connector.weather() = {.lost = 200, .twice = 200, .cut = cut_, .least = 1, .most = 12};
        const int end = turns_ + turns;
        for (int n = 0; turns_ < end; ++n) {
            REQUIRE(n < 4'000'000);
            REQUIRE(net_.now - turn_since_ < 2'000'000);  // nobody waits for ever
            step();
        }
        cut_ = 0;
        net_.connector.weather() = {.least = 1, .most = 12};
        const int last = turns_ + 2;
        for (int n = 0; turns_ < last; ++n) {
            REQUIRE(n < 2'000'000);
            step();
        }
    }
    // How often the line broke while something was under way.
    [[nodiscard]] const std::map<std::string, int>& breaks() const noexcept { return breaks_; }
    int stand_ins = 0, loads = 0, strangers = 0, sits = 0;

private:
    // A question of a turn. He answers each one with an attack, so the host's "nothing" says that it went on without
    // him.
    struct Question {
        bool answered = false;  // by him
        bool over = false;      // the turn does not wait for it any more
        bool counted = false;
    };
    // What has happened in one game (TurnWord::game), as this test knows it.
    struct Truth {
        int reports = 0;  // sent to him
        std::vector<std::uint32_t> read{};
        std::map<std::uint32_t, Question> questions{};  // by their number
        int told = 0;                                   // how often he has read that an answer did not count
        [[nodiscard]] int lost() const {
            return static_cast<int>(std::ranges::count_if(
                questions, [](const auto& q) { return q.second.answered && q.second.over && !q.second.counted; }));
        }
    };

    app::Session& host() { return *t_.host; }
    app::NetGuest& guest() { return *net_.guests.at(1); }
    int roll(int below) {
        luck_ = luck_ * 1664525U + 1013904223U;
        return static_cast<int>((luck_ >> 8U) % static_cast<std::uint32_t>(below));
    }
    // How long he is gone, or somebody waits.
    Millis pause() {
        const int kind = roll(20);
        return kind < 10   ? roll(300)
               : kind < 15 ? 2000 + roll(3000)
               : kind < 18 ? 20'000 + roll(40'000)
                           : 121'000 + roll(60'000);
    }
    static bool person_plays(const save::SaveFile& game) { return game.players[1].raw[kControl] != 0; }

    // Some moments are too short to be hit by luck: one time in so many the line breaks with the next packet.
    void breaks_now(int times) {
        if (cut_ != 0 && guest().here() && roll(times) == 0) {
            net_.connector.weather().cut = 10'000;
        }
    }

    // ---- the host, in every step, also while the guest waits for an answer ----

    void host_goes_on() {
        if (net_.connector.counts().cut != cuts_) {
            cuts_ = net_.connector.counts().cut;
            net_.connector.weather().cut = cut_;
            const std::string what = situation();
            note("the line breaks: " + what);
            ++breaks_[what];
        }
        if (running_) {
            return turn_goes_on();
        }
        if (net_.now < host_at_) {
            return;
        }
        if (!person_plays(*host().save)) {
            return;  // the wrong game: step() opens the right one again
        }
        const auto seats = save::living_seats(*host().save);
        if (std::ranges::all_of(seats, &save::Seat::done)) {
            return begins_turn();
        }
        // He is gone: somebody here may play for him, or another game is loaded.
        const bool here = net_.host->guests().at(1).here;
        if (!here && !app::human_at_computer(host()) && roll(3000) == 0) {
            plays_for_him();
        } else if (saves_.size() > 3 && roll(6000) == 0) {
            loads_another();
        }
    }
    void begins_turn() {
        running_ = true;
        ++turns_;
        turn_since_ = net_.now;
        net_.host->turn_comes();
        number_ = net_.host->turn_begins();
        game_ = net_.host->told().game;
        note(std::format("turn {} of game {}", turns_, game_));
        reports_ = roll(5);
        asks_ = roll(5) < 2;
        waits_ = false;
        host_at_ = net_.now + roll(200);
    }
    void turn_goes_on() {
        if (waits_) {
            const auto said = net_.host->said();
            if (said || !net_.host->waits()) {  // the second: somebody here plays for him now
                Question& q = truth_[game_].questions[asks_him_];
                q.over = true;
                q.counted = said && said->second >= 0;
                waits_ = false;
                note(std::format("question {}: {}", asks_him_, q.counted ? "his answer" : said ? "nothing" : "here"));
            }
            return;
        }
        if (net_.now < host_at_) {
            // Whoever is gone in the middle of a turn can be played for, too.
            if (!net_.host->guests().at(1).here && roll(30'000) == 0 && net_.host->play_here(1)) {
                ++stand_ins;
            }
            return;
        }
        host_at_ = net_.now + roll(100);
        if (reports_ > 0) {
            --reports_;
            app::BattleQuestion q{
                .kind = Kind::report, .turn = &asked_.turn, .tables = asked_.tables.get(), .star = asked_.star};
            q.summary.attacker = 2;
            q.summary.defender = 1;
            q.summary.star = asked_.star;
            if (net_.host->takes(q)) {
                CHECK(net_.host->said().has_value());
                ++truth_[game_].reports;
                note(std::format("report {} goes out", truth_[game_].reports));
            }
            return;
        }
        if (std::exchange(asks_, false)) {
            waits_ = net_.host->takes({.kind = Kind::target,
                                       .turn = &asked_.turn,
                                       .tables = asked_.tables.get(),
                                       .star = asked_.star,
                                       .human = 1});
            asks_him_ = waits_ && net_.host->asked() ? net_.host->asked()->question : 0;
            return;
        }
        auto next = std::make_shared<save::SaveFile>(*host().save);
        ++next->header.stardate_x10;
        save::set_turn_done(*next, 1, false);
        host().save = std::move(next);
        saves_.push_back(host().save);
        running_ = false;
        net_.host->turn_over(number_);
        host_at_ = net_.now + roll(50);
    }
    void plays_for_him() {
        const bool may = net_.host->play_here(1);
        // The row "seat": the host knows it as soon as his program has done anything with it.
        CHECK((may || !sure_ || !person_plays(*host().save)));
        CHECK((!may || guest().secret() != app::SeatKey{}));  // his code is used up with the proof
        if (!may) {
            return;
        }
        ++stand_ins;
        note("somebody here ends his turn");
        REQUIRE(app::take_seat(host(), 1, "walk").has_value());
        (void)app::finish_seat(host());
        app::leave_computer(host());
    }
    void loads_another() {
        ++loads;
        ++opened_;
        // An older state, perhaps one in which the computer plays his empire.
        auto game =
            std::make_shared<save::SaveFile>(*saves_[static_cast<std::size_t>(roll(static_cast<int>(saves_.size())))]);
        if (roll(3) == 0) {
            game->players[1].raw[kControl] = 0;
        }
        host().forget_game();
        host().guests = net_.host;
        host().game_mode = save::SidecarMode::modern;
        host().save = std::move(game);
        host().in_game = true;
        net_.host->look_anew();
        host_at_ = net_.now + 3000;
        note(person_plays(*host().save) ? "a load" : "a load of a game without him");
        if (!person_plays(*host().save)) {
            no_person_until_ = net_.now + 5000 + roll(20'000);
        }
    }

    // ---- the guest: his program, and what he does ----

    void step() {
        net_.step();
        if (no_person_until_ != 0 && net_.now >= no_person_until_) {  // the right game is open again
            no_person_until_ = 0;
            ++opened_;
            host().forget_game();
            host().guests = net_.host;
            host().game_mode = save::SidecarMode::modern;
            host().save = saves_.back();
            host().in_game = true;
            net_.host->look_anew();  // as the screen that opens then
        }
        looks_after_line();
        if (guest().here()) {
            knows_game();
        }
        if (reads_window() || net_.now < his_at_ || !guest().turn()) {
            return;
        }
        if (map_) {
            plays();
        } else if (guest().may_sit()) {
            sits_down();
        }
    }
    void looks_after_line() {
        app::NetGuest& g = guest();
        if (g.here() || g.joining()) {
            back_at_.reset();
            return;
        }
        if (!back_at_) {
            back_at_ = net_.now + pause();
            if (sure_ && roll(6) == 0) {
                somebody_new_comes();
            }
        }
        if (net_.now >= *back_at_) {
            back_at_.reset();
            note(std::format("he tries again, it had ended: {}", net::to_string(g.ended())));
            if (g.ended() == Ended::wrong_code) {  // the line broke at the proof: he types the code again
                g.begin_anew(net_.key_for(1));
            }
            (void)g.start();
        }
    }
    // The program follows "turn" (JoinedGame): another game, his map that is not his any more, an answer too late.
    void knows_game() {
        const app::TurnWord& turn = *guest().turn();
        if (knows_ != turn.game) {
            knows_ = turn.game;
            map_ = false;
        }
        Truth& truth = truth_[turn.game];
        truth.told += guest().take_missed() ? 1 : 0;
        CHECK(truth.told <= truth.lost());
        if (map_ && (turn.playing != std::uint8_t{1} || !turn.stand_in.empty() || player_->door->lost())) {
            map_ = false;
        }
    }
    // True while a window is open.
    bool reads_window() {
        const app::NetQuestion* const window = guest().question();
        if (window == nullptr) {
            window_ = 0;
            return false;
        }
        const bool tells = app::only_tells(window->asked.question->kind);
        if (window_ != window->number) {
            window_ = window->number;
            const int kind = roll(10);
            window_until_ = net_.now + (tells      ? roll(300)
                                        : kind < 5 ? roll(2000)
                                        : kind < 8 ? 60'000 + roll(70'000)
                                                   : 400'000);
        }
        if (net_.now < window_until_) {
            return true;
        }
        const std::uint32_t number = window->number;
        if (!tells) {
            breaks_now(3);
        }
        const auto attack = tells ? app::kNoBattleAnswer : Asked::attack(window->asked);
        REQUIRE(guest().reply(number, attack));
        if (tells) {
            std::vector<std::uint32_t>& read = truth_[*knows_].read;
            CHECK((read.empty() || read.back() < number));  // in their order, and none twice
            read.push_back(number);
            note(std::format("he reads {}, his report {}", number, read.size()));
        } else {
            truth_[*knows_].questions[number].answered = true;
            note(std::format("he answers {}{}", number, guest().here() ? "" : " without a line"));
        }
        return true;
    }
    void sits_down() {
        doing_ = "sit";
        const auto game = guest().turn()->game;
        const std::string error = app::sit_down_far(*player_);
        doing_.clear();
        his_at_ = net_.now + (error.empty() ? roll(300) : 500);
        if (!error.empty()) {
            return;
        }
        sure_ = map_ = true;
        ++sits;
        orders_ = roll(4);
        if (guest().turn()->game != game || net_.host->told().game != game) {
            return;  // loaded in this very moment: he sits down once more
        }
        // The rows "report", "reply" and "turn": before his map opens he has read everything of the turns before.
        const Truth& truth = truth_[game];
        note(std::format("he sits down in game {}", game));
        if (static_cast<int>(truth.read.size()) != truth.reports || truth.told != truth.lost()) {
            INFO(tail());
            CHECK(static_cast<int>(truth.read.size()) == truth.reports);
            CHECK(truth.told == truth.lost());
            FAIL("what follows would only say the same again");
        }
        CHECK(player_->save->header.stardate_x10 == host().save->header.stardate_x10);
    }
    void plays() {
        his_at_ = net_.now + roll(200);
        if (orders_ > 0) {
            --orders_;
            const auto percent = static_cast<std::uint8_t>(10 * roll(6));
            doing_ = "order";
            const int opened = opened_;
            const bool ok =
                app::issue_command(*player_, {.player = 1, .order = sim::SetTaxRate{.percent = percent}}).ok();
            doing_.clear();
            if (ok && opened_ == opened) {  // a load can have undone it while the answer was on its way
                CHECK(host().save->players[1].raw[kTaxRate] == percent);
                CHECK(player_->save->players[1].raw[kTaxRate] == percent);
            }
            return;
        }
        doing_ = "done";
        breaks_now(8);
        (void)player_->door->done(*player_);
        doing_.clear();
        app::leave_computer(*player_);
        map_ = false;
    }
    // His program is a new one, and nobody has the seat.
    void seat_is_free() {
        if (net_.host->guests().contains(1)) {
            net_.host->take_back(1);
        }
        net_.host->give_away(1);
        note("the seat is free, a new program comes");
        Truth& truth = truth_[net_.host->told().game];  // what was on its way to the old one is gone
        truth.reports = static_cast<int>(truth.read.size());
        truth.questions.clear();
        truth.told = 0;
        knows_.reset();
        net_.guests[1] = net_.make_guest(1, own_, kLeavesOpen);
        player_->door = std::make_shared<app::Door>(net_.guests.at(1)->line(), sim::PlayerId{1});
        sure_ = map_ = false;
        back_at_ = net_.now;
    }
    void somebody_new_comes() {
        ++strangers;
        const auto somebody = net_.make_guest(77, own_);
        CHECK_FALSE(somebody->join());  // the seat is his, wherever he is
        CHECK_FALSE(somebody->empire().has_value());
    }
    [[nodiscard]] bool answered() { return truth_[game_].questions[asks_him_].answered; }
    // The last things that happened, for the one who has to find out why.
    void note(const std::string& what) {
        notes_.push_back(std::format("{} ms: {}", net_.now, what));
        if (notes_.size() > 60) {
            notes_.pop_front();
        }
    }
    [[nodiscard]] std::string tail() const {
        std::string out;
        for (const std::string& line : notes_) {
            out += "\n  " + line;
        }
        return out;
    }
    // What was under way when the line broke: the rows of the table.
    [[nodiscard]] std::string situation() {
        app::NetGuest& g = guest();
        const auto truth = truth_.find(net_.host->told().game);
        const bool behind =
            truth != truth_.end() && static_cast<int>(truth->second.read.size()) < truth->second.reports;
        return !sure_                              ? "seat"
               : !doing_.empty()                   ? doing_
               : waits_ && answered()              ? "reply"
               : waits_ && g.question() == nullptr ? "question"
               : waits_                            ? "he thinks"
               : behind && running_                ? "report"
               : behind                            ? "report behind the turn"
               : running_                          ? "turn"
                                                   : "nothing";
    }

    std::uint32_t luck_;
    Net net_;
    TwoTables t_;
    app::GameList own_;
    std::unique_ptr<app::Session> player_;
    Asked asked_;
    std::vector<std::shared_ptr<const save::SaveFile>> saves_{};
    std::map<std::uint32_t, Truth> truth_{};
    std::map<std::string, int> breaks_{};
    int cut_ = 0, cuts_ = 0, opened_ = 0;
    // the host
    bool running_ = false, asks_ = false, waits_ = false;
    int number_ = 0, reports_ = 0, turns_ = 0;
    std::uint32_t game_ = 0;
    std::uint32_t asks_him_ = 0;  // the number of the question the turn waits with
    Millis host_at_ = 0, turn_since_ = 0, no_person_until_ = 0;
    // the guest
    bool sure_ = false;  // his program has got something for his seat, so the host has to know that it is his
    bool map_ = false;
    int orders_ = 0;
    std::optional<std::uint32_t> knows_{};
    std::optional<Millis> back_at_{};
    std::uint32_t window_ = 0;
    Millis window_until_ = 0, his_at_ = 0;
    std::string doing_{};
    std::deque<std::string> notes_{};
};

}  // namespace

TEST_CASE("network turn: a walk through every break between two messages (#2715)", "[app][net]") {
    std::map<std::string, int> breaks;
    int stand_ins = 0, loads = 0, strangers = 0;
    for (std::uint32_t seed = 1; seed <= 4; ++seed) {
        CAPTURE(seed);
        Walk walk(std::format("openmoo2-net-walk-{}", seed), seed);
        walk.goes(60);
        CHECK(walk.sits > 20);
        for (const auto& [what, times] : walk.breaks()) {
            breaks[what] += times;
        }
        stand_ins += walk.stand_ins;
        loads += walk.loads;
        strangers += walk.strangers;
    }
    std::string where;
    for (const auto& [what, times] : breaks) {
        where += std::format("{}: {}, ", what, times);
    }
    INFO(where << stand_ins << " times somebody played for him, " << loads << " loads, " << strangers << " strangers");
    for (const char* row : {"seat", "sit", "order", "done", "report", "report behind the turn", "question", "he thinks",
                            "reply", "nothing"}) {
        CAPTURE(row);
        CHECK(breaks.contains(row));
    }
    CHECK(stand_ins > 5);
    CHECK(loads > 5);
    CHECK(strangers > 5);
}

// Many walks, by hand: OPENMOO2_WALK_SEEDS="100 200" goes from the first number up to the one before the second.
TEST_CASE("network turn: as many walks as somebody wants to wait for", "[.][net-walk]") {
    std::istringstream words(content::environment_variable("OPENMOO2_WALK_SEEDS"));
    std::uint32_t first = 0, last = 0;
    REQUIRE((words >> first >> last));
    for (std::uint32_t seed = first; seed < last; ++seed) {
        CAPTURE(seed);
        Walk walk(std::format("openmoo2-net-walk-{}", seed), seed);
        walk.goes(60);
        CHECK(walk.sits > 10);  // where nobody sits down nothing is compared
    }
}

// The row "seat" packet by packet: the line breaks at each one of the way to the seat.
TEST_CASE("network turn: the seat is his from the packet on that proves his code to the end (#2717, #2595)",
          "[app][net]") {
    Net net({.least = 1, .most = 1});
    TwoTables t(test::make_galaxy_data("openmoo2-net-seat-packets"), 2, {});
    net.open(t);
    net.comes_back = false;
    t.host->guests = net.host;
    const app::GameList own = app::make_game_list(*program(t.data, std::nullopt), {}, false);
    // The line breaks at a packet, so that both sides hear of it, or from that packet on nothing arrives any more.
    const bool silent = GENERATE(false, true);
    int in_between = 0, his = 0, free = 0;
    for (int last = 1; last < 40 && his < 3; ++last) {
        CAPTURE(silent, last);
        if (net.host->guests().contains(1)) {
            net.host->take_back(1);
        }
        net.steps(50);
        net.host->give_away(1);
        int packets = 0;
        net.connector.listener() = [&](int, std::span<const std::uint8_t>) {
            ++packets;
            net.connector.weather().cut = !silent && packets == last ? 10'000 : 0;
            net.connector.weather().lost = silent && packets >= last ? 10'000 : 0;
        };
        auto guest = net.make_guest(1, own);
        guest->pump(net.now);  // so that it knows the time
        REQUIRE(guest->start());
        for (int n = 0; n < 4000 && (packets < last || guest->here() || net.host->guests().at(1).here); ++n) {
            net.step();
            guest->pump(net.now);
        }
        net.steps(1000);
        net.connector.listener() = {};
        net.connector.weather().cut = net.connector.weather().lost = 0;
        REQUIRE_FALSE(guest->here());
        REQUIRE_FALSE(net.host->guests().at(1).here);
        const bool knows = guest->secret() != app::SeatKey{};
        const bool taken = !net.host->code(1).has_value();
        CHECK((knows || !taken));
        in_between += knows && !taken ? 1 : 0;
        his += taken ? 1 : 0;
        free += knows ? 0 : 1;
        // Whoever has the secret comes back with it, also when the last word of the proof was lost; else the code is as
        // good as before.
        const auto again = net.make_guest(1, own, {}, knows ? guest->secret() : app::SeatKey{});
        CHECK(again->join());
        CHECK_FALSE(net.host->code(1).has_value());
    }
    CHECK(free > 3);
    // Only when the last word of the proof is lost, alone or with the first message, which goes right behind it.
    CHECK(in_between >= 1);
    CHECK(in_between <= 2);
    CHECK(his == 3);
}
