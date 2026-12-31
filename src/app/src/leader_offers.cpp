// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "leader_offers.hpp"

#include <utility>

#include "game_inputs.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/leaders_screen.hpp"
#include "openmoo2/ui/leader_offer_screen.hpp"
#include "openmoo2/ui/titled_box.hpp"
#include "settings_effects.hpp"
#include "shown_names.hpp"

namespace openmoo2::app {

// The box of a skill's help (#1872): the game's box with a title, over the map or in the middle of the screen.
ui::SkillHelp skill_help(Session& session, ui::BoxPlace place) {
    if (session.program_is_classic()) {
        return {};
    }
    return {.open = [&session, place](std::string title, std::string text) -> std::unique_ptr<ui::Screen> {
                auto box = ui::load_notice_box_art(*session.assets);
                auto fonts = session.assets->fonts();
                if (!box || !fonts) {
                    OPENMOO2_LOG_WARN("app", "skill help: no box: {}", box ? fonts.error() : box.error());
                    return nullptr;
                }
                return std::make_unique<ui::TitledBoxScreen>(std::move(*box), std::move(*fonts), std::move(title),
                                                             std::move(text), ui::kNoticeTextBaseMap, place);
            },
            .language = session.language};
}

// The window of a leader offering to join, when one waits.
std::optional<ui::Transition> leader_offer_prompt(Session& session, std::function<void()> answered) {
    if (!session.save || !session.assets || !session.rules) {
        return std::nullopt;
    }
    const auto rules = play_rules(session);
    auto offer = save::to_leader_offer_view(*session.save, session.viewer, rules->economy, play_rules(session)->leaders,
                                            session.save_name);
    if (!offer) {
        OPENMOO2_LOG_WARN("app", "leader offer: {}", offer.error().message);
        return std::nullopt;
    }
    if (!*offer) {
        return std::nullopt;
    }
    if ((*offer)->row.no_place) {  // nothing to ask: the answer frees the leader (#2117)
        OPENMOO2_LOG_DEBUG("app", "leader {}: empire {} has no place, not asked", (*offer)->row.record, session.viewer);
        (void)issue_command(session,
                            sim::Command{.player = session.viewer, .order = sim::AnswerLeaderOffer{.accept = false}});
        return std::nullopt;
    }
    show_names(session, (*offer)->row);
    const sim::LeaderOfferView& view = **offer;
    OPENMOO2_LOG_INFO("app", "leader {} offers to join empire {} for {} BC (treasury {})", view.row.record,
                      session.viewer, view.row.cost, view.treasury);
    auto art = ui::load_leader_offer_art(*session.assets, view.row, shown_leader_rules(session),
                                         ui::LeaderOfferMode::after_turn);
    if (!art) {
        OPENMOO2_LOG_WARN("app", "{}", art.error());
        (void)hold_question(session, art.error());
        return std::nullopt;
    }
    auto answer = [&session, answered = std::move(answered)](bool hire) {
        OPENMOO2_LOG_DEBUG("app", "leader offer: hire={}", hire);
        (void)issue_command(session,
                            sim::Command{.player = session.viewer, .order = sim::AnswerLeaderOffer{.accept = hire}});
        answered();
    };
    // The original names every technology of the leader; with the comfort the known ones are marked and those the
    // empire can never have are left out (#704).
    std::string gifts = ui::leader_gift_text(*session.assets, view);
    if (session.comforts.leader_gifts) {
        const auto turn_rules = play_rules(session);
        if (auto real =
                save::to_leader_gifts(*session.save, session.viewer, view.row.record, *turn_rules, session.save_name)) {
            gifts = ui::leader_gift_text(*session.assets, *real, session.language);
        } else {
            OPENMOO2_LOG_WARN("app", "leader offer: {}", real.error().message);
        }
    }
    const render::Size picture = (*art)->box ? (*art)->box->size : render::Size{};
    auto screen = std::make_unique<ui::LeaderOfferScreen>(*art, view.row, view.kind, ui::LeaderOfferMode::after_turn,
                                                          view.treasury, std::move(gifts), std::move(answer));
    screen->set_skill_help(skill_help(session, ui::BoxPlace::map));
    screen->set_shows_answer(
        ui::leader_answer_stays(session.program_is_classic(), session.save->header.raw[save::kDifficultyOffset]));
    screen->set_escape_closes(session.program_is_remake());
    if (session.program_is_classic()) {
        screen->set_button_help([&session](std::string title, std::string text) -> std::unique_ptr<ui::Screen> {
            auto box = ui::load_notice_box_art(*session.assets);
            auto fonts = session.assets->fonts();
            if (!box || !fonts) {
                OPENMOO2_LOG_WARN("app", "leader offer: no help box: {}", box ? fonts.error() : box.error());
                return nullptr;
            }
            return std::make_unique<ui::TitledBoxScreen>(std::move(*box), std::move(*fonts), std::move(title),
                                                         std::move(text), ui::kNoticeTextBaseMap, ui::BoxPlace::map);
        });
    }
    return open_at_star(session, star_of_leader_offer(session), picture, ui::Transition::push(std::move(screen)));
}

}  // namespace openmoo2::app
