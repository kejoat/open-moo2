// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The turn on a worker thread and the screen that shows its battles and questions (turn_run.hpp); next_map() picks
// what follows the turn.
#include "turn_run.hpp"

#include <array>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <format>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "auto_turn.hpp"
#include "battle_log.hpp"
#include "battle_questions.hpp"
#include "fleet_handlers.hpp"
#include "game_inputs.hpp"
#include "job_memory.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/door.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/moved_settings.hpp"
#include "openmoo2/app/run_turns.hpp"
#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/app/turn_record.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/covered_thread.hpp"
#include "openmoo2/core/crash.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/sim/log_words.hpp"
#include "openmoo2/sim/tactical_campaign.hpp"
#include "openmoo2/sim/tactical_moves.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/hotseat_screens.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/tactical_screen.hpp"
#include "switch_asks.hpp"
#include "turn_box.hpp"

namespace openmoo2::app {

bool turn_battle_right_button(const Session& session) {
    return session.right_button || session.program_is_remake() ||
           rule_option_on(session, "fix.ui.right_button_after_load");
}

namespace {

constexpr int kMaxRounds = 1000;  // as the turn's own AUTO battle (run_tactical_battle)

// Thrown by a hook: the turn ends at once and nothing of it counts. The game stays the one before the turn.
struct TurnLeft {
    std::string lost{};  // a loaded turn: why it does not come to the place it was saved at
};

// A battle of the turn as its screen gets it, without pictures. `rules` are the turn's, with the fixes of the game.
std::unique_ptr<ui::TacticalRun> battle_run(const sim::TurnRules& rules, const sim::TurnState& ts,
                                            const sim::TacticalSetup& setup) {
    auto run = std::make_unique<ui::TacticalRun>();
    run->state = setup.state;
    run->pictures = ts.effect_pictures;
    run->combat = &rules.combat;
    run->rules = &rules.tactical;
    run->design = &rules.design;
    run->options = ts.tactical_options;
    run->legal_boxes = ts.tactical_settings.legal_boxes != 0;
    run->grid = ts.tactical_settings.grid != 0;
    run->half_pace = ts.tactical_settings.half_pace != 0;
    run->colony_hits = setup.colony_hits;  // works on the turn's tables, which wait for the battle's end
    run->max_rounds = kMaxRounds;
    return run;
}

// The checksum of the game at a question: what the rules have worked out (that of a battle: battle_check).
std::string check_of(const sim::EconomyState& tables) {
    Sha256 sha;
    sha.update(tables.colonies.bytes());
    sha.update(tables.planets.bytes());
    const std::string seed = std::to_string(tables.rng.seed());
    sha.update(seed);
    return to_hex(sha.finish());
}

// Whether the window over a beaten colony has this answer for the player's fleet. The turn itself takes every number,
// and not every save has a checksum that would tell a wrong one.
bool offers(const BattleQuestion& question, int answer) {
    if (question.kind != BattleQuestion::Kind::choice && question.kind != BattleQuestion::Kind::bombing) {
        return true;
    }
    constexpr int kDestroy = 1, kInvade = 3, kMindControl = 4;
    const sim::ColonyChoice& fleet = question.choice;
    return (answer != kDestroy || fleet.converter) && (answer != kInvade || fleet.troops > 0) &&
           (answer != kMindControl || fleet.mind_control == sim::MindControlRefusal::none);
}

// The turn on its own thread. The battle hooks hand a battle's set-up or a question to the screen thread and wait until
// it is answered; the screen thread only touches the turn's state while the worker waits. An answer is handed over by
// the next wait(), never earlier: the rest of the program's frame still reads the session.
class TurnWorker {
public:
    enum class State : std::uint8_t { running, battle, question, council, done };

    // The turn starts with the first wait(). A loaded game brings the record of the turn it was saved in.
    explicit TurnWorker(Session& session) : session_(session) {
        if (session.program_is_remake()) {
            meanwhile_ = session.while_turn_runs;
            guests_ = session.guests;
            if (guests_) {
                guests_->turn_comes();  // before anything asks who sits where
            }
        }
        test_part_time_ = session.test_turn_time;
        test_holds_ = session.test_turn_holds;
        if (session.turn && session.turn->again) {
            record_ = session.turn;
        } else {
            record_ = std::make_shared<TurnRecord>();
            session.turn = record_;
        }
        again_ = record_->replaying = record_->again;
        record_->check = [this] { return check(); };
    }
    TurnWorker(const TurnWorker&) = delete;
    TurnWorker& operator=(const TurnWorker&) = delete;
    TurnWorker(TurnWorker&&) = delete;
    TurnWorker& operator=(TurnWorker&&) = delete;
    // Leaving early (the program quits or loads another game during a battle): the turn is dropped where it stands and
    // changes nothing any more, so the session may hold another game already.
    ~TurnWorker() {
        {
            const std::lock_guard lock(m_);
            cancel_ = true;
            if (waiting()) {
                state_ = State::running;
            }
        }
        cv_.notify_all();
        if (thread_.joinable()) {
            thread_.join();
        }
        end_for_guests();
        forget_record();
    }

    // Hands over the answer, if there is one, and blocks while the turn runs: a battle or a question waits for the
    // screen, or the turn is over.
    State wait() {
        if (!thread_.joinable()) {
            session_.window_rests = true;  // not at a later pause: whoever clicks through its windows loses no click
            take_rules();
            record_->kept = false;  // from here on it is the running turn's
            if (saves_before_turn(session_)) {
                session_.clock.count();  // as the original at its automatic save
            }
            if (guests_) {
                guests_turn_ = guests_->turn_begins();
            }
            thread_ = CoveredThread([this] { run(); });
        }
        std::unique_lock lock(m_);
        if (answered_ && waiting()) {
            if (state_ == State::question &&
                given_up_.empty()) {  // only now: until its window is closed a save opens with it again
                record_->told = false;
                record_->steps.push_back({.question = static_cast<int>(question_.kind), .answer = reply_});
            }
            state_ = State::running;
            cv_.notify_all();
        }
        session_.stood_still = session_.stood_still || state_ == State::running;
        wait_for_turn(lock);
        if (state_ == State::done) {
            end_for_guests();
            forget_record();
        }
        return state_;
    }
    // The rules of the turn's battles; they last as long as the worker, which every battle's screen holds.
    [[nodiscard]] const sim::TurnRules& rules() const { return *rules_; }
    // The waiting battle and the turn's state (valid while wait() says `battle`).
    [[nodiscard]] const sim::TacticalSetup& battle() const { return *setup_; }
    [[nodiscard]] const sim::TurnState& turn() const { return *turn_; }
    // A loaded battle that goes on: its engine has played the moves already. Null = it starts now.
    [[nodiscard]] std::unique_ptr<ui::TacticalRun> take_run() { return std::move(run_); }
    [[nodiscard]] std::shared_ptr<sim::TacticalMoves> moves() const { return record_->steps.back().moves; }
    // The turn of a loaded game that is still on its way to the place it was saved at when wait() is called first.
    [[nodiscard]] bool from_save() const noexcept { return record_->again; }
    // After `done`: why a loaded turn did not get there; empty = it did.
    [[nodiscard]] const std::string& lost() const noexcept { return lost_; }
    // The waiting question (valid while wait() says `question`).
    [[nodiscard]] const BattleQuestion& question() const { return question_; }
    // The attacks on treaty partners that got a YES in this turn (used while a question waits).
    [[nodiscard]] const std::shared_ptr<ConfirmedAttacks>& confirmed() const noexcept { return confirmed_; }
    // The waiting council and its rules (valid while wait() says `council`).
    [[nodiscard]] const sim::CouncilState& meeting() const { return *meeting_; }
    [[nodiscard]] bool waits_at_council() {
        const std::lock_guard lock(m_);
        return state_ == State::council;
    }
    [[nodiscard]] const sim::CouncilRules& council_rules() const { return *council_rules_; }
    // The screen's side of a pause.
    // The screen's answer: the winner check and the end state, or nothing (not ended, a path that is not ported).
    void answer(std::optional<int> result, const ui::TacticalRun* end) {
        const std::lock_guard lock(m_);
        if (state_ != State::battle) {
            return;
        }
        if (result && end != nullptr) {
            take_end(*turn_, *setup_, *end);
        }
        record_->steps.back().given_up = !result;
        result_ = result;
        run_.reset();  // a loaded battle that no screen has taken: the next battle must not get it
        answered_ = true;
    }
    void reply(BattleAnswer value) {
        // The answer to the waiting question.
        const std::lock_guard lock(m_);
        if (state_ == State::question && !answered_) {
            reply_ = value;
            answered_ = true;
        }
    }
    // The human's vote and answer at the waiting council.
    void vote(sim::CouncilPlan plan) {
        const std::lock_guard lock(m_);
        if (state_ == State::council) {
            plan_ = plan;
            answered_ = true;
        }
    }
    // A file of the data is missing for what the turn waits for (#541): the turn is given up, the game stays as it was.
    // `run`: the battle that was on its way to its screen. A turn from a save keeps its record up to this place.
    void give_up(std::string why, std::unique_ptr<ui::TacticalRun> run) {
        const std::lock_guard lock(m_);
        if (!waiting()) {
            return;
        }
        if (run) {
            run->on_end = nullptr;  // it holds this worker, which would then never go away (battle_screen sets it anew)
            run_ = std::move(run);
        }
        if (record_->again) {
            const std::vector<std::string> lines = format_turn_record(*record_);
            if (auto record = parse_turn_record(lines)) {
                kept_ = std::make_shared<TurnRecord>(std::move(*record));
            } else {
                OPENMOO2_LOG_ERROR("app", "the record of the turn is lost: {}", record.error());
            }
        }
        given_up_ = std::move(why);
        answered_ = true;
        reply_ = kNoBattleAnswer;
    }
    [[nodiscard]] const std::string& error() const noexcept { return error_; }  // after `done`
    // After `done`: the record of a loaded turn that could not go on for want of a file; null = there is none.
    [[nodiscard]] std::shared_ptr<TurnRecord> kept() const { return kept_; }

private:
    // Blocks while the turn's thread works. In the Remake the window gets its moments in between, and so do the lines
    // to other computers: the lock is open then, and what runs there touches nothing of the session.
    void wait_for_turn(std::unique_lock<std::mutex>& lock) {
        const auto stands = [this] { return state_ != State::running; };
        if (!meanwhile_ && !guests_) {
            cv_.wait(lock, stands);
            return;
        }
        const std::function<TurnStands()> until_it_stands = [this, &stands] {
            std::unique_lock own(m_);
            cv_.wait(own, stands);
            return state_ != State::done             ? TurnStands::paused
                   : error_.empty() && lost_.empty() ? TurnStands::happened
                                                     : TurnStands::failed;
        };
        for (std::chrono::milliseconds step = kBusySignAfter; !cv_.wait_for(lock, step, stands); step = kBusyStep) {
            lock.unlock();
            if (guests_) {
                guests_->look_after();
            }
            if (meanwhile_) {
                meanwhile_(until_it_stands);
            }
            lock.lock();
        }
    }

    // By its number: a window may hold this worker for longer than its turn.
    void end_for_guests() {
        if (guests_ && guests_turn_ != 0) {
            guests_->turn_over(guests_turn_);
        }
    }

    // The rules and switches the whole turn runs with, its battles too. Not before it starts: over a loaded game of
    // the original the player chooses the rules while this object waits already.
    void take_rules() {
        if (session_.rules) {
            rules_ = play_rules(session_);
        }
        if (record_->again) {
            return;  // a turn from a save goes on with those it was started with
        }
        record_->options = turn_switches(session_);
        record_->council_winner = session_.council_winner;
        record_->invader_prices = session_.invader_prices;
        if (own_jobs(session_) && rules_ && !rules_->small.fix_job_memory) {
            record_->jobs = session_.remembered_jobs.memory;
        }
    }

    [[nodiscard]] bool waiting() const noexcept { return state_ != State::running && state_ != State::done; }

    // The turn thread: every hook of the turn asks the screen thread and waits.
    void run() {
        crash::test_crash_here("turn");
        using Kind = BattleQuestion::Kind;
        sim::TurnHooks hooks;
        if (guests_) {
            hooks.battle_begins = [this](const sim::TurnState&, const sim::BattleFight&) {
                attacked_seen_ = false;
                report_played_.reset();
                report_again_ = false;
            };
        }
        hooks.tactical_play = [this](sim::TurnState& ts, sim::TacticalSetup& setup) { return play(ts, setup); };
        hooks.tactical_report = [this](sim::EconomyState& st, const sim::CombatState& combat, int star, int result,
                                       int unseen, bool fought) {
            if (report_due()) {
                log_tactical_battle(session_, st, combat, star, result, unseen, report_again_, fought);
            }
        };
        hooks.fallback_report = [this](sim::EconomyState& st, const sim::CombatSummary& summary) {
            if (report_due()) {
                log_computed_battle(session_, st, summary, report_again_);
            }
        };
        hooks.battle_target = [this](sim::TurnState& ts, sim::EconomyState& st, int star, int human) {
            return ask({.kind = Kind::target, .turn = &ts, .tables = &st, .star = star, .human = human});
        };
        hooks.colony_choice = [this](sim::TurnState& ts, sim::EconomyState& st, const sim::ColonyChoice& choice) {
            return ask({.kind = Kind::choice, .turn = &ts, .tables = &st, .choice = choice}).first;
        };
        hooks.colony_bombing = [this](sim::TurnState& ts, sim::EconomyState& st, const sim::ColonyChoice& choice,
                                      const sim::ColonyBombing& bombing) { return bomb(ts, st, choice, bombing); };
        hooks.invasion_shown = [this](sim::TurnState& ts, sim::EconomyState& st, int colony, int attacker, bool won,
                                      const sim::InvasionResult& replay) {
            (void)ask({.kind = Kind::invasion,
                       .turn = &ts,
                       .tables = &st,
                       .colony = colony,
                       .attacker = attacker,
                       .won = won,
                       .replay = replay});
        };
        hooks.techs_captured = [this](sim::TurnState& ts, sim::EconomyState& st, int colony, int attacker,
                                      const std::vector<int>& techs) { captured(ts, st, colony, attacker, techs); };
        hooks.battle_attacked = [this](sim::TurnState& ts, sim::EconomyState& st, int attacker, int defender,
                                       int colony, int star) {
            attacked_seen_ = true;
            (void)ask({.kind = Kind::attacked,
                       .turn = &ts,
                       .tables = &st,
                       .star = star,
                       .colony = colony,
                       .attacker = attacker,
                       .defender = defender});
        };
        hooks.battle_speech = [this](sim::TurnState& ts, sim::EconomyState& st, int attacker, int defender,
                                     int message) { return speech(ts, st, attacker, defender, message); };
        hooks.monster_demand = [this](sim::TurnState& ts, sim::EconomyState& st, int star, int human) {
            return ask({.kind = Kind::monster, .turn = &ts, .tables = &st, .star = star, .human = human}).first;
        };
        hooks.battle_summary = [this](sim::TurnState& ts, sim::EconomyState& st, const sim::CombatSummary& summary) {
            (void)ask({.kind = Kind::report,
                       .turn = &ts,
                       .tables = &st,
                       .star = summary.star,
                       .colony = summary.colony,
                       .summary = summary,
                       .after_notice = std::exchange(attacked_seen_, false)});
        };
        hooks.noncombat_lost = [this](sim::TurnState& ts, sim::EconomyState& st, int defender) {
            (void)ask({.kind = Kind::noncombat, .turn = &ts, .tables = &st, .human = defender});
        };
        hooks.battle_film = [this](sim::TurnState& ts, sim::EconomyState& st, const sim::BattleFilm& film) {
            (void)ask({.kind = Kind::film, .turn = &ts, .tables = &st, .film = film});
        };
        hooks.colony_bombed = [this](sim::TurnState& ts, sim::EconomyState& st, int colony, int attacker,
                                     const sim::BombRecord& record) {
            (void)ask({.kind = Kind::bombed,
                       .turn = &ts,
                       .tables = &st,
                       .colony = colony,
                       .attacker = attacker,
                       .record = record});
        };
        hooks.council_vote = [this](const sim::CouncilState& meeting, const sim::CouncilRules& rules) {
            return council(meeting, rules);
        };
        std::string err;
        try {
            if (record_->broken) {
                throw TurnLeft{.lost = "the record of the turn is not readable"};
            }
            works_longer();
            err = end_turn(session_, hooks);
            if (record_->missed) {
                err.clear();
                throw TurnLeft{.lost = std::format("the turn is over after step {} of {}, it never came to the place "
                                                   "it was saved at",
                                                   next_, record_->steps.size())};
            }
        } catch (const TurnLeft& left) {
            OPENMOO2_LOG_DEBUG("app", "turn thread: the turn is dropped ({})",
                               left.lost.empty() ? "the player left" : left.lost);
            lost_ = left.lost;
        } catch (const std::exception& e) {
            err = std::format("end turn: {}", e.what());
        }
        {
            const std::lock_guard lock(m_);
            if (record_->again && !record_->broken && !kept_ && !paused_ && stops_the_game(session_, err)) {
                kept_ = std::make_shared<TurnRecord>(*record_);  // the turn has not even begun
                kept_->check = {};
            }
            error_ = std::move(err);
            state_ = State::done;
        }
        cv_.notify_all();
    }

    // Blocks until the screen thread has answered (or the program quits). A turn that is given up leaves end_turn by an
    // exception: only its own copy of the game has changed so far.
    void pause(std::unique_lock<std::mutex>& lock, State state) {
        answered_ = false;
        state_ = state;
        record_->waits = true;
        paused_ = true;
        cv_.notify_all();
        cv_.wait(lock, [this] { return state_ == State::running; });
        record_->waits = false;
        if (cancel_) {
            throw TurnLeft{};
        }
        if (!given_up_.empty()) {
            throw std::runtime_error(given_up_);
        }
        if (test_part_time_.count() > 0 || test_holds_) {
            lock.unlock();
            works_longer();
            lock.lock();
            if (cancel_) {
                throw TurnLeft{};
            }
        }
    }

    // For tests: the screen waits meanwhile, as for a turn that has much to do.
    void works_longer() const {
        if (test_part_time_.count() > 0) {
            std::this_thread::sleep_for(test_part_time_);
        }
        if (test_holds_) {
            test_holds_();
        }
    }

    // What a battle leaves for the turn.
    static void take_end(sim::TurnState& ts, sim::TacticalSetup& setup, const ui::TacticalRun& end) {
        setup.state = end.state;
        ts.tactical_settings.legal_boxes = end.legal_boxes ? 1 : 0;  // the other three: the turn itself
        ts.tactical_settings.grid = end.grid ? 1 : 0;
        ts.tactical_settings.half_pace = end.half_pace ? 1 : 0;
    }

    // The record is the session's only as long as this turn runs.
    void forget_record() {
        if (session_.turn == record_) {
            session_.turn.reset();
        }
    }

    // The checksum of what the turn waits with; empty where a save needs none.
    [[nodiscard]] std::string check() const {
        if (state_ == State::battle && answered_ && given_up_.empty()) {
            return battle_check(setup_->state);  // over, its end is still shown (#1118): what it leaves for the turn
        }
        if (state_ == State::battle) {
            const sim::TacticalState* running = record_->steps.back().moves->state;
            return battle_check(running != nullptr ? *running : run_ ? run_->state : setup_->state);
        }
        return state_ == State::question ? check_of(*question_.tables) : std::string{};
    }

    // ---- a loaded turn: the steps of the record are played again (again_) ----
    [[nodiscard]] const TurnStep* next_step() const {
        return again_ && next_ < record_->steps.size() ? &record_->steps[next_] : nullptr;
    }
    // The turn is where it was saved: from here on the player plays. It must be the same turn. `older`: the checksum as
    // a program before #1636 wrote it.
    void go_on(const std::string& now, const std::string& older = {}) {
        if (!again_) {
            return;
        }
        again_ = record_->replaying = false;
        const std::string& saved = record_->saved_check;
        if (next_ != record_->steps.size() || (!saved.empty() && now != saved && older != saved)) {
            throw TurnLeft{.lost = std::format("step {} of {}, checksum {} instead of {}", next_, record_->steps.size(),
                                               now, record_->saved_check)};
        }
        OPENMOO2_LOG_INFO("app", "the turn is where it was saved, after {} steps", next_);
    }
    // A battle of the record is over; `end` is the checksum of its end. The game was saved here, while that end was
    // still shown (#1118), when nothing follows in the record and the checksum is this one; programs before #1118 wrote
    // none here. Another checksum belongs to the question that comes next.
    void battle_over(const std::string& end, const std::string& older) {
        const std::string& saved = record_->saved_check;
        if (next_ == record_->steps.size() && (saved.empty() || saved == end || saved == older)) {
            go_on(end, older);
        }
    }

    // battle_speech hook. A turn that was saved by a program without this scene goes on without it, as it was played:
    // the next thing it asked for is something else, or it stands at the popup after the scene (`told`) (#870).
    int speech(sim::TurnState& ts, sim::EconomyState& st, int attacker, int defender, int message) {
        using Kind = BattleQuestion::Kind;
        const TurnStep* const next = next_step();
        const bool scene =
            next != nullptr && next->kind == TurnStep::Kind::answer && next->question == static_cast<int>(Kind::speech);
        if (again_ && !scene && (next != nullptr || record_->told)) {
            OPENMOO2_LOG_INFO("app", "the turn was saved without the speech of empire {}", attacker);
            return 0;
        }
        return std::max(0, ask({.kind = Kind::speech,
                                .turn = &ts,
                                .tables = &st,
                                .attacker = attacker,
                                .defender = defender,
                                .message = message})
                               .first);
    }

    // techs_captured hook. A turn that was saved by a program without this scene goes on without it, as it was played:
    // the next thing it asked for is something else, or it stands at a later place, which another checksum tells: every
    // later question comes after more draws (#1196).
    void captured(sim::TurnState& ts, sim::EconomyState& st, int colony, int attacker, const std::vector<int>& techs) {
        using Kind = BattleQuestion::Kind;
        if (again_) {
            const TurnStep* const next = next_step();
            const bool scene = next != nullptr ? next->kind == TurnStep::Kind::answer &&
                                                     next->question == static_cast<int>(Kind::captured)
                                               : record_->saved_check == check_of(st);
            if (!scene) {
                OPENMOO2_LOG_INFO("app", "the turn was saved without the technologies captured with colony {}", colony);
                return;
            }
        }
        (void)ask({.kind = Kind::captured,
                   .turn = &ts,
                   .tables = &st,
                   .colony = colony,
                   .attacker = attacker,
                   .techs = techs});
    }

    // colony_bombing hook: every bomb the player lets fall changes the game at once.
    int bomb(sim::TurnState& ts, sim::EconomyState& st, sim::ColonyChoice choice, sim::ColonyBombing bombing) {
        int last = 1;  // what the last bomb left; from 0 on none falls any more
        for (const TurnStep* s = next_step(); s != nullptr && s->kind == TurnStep::Kind::drop; s = next_step()) {
            ++next_;
            last = bombing.drop();
            if (last >= 0) {
                choice.bombs -= bombing.hits - last;
                bombing.hits = last;
            }
        }
        // The save does not say whether the player had halted the bombs. In a loaded game none falls by itself: he sees
        // the popup and goes on, or leaves (#2188). Without people the popup has no button to halt or to go on with:
        // the rest falls on the buildings by itself, as without a save.
        constexpr int kPopulation = 0x0A;
        const bool halted = again_ && last > 0 && bombing.hits > 0 && st.colonies.u8(choice.colony, kPopulation) > 0;
        bombing.drop = [this, last, drop = std::move(bombing.drop)]() mutable {
            if (last > 0) {  // the popup of a loaded game asks once more after the last bomb
                record_->steps.push_back({.kind = TurnStep::Kind::drop});
                last = drop();
            }
            return last;
        };
        return ask({.kind = BattleQuestion::Kind::bombing,
                    .turn = &ts,
                    .tables = &st,
                    .choice = choice,
                    .bombing = std::move(bombing),
                    .halted = halted})
            .first;
    }

    // A battle of the record: its end, or nothing and `run_` when it goes on.
    std::optional<int> battle_again(sim::TurnState& ts, sim::TacticalSetup& setup, const TurnStep& step) {
        auto run = battle_run(*rules_, ts, setup);
        run->battle =
            std::make_unique<sim::TacticalBattle>(run->state, *run->combat, *run->rules, run->pictures, run->options);
        run->battle->on_colony_hits(run->colony_hits);
        const sim::PlayedMoves played = sim::play_moves(*run->battle, *step.moves, run->max_rounds,
                                                        {.legal_boxes = run->legal_boxes, .grid = run->grid},
                                                        ui::keep_open_boxes(*run, step.moves->open_boxes));
        if (!played.problem.empty()) {
            throw TurnLeft{.lost = played.problem};
        }
        run->rounds = played.rounds;
        run->legal_boxes = played.legal_boxes;
        run->grid = played.grid;
        if (step.given_up || (played.ended && (played.result == 0 || !run->battle->unsupported().empty()))) {
            return std::nullopt;
        }
        run->result = played.result;
        // A battle that is over comes to the screen once more when its last result box still waited (#548).
        if (played.ended && run->open_boxes.empty()) {
            take_end(ts, setup, *run);
            return played.result;
        }
        run_ = std::move(run);
        return std::nullopt;
    }

    // tactical_play hook: the battle goes to the screen; empty = the auto-resolve fights it.
    std::optional<int> play(sim::TurnState& ts, sim::TacticalSetup& setup) {
        std::unique_lock lock(m_);
        if (cancel_) {
            throw TurnLeft{};
        }
        if (!rules_) {
            return std::nullopt;
        }
        if (const TurnStep* step = next_step()) {
            if (step->kind != TurnStep::Kind::battle) {
                throw TurnLeft{.lost = std::format("step {} is no battle", next_)};
            }
            ++next_;
            const std::optional<int> result = battle_again(ts, setup, *step);
            if (!run_) {
                battle_over(battle_check(setup.state), battle_check(setup.state, true));
                // Only a save made while this battle's end was shown still needs its line. One made at the council says
                // that it is there (`told`). An old one says nothing: then the log is asked.
                report_played_ = !again_ && !record_->told;
                report_again_ = !again_ && record_->saved_check.empty();
                return result;
            }
            go_on(battle_check(run_->state), battle_check(run_->state, true));
        } else {
            go_on("a battle that was not saved");
            record_->steps.push_back({.kind = TurnStep::Kind::battle, .moves = std::make_shared<sim::TacticalMoves>()});
        }
        setup_ = &setup;
        turn_ = &ts;
        result_.reset();
        OPENMOO2_LOG_DEBUG("app", "turn thread: waits for a tactical battle");
        pause(lock, State::battle);
        report_played_ = true;
        report_again_ = false;
        setup_ = nullptr;
        turn_ = nullptr;
        return result_;
    }

    // council_vote hook: the meeting goes to the screen as it stands after the AI votes.
    sim::CouncilPlan council(const sim::CouncilState& meeting, const sim::CouncilRules& rules) {
        std::unique_lock lock(m_);
        plan_ = sim::kCouncilNobody;
        if (cancel_) {
            throw TurnLeft{};
        }
        go_on("");  // a game saved at the council; its answer is never in the record, nothing is asked after it
        meeting_ = &meeting;
        council_rules_ = &rules;
        OPENMOO2_LOG_DEBUG("app", "turn thread: waits at the council");
        record_->told = true;  // for a save made here: every battle before it has its line
        pause(lock, State::council);
        meeting_ = nullptr;
        council_rules_ = nullptr;
        return plan_;
    }

    // All other hooks: show the question and wait for the answer.
    BattleAnswer ask(BattleQuestion question) {
        std::unique_lock lock(m_);
        if (cancel_) {
            throw TurnLeft{};
        }
        if (const TurnStep* step = next_step()) {
            if (step->kind != TurnStep::Kind::answer || step->question != static_cast<int>(question.kind)) {
                throw TurnLeft{.lost =
                                   std::format("step {} is not question {}", next_, static_cast<int>(question.kind))};
            }
            if (!offers(question, step->answer.first)) {
                throw TurnLeft{.lost = std::format("step {}: nobody can choose {} at colony {}", next_,
                                                   step->answer.first, question.choice.colony)};
            }
            ++next_;
            if (question.kind == BattleQuestion::Kind::target) {
                // An attack on a treaty partner is recorded only after a YES: he is not asked again (#1467).
                const auto [side, colony] = step->answer;
                const int defender = colony >= 0 ? question.tables->colonies.i8(colony, 0) : side;
                if (defender >= 0) {
                    confirmed_->insert({question.human, defender});
                }
            }
            return step->answer;
        }
        if (again_) {
            question.told = record_->told;
            go_on(check_of(*question.tables));
        }
        question_ = std::move(question);
        reply_ = kNoBattleAnswer;
        OPENMOO2_LOG_DEBUG("app", "turn thread: waits at question kind {} (star {}, colony {})",
                           static_cast<int>(question_.kind), question_.star, question_.colony);
        pause(lock, State::question);
        question_ = {};
        OPENMOO2_LOG_DEBUG("app", "turn thread: answered {} {}", reply_.first, reply_.second);
        return reply_;
    }

    Session& session_;
    // A copy of Session::while_turn_runs: read while the turn works on the session.
    std::function<void(const std::function<TurnStands()>&)> meanwhile_{};
    std::chrono::milliseconds test_part_time_{};  // Session::test_turn_time, for the same reason
    std::function<void()> test_holds_{};          // likewise, of Session::test_turn_holds
    std::shared_ptr<TurnGuests> guests_{};        // likewise, of Session::guests
    int guests_turn_ = 0;                         // the number they know this turn by; 0 = it has not begun
    std::shared_ptr<const PlayRules> rules_{};    // null without rule tables
    std::mutex m_;
    std::condition_variable cv_;
    State state_ = State::running;
    sim::TacticalSetup* setup_ = nullptr;
    sim::TurnState* turn_ = nullptr;
    const sim::CouncilState* meeting_ = nullptr;
    const sim::CouncilRules* council_rules_ = nullptr;
    sim::CouncilPlan plan_ = sim::kCouncilNobody;
    BattleQuestion question_{};
    std::shared_ptr<ConfirmedAttacks> confirmed_ = std::make_shared<ConfirmedAttacks>();
    bool attacked_seen_ = false;  // the window "attacked" was shown for the battle whose report comes next
    BattleAnswer reply_ = kNoBattleAnswer;
    bool answered_ = false;
    bool cancel_ = false;
    std::optional<int> result_;
    // Whether the battle that ends now leaves its line in the message log (#2633), as play() has found; one that never
    // came to it (its set-up cannot be fought on the screen) leaves it unless the turn is played again.
    [[nodiscard]] bool report_due() { return std::exchange(report_played_, std::nullopt).value_or(!again_); }
    std::optional<bool> report_played_{};
    bool report_again_ = false;           // ... unless it stands there already
    std::shared_ptr<TurnRecord> record_;  // Session::turn while the turn runs
    bool again_ = false;                  // the steps of a loaded turn are played again; the next one is `next_`
    std::size_t next_ = 0;
    std::unique_ptr<ui::TacticalRun> run_{};  // a loaded battle on its way to its screen
    std::string lost_{};
    std::string error_;
    std::string given_up_;                // why the turn cannot go on
    bool paused_ = false;                 // the player was asked something
    std::shared_ptr<TurnRecord> kept_{};  // see kept()
    CoveredThread thread_;                // last: starts after every other member exists
};

// What a turn that fails gives back.
struct BeforeTurn {
    std::shared_ptr<const save::SaveFile> save;
    MessageLog log;
    std::uint16_t viewer = 0;  // the picture behind a question shows another human's map
};

// A turn that ended with an error. True: the turn itself has happened and only something after it failed, so it goes on
// like every other one, with all its windows. False: the notice, and the game as it was before. `kept`: the record of a
// turn from a save.
bool take_back(Session& session, const std::string& err, const BeforeTurn& before, std::shared_ptr<TurnRecord> kept) {
    OPENMOO2_LOG_ERROR("app", "{}", err);
    if (session.save != before.save) {
        stop_run(session, "an error after the turn", "Run stopped: something failed after the turn.",
                 "Durchlauf angehalten: Nach dem Spielzug ging etwas schief.");
        tell_after_turn(session, err);
        return true;
    }
    tell_turn_failed(session, err);
    if (session.seats) {
        session.seats->before_turn.clear();  // nobody has fallen in it
    }
    (void)run_after_turn(session, false);
    session.viewer = before.viewer;
    if (kept) {
        // It stays the game that was saved in its turn: nothing changes it, every save holds the record (issue_command,
        // turn_record_lines), and TURN goes on. The message log is the one of the place the turn stands at.
        kept->kept = true;
        session.turn = std::move(kept);
        return false;
    }
    session.log = before.log;      // the battles of the turn that did not happen
    forget_battle_lines(session);  // nor those a save made in this turn had already, nor in the logs of the others
    if (played_by_seats(session)) {
        // The last human goes on with his turn and can end it again.
        auto same = std::make_shared<save::SaveFile>(*session.save);
        save::set_turn_done(*same, session.viewer, false);
        const auto before_mark = session.save;
        session.save = std::move(same);
        keep_jobs(session, before_mark);
    }
    return false;
}

// The next galaxy map after the turn, with an `err` that of the unchanged game (take_back() has told it). A map that
// cannot be shown gives `stay` and a notice; the windows of the turn then wait until TURN or the next try.
ui::Transition next_map(Session& session, const std::string& name, const std::string& err, bool replace) {
    if (!err.empty() && !replace) {
        if (session.far_people.contains(session.viewer)) {  // his seat went back to him when the turn began
            auto console = open_next_player(session, name);
            return ui::Transition::replace(console ? std::move(*console) : others_play_screen(session, name));
        }
        return ui::Transition::stay();
    }
    if (err.empty() && played_by_seats(session) && !session.game_end) {
        auto seats = open_next_player(session, name);  // the next human picks himself before anything is shown
        if (seats) {
            // The original fades the old map out; the choice of the next player then stands there at once, the map of
            // the last human left fades in (recorded, docs/re/hotseat.md "Fades and sounds").
            const bool classic = session.program_is_classic();
            const bool map = (*seats)->name() == "galaxy-map";
            return ui::Transition::replace(std::move(*seats)).fading(classic, classic && map);
        }
        OPENMOO2_LOG_ERROR("app", "{}", seats.error());
        return replace ? ui::Transition::quit() : ui::Transition::stay();  // no map: whose eyes see it is not known
    }
    // Run of several turns: windows of a quiet turn are read away.
    const bool running = run_after_turn(session, err.empty());  // #294: reads the windows of a quiet turn
    auto next = build_galaxy_map(session, name);
    if (!next) {
        OPENMOO2_LOG_ERROR("app", "{}", next.error());
        if (session.game_end) {
            const bool fades = end_begins_with_fade(session);
            if (auto flow = open_end_of_game(session, session.main_menu)) {  // the end needs no map
                return ui::Transition::replace(std::move(*flow)).fading(fades, false);
            }
        }
        stop_run(session, "no map", "Run stopped: the map cannot be shown.",
                 "Durchlauf angehalten: Die Karte lässt sich nicht zeigen.");
        if (session.data_notice.empty()) {
            tell_no_map(session, next.error(), err.empty(), !replace);
        }
        session.map_owed = !replace;
        session.windows_held = session.windows_held || err.empty();
        return ui::Transition::stay();
    }
    // Start prompts of the new map: research, the next turn's prompt, the turn box.
    if (err.empty()) {
        arm_research_prompt(session, **next);
        hide_lines_behind_windows(session, **next);
        arm_next_turn(session, **next);
        arm_turn_box(session, **next);
        if (running) {
            arm_run_turns(session, **next);
        }
    }
    if (err.empty()) {
        arm_campaign_end(session, **next);  // the map of a campaign has ended: its result comes first
    }
    if (session.game_end) {
        // The game is over: clips, score screens and the hall of fame take the map's place (#207).
        const bool fades = end_begins_with_fade(session);
        auto flow = open_end_of_game(session, session.main_menu);
        if (flow) {
            return ui::Transition::replace(std::move(*flow)).fading(fades, false);
        }
        OPENMOO2_LOG_ERROR("app", "{}", flow.error());
    }
    session.turn_rests = err.empty();
    return ui::Transition::replace(std::move(*next));
}

// Is this window read away in a run of turns, because "Battles" is off (#1443)? The speech of a leader is diplomacy as
// well. What comes right before a battle that the player fights by hand stays: he has to know whom he fights.
bool run_reads(const Session& session, const BattleQuestion& q) {
    if (!session.run.active || !only_tells(q.kind) || stop_wanted(StopCause::battle, session.comforts)) {
        return false;
    }
    const bool speech = q.kind == BattleQuestion::Kind::speech;
    if (speech && stop_wanted(StopCause::diplomacy, session.comforts)) {
        return false;
    }
    const bool by_hand = q.turn != nullptr && q.turn->options.tactical_combat_off == 0;
    return !by_hand || (!speech && q.kind != BattleQuestion::Kind::attacked);
}

// Waits for the turn like wait(), and in a run of turns reads the windows away that do not stop it. Each one is made
// and dropped, so its line comes into the message log and the turn gets the answer it would get with the window open.
TurnWorker::State wait_and_read(Session& session, TurnWorker& worker) {
    TurnWorker::State state = worker.wait();
    // With people at other computers each window goes to whoever it is for first.
    while (state == TurnWorker::State::question && !person_elsewhere(session) &&
           run_reads(session, worker.question())) {
        const BattleQuestion& q = worker.question();
        OPENMOO2_LOG_DEBUG("app", "run of turns: window {} of the battle step is read", static_cast<int>(q.kind));
        const auto reply = [&worker](BattleAnswer a) { worker.reply(a); };
        const auto snapshot = battle_snapshot(session, q);
        auto screen =
            snapshot ? battle_question_screen(session, q, *snapshot, std::make_shared<ConfirmedAttacks>(), reply)
                     : Expected<std::unique_ptr<ui::Screen>, std::string>{Unexpected<std::string>{snapshot.error()}};
        if (!screen) {
            // The speech's texts say how much the turn draws: without them the turn is given up, as when it is shown.
            if (q.kind == BattleQuestion::Kind::speech && stops_the_game(session, screen.error())) {
                worker.give_up(screen.error(), nullptr);
            } else {
                OPENMOO2_LOG_WARN("app", "battle step: {}; the window is left out", screen.error());
            }
        }
        reply(kNoBattleAnswer);  // counts only when the window has not answered
        state = worker.wait();
    }
    return state;
}

// Stands in for the galaxy map while the turn runs: opens the screen of every battle, question and council the turn
// pauses for, then the next map.
class TurnBattlesScreen final : public ui::Screen {
public:
    TurnBattlesScreen(Session& session, std::string name, BeforeTurn before, std::shared_ptr<TurnWorker> worker)
        : session_(session),
          name_(std::move(name)),
          before_(std::move(before)),
          worker_(std::move(worker)),
          private_seats_(played_by_seats(session) && session.program_is_remake()) {
        session_.battle_choice_palette.reset();        // the map of a new turn has its own palette again
        const auto here = human_at_computer(session);  // after loading: nobody, also when all are done (#570)
        at_computer_ = here ? static_cast<int>(*here) : -1;
        window_for(-1);
    }

    [[nodiscard]] std::string_view name() const noexcept override { return "turn-battles"; }
    ui::Transition handle(const ui::InputEvent& event) override {
        ui::HandOverScreen* const console = asking_console();
        return console != nullptr ? console->handle(event) : ui::Transition::stay();
    }
    void press_lost() override {
        if (ui::HandOverScreen* const console = asking_console()) {
            console->press_lost();
        }
    }
    [[nodiscard]] std::vector<ui::HeldButton> held_buttons() const override {
        const ui::HandOverScreen* const console = asking_console();
        return console != nullptr ? console->held_buttons() : std::vector<ui::HeldButton>{};
    }
    [[nodiscard]] ui::MarkFields mark_fields() const override {
        const ui::HandOverScreen* const console = asking_console();
        return console != nullptr ? console->mark_fields() : ui::MarkFields{};
    }
    [[nodiscard]] bool only_works() const override { return asking_console() == nullptr; }
    [[nodiscard]] bool waits_for_others() const override { return worker_ && person_elsewhere(session_); }
    // Under a window for the person here only its time counts; under anything else the turn goes on.
    ui::Covered goes_on_covered() override {
        if (!waits_for_others() || !session_.guests) {
            return {};
        }
        if (!window_here_) {
            return {.next = tick()};
        }
        if (!session_.guests->here_is_over()) {
            return {};
        }
        OPENMOO2_LOG_INFO("app", "the person at this computer has not answered within the time: nothing");
        worker_->reply(kNoBattleAnswer);  // only the one that the turn waits with counts
        worker_->vote(sim::kCouncilNobody);
        worker_->answer(std::nullopt, nullptr);  // the call to a battle: the auto-resolve fights it
        keep_notices(session_, {render::utf8_to_font_text(session_.language == Language::german
                                                              ? "Das Spiel ging ohne deine Antwort weiter."
                                                              : "The game went on without your answer.")});
        return {.closes = true};
    }
    // One step of the turn per tick: show what the turn waits for, or leave when it is done.
    ui::Transition tick() override {
        if (std::exchange(window_here_, false) && session_.guests) {
            session_.guests->closes_here();
        }
        if (ui::HandOverScreen* const console = asking_console()) {
            (void)console->tick();
        }
        ui::Transition next = step();
        if (next.kind == ui::Transition::Kind::push && worker_) {  // a window for somebody here, or the call to it
            window_here_ = true;
            if (session_.guests && next.next->name() != "tactical") {  // a battle by hand has no end of its time
                session_.guests->opens_here(worker_->waits_at_council());
            }
        }
        return next;
    }
    // The map behind a dialog follows the size of the canvas, like the map of the turn.
    [[nodiscard]] bool wide() const noexcept override { return !backdrop_ || backdrop_->wide(); }
    [[nodiscard]] render::Size largest_canvas() const noexcept override {
        return backdrop_ ? backdrop_->largest_canvas() : ui::kMapLargestCanvas;
    }
    [[nodiscard]] const ui::MapLayout* shown_map() const noexcept override {
        return backdrop_ ? backdrop_->shown_map() : nullptr;
    }
    // Without a map (for a moment) it keeps the size of the map before and after it.
    [[nodiscard]] bool shows_more(render::Size canvas, render::Size than) const override {
        return !backdrop_ || backdrop_->shows_more(canvas, than);
    }
    void draw(ui::Surface& surface) override {
        if (backdrop_) {
            share_canvas(*backdrop_);
            backdrop_->draw(surface);
        } else {
            surface.fill(0);
        }
    }
    // Classic is black there, and several people at one computer: nobody may see the other's map.
    [[nodiscard]] bool shows_nothing() const noexcept override {
        return !backdrop_ && !private_seats_ && session_.program_is_remake();
    }

private:
    // The console while somebody at another computer decides: it has the buttons of the computer that decides.
    [[nodiscard]] ui::HandOverScreen* asking_console() const {
        return worker_ && session_.guests && session_.guests->waits()
                   ? dynamic_cast<ui::HandOverScreen*>(backdrop_.get())
                   : nullptr;
    }
    ui::Transition step() {
        if (!worker_) {  // the turn is over, its map could not be shown: the next try follows when the notice is read
            if (!session_.data_notice.empty()) {
                return ui::Transition::stay();
            }
            session_.windows_held = false;
            look_for_missing_file(session_);
            return leave();
        }
        const TurnWorker::State state = wait_and_read(session_, *worker_);
        if (state == TurnWorker::State::question &&
            goes_elsewhere(worker_->question(), [this](BattleAnswer a) { worker_->reply(a); })) {
            return ui::Transition::stay();
        }
        if (state == TurnWorker::State::question) {
            const bool tells = worker_->question().kind == BattleQuestion::Kind::noncombat ||
                               worker_->question().kind == BattleQuestion::Kind::speech ||
                               worker_->question().kind == BattleQuestion::Kind::captured ||
                               worker_->question().kind == BattleQuestion::Kind::film;  // nothing to decide (#606)
            if (auto call = call_human(human_of(worker_->question()), tells)) {
                return ui::Transition::push(std::move(call));
            }
            window_for(human_of(worker_->question()));
            stop_run(session_, "a battle", "Run stopped at a battle.", "Durchlauf bei einem Kampf angehalten.");
            return question_screen();
        }
        if (state == TurnWorker::State::battle && fought_elsewhere(worker_->battle())) {
            worker_->answer(std::nullopt, nullptr);
            return ui::Transition::stay();
        }
        if (state == TurnWorker::State::battle) {
            if (session_.guests) {
                const int who = human_of(worker_->battle());
                session_.guests->waits_here(who < 0 ? std::nullopt : std::optional{static_cast<sim::PlayerId>(who)});
            }
            stop_run(session_, "a battle", "Run stopped at a battle.", "Durchlauf bei einem Kampf angehalten.");
            backdrop_.reset();
            if (auto call = call_human(human_of(worker_->battle()))) {
                return ui::Transition::push(std::move(call));
            }
            window_for(human_of(worker_->battle()));
            if (human_of(worker_->battle()) < 0) {
                at_computer_ = -1;  // two humans fight it, both sit there: who decides next is called first (#1169)
            }
            if (auto screen = battle_screen()) {
                return ui::Transition::push(std::move(screen));
            }
            if (cannot_ask_) {
                return ui::Transition::stay();
            }
            worker_->answer(std::nullopt, nullptr);  // the auto-resolve fights it
            return ui::Transition::stay();
        }
        if (state == TurnWorker::State::council) {
            if (!session_.guests || !session_.guests->waits()) {
                backdrop_.reset();
            }
            return council_screen();
        }
        std::string err = worker_->error();
        const std::string lost = worker_->lost();
        auto kept = worker_->kept();
        worker_.reset();
        if (!lost.empty()) {
            return before_turn(lost);
        }
        if (!err.empty() && take_back(session_, err, before_, std::move(kept))) {
            err.clear();
        }
        failed_ = std::move(err);
        if (failed_.empty() && !session_.game_end) {
            tell_left_out(session_, left_out_);
        }
        return leave();
    }
    // The turn is over, with `failed_` it did not happen: what comes after it takes this screen's place.
    ui::Transition leave() {
        if (!failed_.empty() && session_.far_people.contains(session_.viewer)) {
            // The last one to end the turn sits elsewhere and goes on there: nobody here sees that map, so none is
            // made. A turn out of a save that waits for a file is tried again from the console, after a while
            // (HostedGame::goes_on).
            if (session_.turn) {
                return ui::Transition::replace(others_play_screen(session_, name_));
            }
            auto console = open_next_player(session_, name_);
            return ui::Transition::replace(console ? std::move(*console) : others_play_screen(session_, name_));
        }
        const bool again = private_seats_ && at_computer_ == static_cast<int>(session_.viewer);
        auto next = next_map(session_, name_, failed_, true);
        if (failed_.empty() || !next.next) {
            return next;
        }
        if (private_seats_ && !again && session_.net_game) {
            // As below, but he may come back at his own computer before he clicks here: then this map opens for nobody.
            auto map = std::make_shared<std::unique_ptr<ui::Screen>>(std::move(next.next));
            return ui::Transition::replace(call_to_seat(session_, name_, session_.viewer, [&session = session_, map] {
                sit_down_at_map(session);
                return ui::Transition::replace(std::move(*map));
            }));
        }
        if (private_seats_ && !again) {
            // Another human was called to the computer meanwhile, or a game was loaded: his map is not for everybody.
            // He sits there from the click on.
            return ui::Transition::restart(
                std::move(next.next), hand_over_screen(session_, session_.viewer, "It is your turn.", "Du bist am Zug.",
                                                       [&session = session_] {
                                                           sit_down_at_map(session);
                                                           return ui::Transition::pop();
                                                       }));
        }
        if (private_seats_) {
            sit_down_at_map(session_);
        }
        return next;
    }
    // The question goes to whoever it is for at another computer (network play). True: the turn waits for that answer,
    // or has it now. False: its window opens here.
    bool goes_elsewhere(const BattleQuestion& q, const std::function<void(BattleAnswer)>& answers) {
        TurnGuests* const guests = session_.guests.get();
        if (guests == nullptr) {
            return false;
        }
        if (!guests->waits()) {  // it is new, or whoever was asked sits here now
            if (!guests->takes(q)) {
                return false;
            }
            if (!guests->fault().empty() && give_up(guests->fault())) {
                return true;  // as at one computer (#541)
            }
            window_for(-1);
            backdrop_ = asking_screen(session_, name_);  // nobody's map while they decide
        }
        if (const auto said = guests->said()) {
            answers(*said);
        }
        return true;
    }
    // A battle of somebody at another computer never comes to a screen here: it is calculated from the start
    // (TurnHooks::force_strategic). Only one that was open in a save made at one computer still gets this far.
    [[nodiscard]] bool fought_elsewhere(const sim::TacticalSetup& setup) const {
        const auto elsewhere = [this](int side) {
            return side >= 0 && session_.far_people.contains(static_cast<std::uint16_t>(side));
        };
        return elsewhere(setup.state.combat.attacker_player) || elsewhere(setup.state.combat.defender_player);
    }

    // Remake with several humans at one computer: whose eyes the question is for; -1 = everybody may see it (a battle
    // of two humans, the notice that one attacks, the report). The list of all windows: docs/design/battle-save.md.
    [[nodiscard]] int human_of(const BattleQuestion& q) const {
        using Kind = BattleQuestion::Kind;
        switch (q.kind) {
            case Kind::target:
            case Kind::noncombat:
            case Kind::monster:
                return q.human;
            case Kind::speech:
                return q.defender;
            case Kind::choice:
            case Kind::bombing:
                return only_human(q.choice.attacker, -1);
            case Kind::captured:
                return q.attacker;
            case Kind::film:  // a film alone shows nothing of an empire; the box after it names what this one gained
                return q.film.techs.empty() ? -1 : q.film.empire;
            default:
                return -1;
        }
    }
    [[nodiscard]] int human_of(const sim::TacticalSetup& setup) const {
        return only_human(setup.state.combat.attacker_player, setup.state.combat.defender_player);
    }
    [[nodiscard]] int only_human(int a, int b) const {
        const auto seats = save::living_seats(*session_.save);
        // -1 when both or neither are humans.
        const auto human = [&seats](int p) {
            return std::ranges::any_of(seats, [p](const save::Seat& s) { return static_cast<int>(s.empire) == p; });
        };
        return human(a) == human(b) ? -1 : (human(a) ? a : b);
    }
    // Tells the session whose eyes the window is for that opens now (human_at_computer).
    void window_for(int empire) {
        if (private_seats_ && session_.seats) {
            session_.seats->window_for = empire;
        }
    }
    // The console that calls another human to the computer, once per change; null only when he sits there already.
    // `tells`: the window only tells him something.
    std::unique_ptr<ui::Screen> call_human(int empire, bool tells = false) {
        if (!private_seats_ || empire < 0 || empire == at_computer_) {
            return nullptr;
        }
        at_computer_ = empire;
        window_for(-1);
        OPENMOO2_LOG_DEBUG("app", "hot seat: player {} is called to the computer", empire);
        backdrop_ = hand_over_screen(session_, -1);
        return tells ? hand_over_screen(session_, empire, "There is news of a battle for you.",
                                        "Es gibt eine Nachricht über einen Kampf für dich.")
                     : hand_over_screen(session_, empire);
    }
    // The map of `reader` behind his window: where he left it, not where the one who ended the turn looks.
    void own_camera(ui::GalaxyMapScreen& map, int reader) {
        const auto* seats = session_.seats.get();
        if (reader < 0 || seats == nullptr || seats->at_computer == static_cast<std::uint16_t>(reader)) {
            return;  // the session holds his view
        }
        camera_ = seats->views[static_cast<std::size_t>(reader)].map_camera;
        map.set_camera(&camera_);
    }

    // The turn waits for a decision that cannot be shown: when a file of the data is missing, the turn is given up.
    bool give_up(const std::string& error, std::unique_ptr<ui::TacticalRun> run = nullptr) {
        cannot_ask_ = stops_the_game(session_, error);
        if (cannot_ask_) {
            worker_->give_up(error, std::move(run));
        }
        return cannot_ask_;
    }

    // The chamber of the waiting council. A human who is out of the game (the last colony fell in this turn's battles)
    // or a chamber that cannot be shown: nobody answers.
    ui::Transition council_screen() {
        const sim::CouncilState& meeting = worker_->meeting();
        constexpr int kEliminated = 0x24, kControl = 0x28, kHuman = 100;
        if (meeting.players.u8(meeting.current, kEliminated) == 0 &&
            meeting.players.u8(meeting.current, kControl) == kHuman) {
            const BattleQuestion asked{.kind = BattleQuestion::Kind::council,
                                       .human = meeting.current,
                                       .council = council_told(meeting, worker_->council_rules())};
            if (goes_elsewhere(asked, [this](BattleAnswer a) {
                    worker_->vote(a.first < 0 ? sim::kCouncilNobody
                                              : sim::CouncilPlan{.vote = a.first, .answer = a.second});
                })) {
                return ui::Transition::stay();
            }
            stop_run(session_, "the council", "Run stopped at the council.", "Durchlauf beim Rat angehalten.");
            auto screen = open_council_screen(session_, meeting, worker_->council_rules(),
                                              [w = worker_](sim::CouncilPlan plan) { w->vote(plan); });
            if (screen) {
                return ui::Transition::push(std::move(*screen));
            }
            if (give_up(screen.error())) {
                return ui::Transition::stay();
            }
            OPENMOO2_LOG_WARN("app", "{}; nobody votes for the player", screen.error());
        }
        worker_->vote(sim::kCouncilNobody);
        return ui::Transition::stay();
    }

    // The dialog of the waiting question over the galaxy map as the battle step sees it (a picture only: the map below
    // a dialog gets no input).
    ui::Transition question_screen() {
        BattleQuestion q = worker_->question();
        if (session_.turn) {
            session_.turn->told = leaves_log_line(q);
        }
        const int reader = private_seats_ ? human_of(q) : -1;
        auto snapshot = battle_snapshot(session_, q, reader);
        if (snapshot && private_seats_ && reader < 0) {
            // What everybody sees stands over the empty console (black without its picture), not over one human's map.
            backdrop_ = hand_over_screen(session_, -1);
        } else if (snapshot) {
            const auto own = std::exchange(session_.save, *snapshot);
            auto map = build_galaxy_map(session_, name_);
            session_.save = own;
            if (map && *map) {
                backdrop_ = std::move(*map);
                if (auto* shown = dynamic_cast<ui::GalaxyMapScreen*>(backdrop_.get())) {
                    if (session_.program_is_classic()) {
                        shown->hide_movement();  // the Remake says here, too, where the fleets go
                    }
                    own_camera(*shown, reader);
                    shown->set_turn_picture(false);
                    q.panel_style = [shown] { return shown->panel_text_style(); };  // below the dialog as long as it
                }
            } else if (!map) {
                OPENMOO2_LOG_WARN("app", "battle step: no map behind the dialog: {}", map.error());
                if (private_seats_) {
                    backdrop_.reset();  // black: the picture before may be another human's
                }
            }
        }
        std::string lost;  // a part of the window that is left out
        auto screen =
            snapshot ? battle_question_screen(
                           session_, q, *snapshot, worker_->confirmed(), [w = worker_](BattleAnswer a) { w->reply(a); },
                           &lost)
                     : Expected<std::unique_ptr<ui::Screen>, std::string>{Unexpected<std::string>{snapshot.error()}};
        if (!lost.empty()) {
            left_out_.push_back({human_of(q), std::move(lost)});
        }
        if (!screen) {
            // The windows that only tell something may be left out; a decision of the player may not (#541), nor the
            // speech, whose texts say how much the turn draws.
            using Kind = BattleQuestion::Kind;
            const bool decides = q.kind == Kind::target || q.kind == Kind::choice || q.kind == Kind::bombing ||
                                 q.kind == Kind::monster || q.kind == Kind::speech;
            if (decides && give_up(screen.error())) {
                return ui::Transition::stay();
            }
            OPENMOO2_LOG_WARN("app", "battle step: {}; the question gets no answer", screen.error());
            left_out_.push_back({human_of(q), screen.error()});
            worker_->reply(kNoBattleAnswer);
            return ui::Transition::stay();
        }
        // The ground combat screen opens with the picture fading out and in; it closes without a fade.
        const bool fades = (*screen)->name() == "ground-combat";
        // The original looks at stars and fleets anew after it, unless its map is drawn once more in the battles.
        if (BattleQuestion::draws_the_map(q.kind)) {
            session_.ground_combat_last = fades;
        }
        // The leader's scene fades the picture before it out, like every statement of an empire.
        return ui::Transition::push(std::move(*screen)).fading(fades || q.kind == BattleQuestion::Kind::speech, fades);
    }

    // The tactical screen of the waiting battle; its end answers the turn.
    std::unique_ptr<ui::Screen> battle_screen() {
        const sim::TacticalSetup& setup = worker_->battle();
        const sim::TurnState& ts = worker_->turn();
        if (!session_.rules || !session_.assets) {
            OPENMOO2_LOG_WARN("app", "tactical battle: no rule tables or pictures; the auto-resolve fights it");
            return nullptr;
        }
        auto run = worker_->take_run();
        if (!run) {
            run = battle_run(worker_->rules(), ts, setup);
        }
        run->moves = worker_->moves();
        if (session_.comforts.save_in_battle && session_.program_is_remake()) {
            run->menu = session_.game_menu;
        }
        run->scan = battle_scan(session_);
        // The original has no save from the middle of a battle, so the Remake's never waits for a map (#1030).
        run->right_button = turn_battle_right_button(session_);
        run->comforts = &session_.comforts;
        run->shorten_names = session_.program_is_remake();
        run->three_paces = session_.program_is_remake();
        run->box_lights_weapons = !boarding_list_fixed(session_);
        run->language = session_.language;
        run->in_turn = true;
        run->super_fast_rules = session_.game_is_classic();   // how the battle is calculated
        run->fast_key_waits = session_.program_is_classic();  // when the key is taken
        run->sound = [&s = session_](const audio::EffectOrder& order) { s.pending_effects.push_back(order); };
        run->fade_after_animation = session_.program_is_remake();
        run->close_after = 2 * ui::ScreenStack::kTicksPerSecond;
        run->on_end = [w = worker_](const ui::TacticalRun& r, int result, int rounds, std::string_view unsupported) {
            if (!unsupported.empty() || result == 0) {
                OPENMOO2_LOG_WARN("app", "tactical battle stopped after {} rounds ({}): the auto-resolve fights it",
                                  rounds, unsupported.empty() ? std::string_view{"no winner"} : unsupported);
                w->answer(std::nullopt, nullptr);
                return;
            }
            OPENMOO2_LOG_INFO("app", "tactical battle ended: result {} ({}) after {} rounds", result,
                              sim::winner_words(result), rounds);
            w->answer(result, &r);
        };
        const int one = private_seats_ ? human_of(setup) : -1;  // the only human of the battle sees it with his eyes
        auto view = ui::tactical_setup_from_state(run->state, one >= 0 ? one : ts.current_player);
        view.screen_before = std::exchange(session_.battle_choice_palette, nullptr);
        auto art = ui::load_tactical_art(*session_.assets, view);
        if (!art) {
            if (give_up(art.error(), std::move(run))) {
                return nullptr;
            }
            OPENMOO2_LOG_WARN("app", "tactical battle: {}; the auto-resolve fights it", art.error());
            return nullptr;
        }
        auto panel = ui::load_tactical_panel_art(*session_.assets);
        if (!panel) {
            if (give_up(panel.error(), std::move(run))) {
                return nullptr;
            }
            OPENMOO2_LOG_WARN("app", "tactical battle: {}; the auto-resolve fights it", panel.error());
            return nullptr;
        }
        run->panel = std::move(*panel);
        OPENMOO2_LOG_INFO("app", "tactical battle: attacker {} against defender {}, {} records; the turn waits",
                          setup.state.combat.attacker_player, setup.state.combat.defender_player,
                          setup.state.combat.count);
        return std::make_unique<ui::TacticalScreen>(std::move(view), std::move(*art), std::move(run));
    }

    // A loaded turn that does not come to the place it was saved at: the game goes on before the turn, and says so.
    ui::Transition before_turn(const std::string& why) {
        OPENMOO2_LOG_WARN("app", "the saved battle cannot go on: {}", why);
        forget_battle_lines(session_);  // the save has them
        const bool seats = played_by_seats(session_);
        auto map = seats ? open_next_player(session_, name_) : build_galaxy_map(session_, name_);
        if (!map) {
            OPENMOO2_LOG_ERROR("app", "{}", map.error());
            return ui::Transition::quit();
        }
        if (!seats) {
            arm_loaded_reports(session_, **map);
        } else if (auto* turn = dynamic_cast<TurnBattlesScreen*>(map->get())) {
            turn->backdrop_ =
                hand_over_screen(session_, -1);  // everybody was done: the turn runs again after the notice
        }
        auto art = ui::load_notice_box_art(*session_.assets);
        auto fonts = session_.assets->fonts();
        if (!art || !fonts) {
            return ui::Transition::replace(std::move(*map));
        }
        const std::string_view text =
            session_.language == Language::german
                ? "Dieser Kampf wurde mit einer anderen Version des Programms oder der Spieldaten gespeichert und "
                  "lässt sich nicht fortsetzen. Beende den Spielzug noch einmal, dann geht das Spiel weiter."
                : "This battle was saved with another version of the program or of the game data and cannot go on. End "
                  "the turn again to go on with the game.";
        return ui::Transition::restart(
            std::move(*map), std::make_unique<ui::NoticeBoxScreen>(*art, *fonts, render::utf8_to_font_text(text),
                                                                   ui::kNoticeTextBaseMap));
    }

    Session& session_;
    std::string name_;
    BeforeTurn before_;
    bool cannot_ask_ = false;          // the turn was given up
    std::string failed_{};             // why the turn did not happen
    std::vector<LeftOut> left_out_{};  // windows of this turn that could not be shown, told after it
    std::shared_ptr<TurnWorker> worker_;
    int at_computer_ = -1;      // the human who answered last, -1 = nobody has sat down
    bool window_here_ = false;  // a window for somebody at this computer, or the call to it, lies over this screen
    bool private_seats_;        // nothing of one human's game may be seen by another (Remake)
    ui::MapCamera camera_{};    // of the map in `backdrop_` when its human does not sit in the session
    std::unique_ptr<ui::Screen> backdrop_{};
};

}  // namespace

// See the header.
void hide_lines_behind_windows(const Session& session, ui::Screen& map) {
    auto* shown = dynamic_cast<ui::GalaxyMapScreen*>(&map);
    if (session.program_is_classic() && shown != nullptr && shown->has_start_prompt()) {
        shown->hide_movement();
    }
}

void begin_turn_for_test(Session& session) {
    TurnWorker worker(session);
    static_cast<void>(worker.wait());
}

// turn_screen() and turn_button(): see turn_run.hpp.
std::unique_ptr<ui::Screen> turn_screen(Session& session, const std::string& name) {
    note_humans(session);
    BeforeTurn before{session.save, session.log, session.viewer};
    if (session.guests) {
        look_again_without_click(session);
    }
    return std::make_unique<TurnBattlesScreen>(session, name, std::move(before), std::make_shared<TurnWorker>(session));
}

ui::Transition turn_button(Session& session, const std::string& name) {
    note_humans(session);
    BeforeTurn before{session.save, session.log, session.viewer};
    auto worker = std::make_shared<TurnWorker>(session);
    if (worker->from_save()) {
        // A turn that waited for a file goes on: its screen also knows what to do when it does not come out as it was.
        return ui::Transition::replace(
            std::make_unique<TurnBattlesScreen>(session, name, std::move(before), std::move(worker)));
    }
    if (wait_and_read(session, *worker) == TurnWorker::State::done) {
        OPENMOO2_LOG_DEBUG("app", "turn button: turn thread started for '{}'", log::path_str(content::from_utf8(name)));
        std::string err = worker->error();
        worker.reset();
        if (!err.empty() && take_back(session, err, before, nullptr)) {
            err.clear();
        }
        return next_map(session, name, err, false);
    }
    return ui::Transition::replace(
        std::make_unique<TurnBattlesScreen>(session, name, std::move(before), std::move(worker)));
}

}  // namespace openmoo2::app
