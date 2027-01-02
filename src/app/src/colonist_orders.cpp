// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Colonists moved between colonies from the colonies list and the colony screen (colonist_orders.hpp): pick up, drop,
// the questions and reports of the original.
#include "openmoo2/app/colonist_orders.hpp"

#include <array>
#include <memory>
#include <string>
#include <utility>

#include "battle_questions.hpp"
#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/save/colony_state.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/titled_box.hpp"
#include "settings_effects.hpp"
#include "shown_names.hpp"
#include "switch_asks.hpp"
#include "translated_sentences.hpp"

namespace openmoo2::app {

bool trip_report_fixed(const Session& session) {
    return rule_option_on(session, "fix.ui.trip_report");
}

Expected<std::shared_ptr<const ui::ColoniesListArt>, std::string> colonies_art(const Session& session,
                                                                               const sim::ColoniesListView& view) {
    return ui::load_colonies_list_art(
        *session.assets, view,
        session.program_is_classic() ? ui::ColoniesBarLook::original : ui::ColoniesBarLook::tidied);
}

namespace {

using Done = ui::ColoniesListScreen::ColonistHandlers::Done;

// E string numbers: questions, their declined forms, refusals, report.
// Offset of the race name in a player record; the two special colonist kinds.
// E string numbers.
constexpr std::size_t kAskTurns = 0x209, kAskFullLater = 0x203, kAskBothLater = 0x204;
constexpr std::size_t kDeclinedTurns = 0xFE, kDeclinedFull = 0xFD, kDeclinedBoth = 0xFC;
constexpr std::size_t kOutpost = 0x1FD, kLastColonist = 0x241, kTooMany = 0x24D, kBlockaded = 0x207,
                      kNoFreighters = 0x184, kOtherOwner = 0x211, kConquered = 0x20E, kNoReason = 0xE4;
constexpr std::size_t kSentAlready = 0x80, kRefusalTitle = 0x1D6, kReportTitle = 0x1D5, kReport = 0x1D1,
                      kTargetBlockaded = 0x84, kJobsChanged = 0x83;
constexpr std::size_t kNoRoomInJob = 0x187, kFarmersOnly = 0x20A, kFixedJob = 0x20C;
constexpr std::size_t kColonistFormat = 0x4C, kConqueredWord = 0x256, kFixedKindName = 0xB3, kFarmerKindName = 0x255;
constexpr std::array<std::size_t, 3> kJobWords{0x123, 0x22D, 0x1C7};
constexpr unsigned kItalian = 4;

// What the boxes need from the player's data.
struct Boxes {
    std::shared_ptr<const ui::NoticeBoxArt> notice{};
    std::shared_ptr<const ui::ConfirmBoxArt> question{};
    std::shared_ptr<const render::FontSet> fonts{};
    std::shared_ptr<const formats::StringTable> e{};
    unsigned language = 0;

    [[nodiscard]] std::string text(std::size_t number) const {
        auto s = e->at(number);
        return s ? std::string{*s} : std::string{};
    }
    template <typename... Args>
        requires(sizeof...(Args) > 0)
    [[nodiscard]] std::string text(std::size_t number, Args... args) const {
        return format_game_text(text(number), std::array<FormatArg, sizeof...(Args)>{FormatArg{args}...});
    }
    [[nodiscard]] std::unique_ptr<ui::Screen> plain(std::size_t number) const {
        OPENMOO2_LOG_DEBUG("app", "colonists: message box {:#x}", number);
        return std::make_unique<ui::NoticeBoxScreen>(notice, fonts, text(number));
    }
};

// The boxes' pictures, fonts and texts; nullptr (logged) when something is missing.
std::shared_ptr<const Boxes> load_boxes(const Session& session) {
    auto notice = ui::load_notice_box_art(*session.assets);
    auto question = ui::load_confirm_box_art(*session.assets);
    auto fonts = session.assets->fonts();
    auto e = session.assets->e_strings();
    if (!notice || !question || !fonts || !e) {
        OPENMOO2_LOG_WARN("app", "colonist orders: {}",
                          !notice     ? notice.error()
                          : !question ? question.error()
                          : !fonts    ? fonts.error()
                                      : e.error());
        return nullptr;
    }
    auto boxes = std::make_shared<Boxes>();
    boxes->notice = *notice;
    boxes->question = *question;
    boxes->fonts = *fonts;
    boxes->e = *e;
    boxes->language = session.assets->language();
    return boxes;
}

// Origin, race and job of a colonist in the order of the data's language.
std::string colonist_name(const Session& session, const Boxes& boxes, const save::SaveFile& save, std::uint32_t word) {
    const sim::EmpireLayout& layout = sim::layout_for_slots(save.players.size());
    const int kind = sim::EmpireLayout::kind_of(word);
    std::string race;
    if (kind == layout.native() || kind == layout.android()) {
        race = boxes.text(kind == layout.native() ? kFarmerKindName : kFixedKindName);
    } else if (static_cast<std::size_t>(kind) < save.players.size()) {
        race = shown_race(session, save, kind);
    }
    const std::string conquered = (word & 0x400U) != 0 ? boxes.text(kConqueredWord) : std::string{};
    const std::uint32_t job = (word >> 7) & 3U;
    const std::string job_word = job < kJobWords.size() ? boxes.text(kJobWords[job]) : std::string{};
    const std::string_view none;
    return boxes.language == kItalian ? boxes.text(kColonistFormat, std::string_view{job_word}, std::string_view{race},
                                                   std::string_view{conquered}, none)
                                      : boxes.text(kColonistFormat, std::string_view{conquered}, std::string_view{race},
                                                   none, std::string_view{job_word});
}

// The message of a refusal; 0 = the original knows no reason to tell.
std::size_t refusal_text(sim::SettleRefusal why) {
    switch (why) {
        case sim::SettleRefusal::other_owner:
            return kOtherOwner;
        case sim::SettleRefusal::source_blockaded:
            return kBlockaded;
        case sim::SettleRefusal::target_outpost:
            return kOutpost;
        case sim::SettleRefusal::last_colonist:
            return kLastColonist;
        case sim::SettleRefusal::conquered:
            return kConquered;
        case sim::SettleRefusal::no_freighters:
            return kNoFreighters;
        case sim::SettleRefusal::too_many:
            return kTooMany;
        case sim::SettleRefusal::none:
        case sim::SettleRefusal::source_closed:
        case sim::SettleRefusal::source_plague:
            break;
    }
    return 0;
}

// The lower half of the word of a colonist in hand (kind, home, job); 0 for one the colony has no place for (#1562).
std::uint32_t word_of(const save::SaveFile& save, const ui::CarriedColonists& carried) {
    if (carried.colony >= save.colonies.size()) {
        return 0;
    }
    const auto& raw = save.colonies[carried.colony].raw;
    const std::size_t at = save::kColonyPopOffset + 4 * std::size_t{carried.pop};
    return at + 1 < raw.size() ? raw[at] | (static_cast<std::uint32_t>(raw[at + 1]) << 8) : 0U;
}

// Why a colonist cannot take a job.
std::size_t job_refusal_text(sim::CommandRefusal why, const save::SaveFile& save, const ui::CarriedColonists& carried) {
    if (why != sim::CommandRefusal::pop_locked) {
        return kNoRoomInJob;
    }
    const int kind = sim::EmpireLayout::kind_of(word_of(save, carried));
    return kind == sim::layout_for_slots(save.players.size()).native() ? kFarmersOnly : kFixedJob;
}

// One drop on another colony: walks through the plan colonist by colonist as the original's loop does, asks, and gives
// the order for those that go when it ends.
class Sending : public std::enable_shared_from_this<Sending> {
public:
    Sending(Session& session, std::shared_ptr<const Boxes> boxes, ui::CarriedColonists carried,
            sim::SendColonists order, sim::SettlePlan plan, SendingScreen screen)
        : session_(&session),
          boxes_(std::move(boxes)),
          carried_(carried),
          order_(order),
          plan_(std::move(plan)),
          screen_(std::move(screen)) {}

    // Goes on from the current colonist; returns the next question, or finishes.
    ui::Transition advance() {
        for (; at_ < plan_.steps.size(); ++at_) {
            last_ = plan_.steps[at_];
            if (last_.refusal != sim::SettleRefusal::none) {
                const std::size_t why = refusal_text(last_.refusal);
                OPENMOO2_LOG_DEBUG("app", "send colonists: refused at number {}, reason {}", at_,
                                   static_cast<int>(last_.refusal));
                return finish(why == 0 ? std::string{} : boxes_->text(why), true);
            }
            // Each kind of question is asked once, and again when the kind changes.
            const Question kind = question(last_);
            if (kind != Question::none && kind != asked_) {
                asked_ = kind;
                return ask(kind);
            }
        }
        return finish({}, false);
    }

private:
    enum class Question : std::uint8_t { none, turns, full, both };

    // Which question a colonist raises: a journey of turns, no room, both.
    static Question question(const sim::SettleStep& step) {
        if (step.no_room) {
            return step.turns != 0 ? Question::both : Question::full;
        }
        return step.turns != 0 ? Question::turns : Question::none;
    }

    // Asks about it; YES goes on, NO ends the order with those already counted.
    ui::Transition ask(Question kind) {
        const auto sent = static_cast<std::int32_t>(at_);
        const std::int32_t left = plan_.waiting - sent;
        const std::int32_t turns = last_.turns;
        std::string text;
        std::string declined;
        const auto words = [this](std::size_t number) { return boxes_->text(number); };
        if (kind == Question::turns) {
            text = boxes_->text(kAskTurns, turns);
            declined = boxes_->text(kDeclinedTurns, turns);
        } else if (kind == Question::full) {
            text =
                sent == 0 ? full_planet_question(*session_, words, left, 0) : boxes_->text(kAskFullLater, sent, left);
            declined = boxes_->text(kDeclinedFull);
        } else {
            text = sent == 0 ? full_planet_question(*session_, words, left, turns)
                             : boxes_->text(kAskBothLater, sent, left, turns);
            declined = boxes_->text(kDeclinedBoth, turns);
        }
        auto box =
            std::make_unique<ui::ConfirmBoxScreen>(boxes_->question, boxes_->fonts, std::move(text), [](bool) {});
        box->set_follow_up([self = shared_from_this(), declined](bool yes) {
            OPENMOO2_LOG_DEBUG("app", "send colonists: question {} at number {}: yes={}",
                               static_cast<int>(self->asked_), self->at_, yes);
            if (!yes) {
                return self->finish(declined, true);
            }
            ++self->at_;
            return self->advance();
        });
        return ui::Transition::push(std::move(box));
    }

    // The refusal, as far as there is one, then the order and the report.
    ui::Transition finish(std::string why, bool refused) {
        const auto sent = static_cast<std::int32_t>(at_);
        if (!refused) {
            return settle();
        }
        if (why.empty()) {
            (void)settle();
            return ui::Transition::push(boxes_->plain(kNoReason));
        }
        if (sent > 0) {
            append(why, boxes_->text(kSentAlready, sent));
        }
        auto refusal = std::make_unique<ui::TitledBoxScreen>(boxes_->notice, boxes_->fonts, boxes_->text(kRefusalTitle),
                                                             std::move(why));
        if (sent > 0) {
            if (screen_.refused) {
                screen_.refused(static_cast<std::uint8_t>(sent));
            }
            // The list below shows the colonies as they were until the box is closed, as in the original.
            refusal->set_follow_up([self = shared_from_this()] { return self->settle(); });
        } else {
            (void)settle();
        }
        return ui::Transition::push(std::move(refusal));
    }

    // Gives the order for the colonists that go and opens the report; who does not go stays in hand.
    ui::Transition settle() {
        const auto sent = static_cast<std::int32_t>(at_);
        std::string report;
        if (sent > 0) {
            const std::string name = colonist_name(*session_, *boxes_, *session_->save, plan_.first);
            const std::string from = planet_name(order_.from);
            const std::string to = planet_name(order_.to);
            order_.count = static_cast<std::uint8_t>(sent);
            OPENMOO2_LOG_DEBUG("app", "send colonists: {} from colony {} to {}, job {}", sent, order_.from, order_.to,
                               static_cast<int>(order_.job));
            const sim::CommandResult r =
                issue_command(*session_, sim::Command{.player = session_->viewer, .order = order_});
            if (!r.ok()) {
                OPENMOO2_LOG_DEBUG("app", "send colonists: refused: {}", r.message);
                screen_.done(std::nullopt, asked_ != Question::none);
                return ui::Transition::stay();
            }
            // The original tells the turns and the blockade of the colonist it tested last. Of a refused one it has
            // neither: "0 turns". fix.ui.trip_report: those of the last one who left (#1476).
            const sim::SettleStep& trip = trip_report_fixed(*session_) ? plan_.steps[at_ - 1] : last_;
            report = boxes_->text(kReport, sent, std::string_view{name}, std::string_view{from}, std::string_view{to},
                                  std::int32_t{trip.turns});
            if (trip.target_blockaded) {
                append(report, boxes_->text(kTargetBlockaded));
            }
            if (plan_.job_changes) {
                append(report, boxes_->text(kJobsChanged));
            }
        }
        std::optional<ui::CarriedColonists> left;
        if (sent < plan_.waiting) {
            if (const auto pop =
                    save::same_colonist_from(*session_->save, carried_.colony, carried_.pop, plan_.first)) {
                left = ui::CarriedColonists{.colony = carried_.colony, .pop = *pop};
            }
        }
        screen_.done(left, asked_ != Question::none);
        if (report.empty()) {
            return ui::Transition::stay();
        }
        auto box = std::make_unique<ui::TitledBoxScreen>(boxes_->notice, boxes_->fonts, boxes_->text(kReportTitle),
                                                         std::move(report));
        if (screen_.reported) {
            box->set_follow_up([self = shared_from_this()] {
                self->screen_.reported();
                return ui::Transition::stay();
            });
        }
        return ui::Transition::push(std::move(box));
    }

    // The parts of a message stand on lines of their own.
    static void append(std::string& text, const std::string& part) { text += '\r' + part; }

    // As the messages print it: the first place of a star has a word of its own, unlike in the list.
    [[nodiscard]] std::string planet_name(std::uint16_t colony) const {
        const std::uint16_t planet = session_->save->colonies[colony].planet;
        return planet < session_->save->planets.size()
                   ? printed_planet_name(*session_, session_->save->planets[planet].star, planet)
                   : std::string{};
    }

    Session* session_;
    std::shared_ptr<const Boxes> boxes_;
    ui::CarriedColonists carried_;
    sim::SendColonists order_;
    sim::SettlePlan plan_;
    SendingScreen screen_;
    std::size_t at_ = 0;  // how many colonists go
    sim::SettleStep last_{};
    Question asked_ = Question::none;
};

// Plans the sending; a refusal at once is a notice, else the colonists are walked through.
ui::Transition start_sending(Session& session, std::shared_ptr<const Boxes> boxes, ui::CarriedColonists carried,
                             std::uint16_t to, std::int8_t job, SendingScreen screen) {
    const sim::SendColonists order{.from = carried.colony, .pop = carried.pop, .to = to, .job = job, .count = 1};
    auto plan =
        save::plan_send_colonists(*session.save, *play_rules(session), session.viewer, order, session.save_name);
    if (!plan) {
        OPENMOO2_LOG_WARN("app", "send colonists: {}", plan.error().message);
        screen.done(std::nullopt, false);
        return ui::Transition::stay();
    }
    if (!plan->pick_up.ok()) {
        OPENMOO2_LOG_INFO("app", "send colonists: {}", plan->pick_up.message);
        // A colony of another empire (a planet of the system on the colony screen): the game's own refusal (#1479).
        if (plan->pick_up.refusal == sim::CommandRefusal::not_owner) {
            return ui::Transition::push(std::make_unique<ui::TitledBoxScreen>(
                boxes->notice, boxes->fonts, boxes->text(kRefusalTitle), boxes->text(kOtherOwner)));
        }
        return ui::Transition::push(boxes->plain(job_refusal_text(plan->pick_up.refusal, *session.save, carried)));
    }
    return std::make_shared<Sending>(session, std::move(boxes), carried, order, std::move(*plan), std::move(screen))
        ->advance();
}

// The colonies list with colonists shown as lifted; nullopt leaves the screen as it is.
std::optional<ui::ColoniesListScreen::Update> pick_up(const Session& session, ui::CarriedColonists colonists) {
    if (!session.save || !session.rules || !session.assets) {
        return std::nullopt;
    }
    auto lifted = save::with_colonists_lifted(*session.save, *play_rules(session), session.viewer, colonists.colony,
                                              colonists.pop, session.save_name);
    if (!lifted) {
        OPENMOO2_LOG_WARN("app", "pick up colonists: {}", lifted.error().message);
        return std::nullopt;
    }
    auto view = save::to_colonies_list_view(*lifted, session.viewer, play_rules(session)->economy, session.save_name,
                                            session_view_options(session));
    if (!view) {
        OPENMOO2_LOG_WARN("app", "pick up colonists: {}", view.error().message);
        return std::nullopt;
    }
    show_names(session, *view);
    auto art = colonies_art(session, *view);
    if (!art) {
        OPENMOO2_LOG_WARN("app", "pick up colonists: {}", art.error());
        return std::nullopt;
    }
    return ui::ColoniesListScreen::Update{.view = std::move(*view), .art = std::move(*art)};
}

}  // namespace

// A drop of the colonists in hand: on their own colony a job change or put back, on another a sending.
ui::Transition drop_carried(Session& session, ui::CarriedColonists carried, std::uint16_t to, std::int8_t job,
                            const SendingScreen& screen) {
    OPENMOO2_LOG_SCOPE("app::drop_colonists", "colony={} pop={} to={} job={}", carried.colony, carried.pop, to, job);
    auto boxes = session.save && session.rules && session.assets ? load_boxes(session) : nullptr;
    if (!boxes || carried.colony >= session.save->colonies.size()) {
        screen.done(std::nullopt, false);
        return ui::Transition::stay();
    }
    if (to == carried.colony) {
        // A click on the own name puts them back where they were.
        if (job != sim::kKeepJob) {
            const std::uint32_t picked = word_of(*session.save, carried);
            OPENMOO2_LOG_DEBUG("app", "colony {}: colonists from {} take job {}", carried.colony, carried.pop,
                               static_cast<int>(job));
            const sim::CommandResult r = issue_command(
                session,
                sim::Command{.player = session.viewer,
                             .order = sim::MoveColonists{
                                 .colony = carried.colony, .pop = carried.pop, .job = static_cast<std::uint8_t>(job)}});
            if (r.refusal == sim::CommandRefusal::unsupported) {
                return ui::Transition::stay();  // no order was possible at all, which the program tells itself
            }
            if (!r.ok()) {
                return ui::Transition::push(boxes->plain(job_refusal_text(r.refusal, *session.save, carried)));
            }
            if (r.rest != sim::CommandRefusal::none) {
                // Some took the job; the others stay in hand.
                const auto pop = save::same_colonist_from(*session.save, carried.colony, carried.pop, picked);
                screen.done(
                    pop ? std::optional{ui::CarriedColonists{.colony = carried.colony, .pop = *pop}} : std::nullopt,
                    false);
                return ui::Transition::push(boxes->plain(job_refusal_text(r.rest, *session.save, carried)));
            }
        }
        screen.done(std::nullopt, false);
        return ui::Transition::stay();
    }
    return start_sending(session, std::move(boxes), carried, to, job, screen);
}

// The callbacks of the colonies list.
ui::ColoniesListScreen::ColonistHandlers colonist_handlers(Session& session) {
    return {.pick_up = [&session](ui::CarriedColonists c) { return pick_up(session, c); },
            .drop =
                [&session](ui::CarriedColonists c, std::uint16_t to, std::int8_t job, const Done& done,
                           const ui::ColoniesListScreen::ColonistHandlers::Told& told) {
                    return drop_carried(session, c, to, job,
                                        {.done = [done](std::optional<ui::CarriedColonists> left, bool) { done(left); },
                                         .refused = [told](std::uint8_t) { told(); }});
                },
            .notice =
                [&session](std::size_t number) {
                    auto boxes = session.assets ? load_boxes(session) : nullptr;
                    return boxes ? ui::Transition::push(boxes->plain(number)) : ui::Transition::stay();
                },
            .leave =
                [&session](ui::CarriedColonists c) {
                    OPENMOO2_LOG_DEBUG("app", "colonies list left with colonists of colony {} in hand", c.colony);
                    if (session.save && session.rules && list_leaves_hand_behind(session)) {
                        leave_colonists_in_hand(session, c.colony, c.pop);
                    }
                }};
}

}  // namespace openmoo2::app
