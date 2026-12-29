// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Who waits to speak, what the player answers, and what comes of it (campaign_talk.hpp).
#include "campaign_talk.hpp"

#include <algorithm>
#include <format>
#include <iterator>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "campaign_boxes.hpp"
#include "campaign_story.hpp"
#include "game_inputs.hpp"
#include "job_memory.hpp"
#include "openmoo2/app/turn_reports.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/sidecar.hpp"
#include "openmoo2/save/turn_state.hpp"

namespace openmoo2::app {

void change_campaign(Session& session, const std::function<void(CampaignGame&)>& change) {
    if (session.campaign) {
        auto after = std::make_shared<CampaignGame>(*session.campaign);
        change(*after);
        session.campaign = std::move(after);
    }
}

void note_campaign(Session& session, std::string_view text) {
    if (session.save) {
        std::ranges::move(save::journal_lines(std::int64_t{save::full_stardate(*session.save)}, text),
                          std::back_inserter(session.journal));
    }
}

// ---- who waits ----

namespace {
// Of several people at one computer only the one whose campaign it is.
bool his_campaign(const Session& session) noexcept {
    return session.campaign && static_cast<int>(session.viewer) == session.campaign->mission.human;
}
}  // namespace

bool scene_waits(const Session& session) noexcept {
    // A question that was put off comes back when the map is over: it cannot be answered later.
    return his_campaign(session) && !session.campaign->state.scenes.empty() &&
           (!session.campaign->answer_later || session.campaign->map_ended());
}

bool question_waits(const Session& session) noexcept {
    return his_campaign(session) && sim::question_waits(session.campaign->mission, session.campaign->state);
}

void ask_again(Session& session) {
    change_campaign(session, [](CampaignGame& now) { now.answer_later = false; });
}

bool somebody_speaks(const Session& session) {
    if (!scene_waits(session)) {
        return false;
    }
    const CampaignGame& game = *session.campaign;
    const campaign::Campaign& c = game.package->campaign;
    return question_waits(session) || std::ranges::any_of(game.state.scenes, [&](const sim::WaitingScene& waits) {
               const auto at = static_cast<std::size_t>(waits.scene);
               return at < c.scenes.size() &&
                      !campaign::shown_now(c, c.scenes[at].talk, game.state.variables, game.run.level).empty();
           });
}

void note_campaign_talk(Session& session, int empire) {
    if (his_campaign(session) && session.campaign->mission.asks_kept) {
        change_campaign(session, [empire](CampaignGame& now) { sim::note_talk(now.mission, now.state, empire); });
    }
}

// ---- an answer on a map ----

std::string answer_campaign(Session& session, int scene, int answer) {
    if (!session.campaign || !session.save || !session.rules) {
        return "no campaign is played";
    }
    auto state = save::to_turn_state(*session.save, session.save_name);
    if (!state) {
        return state.error().message;
    }
    const sim::MissionTalk* const talk = sim::question_of(session.campaign->mission, scene);
    const auto at = static_cast<std::size_t>(std::max(answer, 0));
    const bool touches =
        talk != nullptr && at < talk->answers.size() &&
        std::ranges::any_of(
            talk->answers[at].then, [](const sim::CampaignOrder& o) { return sim::touches_game(o.kind); });
    if (touches) {
        // As for every order: ships and designs have their names from the player's data (#541). What only changes the
        // story needs none of it.
        for (auto* fill : {&fill_nebulae, &fill_ship_texts, &fill_ship_names}) {
            if (const std::string error = fill(session, *state); !error.empty()) {
                tell_data_stop(session, DataStop::order, error);
                return error;
            }
        }
    }
    const auto rules = play_rules(session);
    state->job_memory = jobs_remembered(session, *state, *rules);
    auto after = std::make_shared<CampaignGame>(*session.campaign);
    sim::MissionStep step;
    if (std::string why = sim::answer_scene(*state, after->mission, after->state, scene, answer, step, rules.get());
        !why.empty()) {
        OPENMOO2_LOG_WARN("app", "campaign: the answer is refused: {}", why);
        return why;
    }
    if (step.game_changed) {
        auto next = std::make_shared<save::SaveFile>(*session.save);
        if (auto error = save::apply_turn_state(*next, *state, session.save_name)) {
            return error->message;
        }
        session.replay.catch_up(session);  // the next step of the recording holds what the answer changed
        const auto before = session.save;
        session.save = std::move(next);
        keep_jobs(session, before);
        ++session.revision;
    }
    session.campaign = std::move(after);
    session.open_window.reset();
    session.undo.end_chain(UndoEnd::answered);  // what was said is said
    note_campaign(session, sim::answer_text(session.campaign->mission.human, scene, answer));
    for (const std::string& order : step.journal) {
        note_campaign(session, order);
    }
    for (std::string& report : news_reports(session, *session.campaign, step.news)) {
        session.pending_reports.push_back(std::move(report));
    }
    return {};
}

void answer_by_itself(Session& session) {
    // Every answer uses one up or ends its talk, and a talk goes only on: this ends long before the limit.
    constexpr std::size_t kMost = campaign::kMaxScenes * campaign::kMaxAnswers;
    for (std::size_t n = 0; n < kMost && session.campaign && session.save &&
                            sim::question_waits(session.campaign->mission, session.campaign->state);
         ++n) {
        const CampaignGame& game = *session.campaign;
        const auto waits = std::ranges::find_if(game.state.scenes, [&](const sim::WaitingScene& s) {
            return sim::question_of(game.mission, s.scene) != nullptr;
        });
        if (waits == game.state.scenes.end()) {
            return;
        }
        const int scene = waits->scene;
        if (waits->reply < 0) {
            const auto state = save::to_turn_state(*session.save, session.save_name);
            const int answer = state ? sim::answer_by_itself(*state, game.mission, game.state, scene) : -1;
            if (const std::string why = answer_campaign(session, scene, answer); !why.empty()) {
                OPENMOO2_LOG_WARN("app", "campaign: scene {} has no answer: {}", scene, why);
                return;
            }
        }
        // Nobody hears the reply. What is only told waits for somebody who listens.
        change_campaign(session, [scene](CampaignGame& now) {
            std::vector<sim::WaitingScene>& all = now.state.scenes;
            if (const auto it = std::ranges::find(all, scene, &sim::WaitingScene::scene); it != all.end()) {
                std::rotate(all.begin(), it, it + 1);
                sim::scene_heard(now.mission, now.state);
            }
        });
    }
}

// ---- the talks of a map ----

namespace {

// How a talk goes on: `room` = the one that is on the screen, `asked` = the scene whose question comes once more, so
// that its words are not told again.
struct GoingOn {
    bool before_briefing = false;
    std::optional<campaign::Room> room{};
    int asked = -1;
};

// The talk goes on in the room that is there; a box has nobody who could come in again.
bool same_room(const GoingOn& on, const campaign::Room& room) {
    return on.room == room && room.kind != campaign::RoomKind::box && room.kind != campaign::RoomKind::leader;
}

ui::Transition show_scenes(Session& session, const std::function<ui::Transition()>& then, GoingOn on);

// The scene in front, or `then` when none waits. What comes behind a scene that shows nothing goes into `at_once` as
// long as that waits for it.
struct NextScene {
    bool showing = true;
    std::optional<GoingOn> next{};
};
ui::Transition show_first_scene(Session& session, const std::function<ui::Transition()>& then, const GoingOn& on,
                                const std::shared_ptr<NextScene>& at_once) {
    if (!scene_waits(session) || (on.before_briefing && !session.campaign->state.scenes.front().before)) {
        return then ? then() : ui::Transition::stay();
    }
    const std::shared_ptr<const CampaignGame> game = session.campaign;
    const sim::WaitingScene waits = game->state.scenes.front();
    const std::vector<campaign::Scene>& scenes = game->package->campaign.scenes;
    std::vector<StoryItem> items;
    std::optional<campaign::Room> room;
    if (static_cast<std::size_t>(waits.scene) < scenes.size()) {  // the checks of a save let no other through
        const campaign::Scene& scene = scenes[static_cast<std::size_t>(waits.scene)];
        room = scene.room;
        const TalkPlace place{.package = *game->package, .run = game->run, .variables = game->state.variables};
        OPENMOO2_LOG_INFO("app", "campaign: scene {} of turn {}, {} wait", scene.id, waits.turn,
                          game->state.scenes.size());
        StoryItem item{.title = talk_title(session, place), .room = scene.room, .there = same_room(on, scene.room)};
        const auto reply = static_cast<std::size_t>(std::max(waits.reply, 0));
        if (waits.reply >= 0 && reply < scene.answers.size()) {
            item.lines = talk_lines(session, place, scene.answers[reply].reply);
        } else if (on.asked != waits.scene) {
            item.lines = talk_lines(session, place, scene.talk);
        }
        if (const sim::MissionTalk* talk = sim::question_of(game->mission, waits.scene);
            talk != nullptr && waits.reply < 0) {
            const auto now = save::to_turn_state(*session.save, session.save_name);
            const auto open = [&](std::size_t answer) {
                return now && sim::answer_open(*now, game->mission, game->state, talk->answers.at(answer));
            };
            const GoingOn next{.before_briefing = on.before_briefing, .room = scene.room, .asked = waits.scene};
            auto question = talk_question(session, place, scene, waits.used, open,
                                          [&session, then, next, scene = waits.scene](std::size_t answer) {
                                              // Refused only when a file of the data is missing, which the program
                                              // tells: the question stays.
                                              (void)answer_campaign(session, scene, static_cast<int>(answer));
                                              keep_end_of_map(session);  // what was answered behind the end stays
                                              return show_scenes(session, then, next);
                                          });
            // The map can be looked at first. Not before the briefing, whose pages may hang on the answer, nor when the
            // map is over.
            if (!waits.before && !game->map_ended()) {
                question->leave = [&session, then] {
                    OPENMOO2_LOG_DEBUG("app", "campaign: the player answers later");
                    change_campaign(session, [](CampaignGame& later) { later.answer_later = true; });
                    return then ? then() : ui::Transition::stay();
                };
            }
            item.ask = std::move(question);
        }
        items.push_back(std::move(item));
    }
    return show_story(session, std::move(items), [&session, then, on, waits, room, at_once] {
        change_campaign(session, [](CampaignGame& now) { sim::scene_heard(now.mission, now.state); });
        keep_end_of_map(session);
        const GoingOn next{
            .before_briefing = on.before_briefing, .room = room, .asked = waits.reply >= 0 ? waits.scene : -1};
        if (at_once->showing) {
            at_once->next = next;
            return ui::Transition::stay();
        }
        return show_scenes(session, then, next);
    });
}

// The scenes that wait. Those that show nothing are passed one after the other, not each inside the one before.
ui::Transition show_scenes(Session& session, const std::function<ui::Transition()>& then, GoingOn on) {
    while (true) {
        const auto at_once = std::make_shared<NextScene>();
        ui::Transition shown = show_first_scene(session, then, on, at_once);
        at_once->showing = false;
        if (!at_once->next) {
            return shown;
        }
        on = *at_once->next;
    }
}

}  // namespace

ui::Transition show_waiting_scenes(Session& session, std::function<ui::Transition()> then) {
    return show_scenes(session, then, {});
}

ui::Transition show_scenes_before_briefing(Session& session, std::function<ui::Transition()> then) {
    return show_scenes(session, then, {.before_briefing = true});
}

// ---- a sequence ----

namespace {

// A sequence on its way. The windows keep it.
class Teller : public std::enable_shared_from_this<Teller> {
public:
    using Go = std::function<ui::Transition(const campaign::Run&, bool)>;
    using Leave = std::function<ui::Transition()>;
    Teller(Session& session, std::shared_ptr<const campaign::Package> package, campaign::Run run, CampaignSeat seat,
           Go then, Leave leave)
        : session_(session),
          package_(std::move(package)),
          run_(std::move(run)),
          seat_(std::move(seat)),
          then_(std::move(then)),
          leave_(std::move(leave)) {}

    // The steps from `step` on, up to the next question.
    ui::Transition steps(std::size_t step, const std::optional<campaign::Room>& room = {}) {
        SequencePart part = sequence_story(session_, *package_, run_, seat_, step);
        if (!part.items.empty()) {
            part.items.front().there =
                part.items.front().clip < 0 && same_room({.room = room}, part.items.front().room);
        }
        if (part.asks != nullptr) {
            next_step_ = part.next;
            if (part.items.empty() || part.items.back().clip >= 0 || part.items.back().room != part.asks->room) {
                part.items.push_back({.title = title(), .room = part.asks->room});  // it asks without a word
            }
            part.items.back().ask = question(*part.asks, 0);
        }
        return show_story(
            session_, std::move(part.items),
            [self = shared_from_this()] { return self->then_(self->run_, self->answered_); }, place());
    }

private:
    [[nodiscard]] ui::BoxPlace place() const { return story_place(session_, run_); }
    [[nodiscard]] TalkPlace here() const {
        return {.package = *package_, .run = run_, .variables = run_.variables, .seat = &seat_};
    }
    [[nodiscard]] std::string title() const { return talk_title(session_, here()); }

    std::shared_ptr<StoryQuestion> question(const campaign::Scene& scene, std::uint32_t used) {
        const auto open = [&](std::size_t answer) {
            return campaign::holds(package_->campaign, scene.answers[answer].needs, run_.variables, run_.level);
        };
        auto out = talk_question(session_, here(), scene, used, open,
                                 [self = shared_from_this(), &scene, used](std::size_t answer) {
                                     return self->answered(scene, used, answer);
                                 });
        out->leave = [self = shared_from_this()] { return self->leave_(); };
        return out;
    }
    // The reply, then the question once more, the next scene of the talk, or the next step.
    ui::Transition answered(const campaign::Scene& scene, std::uint32_t used, std::size_t answer) {
        const campaign::SceneAnswer& given = scene.answers[answer];
        run_ = campaign::after_answer(package_->campaign, run_, given);
        answered_ = true;
        StoryItem reply{
            .title = title(), .room = scene.room, .lines = talk_lines(session_, here(), given.reply), .there = true};
        const auto next = [self = shared_from_this(), &scene, &given, used = used | 1U << answer] {
            if (given.again) {
                return self->talk(scene, used, scene.room, false);
            }
            const campaign::Scene* const on = self->package_->campaign.scene(given.to);
            return on != nullptr ? self->talk(*on, 0, scene.room, true) : self->steps(self->next_step_, scene.room);
        };
        return show_story(session_, {std::move(reply)}, next, place());
    }
    // A scene that a talk leads to, or the question of one once more.
    ui::Transition talk(const campaign::Scene& scene, std::uint32_t used, const campaign::Room& before, bool words) {
        StoryItem item{.title = title(), .room = scene.room, .there = same_room({.room = before}, scene.room)};
        if (words) {
            item.lines = talk_lines(session_, here(), scene.talk);
        }
        if (!scene.answers.empty()) {
            item.ask = question(scene, used);
        }
        return show_story(
            session_, {std::move(item)},
            [self = shared_from_this(), &scene] { return self->steps(self->next_step_, scene.room); }, place());
    }

    Session& session_;
    std::shared_ptr<const campaign::Package> package_;  // the scenes live in it
    campaign::Run run_;
    CampaignSeat seat_;
    Go then_;
    Leave leave_;
    bool answered_ = false;
    std::size_t next_step_ = 0;  // behind the scene that asks
};

}  // namespace

ui::Transition tell_sequence(Session& session, std::shared_ptr<const campaign::Package> package, campaign::Run run,
                             CampaignSeat seat, std::function<ui::Transition(const campaign::Run&, bool)> then,
                             std::function<ui::Transition()> leave) {
    return std::make_shared<Teller>(session, std::move(package), std::move(run), std::move(seat), std::move(then),
                                    std::move(leave))
        ->steps(0);
}

}  // namespace openmoo2::app
