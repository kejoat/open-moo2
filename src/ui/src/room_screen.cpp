// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/room_screen.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/render/paragraph.hpp"
#include "openmoo2/ui/colour_finder.hpp"
#include "openmoo2/ui/council_screen.hpp"
#include "openmoo2/ui/news_screen.hpp"
#include "openmoo2/ui/picture_remap.hpp"

namespace openmoo2::ui {
namespace {

using Ramp = std::array<std::uint8_t, formats::kFontColourSlots>;

constexpr int kRaces = 13;  // the archives have pictures of the races 0 to 12
constexpr std::size_t kFont = 4;
constexpr unsigned kOutline = 4;  // all eight directions, black

// Where the words of a room stand: as those of the real screens (audience_screen, news_screen, invader_room_screen,
// council_screen), so a campaign's line looks like one of the game.
struct WordsAt {
    std::int32_t centre = 330, width = 550;
    std::int32_t last_top = 455;  // of the last row
    std::int32_t middle = 0;      // > 0: the rows stand around this one instead
};
constexpr WordsAt words_at(RoomPlace place) noexcept {
    switch (place) {
        case RoomPlace::audience:
            return {.centre = 316, .width = 470, .middle = 440};
        case RoomPlace::news:
            return {.centre = 331, .middle = 445};
        case RoomPlace::invaders:
        case RoomPlace::council:
            break;
    }
    return {};
}

// The colours of the letters; those of the council are looked for in its palette, as its screen does.
Ramp ramp_of(RoomPlace place, const Surface& surface) {
    Ramp out{};
    switch (place) {
        case RoomPlace::audience:
            out.fill(0xFD);
            out[0] = 0xF8;
            break;
        case RoomPlace::news:
            out = {0xF8, 0xFE, 0xFD, 0xFB, 0xFC, 0xFD, 0xFE, 0xFF};
            break;
        case RoomPlace::invaders:
            out = {0xFA, 0xFE, 0xFF, 0xFB, 0xFC, 0xFD, 0xFE, 0xFF};
            break;
        case RoomPlace::council: {
            const ColourFinder finder(surface.palette());
            out.fill(finder.closest({59, 40, 3}));
            out[0] = finder.closest({17, 11, 1});
            out[2] = finder.closest({63, 44, 2});
            break;
        }
    }
    return out;
}

// The rows a text takes in a width, without empty ones; a line `---` is kept as it is.
constexpr std::string_view kNewPage = "---";
std::vector<std::string> rows_of(const render::FontSet& fonts, std::size_t font, std::string_view text,
                                 std::int32_t width) {
    render::ParagraphStyle style;
    style.font = font;
    style.outline_style = 0;
    std::vector<std::string> out;
    for (std::size_t at = 0; at <= text.size();) {
        const std::size_t end = std::min(text.find('\n', at), text.size());
        const std::string_view written = text.substr(at, end - at);
        at = end + 1;
        if (written == kNewPage) {
            out.emplace_back(kNewPage);
            continue;
        }
        for (const render::ParagraphLine& line : render::layout_paragraph(fonts, style, written, width).lines) {
            std::string row;
            for (const render::ParagraphRun& run : line.runs) {
                row += run.text;
            }
            if (!row.empty()) {
                out.push_back(std::move(row));
            }
        }
    }
    return out;
}

// What is said, in pages of `most` rows; the name of who speaks stands on each and is one row. A line without words
// has one page, and there is always one.
std::vector<SpokenPage> pages_of(const render::FontSet& fonts, std::size_t font, const std::vector<SpokenLine>& lines,
                                 std::int32_t width, std::size_t most) {
    std::vector<SpokenPage> out;
    for (const SpokenLine& line : lines) {
        SpokenPage page;
        std::string said = line.text;
        if (!line.who.empty()) {
            if (const std::vector<std::string> name = rows_of(fonts, font, line.who + ":", width); name.size() == 1) {
                page.who = name.front();
            } else {  // too wide for a row of its own: it stands before the words, once
                said = line.who + ": " + line.text;
            }
        }
        const std::size_t room = std::max<std::size_t>(most, 2) - (page.who.empty() ? std::size_t{0} : std::size_t{1});
        const std::size_t before = out.size();
        const auto turn = [&] {
            if (!page.lines.empty()) {
                out.push_back(page);
                page.lines.clear();
            }
        };
        for (std::string& row : rows_of(fonts, font, said, width)) {
            if (row == kNewPage) {
                turn();
                continue;
            }
            if (page.lines.size() == room) {
                turn();
            }
            page.lines.push_back(std::move(row));
        }
        turn();
        if (out.size() == before) {
            out.push_back(page);
        }
    }
    if (out.empty()) {
        out.emplace_back();
    }
    return out;
}

// All frames of a picture.
Expected<std::vector<std::shared_ptr<const render::Sprite>>, std::string> frames_of(Assets& assets,
                                                                                    std::string_view archive,
                                                                                    std::size_t entry) {
    std::vector<std::shared_ptr<const render::Sprite>> out;
    const auto picture = assets.picture(archive, entry);
    if (!picture) {
        return Unexpected<std::string>{picture.error()};
    }
    for (std::size_t f = 0; f < (*picture)->frame_count; ++f) {
        auto frame = assets.sprite(archive, entry, f);
        if (!frame) {
            return Unexpected<std::string>{frame.error()};
        }
        out.push_back(std::move(*frame));
    }
    if (out.empty()) {
        return Unexpected<std::string>{std::format("{} entry {} has no picture", archive, entry)};
    }
    return out;
}

// One step of an animation per two ticks of the original's 18.2 Hz clock (the screen clock runs at 60 Hz).
bool step_due(std::int32_t& clock) noexcept {
    constexpr std::int32_t kClockPerScreenTick = 18207, kClockPerFrame = 2 * 60000;
    clock += kClockPerScreenTick;
    if (clock < kClockPerFrame) {
        return false;
    }
    clock -= kClockPerFrame;
    return true;
}

// What an input means to somebody who listens.
enum class Heard : std::uint8_t { nothing, next, leave };
Heard heard(const InputEvent& event) noexcept {
    if (event.type == InputEvent::Type::key_down) {
        return event.key == Key::escape ? Heard::leave : Heard::next;
    }
    return event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left ? Heard::next
                                                                                           : Heard::nothing;
}

// The words over the room; `larger`: at double size, at the lower edge.
void draw_words(Surface& surface, const RoomArt& art, const SpokenPage& page, bool larger) {
    const render::FontFace& face = art.fonts->faces[kFont];
    const std::int32_t pitch = face.height + face.vspace;
    std::vector<std::string_view> rows;
    if (!page.who.empty()) {
        rows.emplace_back(page.who);
    }
    rows.insert(rows.end(), page.lines.begin(), page.lines.end());
    if (rows.empty()) {
        return;
    }
    render::TextStyle style;
    style.font = kFont;
    style.colours = ramp_of(art.place, surface);
    style.outline_style = kOutline;
    style.outline_colour = 0;
    const auto print = [&](render::Framebuffer8& to, std::int32_t centre, std::int32_t top) {
        for (const std::string_view row : rows) {
            render::draw_text(to, *art.fonts, style, {centre - render::text_width(*art.fonts, style, row) / 2, top},
                              row, nullptr);
            top += pitch;
        }
    };
    const WordsAt at = words_at(art.place);
    const std::int32_t height = pitch * static_cast<std::int32_t>(rows.size());
    if (!larger) {
        print(surface.pixels(), at.centre, at.middle > 0 ? at.middle - height / 2 : at.last_top + pitch - height);
        return;
    }
    // Drawn small on a sheet of a colour that no letter has, then each pixel four times.
    std::uint8_t blank = 1;
    while (std::ranges::find(style.colours, blank) != style.colours.end()) {
        ++blank;
    }
    constexpr std::int32_t kFactor = 2, kRim = 2, kLowest = kScreenSize.h - 2;
    render::Framebuffer8 sheet({kScreenSize.w / kFactor, height + 2 * kRim}, blank);
    print(sheet, sheet.width() / 2, kRim);
    const std::int32_t top = kLowest - kFactor * sheet.height();
    for (std::int32_t y = 0; y < kFactor * sheet.height(); ++y) {
        for (std::int32_t x = 0; x < kScreenSize.w; ++x) {
            if (const std::uint8_t colour = sheet.at({x / kFactor, y / kFactor}); colour != blank) {
                surface.pixels().put({x, top + y}, colour);
            }
        }
    }
}

}  // namespace

namespace {
constexpr std::int32_t kLargerWidth = kScreenSize.w / 2 - 20;  // of a row in letters of double size
// The words beside a portrait.
constexpr std::int32_t kWordsWidth = 252;
}  // namespace

bool speaker_fits(const render::FontSet& fonts, bool portrait, std::string_view who) {
    return rows_of(fonts, portrait ? kNoticeFont : kFont, std::string{who} + ":", portrait ? kWordsWidth : kLargerWidth)
               .size() <= 1;
}

std::vector<SpokenPage> spoken_pages(const render::FontSet& fonts, RoomPlace place,
                                     const std::vector<SpokenLine>& lines, bool larger) {
    return pages_of(fonts, kFont, lines, larger ? kLargerWidth : words_at(place).width, kRoomLines);
}

Transition TalkHooks::over(bool left) const {
    const auto& go = left && leave ? leave : then;
    return go ? in_my_place(go()) : Transition::pop();
}

// ---- the rooms ----

Expected<std::shared_ptr<const RoomArt>, std::string> load_room_art(Assets& assets, RoomPlace place, int race) {
    struct Source {
        std::string_view archive;
        std::size_t palette, room;
    };
    // The audience has a room for each race: its small picture carries the colours (docs/re/diplomacy-audience.md).
    constexpr std::size_t kFirstRoom = 13;
    const auto of_race = static_cast<std::size_t>(std::clamp(race, 0, kRaces - 1));
    const Source from = place == RoomPlace::audience   ? Source{"DIPLOMAT.LBX", of_race, kFirstRoom + 2 * of_race}
                        : place == RoomPlace::news     ? Source{"EVENTS.LBX", 0, 1}
                        : place == RoomPlace::invaders ? Source{"ANTAROOM.LBX", 0, 1}
                                                       : Source{"COUNCIL.LBX", kCouncilPalette, kCouncilChamber};
    auto art = std::make_shared<RoomArt>();
    art->place = place;
    art->race = race;
    const auto palette = assets.picture(from.archive, from.palette);
    const auto room = assets.picture(from.archive, from.room);
    if (!palette || !room) {
        return Unexpected<std::string>{!palette ? palette.error() : room.error()};
    }
    art->palette = (*palette)->palette;
    auto frames = frames_of(assets, from.archive, from.room);
    if (!frames) {
        return Unexpected<std::string>{frames.error()};
    }
    art->frames = std::move(*frames);
    art->loop = (*room)->loop_frame;
    if (place == RoomPlace::audience) {
        // The speaker comes when the room is there; his first picture is the only whole one, so it is not shown again.
        auto speaker = frames_of(assets, from.archive, from.room + 1);
        if (!speaker) {
            return Unexpected<std::string>{speaker.error()};
        }
        art->loop = art->frames.size() + 1;
        art->frames.insert(art->frames.end(), speaker->begin(), speaker->end());
    } else if (place == RoomPlace::council && race >= 0) {
        auto figure = frames_of(assets, from.archive, kCouncilFigure + of_race);
        if (!figure) {
            return Unexpected<std::string>{figure.error()};
        }
        art->figure = std::move(*figure);
    }
    auto fonts = assets.fonts();
    if (!fonts) {
        return Unexpected<std::string>{fonts.error()};
    }
    art->fonts = std::move(*fonts);
    return std::shared_ptr<const RoomArt>{std::move(art)};
}

namespace {
// The picture fades when a talk leaves its room, as between the screens of the game, and not while it goes on there.
Transition out_of_room(Transition next) {
    const auto* room = dynamic_cast<const RoomScreen*>(next.next.get());
    const bool fades = room == nullptr || !room->there_already();
    return std::move(next).fading(fades, fades);
}
}  // namespace

RoomScreen::RoomScreen(std::shared_ptr<const RoomArt> art, const std::vector<SpokenLine>& lines, TalkHooks hooks,
                       bool animated, bool larger, bool there)
    : art_(std::move(art)),
      hooks_(std::move(hooks)),
      animated_(animated),
      larger_(larger),
      there_(there),
      only_asks_(lines.empty()) {
    pages_ = spoken_pages(*art_->fonts, art_->place, lines, larger_);
    draw_frame();
    // Without animations somebody is there all the same: the entrance is over at once. So it is when he was there
    // before.
    const bool enters = art_->place == RoomPlace::audience || art_->place == RoomPlace::invaders;
    while ((!animated_ || there_) && enters && frame_ < art_->loop && frame_ + 1 < art_->frames.size()) {
        next_frame();
    }
    OPENMOO2_LOG_DEBUG("ui", "{}: opened with {} pages, race {}", name(), pages_.size(), art_->race);
}

// Each room has a name of its own, for its music and the log.
std::string_view RoomScreen::name() const noexcept {
    static constexpr std::array<std::string_view, 4> kNames{"room-audience", "room-news", "room-invaders",
                                                            "room-council"};
    return kNames[static_cast<std::size_t>(art_->place) % kNames.size()];
}

int RoomScreen::music_theme() const noexcept {
    return art_->place == RoomPlace::audience && art_->race >= 0 && art_->race < kRaces ? art_->race + 1 : 0;
}

// Draws the present picture of the room into the screen's own.
void RoomScreen::draw_frame() {
    const auto put = [this](const std::vector<std::shared_ptr<const render::Sprite>>& from, std::size_t at) {
        if (at < from.size() && from[at]) {
            render::draw_sprite(picture_, *from[at], {0, 0}, nullptr);
        }
    };
    if (art_->place == RoomPlace::council) {
        picture_.fill(0);
        put(art_->frames, 0);
        if (frame_ > 0) {
            put(art_->frames, frame_);
        }
        put(art_->figure, figure_);
        return;
    }
    put(art_->frames, frame_);
}

// On to the next picture of the animation.
void RoomScreen::next_frame() {
    const std::size_t count = art_->frames.size();
    ++frame_;
    if (frame_ >= count) {
        frame_ = round_start(art_->loop, count);
        // The first picture of the hall and of the studio is the whole one, for the beginning.
        const bool once = art_->place == RoomPlace::council || art_->place == RoomPlace::news;
        frame_ = once && frame_ == 0 && count > 1 ? 1 : frame_;
    }
    figure_ = art_->figure.empty() ? 0 : (figure_ + 1) % art_->figure.size();
    draw_frame();
}

Transition RoomScreen::tick() {
    rest_ = std::max(rest_ - 1, 0);
    if (*go_on_) {  // the question over the room is answered or left
        const std::function<Transition()> go = std::exchange(*go_on_, {});
        return out_of_room(in_my_place(go()));
    }
    if (animated_ && step_due(clock_)) {
        next_frame();
    }
    return only_asks_ && !asking_ && hooks_.ask ? open_question() : Transition::stay();
}

// The box with the question; the room stays below it. The words under it go: the box says them.
Transition RoomScreen::open_question() {
    asking_ = true;
    auto box = hooks_.ask([go = std::weak_ptr{go_on_}](std::function<Transition()> next) {
        if (const auto room = go.lock()) {
            *room = std::move(next);
        }
    });
    return box ? Transition::push(std::move(box)) : out_of_room(hooks_.over(false));
}

// Goes on to the next page, to the question, or out of the room.
Transition RoomScreen::handle(const InputEvent& event) {
    const Heard what = heard(event);
    if (what == Heard::nothing || asking_ || (rest_ > 0 && event.type == InputEvent::Type::mouse_down)) {
        return Transition::stay();
    }
    if (what == Heard::next && page_ + 1 < pages_.size()) {
        ++page_;
        rest_ = kMarkRestTicks;
        return Transition::stay();
    }
    OPENMOO2_LOG_DEBUG("ui", "{}: {} at page {} of {}", name(), what == Heard::leave ? "left" : "heard", page_ + 1,
                       pages_.size());
    return hooks_.ask ? open_question() : out_of_room(hooks_.over(what == Heard::leave));
}

void RoomScreen::draw(Surface& surface) {
    surface.clear_clip();
    surface.pixels() = picture_;
    if (art_->palette) {
        surface.apply(*art_->palette);
    }
    if (!asking_) {
        draw_words(surface, *art_, pages_[page_], larger_);
    }
}

// ---- a leader ----

namespace {

constexpr std::string_view kOfficers = "OFFICER.LBX";
constexpr std::size_t kFirstPortrait = 21;                         // + the leader's record
constexpr render::Point kPortraitAt{20, 44}, kWordsFrom{106, 42};  // from the corner of the box
constexpr std::size_t kBoxLines = 18;

}  // namespace

Expected<std::shared_ptr<const PortraitArt>, std::string> load_portrait_art(Assets& assets, int leader) {
    auto art = std::make_shared<PortraitArt>();
    auto box = load_notice_box_art(assets);
    auto fonts = assets.fonts();
    auto portrait = assets.sprite(kOfficers, kFirstPortrait + static_cast<std::size_t>(std::max(leader, 0)));
    auto palette = assets.font_palette(0);  // of the screens on which the game shows it
    if (!box || !fonts || !portrait || !palette) {
        return Unexpected<std::string>{!box        ? box.error()
                                       : !fonts    ? fonts.error()
                                       : !portrait ? portrait.error()
                                                   : palette.error()};
    }
    art->box = std::move(*box);
    art->fonts = std::move(*fonts);
    art->portrait = std::move(*portrait);
    art->palette =
        formats::PalettePart{.start = 0, .colours = {(*palette)->colours.begin(), (*palette)->colours.end()}};
    return std::shared_ptr<const PortraitArt>{std::move(art)};
}

PortraitBoxScreen::PortraitBoxScreen(std::shared_ptr<const PortraitArt> art, std::string title,
                                     const std::vector<SpokenLine>& lines, TalkHooks hooks, BoxPlace place)
    : art_(std::move(art)), title_(std::move(title)), hooks_(std::move(hooks)), place_(place) {
    pages_ = pages_of(*art_->fonts, kNoticeFont, lines, kWordsWidth, kBoxLines);
}

Transition PortraitBoxScreen::tick() {
    rest_ = std::max(rest_ - 1, 0);
    return Transition::stay();
}

Transition PortraitBoxScreen::handle(const InputEvent& event) {
    const Heard what = heard(event);
    if (what == Heard::nothing || (rest_ > 0 && event.type == InputEvent::Type::mouse_down)) {
        return Transition::stay();
    }
    if (what == Heard::next && page_ + 1 < pages_.size()) {
        ++page_;
        rest_ = kMarkRestTicks;
        return Transition::stay();
    }
    OPENMOO2_LOG_DEBUG("ui", "portrait box: {} at page {} of {}", what == Heard::leave ? "left" : "heard", page_ + 1,
                       pages_.size());
    return hooks_.over(what == Heard::leave);
}

void PortraitBoxScreen::draw(Surface& surface) {
    const render::FontFace& face = art_->fonts->faces[kNoticeFont];
    const std::int32_t pitch = face.height + face.vspace;
    // High enough for the portrait and for the longest page: the box stays where it is.
    std::size_t most = 1;
    for (const SpokenPage& page : pages_) {
        most = std::max(most, page.lines.size() + (page.who.empty() ? std::size_t{0} : std::size_t{1}));
    }
    const std::int32_t least = art_->portrait ? art_->portrait->size.h + kPortraitAt.y - kWordsFrom.y : 0;
    const NoticeLayout box = titled_box_layout(std::max(static_cast<std::int32_t>(most) * pitch - 1, least), place_);
    draw_notice_frame_at(surface, *art_->box, box);
    render::TextStyle style;
    style.font = kNoticeFont;
    style.outline_style = 0;
    style.colours = notice_text_ramp(*art_->box, surface, kNoticeTextBaseMap);
    draw_own_box_title(surface, *art_->fonts, style.colours, box.at, title_);
    if (art_->portrait) {
        const PictureRemap remap = make_picture_remap(art_->palette, surface.palette());
        surface.draw(remapped_sprite(*art_->portrait, remap), {box.at.x + kPortraitAt.x, box.at.y + kPortraitAt.y});
    }
    render::Point at{box.at.x + kWordsFrom.x, box.at.y + kWordsFrom.y};
    const auto print = [&](std::string_view row) {
        render::draw_text(surface.pixels(), *art_->fonts, style, at, row, nullptr);
        at.y += pitch;
    };
    const SpokenPage& page = pages_[page_];
    if (!page.who.empty()) {
        print(page.who);
    }
    for (const std::string& row : page.lines) {
        print(row);
    }
}

}  // namespace openmoo2::ui
