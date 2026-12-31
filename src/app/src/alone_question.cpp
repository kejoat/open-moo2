// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The question before a game of several computers goes on at one (alone_question.hpp).
#include "alone_question.hpp"

#include <algorithm>
#include <cstddef>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/choice_box.hpp"
#include "openmoo2/ui/hotseat_screens.hpp"
#include "openmoo2/ui/message_box.hpp"

namespace openmoo2::app {

bool others_missing(const Session& session) {
    return session.program_is_remake() && session.save && !session.guests && !session.door &&
           std::ranges::any_of(save::living_seats(*session.save), [&session](const save::Seat& seat) {
               return session.seats_elsewhere.contains(seat.empire);
           });
}

namespace {

// Everybody is played here from now on, and a save made after this says so.
ui::Transition goes_on_alone(Session& session, const std::function<ui::Transition()>& then) {
    OPENMOO2_LOG_INFO("app", "the player goes on alone with a game of {} people at other computers",
                      session.seats_elsewhere.size());
    session.seats_elsewhere.clear();
    return then();
}

// The save stays as it is: nothing was played.
ui::Transition to_main_menu(Session& session) {
    OPENMOO2_LOG_INFO("app", "the player does not go on without the others");
    session.forget_game();
    session.save.reset();
    session.in_game = false;
    return session.main_menu ? session.main_menu() : ui::Transition::quit();
}

}  // namespace

Expected<std::unique_ptr<ui::Screen>, std::string> alone_box(Session& session, std::function<ui::Transition()> then) {
    if (!session.assets || !session.save) {
        return Unexpected<std::string>{"no game or no data folder is open"};
    }
    auto art = ui::load_notice_box_art(*session.assets);
    auto fonts = session.assets->fonts();
    if (!art || !fonts) {
        return Unexpected<std::string>{!art ? art.error() : fonts.error()};
    }
    const auto words = [german = session.language == Language::german](std::string_view en, std::string_view de) {
        return render::utf8_to_font_text(german ? de : en);
    };
    std::string names;  // in the codes of the fonts, as the save has them
    for (const save::Seat& seat : save::living_seats(*session.save)) {
        if (session.seats_elsewhere.contains(seat.empire)) {
            names += (names.empty() ? "" : ", ") + session.save->players[seat.empire].leader;
        }
    }
    const std::string text =
        words("In this game others play at their own computers: ",
              "In diesem Spiel spielen andere an ihren Computern: ") +
        names +
        words(". If you go on alone, you play their empires, too, and see everything of them.",
              ". Spielst du allein weiter, dann führst du auch ihre Reiche und siehst alles von ihnen.");
    std::vector<ui::ChoiceOption> options{{.text = words("Go on alone", "Allein weiterspielen")},
                                          {.text = words("Main menu", "Hauptmenü")}};
    const auto choose = [&session, then = std::move(then)](std::size_t option) {
        return option == 0 ? goes_on_alone(session, then) : to_main_menu(session);
    };
    return std::unique_ptr<ui::Screen>{std::make_unique<ui::ChoiceBoxScreen>(
        *art, *fonts,
        ui::ChoiceBoxScreen::Words{
            .title = ui::fitting_box_title(**fonts, words("The others are missing", "Die anderen fehlen")),
            .text = text,
            .back = words("Back", "Zurück"),
            .next = words("Next", "Weiter")},
        std::move(options), ui::ChoiceBoxScreen::Hooks{.choose = choose})};
}

Expected<std::unique_ptr<ui::Screen>, std::string> alone_console(Session& session,
                                                                 std::function<ui::Transition()> then) {
    auto box = alone_box(session, std::move(then));
    if (!box) {
        return box;
    }
    auto console = hand_over_screen(session, -1);  // nobody's map
    if (auto* const shown = dynamic_cast<ui::HandOverScreen*>(console.get())) {
        // The box opens with the first tick and stays until it is answered.
        const auto waits = std::make_shared<std::unique_ptr<ui::Screen>>(std::move(*box));
        shown->watch(
            [waits] { return *waits ? ui::Transition::push(std::exchange(*waits, nullptr)) : ui::Transition::stay(); });
    }
    return console;
}

}  // namespace openmoo2::app
