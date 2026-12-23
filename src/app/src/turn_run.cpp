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
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "auto_turn.hpp"
#include "battle_questions.hpp"
#include "fleet_handlers.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/run_turns.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/sim/tactical_campaign.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/screen_chain.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/tactical_screen.hpp"
#include "openmoo2/ui/video.hpp"
#include "turn_box.hpp"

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

// The turn on its own thread. The battle hooks hand a battle's set-up or a question to the screen thread and wait until
// it is answered; the screen thread only touches the turn's state while the worker waits. An answer is handed over by
// the next wait(), never earlier: the rest of the program's frame still reads the session.
class TurnWorker {
public:
    enum class State : std::uint8_t { running, battle, question, done };

    explicit TurnWorker(Session& session) : session_(session) {
        thread_ = std::thread([this] { run(); });
    }
    TurnWorker(const TurnWorker&) = delete;
    TurnWorker& operator=(const TurnWorker&) = delete;
    TurnWorker(TurnWorker&&) = delete;
    TurnWorker& operator=(TurnWorker&&) = delete;
    // Leaving early (the program quits during a battle): the battle is fought by the auto-resolve, every further
    // question gets no answer, and the turn ends.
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
    }

    // Hands over the answer, if there is one, and blocks while the turn runs: a battle or a question waits for the
    // screen, or the turn is over.
    State wait() {
        std::unique_lock lock(m_);
        if (answered_ && waiting()) {
            state_ = State::running;
            cv_.notify_all();
        }
        cv_.wait(lock, [this] { return state_ != State::running; });
        return state_;
    }
    // The waiting battle and the turn's state (valid while wait() says `battle`).
    [[nodiscard]] const sim::TacticalSetup& battle() const { return *setup_; }
    [[nodiscard]] const sim::TurnState& turn() const { return *turn_; }
    // The waiting question (valid while wait() says `question`).
    [[nodiscard]] const BattleQuestion& question() const { return question_; }
    // The screen's answer: the winner check and the end state, or nothing (not ended, a path that is not ported).
    void answer(std::optional<int> result, const ui::TacticalRun* end) {
        const std::lock_guard lock(m_);
        if (state_ != State::battle) {
            return;
        }
        if (result && end != nullptr) {
            setup_->state = end->state;
            turn_->tactical_settings.legal_boxes = end->legal_boxes ? 1 : 0;  // the other three: the turn itself
            turn_->tactical_settings.grid = end->grid ? 1 : 0;
        }
        result_ = result;
        answered_ = true;
    }
    void reply(BattleAnswer value) {
        const std::lock_guard lock(m_);
        if (state_ == State::question) {
            reply_ = value;
            answered_ = true;
        }
    }
    [[nodiscard]] const std::string& error() const noexcept { return error_; }  // after `done`

private:
    [[nodiscard]] bool waiting() const noexcept { return state_ == State::battle || state_ == State::question; }

    void run() {
        using Kind = BattleQuestion::Kind;
        sim::TurnHooks hooks;
        hooks.tactical_play = [this](sim::TurnState& ts, sim::TacticalSetup& setup) { return play(ts, setup); };
        hooks.battle_target = [this](sim::TurnState& ts, sim::EconomyState& st, int star, int human) {
            return ask({.kind = Kind::target, .turn = &ts, .tables = &st, .star = star, .human = human});
        };
        hooks.colony_choice = [this](sim::TurnState& ts, sim::EconomyState& st, const sim::ColonyChoice& choice) {
            return ask({.kind = Kind::choice, .turn = &ts, .tables = &st, .choice = choice}).first;
        };
        hooks.colony_bombing = [this](sim::TurnState& ts, sim::EconomyState& st, const sim::ColonyChoice& choice,
                                      const sim::ColonyBombing& bombing) {
            return ask({.kind = Kind::bombing, .turn = &ts, .tables = &st, .choice = choice, .bombing = bombing}).first;
        };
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

    // Blocks until the screen thread has answered (or the program quits).
    void pause(std::unique_lock<std::mutex>& lock, State state) {
        answered_ = false;
        state_ = state;
        cv_.notify_all();
        cv_.wait(lock, [this] { return state_ == State::running; });
    }

    std::optional<int> play(sim::TurnState& ts, sim::TacticalSetup& setup) {
        std::unique_lock lock(m_);
        if (cancel_) {
            return std::nullopt;
        }
        setup_ = &setup;
        turn_ = &ts;
        result_.reset();
        pause(lock, State::battle);
        setup_ = nullptr;
        turn_ = nullptr;
        return result_;
    }

    BattleAnswer ask(BattleQuestion question) {
        std::unique_lock lock(m_);
        if (cancel_) {
            return kNoBattleAnswer;
        }
        question_ = std::move(question);
        reply_ = kNoBattleAnswer;
        pause(lock, State::question);
        question_ = {};
        return reply_;
    }

    Session& session_;
    std::mutex m_;
    std::condition_variable cv_;
    State state_ = State::running;
    sim::TacticalSetup* setup_ = nullptr;
    sim::TurnState* turn_ = nullptr;
    BattleQuestion question_{};
    bool attacked_seen_ = false;  // the window "attacked" was shown for the battle whose report comes next
    BattleAnswer reply_ = kNoBattleAnswer;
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
    if (err.empty() && hotseat_game(session) && !session.game_end) {
        auto seats = open_next_player(session, name);  // the next human picks himself before anything is shown
        if (seats) {
            return ui::Transition::replace(std::move(*seats));
        }
        OPENMOO2_LOG_ERROR("app", "{}", seats.error());
    }
    const bool running = run_after_turn(session, err.empty());  // #294: reads the windows of a quiet turn
    auto next = build_galaxy_map(session, name);
    if (!next) {
        OPENMOO2_LOG_ERROR("app", "{}", next.error());
        return replace ? ui::Transition::quit() : ui::Transition::stay();
    }
    if (err.empty()) {
        arm_research_prompt(session, **next);
        arm_next_turn(session, **next);
        arm_turn_box(session, **next);
        if (running) {
            arm_run_turns(session, **next);
        }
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
        : session_(session),
          name_(std::move(name)),
          worker_(std::move(worker)),
          at_computer_(session.viewer),
          private_seats_(hotseat_game(session) && session.game_mode == save::SidecarMode::modern) {}

    [[nodiscard]] std::string_view name() const noexcept override { return "turn-battles"; }
    ui::Transition handle(const ui::InputEvent& /*event*/) override { return ui::Transition::stay(); }
    ui::Transition tick() override {
        const TurnWorker::State state = worker_->wait();
        if (state == TurnWorker::State::question) {
            if (auto call = call_human(human_of(worker_->question()))) {
                return ui::Transition::push(std::move(call));
            }
            stop_run(session_, "Run stopped at a battle.", "Durchlauf bei einem Kampf angehalten.");
            return question_screen();
        }
        if (state == TurnWorker::State::battle) {
            stop_run(session_, "Run stopped at a battle.", "Durchlauf bei einem Kampf angehalten.");
            backdrop_.reset();
            if (auto call = call_human(human_of(worker_->battle()))) {
                return ui::Transition::push(std::move(call));
            }
            if (auto screen = battle_screen()) {
                return ui::Transition::push(with_extra_star_film(std::move(screen)));
            }
            worker_->answer(std::nullopt, nullptr);  // the auto-resolve fights it
            return ui::Transition::stay();
        }
        const std::string err = worker_->error();
        worker_.reset();
        return next_map(session_, name_, err, true);
    }
    // The map behind a dialog follows the width of the canvas, like the map of the turn.
    [[nodiscard]] bool wide() const noexcept override { return !backdrop_ || backdrop_->wide(); }
    void draw(ui::Surface& surface) override {
        if (backdrop_) {
            backdrop_->set_canvas_width(canvas_width());
            backdrop_->draw(surface);
        } else {
            surface.fill(0);
        }
    }

private:
    // Remake with several humans at one computer: whose eyes the question is for; -1 = everybody may see it (a battle
    // of two humans, the notice that one attacks, the report).
    [[nodiscard]] int human_of(const BattleQuestion& q) const {
        using Kind = BattleQuestion::Kind;
        switch (q.kind) {
            case Kind::target:
            case Kind::noncombat:
            case Kind::monster:
                return q.human;
            case Kind::choice:
            case Kind::bombing:
                return only_human(q.choice.attacker, -1);
            default:
                return -1;
        }
    }
    [[nodiscard]] int human_of(const sim::TacticalSetup& setup) const {
        return only_human(setup.state.combat.attacker_player, setup.state.combat.defender_player);
    }
    [[nodiscard]] int only_human(int a, int b) const {
        const auto seats = save::living_seats(*session_.save);
        const auto human = [&seats](int p) {
            return std::ranges::any_of(seats, [p](const save::Seat& s) { return static_cast<int>(s.empire) == p; });
        };
        return human(a) == human(b) ? -1 : (human(a) ? a : b);
    }
    // The console that calls another human to the computer, once per change; null when he sits there already.
    std::unique_ptr<ui::Screen> call_human(int empire) {
        if (!private_seats_ || empire < 0 || empire == at_computer_) {
            return nullptr;
        }
        at_computer_ = empire;
        backdrop_ = hand_over_screen(session_, -1);
        return hand_over_screen(session_, empire);
    }

    // The dialog of the waiting question over the galaxy map as the battle step sees it (a picture only: the map below
    // a dialog gets no input).
    ui::Transition question_screen() {
        BattleQuestion q = worker_->question();
        auto snapshot = battle_snapshot(session_, q);
        if (snapshot) {
            const auto own = std::exchange(session_.save, *snapshot);
            // What everybody sees stands over the empty console, not over one human's map.
            const bool hidden = private_seats_ && human_of(q) < 0;
            auto map = hidden ? Expected<std::unique_ptr<ui::Screen>, std::string>{hand_over_screen(session_, -1)}
                              : build_galaxy_map(session_, name_);
            session_.save = own;
            if (map && *map) {
                backdrop_ = std::move(*map);
                if (auto* shown = dynamic_cast<ui::GalaxyMapScreen*>(backdrop_.get())) {
                    shown->set_turn_picture(false);
                    q.panel_style = [shown] { return shown->panel_text_style(); };  // below the dialog as long as it
                }
            } else if (!map) {
                OPENMOO2_LOG_WARN("app", "battle step: no map behind the dialog: {}", map.error());
            }
        }
        auto screen =
            snapshot ? battle_question_screen(session_, q, *snapshot, confirmed_,
                                              [w = worker_](BattleAnswer a) { w->reply(a); })
                     : Expected<std::unique_ptr<ui::Screen>, std::string>{Unexpected<std::string>{snapshot.error()}};
        if (!screen) {
            OPENMOO2_LOG_WARN("app", "battle step: {}; the question gets no answer", screen.error());
            worker_->reply(kNoBattleAnswer);
            return ui::Transition::stay();
        }
        // The ground combat screen opens with the picture fading out and in; it closes without a fade.
        const bool fades = (*screen)->name() == "ground-combat";
        return ui::Transition::push(std::move(*screen)).fading(fades, fades);
    }

    // The film before the battle at the extra star (docs/re/videos.md "Event clips", #229): the original plays it
    // when the combat routine starts for that star, before the battle screen; a key or the left button ends it.
    // Without a sound sink the program plays no films (as the ending clips).
    std::unique_ptr<ui::Screen> with_extra_star_film(std::unique_ptr<ui::Screen> battle) const {
        if (!worker_->battle().extra_star || !session_.files || session_.audio_sink == nullptr) {
            return battle;
        }
        content::DataFiles& files = *session_.files;
        audio::AudioSink& sink = *session_.audio_sink;
        const ui::VideoFit fit = session_.video_fit;
        auto held = std::make_shared<std::unique_ptr<ui::Screen>>(std::move(battle));
        std::vector<ui::ScreenChain::Stage> stages;
        stages.push_back([&files, &sink, fit]() -> std::unique_ptr<ui::Screen> {
            return std::make_unique<ui::VideoSequenceScreen>(
                std::vector<ui::VideoStep>{{.clip = std::string{kExtraStarClip}}}, make_video_loader(files, sink), fit);
        });
        stages.push_back([held]() { return std::move(*held); });
        return std::make_unique<ui::ScreenChain>(std::move(stages));
    }

    std::unique_ptr<ui::Screen> battle_screen() {
        const sim::TacticalSetup& setup = worker_->battle();
        const sim::TurnState& ts = worker_->turn();
        if (!session_.rules || !session_.assets) {
            OPENMOO2_LOG_WARN("app", "tactical battle: no rule tables or pictures; the auto-resolve fights it");
            return nullptr;
        }
        auto run = std::make_unique<ui::TacticalRun>();
        run->state = setup.state;
        run->pictures = ts.effect_pictures;
        run->combat = &session_.rules->combat;
        run->rules = &session_.rules->tactical;
        run->design = &session_.rules->design;
        run->options = ts.tactical_options;
        run->legal_boxes = ts.tactical_settings.legal_boxes != 0;
        run->grid = ts.tactical_settings.grid != 0;
        run->scan = battle_scan(session_);
        run->colony_hits = setup.colony_hits;  // works on the turn's tables, which wait for the battle's end
        run->max_rounds = kMaxRounds;
        run->in_turn = true;
        run->sound = [&s = session_](const audio::EffectOrder& order) { s.pending_effects.push_back(order); };
        run->close_after = 2 * ui::ScreenStack::kTicksPerSecond;
        run->on_end = [w = worker_](const ui::TacticalRun& r, int result, int rounds, std::string_view unsupported) {
            if (!unsupported.empty() || result == 0) {
                OPENMOO2_LOG_WARN("app", "tactical battle stopped after {} rounds ({}): the auto-resolve fights it",
                                  rounds, unsupported.empty() ? std::string_view{"no winner"} : unsupported);
                w->answer(std::nullopt, nullptr);
                return;
            }
            OPENMOO2_LOG_INFO("app", "tactical battle ended: result {} after {} rounds", result, rounds);
            w->answer(result, &r);
        };
        auto view = ui::tactical_setup_from_state(run->state, ts.current_player);
        view.screen_before = std::exchange(session_.battle_choice_palette, nullptr);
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

    static constexpr std::string_view kExtraStarClip = "DIMTVFIN";
    static constexpr int kMaxRounds = 1000;  // as the turn's own AUTO battle (run_tactical_battle)
    Session& session_;
    std::string name_;
    std::shared_ptr<TurnWorker> worker_;
    int at_computer_;     // the human who answered last
    bool private_seats_;  // nothing of one human's game may be seen by another (Remake)
    std::unique_ptr<ui::Screen> backdrop_{};
    std::shared_ptr<ConfirmedAttacks> confirmed_ = std::make_shared<ConfirmedAttacks>();
};

}  // namespace

std::unique_ptr<ui::Screen> turn_screen(Session& session, const std::string& name) {
    return std::make_unique<TurnBattlesScreen>(session, name, std::make_shared<TurnWorker>(session));
}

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
