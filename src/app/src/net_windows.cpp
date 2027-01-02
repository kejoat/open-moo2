// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The windows of a turn at the computer of a guest (net_windows.hpp).
#include "net_windows.hpp"

#include <algorithm>
#include <cstdint>
#include <format>
#include <functional>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "battle_questions.hpp"
#include "door_seat.hpp"
#include "game_inputs.hpp"
#include "net_join_flow.hpp"
#include "net_room_window.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/door.hpp"
#include "openmoo2/app/game_list.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/net_game.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/choice_box.hpp"
#include "openmoo2/ui/comfort_layer.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::app {
namespace {

constexpr std::size_t kBannerByte = 0x26;  // of a player's record in the save: the colour of the banner

// The game at the moment of a question, as its window reads it: the copy that came along and the tables made of it.
struct Moment {
    std::shared_ptr<const save::SaveFile> copy{};
    sim::TurnState turn{};
    std::unique_ptr<sim::EconomyState> tables{};
};

// The error says what cannot be read.
Expected<std::shared_ptr<Moment>, std::string> moment_of(const Session& session, const TurnQuestion& asked) {
    auto read = copy_from_bytes(asked.copy, names_language(session));
    if (!read) {
        return Unexpected<std::string>{std::move(read.error())};
    }
    auto out = std::make_shared<Moment>();
    out->copy = std::make_shared<const save::SaveFile>(std::move(read->game));
    auto turn = save::to_turn_state(*out->copy, "copy");
    if (!turn) {
        return Unexpected<std::string>{turn.error().message};
    }
    auto tables = save::to_economy_state(*out->copy, "copy");
    if (!tables) {
        return Unexpected<std::string>{tables.error().message};
    }
    out->turn = std::move(*turn);
    out->tables = std::make_unique<sim::EconomyState>(std::move(*tables));
    return out;
}

// Like the screen of a turn at one computer (turn_run.cpp), without the turn: it stands under the windows and shows
// the map behind them.
class GuestWindowsScreen final : public ui::Screen {
public:
    GuestWindowsScreen(Session& session, std::string name) : session_(session), name_(std::move(name)) {}

    [[nodiscard]] std::string_view name() const noexcept override { return "turn-windows"; }
    ui::Transition handle(const ui::InputEvent& /*event*/) override { return ui::Transition::stay(); }
    [[nodiscard]] bool only_works() const override { return true; }
    [[nodiscard]] bool waits_for_others() const override { return true; }

    ui::Transition tick() override {
        auto* game = dynamic_cast<JoinedGame*>(session_.net_game.get());
        const NetQuestion* question = game != nullptr ? game->guest().question() : nullptr;
        if (question != nullptr) {
            quiet_ = 0;
            return open(*game, *question);
        }
        // Between two windows the turn goes on at the other computer for a moment: no console for so short a time.
        const auto* turn = game != nullptr && game->guest().turn() ? &*game->guest().turn() : nullptr;
        if (backdrop_ && turn != nullptr && turn->running && ++quiet_ < kShortWait) {
            return ui::Transition::stay();
        }
        leave_computer(session_);  // his view goes away with the windows, and the lines of the battle with it
        return ui::Transition::replace(others_play_screen(session_, name_)).fading(true, false);
    }

    [[nodiscard]] bool wide() const noexcept override { return !backdrop_ || backdrop_->wide(); }
    [[nodiscard]] render::Size largest_canvas() const noexcept override {
        return backdrop_ ? backdrop_->largest_canvas() : ui::kMapLargestCanvas;
    }
    [[nodiscard]] bool shows_more(render::Size canvas, render::Size than) const override {
        return !backdrop_ || backdrop_->shows_more(canvas, than);
    }
    void draw(ui::Surface& surface) override {
        if (backdrop_) {
            share_canvas(*backdrop_);
            backdrop_->draw(surface);
        } else {
            surface.fill(0);
        }
    }
    // Before the first window the picture before stays.
    [[nodiscard]] bool shows_nothing() const noexcept override { return !backdrop_; }

private:
    static constexpr int kShortWait = 45;  // ticks

    // The window of `asked`. One that cannot be shown is answered with "nothing", and its missing file is named.
    ui::Transition open(JoinedGame& game, const NetQuestion& asked) {
        const std::uint32_t number = asked.number;
        const BattleQuestion::Kind kind = asked.asked.question->kind;
        auto moment = moment_of(session_, asked.asked);
        if (!moment) {
            OPENMOO2_LOG_ERROR("app", "question {} of the turn cannot be read: {}", number,
                               log::untrusted(moment.error()));
            game.answer(number, kNoBattleAnswer);
            return ui::Transition::stay();
        }
        game.shows(number, (*moment)->copy);
        sit_down_at_map(session_);                 // his own map stands behind the window, where he left it
        BattleQuestion q = *asked.asked.question;  // `asked` goes with the answer
        if (kind == BattleQuestion::Kind::report && game.guest().turn()) {
            q.report = asked.report_number(game.guest().turn()->game);
        }
        moment_ = std::move(*moment);
        q.turn = &moment_->turn;
        q.tables = moment_->tables.get();
        put_map(q);
        // The window may stand longer than this screen and than the game itself.
        const auto reply = [&session = session_, moment = moment_, number](BattleAnswer said) {
            if (auto* joined = dynamic_cast<JoinedGame*>(session.net_game.get())) {
                joined->answer(number, said);
            }
        };
        // A missing file is named at once: what waits for his next turn is made anew when he sits down.
        const auto tell = [this](const std::string& why) {
            const std::size_t before = session_.pending_reports.size();
            tell_lost_window(session_, "window of the turn", why);
            if (session_.pending_reports.size() > before) {
                session_.data_notice = std::move(session_.pending_reports.back());
                session_.pending_reports.pop_back();
            }
        };
        std::string lost;  // a part of the window that is left out
        auto screen = battle_question_screen(session_, q, moment_->copy, game.confirmed(), reply, &lost);
        if (!lost.empty()) {
            tell(lost);
        }
        if (!screen) {
            tell(screen.error());
            game.answer(number, kNoBattleAnswer);
            return ui::Transition::stay();
        }
        OPENMOO2_LOG_DEBUG("app", "question {} of the turn (kind {}) is open as '{}'", number, static_cast<int>(kind),
                           (*screen)->name());
        // The same fades as at one computer (turn_run.cpp).
        const bool fades = (*screen)->name() == "ground-combat";
        if (BattleQuestion::draws_the_map(kind)) {
            session_.ground_combat_last = fades;
        }
        return ui::Transition::push(std::move(*screen)).fading(fades || kind == BattleQuestion::Kind::speech, fades);
    }

    // The map of the moment behind the window; without one the console's picture.
    void put_map(BattleQuestion& q) {
        const auto own = std::exchange(session_.save, moment_->copy);
        auto map = build_galaxy_map(session_, name_);
        session_.save = own;
        if (!map || !*map) {
            OPENMOO2_LOG_WARN("app", "no map behind a window of the turn: {}", map ? "none" : map.error());
            backdrop_ = hand_over_screen(session_, -1);
            return;
        }
        backdrop_ = std::move(*map);
        if (auto* shown = dynamic_cast<ui::GalaxyMapScreen*>(backdrop_.get())) {
            shown->set_turn_picture(false);
            q.panel_style = [shown] { return shown->panel_text_style(); };  // it stands as long as the window
        }
    }

    Session& session_;
    std::string name_;
    std::shared_ptr<Moment> moment_{};  // the map reads its copy
    std::unique_ptr<ui::Screen> backdrop_{};
    int quiet_ = 0;  // ticks without a window
};

}  // namespace

std::unique_ptr<ui::Screen> guest_windows_screen(Session& session, std::string name) {
    return std::make_unique<GuestWindowsScreen>(session, std::move(name));
}

ui::OthersView others_view(const Session& session, const TurnWord* turn, const std::string& instead, bool names) {
    const bool german = session.language == Language::german;
    const auto words = [german](std::string_view english, std::string_view in_german) {
        return render::utf8_to_font_text(german ? in_german : english);
    };
    ui::OthersView out;
    if (turn != nullptr && turn->stardate > 0) {
        const std::string date = stardate_text(session, turn->stardate);
        out.title = words("Stardate " + date, "Sternzeit " + date);
    }
    const auto in = [](const std::vector<std::uint8_t>& empires, std::uint16_t empire) {
        return std::ranges::find(empires, empire) != empires.end();
    };
    // The turn waits for him, or he plays. A guest who has not sat down in this game yet knows no names.
    std::string who;
    std::optional<std::uint8_t> active;
    if (turn != nullptr) {
        active = turn->running ? turn->asked : turn->playing;
        who = active ? words("Somebody else", "Jemand anderes") : std::string{};
    }
    if (turn != nullptr && session.save && names) {
        for (const save::Seat& seat : save::living_seats(*session.save)) {
            if (in(turn->fallen, seat.empire)) {
                continue;  // his copy is older than that
            }
            const save::Player& player = session.save->players[seat.empire];
            const bool his = active && *active == seat.empire;
            who = his ? player.leader : who;
            std::string state;
            if (in(turn->stand_in, seat.empire)) {
                state = words("is played for", "wird vertreten");
            } else if (in(turn->gone, seat.empire)) {
                state = words("gone", "nicht da");
            } else if (his) {
                state = turn->running ? words("decides", "entscheidet") : words("is playing", "spielt");
            } else if (turn->running || !in(turn->missing, seat.empire)) {
                state = words("done", "fertig");
            } else {
                state = words("waits", "wartet");
            }
            out.rows.push_back(
                {.banner = player.raw[kBannerByte], .name = player.leader, .state = std::move(state), .strong = his});
        }
    }
    if (!instead.empty()) {
        out.line = render::utf8_to_font_text(instead);
    } else if (turn != nullptr && turn->over) {
        out.line = words("The game is over", "Das Spiel ist zu Ende");
        out.rows.clear();  // nobody plays or waits
    } else if (turn == nullptr) {
        out.line = words("Waiting for the other computer", "Warten auf den anderen Computer");
    } else if (turn->gathers) {
        out.line = words("The game begins when everybody is here", "Das Spiel beginnt, wenn alle da sind");
    } else if (turn->running && who.empty()) {
        out.line = words("The turn is calculated", "Der Spielzug wird berechnet");
    } else if (turn->running) {
        out.line = who + words(" has to decide", " muss entscheiden");
    } else if (!who.empty()) {
        out.line = who + words(" is playing", " spielt");
    } else {
        out.line = words("The next one takes a seat", "Der Nächste setzt sich");
    }
    return out;
}

namespace {}  // namespace

// Before the other program has said its first word nobody has answered; afterwards it was the line that broke.
std::string why_not_connected(const Session& session, const NetGuest& guest) {
    const bool german = session.language == Language::german;
    switch (guest.ended()) {
        case net::Ended::left:
            return german ? "Das Spiel wurde am anderen Computer geschlossen."
                          : "The game was closed at the other computer.";
        case net::Ended::no_seat:
            if (guest.refused_at_door()) {
                return german ? "In diesem Spiel ist kein Platz für dich, oder die Verbindung wurde gestört. Wer es "
                                "geöffnet hat, kann dir einen neuen Code geben."
                              : "There is no seat for you in this game, or the line was disturbed. Whoever opened it "
                                "can give you a new code.";
            }
            return german ? "In diesem Spiel ist kein Platz für dich. Wer es geöffnet hat, kann dir einen neuen Code "
                            "geben."
                          : "There is no seat for you in this game. Whoever opened it can give you a new code.";
        case net::Ended::wrong_code:
            return german ? "Der Code stimmt nicht, oder die Verbindung ist abgebrochen. Bitte gib ihn noch einmal ein."
                          : "The code is not right, or the line broke. Please type it again.";
        case net::Ended::other_game:
            return german ? "Am anderen Computer wurde ein anderes Spiel geladen. Darin hast du keinen Platz: Du "
                            "brauchst einen neuen Code."
                          : "Another game was loaded at the other computer. You have no seat in it: you need a new "
                            "code.";
        case net::Ended::replaced:
            return german ? "Dein Platz wird jetzt an einem anderen Computer gespielt."
                          : "Your seat is now played at another computer.";
        case net::Ended::full:
            return german ? "Dort wollen gerade zu viele auf einmal herein. Bitte versuche es gleich noch einmal."
                          : "Too many are trying to join there at the moment. Please try again soon.";
        case net::Ended::locked_out:
            return german ? "Zu viele Versuche. Bitte warte zehn Minuten." : "Too many tries. Please wait ten minutes.";
        case net::Ended::other_version:
        case net::Ended::other_parts: {
            int room = 3;  // so many fit into the box
            std::string out;
            for (const ListDifference& difference : guest.differences()) {
                if (difference.what == ListDifference::What::program && !plain_program(difference.host)) {
                    continue;  // the words of a program that is none of ours
                }
                if (difference.refuses() && room-- > 0) {
                    out += (out.empty() ? "" : " ") + difference_text(difference, session.language);
                }
            }
            return !out.empty() ? out
                   : german     ? "Ihr habt verschiedene Versionen des Spiels."
                                : "You have different versions of the game.";
        }
        default:
            break;
    }
    if (guest.seated()) {
        return german ? "Die Verbindung ist abgebrochen. Dein Platz bleibt dir."
                      : "The connection broke. Your seat stays yours.";
    }
    if (!guest.host()) {
        return german ? "Unter dieser Adresse antwortet niemand. Ist das Spiel dort offen, und lässt die Firewall es "
                        "durch?"
                      : "Nobody answers at this address. Is the game open there, and does the firewall let it through?";
    }
    return german ? "Die Verbindung ist abgebrochen." : "The connection broke.";
}

namespace {

// A box that asks a guest how it goes on: by staying, when that makes sense, or in the main menu.
struct WayOn {
    std::string_view title_en, title_de;
    std::string text{};  // UTF-8, in his language
    std::string_view stay_en{}, stay_de{};
    std::function<ui::Transition(JoinedGame&)> stays{};  // empty: there is only the main menu
    bool other_address = false;                          // also the page to join, with the address that did not work
};
Expected<std::unique_ptr<ui::Screen>, std::string> way_on_box(Session& session, WayOn way) {
    if (!session.assets) {
        return Unexpected<std::string>{"no data folder is open"};
    }
    auto art = ui::load_notice_box_art(*session.assets);
    auto fonts = session.assets->fonts();
    if (!art || !fonts) {
        return Unexpected<std::string>{!art ? art.error() : fonts.error()};
    }
    const auto words = [german = session.language == Language::german](std::string_view en, std::string_view de) {
        return render::utf8_to_font_text(german ? de : en);
    };
    std::vector<ui::ChoiceOption> options;
    if (way.stays) {
        options.push_back({.text = words(way.stay_en, way.stay_de)});
    }
    const bool other = way.other_address && session.join_net_game != nullptr;
    if (other) {
        options.push_back({.text = words("Another address", "Andere Adresse")});
    }
    options.push_back({.text = words("Main menu", "Hauptmenü")});
    const auto choose = [&session, stays = way.stays, other](std::size_t option) {
        auto* joined = dynamic_cast<JoinedGame*>(session.net_game.get());
        if (joined == nullptr) {
            return ui::Transition::pop();
        }
        if (stays && option == 0) {
            return stays(*joined);
        }
        const std::string place = joined->place();
        ui::Transition menu = joined->leave();
        return other && option == (stays ? 1U : 0U) ? with_join_page(session, std::move(menu), place) : std::move(menu);
    };
    std::unique_ptr<ui::Screen> box = std::make_unique<ui::ChoiceBoxScreen>(
        *art, *fonts,
        ui::ChoiceBoxScreen::Words{.title = ui::fitting_box_title(**fonts, words(way.title_en, way.title_de)),
                                   .text = render::utf8_to_font_text(way.text),
                                   .back = words("Back", "Zurück"),
                                   .next = words("Next", "Weiter")},
        std::move(options), ui::ChoiceBoxScreen::Hooks{.choose = choose});
    return box;
}

}  // namespace

Expected<std::unique_ptr<ui::Screen>, std::string> no_connection_box(Session& session, const NetGuest& guest) {
    WayOn way{.title_en = "No connection",
              .title_de = "Keine Verbindung",
              .text = why_not_connected(session, guest),
              .other_address = true};
    // His seat may only be missing in the game that is open there now: it waits for him.
    const bool waits = guest.ended() == net::Ended::no_seat || guest.ended() == net::Ended::other_game;
    if (!guest.final() || (waits && guest.empire())) {
        way.stay_en = "Try again";
        way.stay_de = "Noch einmal versuchen";
        way.stays = [](JoinedGame& joined) {
            joined.try_again();
            return ui::Transition::pop();
        };
    }
    return way_on_box(session, std::move(way));
}

Expected<std::unique_ptr<ui::Screen>, std::string> game_over_box(Session& session) {
    const auto again = [](JoinedGame& joined) {
        joined.try_again();
        return joined.waits_for_next_game();
    };
    return way_on_box(session,
                      {.title_en = "The game is over",
                       .title_de = "Das Spiel ist zu Ende",
                       .text = session.language == Language::german
                                   ? "Am anderen Computer läuft das Spiel nicht mehr. Wird es dort wieder für andere "
                                     "geöffnet, dann versuche es noch einmal. War es zu Ende gespielt, brauchst du "
                                     "dafür einen neuen Code."
                                   : "The game does not run any more at the other computer. When it is opened for "
                                     "others there again, try again. If it was played to its end, you need a new code "
                                     "for that.",
                       .stay_en = "Try again",
                       .stay_de = "Noch einmal versuchen",
                       .stays = again});
}

Expected<std::unique_ptr<ui::Screen>, std::string> fallen_box(Session& session) {
    const auto wait = [](JoinedGame& joined) { return joined.waits_for_next_game(); };
    return way_on_box(session,
                      {.title_en = "Your empire has fallen",
                       .title_de = "Dein Reich ist untergegangen",
                       .text = session.language == Language::german
                                   ? "Die anderen spielen weiter. Du kannst hier bleiben und sehen, wer am Zug "
                                     "ist, oder ins Hauptmenü gehen."
                                   : "The others play on. You can stay here and see whose turn it is, or go to "
                                     "the main menu.",
                       .stay_en = "Stay here",
                       .stay_de = "Hier bleiben",
                       .stays = wait});
}

void draw_net_sign(ui::Surface& surface, const Session& session, const ui::Screen* top, const ui::BoxScale& boxes) {
    if (!session.net_game || !session.assets || top == nullptr || top->name() == "hand-over") {
        return;
    }
    const std::string words = session.net_game->sign();
    const auto fonts = session.assets->fonts();
    if (words.empty() || !fonts) {
        return;
    }
    const std::int32_t factor =
        ui::access_look().large_boxes ? ui::larger_hint({surface.width(), surface.height()}) : 1;
    ui::draw_message(surface, **fonts, words, {}, factor, boxes);
}

}  // namespace openmoo2::app
