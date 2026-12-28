// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "campaign_story.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <memory>
#include <utility>

#include "campaign_boxes.hpp"
#include "event_films.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/screen_chain.hpp"
#include "openmoo2/ui/video.hpp"

namespace openmoo2::app {
namespace {

using campaign::RoomKind;

// In the order of campaign::kClipNames (docs/re/videos.md).
constexpr std::array<ClipFile, campaign::kClipNames.size()> kClipFiles{{{.file = "INTRO"},
                                                                        {.file = "GENWINFN"},
                                                                        {.file = "WININFIN"},
                                                                        {.file = "ANWINFIN"},
                                                                        {.file = "LOSERFIN"},
                                                                        {.file = "ANATKFIN", .small = true},
                                                                        {.file = "DIMTVFIN", .small = true},
                                                                        {.file = "AMEBAFIN", .small = true},
                                                                        {.file = "PLNTDFIN", .small = true},
                                                                        {.file = "ORIONFIN", .small = true}}};

ui::RoomPlace place_of(RoomKind kind) noexcept {
    switch (kind) {
        case RoomKind::audience:
            return ui::RoomPlace::audience;
        case RoomKind::invaders:
            return ui::RoomPlace::invaders;
        case RoomKind::council:
            return ui::RoomPlace::council;
        default:
            return ui::RoomPlace::news;
    }
}

// The lines in the codes of the fonts.
std::vector<ui::SpokenLine> in_codes(const std::vector<ui::SpokenLine>& lines) {
    std::vector<ui::SpokenLine> out;
    for (const ui::SpokenLine& line : lines) {
        out.push_back({render::utf8_to_font_text(line.who), render::utf8_to_font_text(line.text)});
    }
    return out;
}

// The clip as a screen of its own; an error names what is missing. The small ones stand in their frame over the map,
// whose colours they share; over the main menu they would spoil its colours, so there they fill the window, too.
Expected<std::unique_ptr<ui::Screen>, std::string> clip_screen(Session& session, std::size_t clip, bool over_map) {
    const ClipFile from = clip_file(clip);
    if (from.small && over_map) {
        return event_film(session, from.file);
    }
    if (!session.files || session.audio_sink == nullptr) {
        return Unexpected<std::string>{"no data files or no sound sink"};
    }
    auto screen = std::make_unique<ui::VideoSequenceScreen>(
        std::vector<ui::VideoStep>{{.clip = std::string{from.file}, .fade = ui::VideoFade::quick}},
        make_video_loader(*session.files, *session.audio_sink), session.video_fit, session.video_pace);
    if (screen->current() == nullptr) {
        return Unexpected<std::string>{std::format("{} cannot be played", from.file)};
    }
    return std::unique_ptr<ui::Screen>{std::move(screen)};
}

// A story on its way. The windows keep it: each knows which thing comes behind it.
class Story : public std::enable_shared_from_this<Story> {
public:
    Story(Session& session, std::vector<StoryItem> items, std::function<ui::Transition()> then, ui::BoxPlace place,
          std::shared_ptr<const ui::NoticeBoxArt> art, std::shared_ptr<const render::FontSet> fonts)
        : session_(session),
          items_(std::move(items)),
          then_(std::move(then)),
          place_(place),
          art_(std::move(art)),
          fonts_(std::move(fonts)) {}

    // The window of thing `index`, or of the first one behind it that can be shown.
    ui::Transition at(std::size_t index) {
        for (; index < items_.size(); ++index) {
            const StoryItem& item = items_[index];
            if (item.clip >= 0) {
                auto clip = clip_screen(session_, static_cast<std::size_t>(item.clip), place_ == ui::BoxPlace::map);
                if (clip) {
                    return ui::Transition::push(chain_of(std::move(*clip), index));
                }
                missing(campaign::kClipNames.at(static_cast<std::size_t>(item.clip)), clip.error());
                continue;
            }
            if (item.lines.empty()) {
                continue;
            }
            if (item.room.kind == RoomKind::box) {
                return box(index, boxes_of(item), 0);
            }
            auto [screen, error] = item.room.kind == RoomKind::leader ? portrait(item, index) : room(item, index);
            if (screen) {
                // A room fades in, as the screens of the game do; a portrait is only a box.
                const bool fades = item.room.kind != RoomKind::leader;
                return ui::Transition::push(std::move(screen)).fading(fades, fades);
            }
            missing(std::format("room {} {} {}", static_cast<int>(item.room.kind), item.room.race, item.room.leader),
                    error);
            std::vector<std::string> pages = boxes_of(item);
            if (session_.rooms_missed.insert("told").second) {  // the player reads it once, whatever is missing
                pages.push_back(render::utf8_to_font_text(
                    campaign_words(session_,
                                   "Somebody spoke here in a room of the game. Its picture cannot be shown: a file of "
                                   "the game data is missing or damaged.",
                                   "Hier hat jemand in einem Raum des Spiels gesprochen. Das Bild davon lässt sich "
                                   "nicht zeigen: Eine Datei der Spieldaten fehlt oder ist beschädigt.")));
            }
            return box(index, std::move(pages), 0);
        }
        return end();
    }

private:
    struct Shown {
        std::unique_ptr<ui::Screen> screen{};
        std::string error{};
    };

    ui::Transition end() const { return then_ ? then_() : ui::Transition::stay(); }

    ui::TalkHooks hooks(std::size_t index) {
        return {.then = [self = shared_from_this(), index] { return self->at(index + 1); },
                .leave =
                    [self = shared_from_this()] {
                        OPENMOO2_LOG_DEBUG("app", "campaign: the player leaves what is told");
                        return self->end();
                    }};
    }

    // Notes that something of the player's data is not there, once for each.
    void missing(std::string_view what, const std::string& error) {
        if (session_.rooms_missed.insert(std::string{what}).second) {
            OPENMOO2_LOG_WARN("app", "campaign: {} is not shown: {}", what, error);
        }
    }

    // What is said as pages of boxes, each line with who says it.
    std::vector<std::string> boxes_of(const StoryItem& item) const {
        std::vector<std::string> out;
        for (const ui::SpokenLine& line : in_codes(item.lines)) {
            const std::string text = line.who.empty() ? line.text : std::format("{}: {}", line.who, line.text);
            for (std::string& page : ui::titled_box_pages(*fonts_, text)) {
                out.push_back(std::move(page));
            }
        }
        return out;
    }
    ui::Transition box(std::size_t index, std::vector<std::string> pages, std::size_t page) {
        if (!art_) {
            OPENMOO2_LOG_WARN("app", "campaign: {} pages are not told, there is no box for them", pages.size());
            return at(index + 1);
        }
        auto shown = std::make_unique<ui::TitledBoxScreen>(art_, fonts_, render::utf8_to_font_text(items_[index].title),
                                                           pages[page], ui::kNoticeTextBaseMap, place_);
        ui::TalkHooks go = hooks(index);
        shown->set_leave(std::move(go.leave));
        if (page + 1 < pages.size()) {
            shown->set_follow_up([self = shared_from_this(), index, pages = std::move(pages), page] {
                return self->box(index, pages, page + 1);
            });
        } else {
            shown->set_follow_up(std::move(go.then));
        }
        return ui::Transition::push(std::move(shown));
    }

    Shown room(const StoryItem& item, std::size_t index) {
        auto art = ui::load_room_art(*session_.assets, place_of(item.room.kind), item.room.race);
        if (!art) {
            return {.error = art.error()};
        }
        return {.screen = std::make_unique<ui::RoomScreen>(std::move(*art), in_codes(item.lines), hooks(index),
                                                           session_.options.animations, ui::access_look().large_boxes)};
    }
    Shown portrait(const StoryItem& item, std::size_t index) {
        auto art = ui::load_portrait_art(*session_.assets, item.room.leader);
        if (!art) {
            return {.error = art.error()};
        }
        return {.screen =
                    std::make_unique<ui::PortraitBoxScreen>(std::move(*art), render::utf8_to_font_text(item.title),
                                                            in_codes(item.lines), hooks(index), place_)};
    }
    // A clip closes itself; the chain around it knows what follows.
    std::unique_ptr<ui::Screen> chain_of(std::unique_ptr<ui::Screen> clip, std::size_t index) {
        std::vector<ui::ScreenChain::Stage> stages{
            [held = std::make_shared<std::unique_ptr<ui::Screen>>(std::move(clip))] { return std::move(*held); }};
        ui::TalkHooks go = hooks(index);
        auto chain = std::make_unique<ui::ScreenChain>(std::move(stages),
                                                       [next = std::move(go.then)] { return ui::in_my_place(next()); });
        chain->set_leave([leave = std::move(go.leave)] { return ui::in_my_place(leave()); });
        return chain;
    }

    Session& session_;
    std::vector<StoryItem> items_;
    std::function<ui::Transition()> then_;
    ui::BoxPlace place_;
    std::shared_ptr<const ui::NoticeBoxArt> art_;
    std::shared_ptr<const render::FontSet> fonts_;
};

}  // namespace

ClipFile clip_file(std::size_t clip) noexcept {
    return kClipFiles[std::min(clip, kClipFiles.size() - 1)];
}

ui::Transition show_story(Session& session, std::vector<StoryItem> items, std::function<ui::Transition()> then,
                          ui::BoxPlace place) {
    auto art = session.assets ? ui::load_notice_box_art(*session.assets)
                              : Unexpected<std::string>{std::string{"no data folder is open"}};
    auto fonts = session.assets ? session.assets->fonts() : Unexpected<std::string>{std::string{"no fonts"}};
    if (!fonts) {
        OPENMOO2_LOG_WARN("app", "campaign: {} things are not told: {}", items.size(), fonts.error());
        return then ? then() : ui::Transition::stay();
    }
    if (!art) {  // the rooms and the clips do without it
        OPENMOO2_LOG_WARN("app", "campaign: only rooms and clips are told: {}", art.error());
    }
    OPENMOO2_LOG_DEBUG("app", "campaign: {} things are told", items.size());
    return std::make_shared<Story>(session, std::move(items), std::move(then), place,
                                   art ? std::move(*art) : std::shared_ptr<const ui::NoticeBoxArt>{}, std::move(*fonts))
        ->at(0);
}

}  // namespace openmoo2::app
