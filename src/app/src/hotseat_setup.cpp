// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The way into a game of several humans at one computer (docs/re/hotseat.md "Set-up").
#include <array>
#include <format>
#include <utility>

#include "alone_question.hpp"
#include "game_inputs.hpp"
#include "net_hint.hpp"
#include "net_join_flow.hpp"
#include "net_room_flow.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/game_menu.hpp"
#include "openmoo2/ui/hotseat_screens.hpp"
#include "openmoo2/ui/message_box.hpp"

namespace openmoo2::app {
namespace {

constexpr std::size_t kHOnlyOneHuman = 0xA2, kHStart = 0xA3, kHComputerOne = 0xA4, kHPlayersMany = 0xA5;

// A string of the H table; "" when missing.
std::string h_text(const Session& session, std::size_t number) {
    if (auto h = session.assets->h_strings()) {
        if (auto s = (*h)->at(number)) {
            return std::string{*s};
        }
    }
    return {};
}

// All humans are chosen: starts the game and shows its map.
ui::Transition open_map_or_seats(const Options& options, Session& session, const HotseatHumans& humans) {
    OPENMOO2_LOG_DEBUG("app", "hot seat: start, {} humans of {} players", humans.chosen.size(),
                       static_cast<int>(humans.settings.players));
    auto game = start_new_game(options, session, humans.settings, humans.chosen);
    if (!game) {
        OPENMOO2_LOG_WARN("app", "{}", game.error());
        tell_data_stop(session, DataStop::start, game.error());
        return ui::Transition::stay();
    }
    return ui::Transition::restart(std::move(*game)).fading(true, false);
}

// BEGIN GAME asks first: how many humans and computer players, or whether one human alone is meant.
ui::Transition ask_begin(const Options& options, Session& session, const std::shared_ptr<HotseatHumans>& humans) {
    const auto count = static_cast<int>(humans->chosen.size());
    const int computers = humans->settings.players - count;
    OPENMOO2_LOG_TRACE("app", "hot seat: begin with {} humans, {} computers", count, computers);
    std::string text = h_text(session, kHOnlyOneHuman);
    if (count > 1 && humans->settings.random_players) {  // #705: the question must not tell how many there are
        text = render::utf8_to_font_text(
            session.language == Language::german
                ? std::format("Das Spiel mit {} Personen und einer zufälligen Anzahl von Computergegnern beginnen?",
                              count)
                : std::format("Start the game with {} people and a random number of computer players?", count));
    } else if (count > 1) {
        const std::string many = h_text(session, kHPlayersMany);
        const std::string rest = computers == 1 ? h_text(session, kHComputerOne) : many;
        text = format_game_text(h_text(session, kHStart),
                                std::array<FormatArg, 4>{static_cast<std::int32_t>(count), std::string_view{many},
                                                         static_cast<std::int32_t>(computers), std::string_view{rest}});
    }
    auto art = ui::load_confirm_box_art(*session.assets);
    auto fonts = session.assets->fonts();
    if (!art || !fonts) {
        OPENMOO2_LOG_WARN("app", "question box: {}", !art ? art.error() : fonts.error());
        return open_map_or_seats(options, session, *humans);
    }
    auto box = std::make_unique<ui::ConfirmBoxScreen>(*art, *fonts, std::move(text), nullptr,
                                                      ui::box_text_base(ui::kQuestionKindBase, 0));
    box->set_follow_up([&options, &session, humans](bool yes) {
        return yes ? open_map_or_seats(options, session, *humans) : ui::Transition::pop();
    });
    return ui::Transition::push(std::move(box));
}

ui::Transition tell(Session& session, std::string_view english, std::string_view german) {
    auto art = ui::load_notice_box_art(*session.assets);
    auto fonts = session.assets->fonts();
    if (!art || !fonts) {
        return ui::Transition::stay();
    }
    return ui::Transition::push(std::make_unique<ui::NoticeBoxScreen>(
        *art, *fonts, render::utf8_to_font_text(session.language == Language::german ? german : english),
        ui::kNoticeTextBaseMap));
}

// The kinds of play over a line are not part of this program yet (#23).
ui::Transition no_network(Session& session) {
    return tell(session,
                "Games over a network are not part of this version yet. Please choose HOTSEAT: several players at one "
                "computer.",
                "Spiele über ein Netzwerk gibt es in dieser Version noch nicht. Bitte HOTSEAT wählen: mehrere Spieler "
                "an einem Computer.");
}

// The original's red box with one of its own texts, over the console.
ui::Transition red_notice(Session& session, std::string text) {
    auto base = ui::load_multiplayer_art(*session.assets);
    if (!base) {
        return cannot_open(session, base.error());
    }
    auto box = ui::load_warning_box_art(*session.assets, base->palette);
    if (!box) {
        return cannot_open(session, box.error());
    }
    return ui::Transition::push(
        std::make_unique<ui::WarningBoxScreen>(*box, base->fonts, std::move(text), std::nullopt));
}

}  // namespace

// Leaves the set-up back to the multiplayer window.
ui::Transition back_to_multiplayer_setup(const Options& options, Session& session) {
    auto menu = open_main_menu(options, session);
    auto setup = open_multiplayer_setup(options, session);
    if (!menu || !setup) {
        OPENMOO2_LOG_WARN("app", "{}", !menu ? menu.error() : setup.error());
        return ui::Transition::pop();
    }
    return ui::Transition::restart(std::move(*menu), std::move(*setup)).fading(true, true);
}

// The window that chooses the kind of multiplayer game.
Expected<std::unique_ptr<ui::Screen>, std::string> open_multiplayer_setup(const Options& options, Session& session) {
    auto art = ui::load_multiplayer_setup_art(*session.assets);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    // The list of the saves opens over this window and closes before it, so these options may live here.
    auto into_room = std::make_shared<Options>(options);
    into_room->into_room = true;
    return std::unique_ptr<ui::Screen>{std::make_unique<ui::MultiplayerSetupScreen>(
        std::move(*art), ui::MultiplayerMode::hotseat,
        [&options, &session, into_room](ui::MultiplayerMode mode, ui::MultiplayerButton button) -> ui::Transition {
            OPENMOO2_LOG_DEBUG("app", "multiplayer setup: mode {}, button {}", static_cast<int>(mode),
                               static_cast<int>(button));
            if (button == ui::MultiplayerButton::cancel) {
                return ui::Transition::pop().fading(true, true);
            }
            if (mode == ui::MultiplayerMode::network && button == ui::MultiplayerButton::join &&
                session.program_is_remake() && session.join_net_game) {
                return after_network_hint(session, [&session] {
                    auto page = open_join_page(session);
                    return page ? ui::Transition::push(std::move(*page)).fading(true, true)
                                : cannot_open(session, page.error());
                });
            }
            const bool start = button == ui::MultiplayerButton::start;
            const bool network =
                mode == ui::MultiplayerMode::network && session.program_is_remake() && session.new_net_game;
            if ((mode != ui::MultiplayerMode::hotseat && !network) ||
                (!start && button != ui::MultiplayerButton::load)) {
                return no_network(session);
            }
            const bool classic = session.program_is_classic();
            if (!start && classic) {
                if (std::string none = no_multiplayer_save(session); !none.empty()) {
                    return red_notice(session, std::move(none));
                }
            }
            const auto go_on = [&options, &session, into_room, start, classic, network] {
                auto humans = std::make_shared<HotseatHumans>();
                humans->network = network;
                auto next = start     ? open_new_game_options(options, session, std::move(humans))
                            : classic ? open_multiplayer_load_list(options, session)
                                      : open_load_list(network ? *into_room : options, session, true);
                if (!next) {
                    return cannot_open(session, next.error());
                }
                return ui::Transition::push(std::move(*next)).fading(start || classic, false);
            };
            return network ? after_network_hint(session, go_on) : go_on();
        })};
}

// Asks for the next human, or begins when all seats are taken.
ui::Transition hotseat_players(const Options& options, Session& session, std::shared_ptr<HotseatHumans> humans) {
    OPENMOO2_LOG_TRACE("app", "hot seat set-up: {} humans chosen", humans->chosen.size());
    if (humans->chosen.empty()) {
        return back_to_multiplayer_setup(options, session);
    }
    if (humans->network) {  // the others choose in the room, each at their own computer (#2877)
        return open_room_for_new_game(options, session, humans->settings, humans->chosen.front());
    }
    // With a random number (#705) `players` is the most; there are eight banners to choose from.
    const std::size_t seats = humans->settings.random_players
                                  ? std::min<std::size_t>(humans->settings.players, sim::kBannerCount)
                                  : humans->settings.players;
    if (humans->chosen.size() >= seats) {
        return open_map_or_seats(options, session, *humans);
    }
    auto art = ui::load_hotseat_setup_art(*session.assets);
    if (!art) {
        return cannot_open(session, art.error());
    }
    return ui::Transition::replace(
               std::make_unique<ui::HotseatSetupScreen>(
                   std::move(*art), static_cast<int>(humans->chosen.size()), static_cast<int>(humans->settings.players),
                   [&options, &session, humans](ui::HotseatButton button) -> ui::Transition {
                       OPENMOO2_LOG_DEBUG("app", "hot seat set-up: button {}", static_cast<int>(button));
                       switch (button) {
                           case ui::HotseatButton::add_human:
                               return choose_next_human(options, session, humans);
                           case ui::HotseatButton::begin:
                               return ask_begin(options, session, humans);
                           default:
                               return back_to_multiplayer_setup(options, session);
                       }
                   },
                   humans->settings.random_players))
        .fading(true, true);
}

}  // namespace openmoo2::app
