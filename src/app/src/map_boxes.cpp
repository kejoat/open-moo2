// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "map_boxes.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <utility>

#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/game_menu.hpp"
#include "openmoo2/ui/map_boxes.hpp"
#include "openmoo2/ui/message_box.hpp"

namespace openmoo2::app {
namespace {

constexpr std::string_view kFreighterFix = "fix.popup.freighter_box";

// H strings of the notices and the freighter box.
constexpr std::size_t kHOneRelocation = 209;
constexpr std::size_t kHNoRelocation = 210;
constexpr std::size_t kHNoFreighters = 223;
constexpr std::size_t kHNoShipsSelected = 230;  // the original prints this one when all freighters are in use
constexpr std::size_t kHFreightersInUse = 236;
constexpr std::size_t kHChooseNumber = 237;
constexpr std::size_t kHShortQuestion = 238;
constexpr std::size_t kHScrapping = 239;
constexpr std::size_t kHFreighter = 240;
constexpr std::size_t kHFreighters = 241;
constexpr std::uint8_t kQuestionOnMap = ui::box_text_base(ui::kQuestionKindBase, 0);

// R strings of the command summary; where there are two, the second is the one for a single base or ship.
constexpr std::size_t kRStart = 42;
constexpr std::size_t kRSmallBases = 43, kRSmallBase = 44;
constexpr std::size_t kRMiddleBases = 45, kRMiddleBase = 46;
constexpr std::size_t kRLargeBases = 47, kRLargeBase = 48;
constexpr std::size_t kRRace = 49, kRGovernment = 50, kRTotal = 51;
constexpr std::size_t kRShipClass = 52, kRShipsOfClass = 53;
constexpr std::size_t kRNoncombat = 54, kRNoncombats = 55;
constexpr std::size_t kRUsedOne = 56, kRUsed = 57, kRMaintenance = 58, kRTitle = 59;
constexpr std::size_t kApplicationName = 83;              // technology names: the applications follow the fields
constexpr std::size_t kHullName = 542, kHullNames = 551;  // technology names: the nine classes, one ship and several
constexpr std::string_view kRule = "-------------------\n";

// The help entries of the five pictures, in the order of the panel.
constexpr std::array<std::size_t, 5> kPictureHelp{286, 288, 290, 291, 292};

std::string h_text(Session& session, std::size_t number) {
    if (auto h = session.assets->h_strings()) {
        if (auto s = (*h)->at(number)) {
            return std::string{*s};
        }
    }
    OPENMOO2_LOG_WARN("app", "map boxes: H string {} is missing", number);
    return {};
}

std::string r_text(Session& session, std::size_t number) {
    if (auto r = session.assets->r_strings()) {
        if (auto s = (*r)->at(number)) {
            return std::string{*s};
        }
    }
    OPENMOO2_LOG_WARN("app", "map boxes: R string {} is missing", number);
    return {};
}

std::string freighter_word(Session& session, std::int32_t count) {
    return h_text(session, count == 1 ? kHFreighter : kHFreighters);
}

bool freighter_fix(const Session& session) {
    return session.sidecar &&
           std::ranges::find(session.sidecar->options, kFreighterFix) != session.sidecar->options.end();
}

ui::Transition failed(std::string_view box, std::string_view why) {
    OPENMOO2_LOG_WARN("app", "{}: {}", box, why);
    return ui::Transition::stay();
}

ui::Transition help_window(Session& session, std::size_t record) {
    auto pages = ui::load_help_pages(*session.assets, record);
    auto art = ui::load_notice_box_art(*session.assets);
    auto fonts = session.assets->fonts();
    if (!pages || !art || !fonts) {
        return failed("help window", !pages ? pages.error() : (!art ? art.error() : fonts.error()));
    }
    return ui::Transition::push(std::make_unique<ui::HelpWindowScreen>(*art, *fonts, std::move(*pages)));
}

ui::HelpOpener help_opener(Session& session) {
    return [&session](std::size_t record) { return help_window(session, record); };
}

ui::Transition tax_box(Session& session, const sim::TurnState& state) {
    auto art = ui::load_tax_box_art(*session.assets);
    if (!art) {
        return failed("tax box", art.error());
    }
    auto choose = [&session](int percent) {
        const sim::SetTaxRate order{.percent = static_cast<std::uint8_t>(percent)};
        return issue_command(session, sim::Command{.player = session.viewer, .order = order}).ok();
    };
    return ui::Transition::push(std::make_unique<ui::TaxBoxScreen>(*art, state.players.u8(session.viewer, 0x31),
                                                                   std::move(choose), help_opener(session)));
}

ui::Transition summary_box(Session& session, sim::TurnState& state, const sim::TurnRules& rules) {
    auto art = ui::load_notice_box_art(*session.assets);
    auto fonts = session.assets->fonts();
    if (!art || !fonts) {
        return failed("command summary", !art ? art.error() : fonts.error());
    }
    const sim::CommandSummary summary = sim::command_summary(state, rules, static_cast<sim::PlayerId>(session.viewer));
    return ui::Transition::push(std::make_unique<ui::SummaryBoxScreen>(*art, *fonts, r_text(session, kRTitle),
                                                                       command_summary_text(session, state, summary)));
}

// "Scrapping n freighters"; they are gone when the notice closes.
ui::Transition scrap(Session& session, std::int32_t count, bool replace) {
    const auto order = [&session, count]() {
        const sim::ScrapFreighters freighters{.count = static_cast<std::uint16_t>(count)};
        (void)issue_command(session, sim::Command{.player = session.viewer, .order = freighters});
    };
    auto art = ui::load_notice_box_art(*session.assets);
    auto fonts = session.assets->fonts();
    if (!art || !fonts) {
        order();
        (void)failed("freighters", !art ? art.error() : fonts.error());
        return ui::Transition::pop();
    }
    const std::string word = freighter_word(session, count);
    auto box = std::make_unique<ui::NoticeBoxScreen>(
        *art, *fonts,
        format_game_text(h_text(session, kHScrapping), std::array<FormatArg, 2>{count, std::string_view{word}}),
        ui::kNoticeTextBaseMap);
    box->set_on_close(order);
    return replace ? ui::Transition::replace(std::move(box)) : ui::Transition::push(std::move(box));
}

// ACCEPT of the freighter box: the original asks first when the empire would be left short (even for 0 freighters).
ui::Transition scrap_chosen(Session& session, std::int32_t count, std::int32_t owned, std::int32_t surplus) {
    if (owned - count > 0 && surplus - count > 0) {
        return count > 0 ? scrap(session, count, true) : ui::Transition::pop();
    }
    auto art = ui::load_confirm_box_art(*session.assets);
    auto fonts = session.assets->fonts();
    if (!art || !fonts) {
        (void)failed("freighter question", !art ? art.error() : fonts.error());
        return ui::Transition::pop();
    }
    const std::string surplus_word = freighter_word(session, surplus);
    const std::string word = freighter_word(session, count);
    auto box = std::make_unique<ui::ConfirmBoxScreen>(
        *art, *fonts,
        format_game_text(
            h_text(session, kHShortQuestion),
            std::array<FormatArg, 4>{surplus, std::string_view{surplus_word}, count, std::string_view{word}}),
        nullptr, kQuestionOnMap);
    box->set_follow_up([&session, count](bool yes) {
        return yes && count > 0 ? scrap(session, count, false) : ui::Transition::stay();
    });
    return ui::Transition::replace(std::move(box));
}

ui::Transition freighter_box(Session& session, const ui::GalaxyMapScreen& map, const sim::TurnState& state) {
    const auto player = static_cast<sim::PlayerId>(session.viewer);
    const std::int32_t owned = state.players.i16(session.viewer, 0x36);
    const std::int32_t surplus = state.players.i16(session.viewer, 0x38);
    const std::int32_t most = sim::freighters_to_scrap(state, player);
    const bool fixed = freighter_fix(session);
    if (owned < 1 || most < 1) {
        auto art = ui::load_warning_box_art(*session.assets, map.screen_palette());
        auto fonts = session.assets->fonts();
        if (!art || !fonts) {
            return failed("freighters", !art ? art.error() : fonts.error());
        }
        const std::size_t text = owned < 1 ? kHNoFreighters : (fixed ? kHFreightersInUse : kHNoShipsSelected);
        return ui::Transition::push(std::make_unique<ui::WarningBoxScreen>(*art, *fonts, h_text(session, text)));
    }
    auto art = ui::load_freighter_box_art(*session.assets, map.screen_palette());
    if (!art) {
        return failed("freighter box", art.error());
    }
    ui::FreighterBoxScreen::Options options;
    options.text = h_text(session, kHChooseNumber);
    options.text_style = map.panel_text_style();
    options.most = most;
    options.swapped_keys = !fixed;
    auto done = [&session, owned, surplus](int count) { return scrap_chosen(session, count, owned, surplus); };
    return ui::Transition::push(
        std::make_unique<ui::FreighterBoxScreen>(*art, std::move(options), std::move(done), help_opener(session)));
}

}  // namespace

std::string command_summary_text(Session& session, const sim::TurnState& state, const sim::CommandSummary& summary) {
    std::string out;
    const auto add = [&](std::string_view format, std::span<const FormatArg> args) {
        out += format_game_text(format, args);
    };
    const auto words = [&](std::int32_t points, std::size_t r) {
        const std::string text = r_text(session, r);
        add("%d %s\n", std::array<FormatArg, 2>{points, std::string_view{text}});
    };
    const auto named = [&](std::int32_t points, std::string_view name) {
        add("%d : %s\n", std::array<FormatArg, 2>{points, name});
    };
    const auto counted = [&](std::int32_t count, std::int32_t points_each, std::size_t one, std::size_t many) {
        if (count == 1) {
            add(r_text(session, one), std::array<FormatArg, 1>{points_each});
        } else if (count > 1) {
            add(r_text(session, many), std::array<FormatArg, 2>{count * points_each, count});
        }
    };
    std::shared_ptr<const std::vector<std::string>> names;
    if (auto loaded = session.assets->tech_names()) {
        names = *loaded;
    } else {
        OPENMOO2_LOG_WARN("app", "command summary: {}", loaded.error());
    }
    const auto tech = [&](std::size_t number) {
        return names && number < names->size() ? std::string_view{(*names)[number]} : std::string_view{};
    };

    words(sim::CommandSummary::kStart, kRStart);
    counted(summary.small_bases, 1, kRSmallBase, kRSmallBases);
    counted(summary.middle_bases, 2, kRMiddleBase, kRMiddleBases);
    counted(summary.large_bases, 3, kRLargeBase, kRLargeBases);
    if (summary.communication != 0) {
        named(summary.communication, tech(kApplicationName + static_cast<std::size_t>(summary.communication_tech)));
    }
    if (summary.officer_points != 0) {
        std::string name;
        for (int i = 0; i < 15 && state.leaders.u8(summary.officer, i) != 0; ++i) {
            name.push_back(static_cast<char>(state.leaders.u8(summary.officer, i)));
        }
        named(summary.officer_points, name);
    }
    if (summary.race_points != 0) {
        words(summary.race_points, kRRace);
    }
    if (summary.government_points != 0) {
        words(summary.government_points, kRGovernment);
    }
    if (summary.total > sim::CommandSummary::kStart) {
        words(summary.total, kRTotal);
    }
    out += kRule;

    for (std::size_t hull = 0; hull < summary.ships.size(); ++hull) {
        const std::int32_t count = summary.ships[hull];
        const std::int32_t points = static_cast<std::int32_t>(hull) + 1;
        if (count == 1) {
            add(r_text(session, kRShipClass), std::array<FormatArg, 2>{points, tech(kHullName + hull)});
        } else if (count > 1) {
            add(r_text(session, kRShipsOfClass),
                std::array<FormatArg, 3>{count * points, count, tech(kHullNames + hull)});
        }
    }
    counted(summary.noncombat, 1, kRNoncombat, kRNoncombats);
    words(summary.used, summary.used == 1 ? kRUsedOne : kRUsed);
    out += kRule;
    if (summary.used != 0) {
        const std::string text = r_text(session, kRMaintenance);
        if (summary.missing() > 0) {
            add("(%s %d * %d + %d * %d : %d BC)",
                std::array<FormatArg, 6>{std::string_view{text}, 0, summary.total, summary.rate, summary.missing(),
                                         summary.maintenance});
        } else {
            add("(%s 0 BC)", std::array<FormatArg, 1>{std::string_view{text}});
        }
    }
    return out;
}

ui::Transition relocation_notice(Session& session) {
    if (!session.save || !session.assets) {
        return ui::Transition::stay();
    }
    constexpr std::size_t kRelocations = 0x54;  // star record: one star number per empire, 0xFFFF = none
    std::size_t count = 0;
    for (std::size_t i = 0; i < session.save->star_count && i < session.save->stars.size(); ++i) {
        const auto& raw = session.save->stars[i].raw;
        const std::size_t at = kRelocations + 2U * session.viewer;
        count += raw[at] != 0xFF || raw[at + 1] != 0xFF ? 1U : 0U;
    }
    if (count > 1) {  // the original then lets the player change them with the pointer
        OPENMOO2_LOG_INFO("app", "{} star relocations: changing them on the map is not implemented", count);
        return ui::Transition::stay();
    }
    auto art = ui::load_notice_box_art(*session.assets);
    auto fonts = session.assets->fonts();
    if (!art || !fonts) {
        return failed("relocations", !art ? art.error() : fonts.error());
    }
    return ui::Transition::push(std::make_unique<ui::NoticeBoxScreen>(
        *art, *fonts, h_text(session, count == 1 ? kHOneRelocation : kHNoRelocation), ui::kNoticeTextBaseMap,
        ui::kNoticeMapShift));
}

bool has_own_colony(const Session& session, std::size_t star) {
    return session.save && std::ranges::any_of(session.save->colonies, [&](const save::Colony& c) {
               return c.owner == session.viewer && c.planet < session.save->planets.size() &&
                      session.save->planets[c.planet].star == star;
           });
}

void install_map_boxes(Session& session, ui::GalaxyMapScreen& map, TurnRulesSource rules) {
    map.set_value_box_handler(
        [&session, &map, rules = std::move(rules)](ui::ValueBox box, bool right_button) -> ui::Transition {
            if (!session.save || !session.assets || !session.rules) {
                return ui::Transition::stay();
            }
            if (right_button) {
                return help_window(session, kPictureHelp[static_cast<std::size_t>(box)]);
            }
            auto state = save::to_turn_state(*session.save, session.save_name);
            if (!state) {
                return failed("map boxes", state.error().message);
            }
            switch (box) {
                case ui::ValueBox::money:
                    return tax_box(session, *state);
                case ui::ValueBox::command:
                    return summary_box(session, *state, *rules());
                case ui::ValueBox::freighters:
                    return freighter_box(session, map, *state);
                case ui::ValueBox::food:
                case ui::ValueBox::research:
                    break;
            }
            return ui::Transition::stay();
        });
}

}  // namespace openmoo2::app
