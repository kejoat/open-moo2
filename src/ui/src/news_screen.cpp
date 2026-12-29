// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/news_screen.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/render/paragraph.hpp"
#include "openmoo2/ui/pointer.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kArchive = "EVENTS.LBX";
constexpr std::size_t kEntryPalette = 0, kEntryStudio = 1, kEntryPictures = 2;
constexpr render::Point kMonitor{320, 14};

constexpr std::size_t kFirstStoryColour = 184;  // from here on a story's picture may bring its own colours
constexpr std::size_t kFont = 4;
constexpr unsigned kOutline = 4;  // all eight directions, black
constexpr std::array<std::uint8_t, formats::kFontColourSlots> kColours{0xF8, 0xFE, 0xFD, 0xFB, 0xFC, 0xFD, 0xFE, 0xFF};
constexpr std::int32_t kTextCentre = 331, kTextWidth = 550, kTextMiddle = 445;
// The ranking of kind 31: three names a line, the first at this column (pixel-equal to a capture, #1232).
constexpr std::size_t kRankingColumns = 3;
constexpr std::int32_t kRankingGap = 4;
constexpr std::int32_t kRankingLeft = 175;

// The text's top row: centred on a fixed row; two and three rows count a little less, longer texts more. The original's
// height is one less than rows x line pitch (verified with texts of one to four rows).
[[nodiscard]] std::int32_t text_top(std::int32_t height) noexcept {
    height -= 1;
    if (height > 60) {
        height += 14;
    } else if (height > 18) {
        height -= 4;
    }
    return kTextMiddle - height / 2;
}

}  // namespace

// See the header.
std::string with_ranking(std::string_view headline, std::span<const std::string> names) {
    std::string text{headline};
    for (std::size_t i = 0; i < names.size(); ++i) {
        text += std::format("{}\t{}. {}", i % kRankingColumns == 0 ? "\n" : "", i + 1, names[i]);
    }
    return text;
}

RankedText ranked_text(std::string_view text) {
    RankedText out;
    std::size_t at = text.find("\n\t");
    out.headline = std::string{text.substr(0, at)};
    while (at != std::string_view::npos) {
        const std::size_t end = text.find("\n\t", at + 1);
        std::string_view line = text.substr(at + 2, end == std::string_view::npos ? end : end - at - 2);
        std::vector<std::string>& row = out.rows.emplace_back();
        for (std::size_t tab = line.find('\t'); tab != std::string_view::npos; tab = line.find('\t')) {
            row.emplace_back(line.substr(0, tab));
            line.remove_prefix(tab + 1);
        }
        row.emplace_back(line);
        at = end;
    }
    return out;
}

std::string ranking_cell(const render::FontSet& fonts, const render::TextStyle& style, std::string cell) {
    const auto too_wide = [&](std::string_view shown) {
        return render::text_width(fonts, style, shown) > kRankingStep - kRankingGap;
    };
    if (!too_wide(cell)) {
        return cell;
    }
    while (!cell.empty() && too_wide(cell + ".")) {
        cell.pop_back();
    }
    return cell + ".";
}

void draw_ranking(render::Framebuffer8& pixels, const render::FontSet& fonts, const render::TextStyle& style,
                  render::Point at, std::int32_t pitch, const RankedText& text, bool cut) {
    for (const std::vector<std::string>& row : text.rows) {
        std::int32_t x = at.x;
        for (const std::string& cell : row) {
            render::draw_text(pixels, fonts, style, {x, at.y}, cut ? ranking_cell(fonts, style, cell) : cell, nullptr);
            x += kRankingStep;
        }
        at.y += pitch;
    }
}

// Studio, the stories' pictures and the font.
Expected<std::shared_ptr<const NewsArt>, std::string> load_news_art(Assets& assets, std::vector<NewsStory> stories) {
    auto art = std::make_shared<NewsArt>();
    const auto fail = [](const std::string& what) { return Unexpected<std::string>{"news: " + what}; };
    auto palette = assets.picture(kArchive, kEntryPalette);
    auto studio = assets.picture(kArchive, kEntryStudio);
    if (!palette || !studio) {
        return fail(!palette ? palette.error() : studio.error());
    }
    art->palette = (*palette)->palette;
    art->pointer_images = pointer_of_picture(assets, kArchive, kEntryPalette);
    for (std::size_t f = 0; f < (*studio)->frame_count; ++f) {
        auto frame = assets.sprite(kArchive, kEntryStudio, f);
        if (!frame) {
            return fail(frame.error());
        }
        art->frames.push_back(*frame);
    }
    art->loop = (*studio)->loop_frame;
    for (const NewsStory& story : stories) {
        const std::size_t entry = kEntryPictures + static_cast<std::size_t>(story.kind);
        auto head = assets.picture(kArchive, entry);
        auto picture = assets.sprite(kArchive, entry);
        if (!head || !picture) {
            return fail(!head ? head.error() : picture.error());
        }
        art->picture_palettes.push_back((*head)->palette);
        art->pictures.push_back(*picture);
    }
    auto fonts = assets.fonts();
    if (!fonts) {
        return fail(fonts.error());
    }
    art->fonts = *fonts;
    art->stories = std::move(stories);
    return std::shared_ptr<const NewsArt>{std::move(art)};
}

namespace {

// The text of a page, laid out: a story's intro, or the story.
struct PageText {
    RankedText text{};
    render::ParagraphLayout layout{};
    render::TextStyle style{};
    std::int32_t top = 0;
    std::int32_t right = 0;  // the last column its letters and their outline reach
};

[[nodiscard]] PageText page_text(const NewsArt& art, std::size_t page) {
    render::ParagraphStyle style;
    style.font = kFont;
    style.colours.fill(kColours);
    style.outline_style = 0;
    PageText out;
    const NewsStory& story = art.stories[page / 2];
    out.text = ranked_text(page % 2 == 1 ? story.text : story.intro);
    out.layout = render::layout_paragraph(*art.fonts, style, out.text.headline, kTextWidth);
    out.style.font = kFont;
    out.style.colours = kColours;
    out.style.outline_style = kOutline;
    out.style.outline_colour = 0;
    out.top = text_top(out.layout.pitch * static_cast<std::int32_t>(out.layout.lines.size() + out.text.rows.size()));
    for (const render::ParagraphLine& line : out.layout.lines) {
        for (const render::ParagraphRun& run : line.runs) {
            const std::int32_t w = render::text_width(*art.fonts, out.style, run.text);
            out.right = std::max(out.right, kTextCentre - w / 2 + w);
        }
    }
    for (const std::vector<std::string>& row : out.text.rows) {
        for (std::size_t i = 0; i < row.size(); ++i) {
            out.right = std::max(out.right, kRankingLeft + kRankingStep * static_cast<std::int32_t>(i) +
                                                render::text_width(*art.fonts, out.style, row[i]));
        }
    }
    return out;
}

// The headline of a page, line by line; the row below it is given back.
std::int32_t draw_headline(Surface& surface, const NewsArt& art, const PageText& page, const render::ClipRect* clip) {
    std::int32_t y = page.top;
    for (const render::ParagraphLine& line : page.layout.lines) {
        for (const render::ParagraphRun& run : line.runs) {
            render::draw_text(surface.pixels(), *art.fonts, page.style,
                              {kTextCentre - render::text_width(*art.fonts, page.style, run.text) / 2, y}, run.text,
                              clip);
        }
        y += page.layout.pitch;
    }
    return y;
}

}  // namespace

// See the header.
void draw_news_rest(Surface& surface, const NewsArt& art, std::size_t pages) {
    if (!art.fonts || art.stories.empty()) {
        return;
    }
    const PageText first = page_text(art, 0);
    const std::int32_t row = first.top - 1;
    std::int32_t from = 0;  // the first column that no later page has drawn over
    for (std::size_t page = 1; page < std::min(pages, 2 * art.stories.size()); ++page) {
        if (const PageText later = page_text(art, page); later.top <= row) {
            from = std::max(from, later.right + 1);
        }
    }
    const render::ClipRect clip{from, row, surface.width() - 1, row};
    if (from < surface.width()) {
        (void)draw_headline(surface, art, first, &clip);
    }
}

// One page: a story's intro, or its picture and text.
void draw_news_page(Surface& surface, const NewsArt& art, std::size_t page, bool cut_names, bool whole_outline) {
    const std::size_t n = page / 2;
    if (n >= art.stories.size()) {
        return;
    }
    const bool story = page % 2 == 1;
    if (story && n < art.pictures.size() && art.pictures[n]) {
        if (n < art.picture_palettes.size() && art.picture_palettes[n]) {
            surface.apply(*art.picture_palettes[n]);
        }
        surface.draw(*art.pictures[n], kMonitor);
    }
    if (!art.fonts) {
        return;
    }
    const PageText text = page_text(art, page);
    // The original draws nothing above the text's own first row after the first page.
    const render::ClipRect below{0, text.top, surface.width() - 1, surface.height() - 1};
    const std::int32_t y = draw_headline(surface, art, text, whole_outline || page == 0 ? nullptr : &below);
    draw_ranking(surface.pixels(), *art.fonts, text.style, {kRankingLeft, y}, text.layout.pitch, text.text, cut_names);
}

// The news broadcast, one intro and one text page per story.
NewsScreen::NewsScreen(std::shared_ptr<const NewsArt> art, bool animated) : art_(std::move(art)), animated_(animated) {
    draw_frame();
    OPENMOO2_LOG_DEBUG("ui", "news: opened with {} stories", art_ ? art_->stories.size() : 0);
}

// Draws the studio's current frame.
void NewsScreen::draw_frame() {
    if (art_ && state_.frame < art_->frames.size() && art_->frames[state_.frame]) {
        render::draw_sprite(picture_, *art_->frames[state_.frame], {0, 0}, nullptr);
    }
}

// The next page; after the last one the screen fades out.
Transition NewsScreen::next_page() {
    if (!art_ || state_.page + 1 >= 2 * art_->stories.size()) {
        OPENMOO2_LOG_DEBUG("ui", "news: closed");
        return Transition::pop().fading(true, true);
    }
    ++state_.page;
    state_.bare = true;
    OPENMOO2_LOG_DEBUG("ui", "news: page {}", state_.page);
    return Transition::stay();
}

// A key or click turns the page; the original's way of clicking needs the button held until it is seen.
Transition NewsScreen::handle(const InputEvent& event) {
    const bool left = event.button == MouseButton::left;
    if (event.type == InputEvent::Type::mouse_down && left && original_clicks_) {
        press_ = Press::down;
        return Transition::stay();
    }
    if (event.type == InputEvent::Type::mouse_up && left && original_clicks_) {
        const bool counts = press_ == Press::seen;
        if (press_ == Press::down) {
            OPENMOO2_LOG_DEBUG("ui", "news: click too short, not seen");
        }
        press_ = Press::none;
        return counts ? next_page() : Transition::stay();
    }
    if (event.type == InputEvent::Type::key_down && original_clicks_ && event.key != Key::enter) {
        return Transition::stay();  // the original's pages have no key; only Enter stands for a click
    }
    if (event.type == InputEvent::Type::key_down || (event.type == InputEvent::Type::mouse_down && left)) {
        return next_page();
    }
    return Transition::stay();
}

// Animates the studio and shows the page text after the first frame.
Transition NewsScreen::tick() {
    // One picture per two ticks of the original's 18.2 Hz clock (the screen clock runs at 60 Hz).
    constexpr std::int32_t kClockPerScreenTick = 18207;
    constexpr std::int32_t kClockPerFrame = 2 * 60000;
    clock_ += kClockPerScreenTick;
    if (clock_ >= kClockPerFrame) {
        clock_ -= kClockPerFrame;
        if (press_ == Press::down) {  // the original looks at the mouse once per picture
            press_ = Press::seen;
        }
        state_.bare = false;
        if (animated_ && art_ && !art_->frames.empty()) {
            ++state_.frame;
            if (state_.frame >= art_->frames.size()) {
                state_.frame = round_start(art_->loop, art_->frames.size());
            }
            if (state_.frame == 0 && art_->frames.size() > 1) {
                state_.frame = 1;  // the first picture is shown only once
            }
            draw_frame();
        }
    }
    return Transition::stay();
}

// The studio at rest is its first picture; whatever moves in it covers what lies behind.
static ScenePainting news_painting(const NewsArt& art) {
    ScenePainting out =
        painting_of(art.palette, art.frames, 0, art.frames.size(), round_start(art.loop, art.frames.size()));
    out.holes = hole_colours(out.colours, kFirstStoryColour);
    return out;
}

// The studio in a picture of the player's own.
TrueScene NewsScreen::true_scene(const SceneFrame& frame) {
    return art_ && own_.fit(frame, [this] { return news_painting(*art_); }) ? own_.paint(picture_) : TrueScene{};
}

void NewsScreen::draw(Surface& surface) {
    surface.clear_clip();
    if (own_.shown()) {
        surface.fill(own_.hole());
    } else {
        surface.pixels() = picture_;
    }
    if (!art_) {
        return;
    }
    surface.set_pointer_images(art_->pointer_images);
    if (art_->palette) {
        surface.apply(*art_->palette);
    }
    if (original_clicks_ && state_.page > 0) {
        draw_news_rest(surface, *art_, state_.page + (state_.bare ? 0 : 1));
    }
    if (!state_.bare) {
        draw_news_page(surface, *art_, state_.page, !original_clicks_, !original_clicks_);
    }
}

}  // namespace openmoo2::ui
