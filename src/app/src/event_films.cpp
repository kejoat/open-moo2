// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "event_films.hpp"

#include <cstddef>
#include <utility>
#include <vector>

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/event_clip_screen.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/screen_chain.hpp"

namespace openmoo2::app {
namespace {

// H strings of the box after the film of the beaten guardian: without and with the officer and his ship.
constexpr std::size_t kHRewardTechs = 0x25;
constexpr std::size_t kHRewardOfficer = 0x26;
constexpr std::size_t kResearchFields = 83;  // the technology name list starts with the research fields

// The box naming what the beaten guardian left behind.
Expected<std::unique_ptr<ui::Screen>, std::string> reward_box(Session& session, const sim::BattleFilm& film) {
    auto h = session.assets->h_strings();
    auto names = session.assets->shown_tech_names();
    auto fonts = session.assets->fonts();
    auto notice = ui::load_notice_box_art(*session.assets);
    if (!h || !names || !fonts || !notice) {
        return Unexpected<std::string>{!h       ? h.error()
                                       : !names ? names.error()
                                       : !fonts ? fonts.error()
                                                : notice.error()};
    }
    const auto message = (*h)->at(film.officer ? kHRewardOfficer : kHRewardTechs);
    std::vector<std::string> techs;
    for (const int app : film.techs) {
        const std::size_t at = kResearchFields + static_cast<std::size_t>(app);
        techs.push_back(at < (*names)->size() ? (**names)[at] : std::string{});
    }
    return std::unique_ptr<ui::Screen>{std::make_unique<ui::NoticeBoxScreen>(
        *notice, *fonts, guardian_reward_text(message ? std::string_view{*message} : std::string_view{}, techs),
        ui::kNoticeTextBaseMap)};
}

}  // namespace

// The video of the player's data for each film.
std::string_view battle_film_clip(sim::BattleFilm::Kind kind) noexcept {
    switch (kind) {
        case sim::BattleFilm::Kind::planet_destroyed:
            return "PLNTDFIN";
        case sim::BattleFilm::Kind::colony_devoured:
            return "AMEBAFIN";
        case sim::BattleFilm::Kind::invaders_home:
            return "DIMTVFIN";
        case sim::BattleFilm::Kind::guardian_beaten:
            break;
    }
    return "ORIONFIN";
}

// The box's text: the message and one line per technology.
std::string guardian_reward_text(std::string_view message, const std::vector<std::string>& techs) {
    std::string text{message};
    for (const std::string& name : techs) {
        // Code 26 with '0': the line starts at the left; '^' is the marker in front of the name.
        text +=
            "\x1a"
            "0^ ";
        text += name;
        text += '\n';
    }
    return text;
}

// One full-screen film in its frame.
Expected<std::unique_ptr<ui::Screen>, std::string> event_film(Session& session, std::string_view clip) {
    if (!session.assets || !session.files || session.audio_sink == nullptr) {
        return Unexpected<std::string>{"no data files or no sound sink"};
    }
    OPENMOO2_LOG_DEBUG("app", "film {}", clip);
    auto frame = ui::load_event_clip_frame(*session.assets);
    if (!frame) {
        return Unexpected<std::string>{frame.error()};
    }
    auto player = make_video_loader(*session.files, *session.audio_sink)(std::string{clip}, false);
    if (!player) {
        return Unexpected<std::string>{player.error()};
    }
    return std::unique_ptr<ui::Screen>{std::make_unique<ui::EventClipScreen>(std::move(*frame), std::move(*player))};
}

// The film after a battle, followed by the reward box when there is one.
Expected<std::unique_ptr<ui::Screen>, std::string> battle_film_screen(Session& session, const sim::BattleFilm& film,
                                                                      std::string* lost) {
    const std::string_view clip = battle_film_clip(film.kind);
    auto screen = event_film(session, clip);
    if (!screen) {
        OPENMOO2_LOG_WARN("app", "the film {} is skipped: {}", clip, screen.error());
    }
    // The original shows the box only when there is a technology to name.
    if (film.kind != sim::BattleFilm::Kind::guardian_beaten || film.techs.empty() || !session.assets) {
        return screen;
    }
    auto box = reward_box(session, film);
    if (!box) {
        OPENMOO2_LOG_WARN("app", "the box after the film is skipped: {}", box.error());
        if (screen && lost != nullptr) {
            *lost = box.error();
        }
        return screen;
    }
    if (!screen) {
        if (lost != nullptr) {
            *lost = screen.error();
        }
        return box;
    }
    std::vector<ui::ScreenChain::Stage> stages;
    for (auto* stage : {&*screen, &*box}) {
        stages.push_back(
            [held = std::make_shared<std::unique_ptr<ui::Screen>>(std::move(*stage))] { return std::move(*held); });
    }
    return std::unique_ptr<ui::Screen>{std::make_unique<ui::ScreenChain>(std::move(stages))};
}

}  // namespace openmoo2::app
