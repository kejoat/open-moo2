// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The screen that plays a recorded game (replay_screen.hpp): the galaxy map with a button bar.
#include "openmoo2/app/replay_screen.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <utility>

#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "shown_names.hpp"

namespace openmoo2::app {
namespace {

// Layout of the bar at the bottom and the play speeds.
constexpr std::int32_t kBarHeight = 52;
constexpr std::int32_t kStatusDown = 6;
constexpr std::int32_t kButtonsDown = 26;
constexpr std::array<std::int32_t, kReplayButtons> kWidths{104, 46, 40, 40, 46, 88, 132, 90};
constexpr std::int32_t kGap = 4;
constexpr ui::TextLook kStatus{.font = 2, .shade = {0, 14, 0}, .body = {30, 54, 24}};
constexpr std::array<int, kReplaySpeeds> kSpeedTicksTenths{15, 5, 1};  // a turn every 1.5 s, 0.5 s, 0.1 s

// The buttons in a centred row.
std::vector<render::Rect> rects(render::Size canvas) {
    std::int32_t total = -kGap;
    for (const std::int32_t w : kWidths) {
        total += w + kGap;
    }
    std::vector<render::Rect> out;
    std::int32_t x = (canvas.w - total) / 2;
    for (const std::int32_t w : kWidths) {
        out.push_back({x, canvas.h - kBarHeight + kButtonsDown, w, ui::kMetalButtonHeight});
        x += w + kGap;
    }
    return out;
}

}  // namespace

// Opens the replay, or a box that says why not.
ui::Transition open_replay(Session& session) {
    const bool de = session.language == Language::german;
    const std::string_view title = de ? "Wiederholung" : "Replay";
    std::string problem;
    if (!session.save || (!session.in_game && !session.replay.finished())) {
        problem = de ? "Es läuft kein Spiel, das man ansehen könnte." : "There is no game to watch.";
    } else if (!session.comforts.replays || session.game_mode != save::SidecarMode::modern) {
        problem = de ? "Die Wiederholung gibt es nur im Remake-Modus und wenn ihr Schalter an ist."
                     : "Watching works in Remake mode with its switch on only.";
    } else if (!session.replay.finished() && !human_at_computer(session)) {
        // Between two turns of several humans, after loading, while somebody is called (#567).
        problem = de ? "Die Wiederholung zeigt, was ein Spieler sieht. Sie öffnet sich, wenn er am Zug ist."
                     : "The replay shows what one player sees. It opens when that player's turn has come.";
    } else {
        session.replay.catch_up(session);
        auto screen = ReplayScreen::open(session);
        if (screen) {
            return ui::Transition::push(std::move(*screen));
        }
        problem = screen.error();
    }
    OPENMOO2_LOG_WARN("app", "replay: {}", problem);
    auto art = session.assets ? ui::load_metal_art(*session.assets)
                              : Expected<std::shared_ptr<const ui::MetalArt>, std::string>{Unexpected<std::string>{""}};
    if (!art || !(*art)->help) {
        return ui::Transition::stay();
    }
    return ui::Transition::push(std::make_unique<ui::HelpBoxScreen>((*art)->help, std::string(title), problem));
}

ReplayScreen::ReplayScreen(std::unique_ptr<ReplayPlayer> player, std::shared_ptr<const ui::MetalArt> art,
                           std::uint16_t viewer)
    : player_(std::move(player)),
      art_(std::move(art)),
      view_(viewer),
      row_(rects(ui::kScreenSize)),
      language_(player_->session().language) {
    refresh();
}

Expected<std::unique_ptr<ReplayScreen>, std::string> ReplayScreen::open(const Session& running) {
    auto player = ReplayPlayer::open(running);
    if (!player) {
        return Unexpected<std::string>{player.error()};
    }
    auto art = ui::load_metal_art(*(*player)->session().assets);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    return std::unique_ptr<ReplayScreen>(
        new ReplayScreen(std::move(*player), std::move(*art), human_at_computer(running).value_or(running.viewer)));
}

void ReplayScreen::canvas_changed() {
    row_ = ui::ButtonRow(rects({canvas_width(), canvas_height()}));
    refresh();
}

void ReplayScreen::look_at_language() {
    player_->session().language = language_;
}

// Builds the map of the shown turn, for one empire or with everything known.
void ReplayScreen::refresh() {
    Session& s = player_->session();
    s.new_ships_unread = {};  // no windows of a turn are read here: its new ships count at once (#1450)
    auto map = build_galaxy_map(s, s.save_name);
    if (!map) {
        OPENMOO2_LOG_WARN("app", "replay: {}", map.error());
        map_.reset();
    } else {
        map_ = std::move(*map);
        map_->set_canvas({canvas_width(), canvas_height()});
        if (auto state = save::to_game_state(*s.save, s.save_name)) {
            empires_ = static_cast<int>(state->empires.size());
        }
        auto* galaxy = dynamic_cast<ui::GalaxyMapScreen*>(map_.get());
        const std::uint16_t current = s.viewer;  // build_galaxy_map set the player whose turn it is
        if (view_ != kReplayViewAll) {
            s.viewer = static_cast<std::uint16_t>(view_);
            if (auto view = session_galaxy_view(s); view && galaxy != nullptr) {
                galaxy->set_view(std::move(*view));
            }
        } else if (auto state = save::to_game_state(*s.save, s.save_name); state && galaxy != nullptr) {
            s.viewer = current;
            for (sim::Empire& e : state->empires) {
                e.known = 0xFF;
                e.all_seeing = true;
                e.galactic_lore = true;
            }
            for (sim::Star& star : state->galaxy.stars) {
                star.explored_by = 0xFF;
            }
            sim::ViewOptions options = session_view_options(s);
            options.orders_of_others_hidden = false;  // here everything is shown
            galaxy->set_view(sim::galaxy_view(*state, current, options));
        }
    }
    renew_buttons();
}

void ReplayScreen::renew_buttons() {
    for (std::size_t i = 0; i < kReplayButtons; ++i) {
        row_.enable(i, enabled(static_cast<ReplayButton>(i)));
    }
}

// Which buttons can be pressed now.
bool ReplayScreen::enabled(ReplayButton b) const {
    const std::size_t turn = on_the_way_ ? player_->target() : player_->turn();  // where the next click counts from
    switch (b) {
        case ReplayButton::play:
            return player_->turn() + 1 < player_->turns() && player_->problem().empty();
        case ReplayButton::forward:
        case ReplayButton::forward_ten:
            return turn + 1 < player_->turns() && (player_->problem().empty() || player_->goes_on_at());
        case ReplayButton::back:
        case ReplayButton::back_ten:
            return turn > 0;
        case ReplayButton::view:
            return player_->game_over();
        case ReplayButton::speed:
        case ReplayButton::leave:
            return true;
    }
    return false;
}

std::string ReplayScreen::label(ReplayButton b) const {
    const bool de = player_->session().language == Language::german;
    switch (b) {
        case ReplayButton::play:
            return playing_ ? "Pause" : (de ? "Abspielen" : "Play");
        case ReplayButton::back_ten:
            return "-10";
        case ReplayButton::back:
            return "-1";
        case ReplayButton::forward:
            return "+1";
        case ReplayButton::forward_ten:
            return "+10";
        case ReplayButton::speed:
            return std::format("{} {}", de ? "Tempo" : "Speed", speed_ + 1);
        case ReplayButton::view: {
            if (view_ == kReplayViewAll) {
                return de ? "Alles" : "All";
            }
            if (!player_->game_over()) {
                return de ? "Eigene Sicht" : "Own view";
            }
            return std::format("{} {}", de ? "Sicht" : "View", view_ + 1);
        }
        case ReplayButton::leave:
            return de ? "Beenden" : "Leave";
    }
    return {};
}

// The line above the buttons.
std::string ReplayScreen::status() const {
    const Session& s = player_->session();
    const bool de = s.language == Language::german;
    const bool stopped = !player_->problem().empty();
    const std::uint32_t stardate = s.save ? s.save->header.stardate_x10 : 0;
    std::string out = std::format("{}: {} {}/{}, {} {}",
                                  stopped ? (de ? "Die Wiederholung steht" : "The replay has stopped")
                                  : de    ? "Wiederholung, nur zum Zusehen"
                                          : "Replay, watching only",
                                  de ? "Spielzug" : "turn", player_->turn() + 1, player_->turns(),
                                  de ? "Sternzeit" : "stardate", stardate_text(s, stardate));
    if (view_ == kReplayViewAll) {
        out += de ? ", ganze Karte" : ", whole map";
    } else if (player_->game_over() && static_cast<std::size_t>(view_) < s.save->players.size()) {
        out += std::format(", {}", data_name(s, shown_race(s, *s.save, view_)));
    }
    return out;
}

render::Rect ReplayScreen::button(ReplayButton b) const {
    return row_.rect(static_cast<std::size_t>(b));
}

// What a button does.
void ReplayScreen::press(ReplayButton b) {
    if (!enabled(b)) {
        return;
    }
    const std::size_t turn = on_the_way_ ? player_->target() : player_->turn();
    OPENMOO2_LOG_DEBUG("app", "replay: button {} at turn {} of {}", static_cast<int>(b), turn + 1, player_->turns());
    switch (b) {
        case ReplayButton::play:
            playing_ = !playing_;
            ticks_ = 0;
            break;
        case ReplayButton::back_ten:
        case ReplayButton::back:
            playing_ = false;
            travel(turn - std::min<std::size_t>(turn, b == ReplayButton::back ? 1 : 10));
            break;
        case ReplayButton::forward:
        case ReplayButton::forward_ten:
            playing_ = false;
            travel(turn + (b == ReplayButton::forward ? 1 : 10));
            break;
        case ReplayButton::speed:
            speed_ = (speed_ + 1) % kReplaySpeeds;
            break;
        case ReplayButton::view: {
            view_ = view_ == kReplayViewAll ? 0 : (view_ + 1 < empires_ ? view_ + 1 : kReplayViewAll);
            refresh();
            break;
        }
        case ReplayButton::leave:
            leaving_ = true;
            break;
    }
}

// Keys and buttons; closes after "Leave".
ui::Transition ReplayScreen::handle(const ui::InputEvent& event) {
    using Type = ui::InputEvent::Type;
    if (event.type == Type::key_down) {
        switch (event.key) {
            case ui::Key::escape:
                press(ReplayButton::leave);
                break;
            case ui::Key::space:
                press(ReplayButton::play);
                break;
            case ui::Key::right:
                press(ReplayButton::forward);
                break;
            case ui::Key::left:
                press(ReplayButton::back);
                break;
            case ui::Key::page_down:
                press(ReplayButton::forward_ten);
                break;
            case ui::Key::page_up:
                press(ReplayButton::back_ten);
                break;
            case ui::Key::character:
                if (event.character == '+' || event.character == '-') {
                    press(ReplayButton::speed);
                } else if (event.character == 'v') {
                    press(ReplayButton::view);
                }
                break;
            default:
                break;
        }
    } else if (const auto clicked = row_.handle(event)) {
        press(static_cast<ReplayButton>(*clicked));
    }
    return leaving_ ? ui::Transition::pop() : ui::Transition::stay();
}

// What the player has to say before the start and at a stop. The sentences are too long for the bar.
ui::Transition ReplayScreen::tell() {
    if (!art_->help) {
        return ui::Transition::stay();
    }
    if (player_->problem().empty()) {
        told_.clear();  // the next stop is told again, also the same one
    }
    std::string text;
    if (!std::exchange(notice_told_, true)) {
        text = player_->notice();
    } else if (player_->problem() != told_ && !player_->problem().empty()) {
        text = told_ = player_->problem();
    }
    if (text.empty()) {
        return ui::Transition::stay();
    }
    const bool de = player_->session().language == Language::german;
    return ui::Transition::push(std::make_unique<ui::HelpBoxScreen>(art_->help, de ? "Wiederholung" : "Replay", text));
}

void ReplayScreen::travel(std::size_t turn) {
    player_->aim(turn);
    on_the_way_ = player_->play_on();
    if (!on_the_way_) {
        arrived();
    } else {
        renew_buttons();  // the next click counts from the goal
    }
}

// The way is played, or it stopped on it.
void ReplayScreen::arrived() {
    if (player_->turn() + 1 >= player_->turns() || !player_->problem().empty()) {
        playing_ = false;
    }
    refresh();
}

// Plays on by the chosen speed.
ui::Transition ReplayScreen::tick() {
    look_at_language();
    if (ui::Transition box = tell(); box.next) {
        return box;
    }
    if (on_the_way_) {
        on_the_way_ = player_->play_on();
        if (!on_the_way_) {
            arrived();
        }
        return ui::Transition::stay();
    }
    if (!playing_) {
        return ui::Transition::stay();
    }
    const int wait =
        std::max(1, ui::ScreenStack::kTicksPerSecond * kSpeedTicksTenths[static_cast<std::size_t>(speed_)] / 10);
    if (++ticks_ >= wait) {
        ticks_ = 0;
        travel(player_->turn() + 1);
    }
    return ui::Transition::stay();
}

void ReplayScreen::draw(ui::Surface& surface) {
    look_at_language();
    if (map_) {
        map_->draw(surface);
    }
    ui::NativePainter painter(surface, art_->palette, art_->fonts.get());
    const std::int32_t width = canvas_width();
    const std::int32_t top = canvas_height() - kBarHeight;
    surface.pixels().fill_rect({0, top, width, kBarHeight}, painter.colour({0, 3, 4}));
    surface.pixels().fill_rect({0, top, width, 1}, painter.colour({0, 30, 0}));
    painter.text(kStatus, {width / 2, top + kStatusDown}, status(), ui::TextPlace::centre);
    for (std::size_t i = 0; i < kReplayButtons; ++i) {
        const render::Rect r = row_.rect(i);
        ui::draw_socket(painter, *art_, r);
        ui::draw_button(painter, art_->button, r, label(static_cast<ReplayButton>(i)), row_.held() == i,
                        row_.enabled(i));
    }
}

}  // namespace openmoo2::app
