// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "translated_sentences.hpp"

#include <algorithm>
#include <array>

#include "openmoo2/app/app.hpp"
#include "openmoo2/core/game_format.hpp"
#include "openmoo2/ui/assets.hpp"

namespace openmoo2::app {
namespace {

constexpr std::string_view kRepair = "fix.ui.values_in_sentences";

}  // namespace

std::string full_planet_question(const Session& session, const SentenceText& text, std::int32_t left,
                                 std::int32_t turns) {
    constexpr std::size_t kAskFull = 0x205, kAskBoth = 0x206;
    const std::string format = text(turns == 0 ? kAskFull : kAskBoth);
    const std::size_t usual = turns == 0 ? 0 : 1;  // the numbers of the English sentence
    std::array<FormatArg, 2> values{turns, std::int32_t{0}};
    if (game_format_places(format, 'd') > usual) {  // the Spanish one names the settlers first
        values = rule_option_on(session, kRepair) ? std::array<FormatArg, 2>{left, turns}
                                                  : std::array<FormatArg, 2>{turns, std::int32_t{0}};
    }
    return format_game_text(format, values);
}

std::string no_money_answer(const Session& session, const SentenceText& text, std::int32_t demand,
                            std::string_view leader, std::string_view star) {
    constexpr std::size_t kNoMoney = 0x247;
    const std::string format = text(kNoMoney);
    if (game_format_places(format, 's') == 1 && rule_option_on(session, kRepair)) {
        return format_game_text(format, std::array<FormatArg, 2>{demand, star});
    }
    return format_game_text(format, std::array<FormatArg, 3>{demand, leader, star});
}

bool smallest_galaxy_reads_medium(const Session& session) {
    if (!session.assets || session.assets->language() != static_cast<unsigned>(DataLanguage::italian)) {
        return false;
    }
    const bool classic = session.program_mode.value_or(session.game_mode) == save::SidecarMode::classic;
    const auto chosen = remembered_rules(session, classic ? sim::RuleMode::classic : sim::RuleMode::remake);
    return std::ranges::find(chosen, kRepair) == chosen.end();
}

}  // namespace openmoo2::app
