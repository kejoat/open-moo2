// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "turn_run.hpp"

#include <array>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <format>
#include <memory>
#include <mutex>
#include <optional>
#include <string_view>
#include <thread>
#include <utility>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/tactical_campaign.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/tactical_screen.hpp"

namespace openmoo2::app {

sim::EffectPictures load_effect_pictures(content::DataFiles& files) {
    // Explosion kind -> archive and entry (the pictures the original's explosion animation loads).
    struct Source {
        std::string_view archive;
        std::size_t entry;
    };
    static constexpr std::array<Source, 5> kSources{
        {{"CMBTSFX.LBX", 0x34}, {"CMBTSFX.LBX", 0x34}, {"CMBTSFX.LBX", 6}, {"SPHERSFX.LBX", 0}, {"SPHERSFX.LBX", 1}}};
    sim::EffectPictures out{};
    for (std::size_t k = 0; k < kSources.size(); ++k) {
        auto lbx = files.archive(kSources[k].archive);
        if (!lbx || kSources[k].entry >= (*lbx)->count() || (*lbx)->entries[kSources[k].entry].size() < 8) {
            OPENMOO2_LOG_WARN("app", "explosion picture {} entry {} not readable: the tactical battle uses 0 x 0",
                              kSources[k].archive, kSources[k].entry);
            continue;
        }
        const auto& e = (*lbx)->entries[kSources[k].entry];
        const auto s16 = [&e](std::size_t at) {
            return static_cast<int>(static_cast<std::int16_t>(static_cast<std::uint16_t>(e[at] | (e[at + 1] << 8))));
        };
        out[k] = {s16(0), s16(6)};
    }
    return out;
}

namespace {

// The turn on its own thread. The tactical play hook hands the set-up of a battle to the screen thread and waits
// until the screen has played it; the screen thread only touches the set-up while the worker waits.
class TurnWorker {
public:
    enum class State : std::uint8_t { running, battle, done };

    explicit TurnWorker(Session& session) : session_(session) {
        thread_ = std::thread([this] { run(); });
    }
    TurnWorker(const TurnWorker&) = delete;
    TurnWorker& operator=(const TurnWorker&) = delete;
    TurnWorker(TurnWorker&&) = delete;
    TurnWorker& operator=(TurnWorker&&) = delete;
    // Leaving early (the program quits during a battle): the battle is fought by the auto-resolve and the turn ends.
    ~TurnWorker() {
        {
            const std::lock_guard lock(m_);
            cancel_ = true;
            if (state_ == State::battle) {
                result_.reset();
                answered_ = true;
                state_ = State::running;
            }
        }
        cv_.notify_all();
        if (thread_.joinable()) {
            thread_.join();
        }
    }

    // Blocks while the turn runs: a battle waits for the screen, or the turn is over.
    State wait() {
        std::unique_lock lock(m_);
        cv_.wait(lock, [this] { return state_ != State::running; });
        return state_;
    }
    // The waiting battle and the turn's state (valid while wait() says `battle`).
    [[nodiscard]] const sim::TacticalSetup& battle() const { return *setup_; }
    [[nodiscard]] const sim::TurnState& turn() const { return *turn_; }
    // The screen's answer: the winner check and the end state, or nothing (not ended, a path that is not ported).
    void answer(std::optional<int> result, const sim::TacticalState* end) {
        {
            const std::lock_guard lock(m_);
            if (state_ != State::battle) {
                return;
            }
            if (result && end != nullptr) {
                setup_->state = *end;
            }
            result_ = result;
            answered_ = true;
            state_ = State::running;
        }
        cv_.notify_all();
    }
    [[nodiscard]] const std::string& error() const noexcept { return error_; }  // after `done`

private:
    void run() {
        sim::TurnHooks hooks;
        hooks.tactical_play = [this](sim::TurnState& ts, sim::TacticalSetup& setup) { return play(ts, setup); };
        std::string err;
        try {
            err = end_turn(session_, hooks);
        } catch (const std::exception& e) {
            err = std::format("end turn: {}", e.what());
        }
        {
            const std::lock_guard lock(m_);
            error_ = std::move(err);
            state_ = State::done;
        }
        cv_.notify_all();
    }

    std::optional<int> play(sim::TurnState& ts, sim::TacticalSetup& setup) {
        std::unique_lock lock(m_);
        if (cancel_) {
            return std::nullopt;
        }
        setup_ = &setup;
        turn_ = &ts;
        answered_ = false;
        state_ = State::battle;
        cv_.notify_all();
        cv_.wait(lock, [this] { return answered_; });
        setup_ = nullptr;
        turn_ = nullptr;
        return result_;
    }

    Session& session_;
    std::mutex m_;
    std::condition_variable cv_;
    State state_ = State::running;
    sim::TacticalSetup* setup_ = nullptr;
    sim::TurnState* turn_ = nullptr;
    bool answered_ = false;
    bool cancel_ = false;
    std::optional<int> result_;
    std::string error_;
    std::thread thread_;  // last: starts after every other member exists
};

// The next galaxy map after the turn (or the unchanged game's map after an error).
ui::Transition next_map(Session& session, const std::string& name, const std::string& err, bool replace) {
    if (!err.empty()) {
        OPENMOO2_LOG_ERROR("app", "{}", err);
        if (!replace) {
            return ui::Transition::stay();
        }
    }
    auto next = build_galaxy_map(session, name);
    if (!next) {
        OPENMOO2_LOG_ERROR("app", "{}", next.error());
        return replace ? ui::Transition::quit() : ui::Transition::stay();
    }
    if (err.empty()) {
        arm_research_prompt(session, **next);
    }
    if (session.game_end) {
        // The game is over: clips, score screens and the hall of fame take the map's place (#207).
        auto flow = open_end_of_game(session, session.main_menu);
        if (flow) {
            return ui::Transition::replace(std::move(*flow));
        }
        OPENMOO2_LOG_ERROR("app", "{}", flow.error());
    }
    return ui::Transition::replace(std::move(*next));
}

// Stands in for the galaxy map while the turn runs: opens the tactical screen of every battle the turn pauses for,
// then the next map.
class TurnBattlesScreen final : public ui::Screen {
public:
    TurnBattlesScreen(Session& session, std::string name, std::shared_ptr<TurnWorker> worker)
        : session_(session), name_(std::move(name)), worker_(std::move(worker)) {}

    [[nodiscard]] std::string_view name() const noexcept override { return "turn-battles"; }
    ui::Transition handle(const ui::InputEvent& /*event*/) override { return ui::Transition::stay(); }
    ui::Transition tick() override {
        if (worker_->wait() == TurnWorker::State::battle) {
            if (auto screen = battle_screen()) {
                return ui::Transition::push(std::move(screen));
            }
            worker_->answer(std::nullopt, nullptr);  // the auto-resolve fights it
            return ui::Transition::stay();
        }
        const std::string err = worker_->error();
        worker_.reset();
        return next_map(session_, name_, err, true);
    }
    void draw(ui::Surface& surface) override { surface.fill(0); }

private:
    std::unique_ptr<ui::Screen> battle_screen() {
        const sim::TacticalSetup& setup = worker_->battle();
        const sim::TurnState& ts = worker_->turn();
        if (!session_.rules || !session_.assets) {
            OPENMOO2_LOG_WARN("app", "tactical battle: no rule tables or pictures; the auto-resolve fights it");
            return nullptr;
        }
        if (setup.state.initiative != 0) {
            OPENMOO2_LOG_WARN("app",
                              "tactical battle: the ship initiative option is not ported; the auto-resolve "
                              "fights it");
            return nullptr;
        }
        auto run = std::make_unique<ui::TacticalRun>();
        run->state = setup.state;
        run->pictures = ts.effect_pictures;
        run->combat = &session_.rules->combat;
        run->rules = &session_.rules->tactical;
        run->design = &session_.rules->design;
        run->options = ts.tactical_options;
        run->max_rounds = kMaxRounds;
        run->in_turn = true;
        run->close_after = 2 * ui::ScreenStack::kTicksPerSecond;
        run->on_end = [w = worker_](const ui::TacticalRun& r, int result, int rounds, std::string_view unsupported) {
            if (!unsupported.empty() || result == 0) {
                OPENMOO2_LOG_WARN("app", "tactical battle stopped after {} rounds ({}): the auto-resolve fights it",
                                  rounds, unsupported.empty() ? std::string_view{"no winner"} : unsupported);
                w->answer(std::nullopt, nullptr);
                return;
            }
            OPENMOO2_LOG_INFO("app", "tactical battle ended: result {} after {} rounds", result, rounds);
            w->answer(result, &r.state);
        };
        auto view = ui::tactical_setup_from_state(run->state, ts.current_player);
        auto art = ui::load_tactical_art(*session_.assets, view);
        if (!art) {
            OPENMOO2_LOG_WARN("app", "tactical battle: {}; the auto-resolve fights it", art.error());
            return nullptr;
        }
        auto panel = ui::load_tactical_panel_art(*session_.assets);
        if (!panel) {
            OPENMOO2_LOG_WARN("app", "tactical battle: {}; the auto-resolve fights it", panel.error());
            return nullptr;
        }
        run->panel = std::move(*panel);
        OPENMOO2_LOG_INFO("app", "tactical battle: attacker {} against defender {}, {} records; the turn waits",
                          setup.state.combat.attacker_player, setup.state.combat.defender_player,
                          setup.state.combat.count);
        return std::make_unique<ui::TacticalScreen>(std::move(view), std::move(*art), std::move(run));
    }

    static constexpr int kMaxRounds = 1000;  // as the turn's own AUTO battle (run_tactical_battle)
    Session& session_;
    std::string name_;
    std::shared_ptr<TurnWorker> worker_;
};

}  // namespace

ui::Transition turn_button(Session& session, const std::string& name) {
    auto worker = std::make_shared<TurnWorker>(session);
    if (worker->wait() == TurnWorker::State::done) {
        const std::string err = worker->error();
        worker.reset();
        return next_map(session, name, err, false);
    }
    return ui::Transition::replace(std::make_unique<TurnBattlesScreen>(session, name, std::move(worker)));
}

}  // namespace openmoo2::app
