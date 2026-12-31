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
#include "running_session.hpp"

namespace openmoo2::app {

bool others_missing(const Session& session) {
    return session.program_is_remake() && session.save && !session.guests && !session.door &&
           std::ranges::any_of(save::living_seats(*session.save), [&session](const save::Seat& seat) {
               return session.seats_elsewhere.contains(seat.empire);
           });
}

namespace {

// The game while nobody has answered: out of the session, so nothing in the program can show, play, save or repeat it.
struct Held {
    explicit Held(const Session& session) : game(session) {}
    RunningGame game;
};

// The save stays as it is: nothing was played. What the program has to say (a file that is missing) is still said.
ui::Transition to_main_menu(Session& session) {
    const std::string notice = session.data_notice, missing = session.data_missing;
    session.forget_game();
    session.save.reset();
    session.in_game = false;
    session.data_notice = notice;
    session.data_missing = missing;
    return session.main_menu ? session.main_menu() : ui::Transition::quit();
}

// Everybody is played here from now on, and a save made after this says so.
ui::Transition goes_on_alone(Session& session, const std::shared_ptr<Held>& held,
                             const std::function<ui::Transition()>& then) {
    std::move(held->game).restore(session);
    OPENMOO2_LOG_INFO("app", "the player goes on alone with a game of {} people at other computers",
                      session.seats_elsewhere.size());
    session.seats_elsewhere.clear();
    ui::Transition next = then();
    if (next.kind == ui::Transition::Kind::stay) {
        OPENMOO2_LOG_WARN("app", "the game cannot be shown: back to the main menu");
        return to_main_menu(session);  // the box is gone with the answer: an empty console would stay for ever
    }
    return next;
}

// "Go on alone" and the main menu, over the console. It has no CLOSE, and Escape does nothing.
Expected<std::unique_ptr<ui::Screen>, std::string> alone_box(Session& session, const std::shared_ptr<Held>& held,
                                                             std::function<ui::Transition()> then) {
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
    const std::string text = words("In this game others play at their own computers: ",
                                   "In diesem Spiel spielen andere an ihren Computern: ") +
                             names +
                             words(". If you go on alone, you play their empires, too, and see everything of them.",
                                   ". Spielst du allein weiter, dann führst du auch ihre Reiche und siehst alles von "
                                   "ihnen.");
    std::vector<ui::ChoiceOption> options{{.text = words("Go on alone", "Allein weiterspielen")},
                                          {.text = words("Main menu", "Hauptmenü")}};
    const auto choose = [&session, held, then = std::move(then)](std::size_t option) {
        if (option == 0) {
            return goes_on_alone(session, held, then);
        }
        OPENMOO2_LOG_INFO("app", "the player does not go on without the others");
        return to_main_menu(session);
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

}  // namespace

Expected<std::unique_ptr<ui::Screen>, std::string> alone_console(Session& session,
                                                                 std::function<ui::Transition()> then) {
    const auto held = std::make_shared<Held>(session);
    auto box = alone_box(session, held, std::move(then));
    if (!box) {
        return box;
    }
    auto console = hand_over_screen(session, -1);  // nobody's map
    // The box opens with the first tick and stays until it is answered.
    if (auto* const shown = dynamic_cast<ui::HandOverScreen*>(console.get())) {
        const auto waits = std::make_shared<std::unique_ptr<ui::Screen>>(std::move(*box));
        shown->watch(
            [waits] { return *waits ? ui::Transition::push(std::exchange(*waits, nullptr)) : ui::Transition::stay(); });
    }
    const std::string notice = session.data_notice, missing = session.data_missing;
    session.forget_game();
    session.save.reset();
    session.in_game = false;
    session.data_notice = notice;
    session.data_missing = missing;
    return console;
}

}  // namespace openmoo2::app
