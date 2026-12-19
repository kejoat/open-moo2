// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "leader_offers.hpp"

#include <array>
#include <string>
#include <utility>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/text.hpp"
#include "openmoo2/save/leaders_screen.hpp"
#include "openmoo2/ui/leader_offer_screen.hpp"

namespace openmoo2::app {
namespace {

constexpr std::size_t kEGiftHeader = 0xD0;   // before the first technology
constexpr std::size_t kEGift = 7;            // one technology
constexpr std::size_t kResearchFields = 83;  // the technology name list starts with the research fields

// " bringing ...": the technologies the leader brings along, as the original builds it into the offer's sentence.
std::string gift_text(Session& session, const std::vector<std::uint8_t>& gifts) {
    auto e = session.assets->e_strings();
    auto names = session.assets->tech_names();
    if (gifts.empty() || !e || !names) {
        return {};
    }
    const auto text = [&](std::size_t number) {
        auto s = (*e)->at(number);
        return s ? std::string{*s} : std::string{};
    };
    std::string out = text(kEGiftHeader);
    for (std::size_t i = 0; i < gifts.size(); ++i) {
        const std::size_t n = kResearchFields + gifts[i];
        const std::string name = n < (*names)->size() ? (**names)[n] : std::string{};
        out += i == 0 ? "" : ", ";
        out += format_game_text(text(kEGift), std::array<FormatArg, 1>{std::string_view{name}});
    }
    return out;
}

}  // namespace

std::optional<ui::Transition> leader_offer_prompt(Session& session, std::function<void()> answered) {
    if (!session.save || !session.assets || !session.rules) {
        return std::nullopt;
    }
    const auto& rules = *session.rules;
    auto offer =
        save::to_leader_offer_view(*session.save, session.viewer, rules.economy, rules.leaders, session.save_name);
    if (!offer) {
        OPENMOO2_LOG_WARN("app", "leader offer: {}", offer.error().message);
        return std::nullopt;
    }
    if (!*offer) {
        return std::nullopt;
    }
    const sim::LeaderOfferView& view = **offer;
    OPENMOO2_LOG_INFO("app", "leader {} offers to join empire {} for {} BC (treasury {})", view.row.record,
                      session.viewer, view.row.cost, view.treasury);
    auto art = ui::load_leader_offer_art(*session.assets, view.row, rules.leaders, ui::LeaderOfferMode::after_turn);
    if (!art) {
        OPENMOO2_LOG_WARN("app", "{}", art.error());
        return std::nullopt;
    }
    auto answer = [&session, answered = std::move(answered)](bool hire) {
        (void)issue_command(session,
                            sim::Command{.player = session.viewer, .order = sim::AnswerLeaderOffer{.accept = hire}});
        answered();
    };
    return ui::Transition::push(
        std::make_unique<ui::LeaderOfferScreen>(*art, view.row, view.kind, ui::LeaderOfferMode::after_turn,
                                                view.treasury, gift_text(session, view.gifts), std::move(answer)));
}

}  // namespace openmoo2::app
