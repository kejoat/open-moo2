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
#include "openmoo2/ui/event_clip_screen.hpp"
#include "openmoo2/ui/field_mark.hpp"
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
        auto small = event_film(session, from.file);
        if (auto* film = small ? dynamic_cast<ui::EventClipScreen*>(small->get()) : nullptr) {
            film->rest_clicks(ui::kMarkRestTicks);
        }
        return small;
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
    screen->rest_clicks(ui::kMarkRestTicks);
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
            if (item.lines.empty() && !item.ask) {
                continue;
            }
            if (item.room.kind == RoomKind::box) {
                return in_boxes(index, false);
            }
            if (item.lines.empty() && item.room.kind == RoomKind::leader) {
                return question(index);
            }
            auto [screen, error] = item.room.kind == RoomKind::leader ? portrait(item, index) : room(item, index);
            if (screen) {
                // A room fades in, as the screens of the game do; a portrait is only a box.
                const bool fades = item.room.kind != RoomKind::leader && !item.there;
                return ui::Transition::push(std::move(screen)).fading(fades, fades);
            }
            missing(std::format("room {} {} {}", static_cast<int>(item.room.kind), item.room.race, item.room.leader),
                    error);
            // The player reads it once, whatever is missing.
            return in_boxes(index, session_.rooms_missed.insert("told").second);
        }
        return end();
    }

private:
    struct Shown {
        std::unique_ptr<ui::Screen> screen{};
        std::string error{};
    };

    ui::Transition end() const { return then_ ? then_() : ui::Transition::stay(); }

    // Behind the words of a thing: its question, else the next one.
    ui::Transition behind(std::size_t index) { return items_[index].ask ? question(index) : at(index + 1); }
    // Escape: a question that still comes has to be answered.
    ui::Transition leave(std::size_t index) {
        OPENMOO2_LOG_DEBUG("app", "campaign: the player leaves what is told");
        for (; index < items_.size(); ++index) {
            if (items_[index].ask) {
                return question(index);
            }
        }
        return end();
    }

    ui::TalkHooks hooks(std::size_t index) {
        return {.then = [self = shared_from_this(), index] { return self->behind(index); },
                .leave = [self = shared_from_this(), index] { return self->leave(index); }};
    }

    // The title of a thing as the boxes have room for it (#2363).
    std::string title_of(const StoryItem& item) const {
        return ui::fitting_box_title(*fonts_, render::utf8_to_font_text(item.title));
    }

    // The box with the question of a thing.
    std::unique_ptr<ui::Screen> question_box(std::size_t index, ui::ChoiceBoxScreen::Hooks go, ui::BoxPlace place) {
        const StoryItem& item = items_[index];
        const auto words = [](const std::string& text) { return render::utf8_to_font_text(text); };
        std::vector<ui::ChoiceOption> options;
        for (const ui::ChoiceOption& o : item.ask->options) {
            options.push_back({.text = words(o.text), .reason = words(o.reason), .open = o.open});
        }
        return std::make_unique<ui::ChoiceBoxScreen>(
            art_, fonts_,
            ui::ChoiceBoxScreen::Words{.title = title_of(item),
                                       .text = words(item.ask->text),
                                       .back = words(campaign_words(session_, "Back", "Zurück")),
                                       .next = words(campaign_words(session_, "Next", "Weiter"))},
            std::move(options), std::move(go), place);
    }
    ui::Transition question(std::size_t index) {
        const auto ask = items_[index].ask;
        ui::ChoiceBoxScreen::Hooks go{.choose = ask->choose};
        if (ask->leave) {
            go.leave = [ask] {
                ui::Transition next = ask->leave();
                return next.kind == ui::Transition::Kind::stay ? ui::Transition::pop() : std::move(next);
            };
        }
        return ui::Transition::push(question_box(index, std::move(go), place_));
    }
    // The same over a room, which stays below until the box is closed and then goes on.
    std::unique_ptr<ui::Screen> question_in_room(std::size_t index, const ui::TalkHooks::GoOn& go_on) {
        const auto ask = items_[index].ask;
        ui::ChoiceBoxScreen::Hooks go{.choose = [ask, go_on](std::size_t option) {
            go_on([ask, option] { return ask->choose(option); });
            return ui::Transition::pop();
        }};
        if (ask->leave) {
            // What leaving opens lies over the box: it may lead back to it. Else the box closes and the room goes on.
            go.leave = [ask, go_on] {
                ui::Transition next = ask->leave();
                if (next.kind != ui::Transition::Kind::stay) {
                    return next;
                }
                go_on([] { return ui::Transition::stay(); });
                return ui::Transition::pop();
            };
        }
        return question_box(index, std::move(go), ui::BoxPlace::screen);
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
    // A talk in the usual box. The last words stand with the question, so they are not told before it; a question
    // without words of its own has none of them (#2366). `excuse`: why there is no room.
    ui::Transition in_boxes(std::size_t index, bool excuse) {
        StoryItem item = items_[index];
        if (item.ask && !item.ask->text.empty() && !item.lines.empty()) {
            item.lines.pop_back();
        }
        std::vector<std::string> pages = boxes_of(item);
        if (excuse) {
            pages.push_back(render::utf8_to_font_text(
                campaign_words(session_,
                               "Somebody spoke here in a room of the game. Its picture cannot be shown: a file of "
                               "the game data is missing or damaged.",
                               "Hier hat jemand in einem Raum des Spiels gesprochen. Das Bild davon lässt sich "
                               "nicht zeigen: Eine Datei der Spieldaten fehlt oder ist beschädigt.")));
        }
        return pages.empty() ? behind(index) : box(index, std::move(pages), 0);
    }
    ui::Transition box(std::size_t index, std::vector<std::string> pages, std::size_t page) {
        auto shown = std::make_unique<ui::TitledBoxScreen>(art_, fonts_, title_of(items_[index]), pages[page],
                                                           ui::kNoticeTextBaseMap, place_);
        shown->set_own_title();
        shown->rest_clicks();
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
        ui::TalkHooks go = hooks(index);
        if (item.ask) {
            go.ask = [self = shared_from_this(), index](const ui::TalkHooks::GoOn& go_on) {
                return self->question_in_room(index, go_on);
            };
        }
        return {.screen = std::make_unique<ui::RoomScreen>(std::move(*art), in_codes(item.lines), std::move(go),
                                                           session_.options.animations, ui::access_look().large_boxes,
                                                           item.there)};
    }
    Shown portrait(const StoryItem& item, std::size_t index) {
        auto art = ui::load_portrait_art(*session_.assets, item.room.leader);
        if (!art) {
            return {.error = art.error()};
        }
        return {.screen = std::make_unique<ui::PortraitBoxScreen>(std::move(*art), title_of(item), in_codes(item.lines),
                                                                  hooks(index), place_)};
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
        const auto asks = std::ranges::find_if(items, [](const StoryItem& i) { return i.ask != nullptr; });
        if (asks != items.end()) {
            return asks->ask->choose(asks->ask->by_itself);
        }
        return then ? then() : ui::Transition::stay();
    }
    if (!art) {
        OPENMOO2_LOG_WARN("app", "campaign: the boxes of a story are plain ones: {}", art.error());
    }
    OPENMOO2_LOG_DEBUG("app", "campaign: {} things are told", items.size());
    return std::make_shared<Story>(session, std::move(items), std::move(then), place,
                                   art ? std::move(*art) : ui::plain_notice_box_art(), std::move(*fonts))
        ->at(0);
}

}  // namespace openmoo2::app
