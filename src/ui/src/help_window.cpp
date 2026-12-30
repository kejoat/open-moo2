// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/help_window.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <format>
#include <span>

#include "openmoo2/core/log.hpp"
#include "openmoo2/render/paragraph.hpp"
#include "openmoo2/ui/native_look.hpp"

namespace openmoo2::ui {
namespace {

// A record of the help archive (docs/re/formats/lbx-text.md).
constexpr std::size_t kTableHeader = 4;
constexpr std::size_t kRecordSize = 1403;
constexpr std::size_t kTitleSize = 80;
constexpr std::size_t kArchiveAt = 80;
constexpr std::size_t kArchiveSize = 14;
constexpr std::size_t kPictureAt = 94;
constexpr std::size_t kFrameAt = 96;
constexpr std::size_t kNextAt = 99;
constexpr std::size_t kTextAt = 103;
constexpr char kNoTitle = 0x14;
constexpr std::uint32_t kNextRecord = 0xFFFFFFFF;

// The inside of the box, from its top left corner.
constexpr std::int32_t kTextLeft = 20;
constexpr std::int32_t kTitleTop = 11;
constexpr std::int32_t kFirstText = 42;  // the first text never starts higher
constexpr std::int32_t kTextWidth = 339;
constexpr std::int32_t kPictureRight = 354;
constexpr std::int32_t kPictureGap = 6;
constexpr std::int32_t kAfterTitle = 4;
constexpr std::int32_t kAfterText = 8;
constexpr std::size_t kTitleFont = 4;
constexpr std::size_t kTextFont = 2;
constexpr char kColumnCode = 7;  // followed by X, a number and a full stop: go on in this column

// A text of a record's field: up to the first zero byte.
std::string text_at(std::span<const std::uint8_t> bytes, std::size_t at, std::size_t length) {
    std::string out;
    for (std::size_t k = at; k < bytes.size() && k < at + length && bytes[k] != 0; ++k) {
        out.push_back(static_cast<char>(bytes[k]));
    }
    return out;
}

// The switches (23 to 25) and the two buttons (26, 27) of the new game screen, which its help records show again. Told
// by the picture and not by the record, because the records have other numbers in some copies.
bool is_new_game_button(std::string_view archive, std::size_t entry) {
    return archive == "NEWGAME.LBX" && entry >= 23 && entry <= 27;
}

// The box of the picture's pixels that are not clear.
render::Rect shown_part(const render::Sprite& sprite) {
    const PixelImage image = to_pixels(sprite);
    std::int32_t x1 = image.size.w;
    std::int32_t y1 = image.size.h;
    std::int32_t x2 = -1;
    std::int32_t y2 = -1;
    for (std::int32_t y = 0; y < image.size.h; ++y) {
        for (std::int32_t x = 0; x < image.size.w; ++x) {
            if (image.at(x, y) != PixelImage::kClear) {
                x1 = std::min(x1, x);
                y1 = std::min(y1, y);
                x2 = std::max(x2, x);
                y2 = std::max(y2, y);
            }
        }
    }
    return x2 < 0 ? render::Rect{} : render::Rect{x1, y1, x2 - x1 + 1, y2 - y1 + 1};
}

// The record's picture, if it names one; missing = a WARN and no picture.
void load_picture(Assets& assets, std::span<const std::uint8_t> record, HelpPage& page) {
    std::string archive = text_at(record, kArchiveAt, kArchiveSize);
    if (archive.empty()) {
        return;
    }
    std::ranges::transform(archive, archive.begin(),
                           [](char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c; });
    if (archive.find('.') == std::string::npos) {
        archive += ".LBX";
    }
    const std::size_t entry = record[kPictureAt] | (std::size_t{record[kPictureAt + 1]} << 8U);
    if (auto sprite = assets.sprite(archive, entry, record[kFrameAt])) {
        page.picture = *sprite;
        page.shown = shown_part(**sprite);
        page.new_game_button = is_new_game_button(archive, entry);
    } else {
        OPENMOO2_LOG_WARN("ui", "help box without its picture: {}", sprite.error());
    }
}

// One cell of a table text and where it stands.
struct Words {
    render::Point at{};  // from the first row of the text
    std::string text{};
};

// A line of a table text that uses no column, wrapped to the width of the box (Remake only, #312).
struct WrappedLine {
    std::int32_t y = 0;  // from the first row of the text
    render::ParagraphLayout layout{};
};

// The words of a table, a text with column codes: it is printed line by line and never wrapped, as in the original.
// With `wrap_plain` a line without any column code is laid out as a paragraph of the box's width instead; the lines
// that use a column stay as they are.
std::vector<Words> table_words(std::string_view text, const render::FontSet& fonts, const render::ParagraphStyle& style,
                               bool wrap_plain, std::int32_t& height, std::vector<WrappedLine>& wrapped) {
    const render::FontFace& face = fonts.faces[style.font];
    const std::int32_t pitch = face.height + face.vspace;
    std::vector<Words> out;
    for (height = 0; !text.empty(); height += pitch) {
        const std::size_t end = std::min(text.find('\n'), text.size());
        std::string_view line = text.substr(0, end);
        text.remove_prefix(std::min(end + 1, text.size()));
        if (wrap_plain && !line.empty() && line.find(kColumnCode) == std::string_view::npos) {
            WrappedLine w{.y = height, .layout = layout_paragraph(fonts, style, line, kTextWidth)};
            const auto rows = static_cast<std::int32_t>(w.layout.lines.size());
            height += std::max(rows - 1, 0) * pitch;
            wrapped.push_back(std::move(w));
            continue;
        }
        std::int32_t x = 0;
        while (!line.empty()) {
            if (line.front() == kColumnCode) {
                line.remove_prefix(std::min<std::size_t>(2, line.size()));
                const auto number = std::from_chars(line.data(), line.data() + line.size(), x);
                line.remove_prefix(static_cast<std::size_t>(number.ptr - line.data()));
                if (line.starts_with('.')) {
                    line.remove_prefix(1);
                }
                continue;
            }
            const std::string_view words = line.substr(0, std::min(line.find(kColumnCode), line.size()));
            out.push_back({{x, height}, std::string{words}});
            line.remove_prefix(words.size());
        }
    }
    return out;
}

// Where the parts of one page stand, and the whole box.
struct PagePlace {
    std::int32_t title_y = 0;
    std::int32_t text_y = 0;
    render::ParagraphLayout title{};
    render::ParagraphLayout text{};
    std::vector<Words> table{};          // instead of `text`
    std::vector<WrappedLine> wrapped{};  // lines of the table text that use no column, wrapped (Remake)
};

// The height of a paragraph: every line with its feed, without the spacing's last row.
// The last line counts with one row of its spacing.
std::int32_t height_of(const render::FontSet& fonts, const render::ParagraphLayout& layout) {
    const std::int32_t spacing = fonts.faces[layout.style.font].vspace;
    return static_cast<std::int32_t>(layout.lines.size()) * layout.pitch - spacing + 1;
}

// The rows after a title and after a text, and the font of the texts.
struct Spacing {
    std::int32_t after_title = kAfterTitle;
    std::int32_t after_text = kAfterText;
    std::size_t font = kTextFont;
};

struct BoxLayout {
    std::vector<PagePlace> places{};
    std::int32_t body = 0;
    std::size_t font = kTextFont;
};

// The pages one below the other; the title is as high as its picture, the first text starts at a fixed row.
BoxLayout lay_out(const HelpWindowArt& art, const Spacing& spacing) {
    render::ParagraphStyle title;
    title.font = kTitleFont;
    title.outline_style = 0;
    render::ParagraphStyle text = title;
    text.font = spacing.font;
    BoxLayout out{.font = spacing.font};
    std::int32_t y = kTitleTop;
    for (const HelpPage& page : art.pages) {
        PagePlace place;
        place.title_y = y;
        const std::int32_t width = page.picture ? kTextWidth - (page.shown.w + kPictureGap) : kTextWidth;
        std::int32_t row = page.picture ? page.shown.h : 0;
        if (!page.title.empty()) {
            place.title = layout_paragraph(*art.fonts, title, page.title, width);
            row = std::max(row, height_of(*art.fonts, place.title));
        }
        y += row + spacing.after_title;
        if (out.places.empty()) {
            y = std::max(y, kFirstText);
        }
        place.text_y = y;
        place.text.style = text;
        if (page.text.find(kColumnCode) != std::string::npos) {
            std::int32_t height = 0;
            place.table = table_words(page.text, *art.fonts, text, art.wrap_table_lines, height, place.wrapped);
            y += height + spacing.after_text;
        } else {
            place.text = layout_paragraph(*art.fonts, text, page.text, kTextWidth);
            y += height_of(*art.fonts, place.text) + spacing.after_text;
        }
        out.places.push_back(std::move(place));
    }
    out.body = y - kFirstText;
    return out;
}

// Over the galaxy map the box stands in the middle of the map.
NoticeLayout frame_of(std::int32_t body, HelpLook look) {
    return look == HelpLook::map ? map_box_layout(body) : notice_layout(body);
}

// The pages as this box shows them. In the Remake one that is too high for the screen gets fewer empty rows, first
// after the texts, then after the titles, and at last the smaller font.
BoxLayout lay_out(const HelpWindowArt& art, HelpLook look) {
    constexpr std::int32_t kLeastAfterText = 2, kLeastAfterTitle = 1;
    Spacing spacing;
    BoxLayout out = lay_out(art, spacing);
    const auto cut = [look](std::int32_t body) {
        const std::int32_t top = frame_of(body, look).at.y;
        return top < 0 || top + body + kNoticeExtra > kScreenSize.h;
    };
    while (art.whole_on_screen && cut(out.body)) {
        if (spacing.after_text > kLeastAfterText) {
            --spacing.after_text;
        } else if (spacing.after_title > kLeastAfterTitle) {
            --spacing.after_title;
        } else if (spacing.font > 0) {
            --spacing.font;
        } else {
            break;
        }
        out = lay_out(art, spacing);
    }
    return out;
}

}  // namespace

// See the header.
std::size_t help_record_count(Assets& assets) {
    const auto bytes = assets.help_entry(0);
    return bytes && bytes->size() > kTableHeader ? (bytes->size() - kTableHeader) / kRecordSize : 0;
}

// Follows the record's chain to at most nine pages.
Expected<std::vector<HelpPage>, std::string> load_help_pages(Assets& assets, std::size_t record) {
    const auto bytes = assets.help_entry(0);
    if (!bytes) {
        OPENMOO2_LOG_WARN("ui", "help record {}: {}", record, bytes.error());
        return Unexpected<std::string>{bytes.error()};
    }
    const std::size_t count = help_record_count(assets);
    if (record >= count) {
        OPENMOO2_LOG_WARN("ui", "help record {} of {} does not exist", record, count);
        return Unexpected<std::string>{std::format("help record {} of {} does not exist", record, count)};
    }
    std::vector<HelpPage> pages;
    while (pages.size() < kHelpMaxPages && record < count) {
        const auto raw = bytes->subspan(kTableHeader + record * kRecordSize, kRecordSize);
        HelpPage page;
        page.title = assets.shown_help_title(record, text_at(raw, 0, kTitleSize));
        if (page.title.starts_with(kNoTitle)) {
            page.title.clear();
        }
        auto own = assets.own_help(record);
        page.text = own ? std::move(*own) : assets.shown_help(text_at(raw, kTextAt, kRecordSize - kTextAt));
        load_picture(assets, raw, page);
        pages.push_back(std::move(page));
        std::uint32_t next = 0;
        for (std::size_t k = 4; k-- > 0;) {
            next = (next << 8U) | raw[kNextAt + k];
        }
        if (next == 0) {
            break;
        }
        record = next == kNextRecord ? record + 1 : next;
    }
    OPENMOO2_LOG_TRACE("ui", "help record: {} pages", pages.size());
    return pages;
}

// Loads the pages with the box pictures and fonts.
Expected<std::shared_ptr<const HelpWindowArt>, std::string> load_help_window(Assets& assets, std::size_t record,
                                                                             bool remake, bool drop_new_game_buttons) {
    auto art = std::make_shared<HelpWindowArt>();
    art->wrap_table_lines = remake;
    art->whole_on_screen = remake;
    auto pages = load_help_pages(assets, record);
    auto box = load_notice_box_art(assets);
    auto fonts = assets.fonts();
    for (const std::string& error : {pages ? std::string{} : pages.error(), box ? std::string{} : box.error(),
                                     fonts ? std::string{} : fonts.error()}) {
        if (!error.empty()) {
            return Unexpected<std::string>{error};
        }
    }
    art->pages = std::move(*pages);
    for (HelpPage& page : art->pages) {
        if (drop_new_game_buttons && page.new_game_button) {
            page.picture.reset();
            page.shown = {};
        }
    }
    art->box = std::move(*box);
    art->fonts = std::move(*fonts);
    return std::shared_ptr<const HelpWindowArt>{std::move(art)};
}

// Draws the box with all its pages.
void draw_help_window(Surface& surface, const HelpWindowArt& art, HelpLook look) {
    const std::uint8_t group = look == HelpLook::main_menu     ? 1
                               : look == HelpLook::colony      ? 2
                               : look == HelpLook::information ? 3
                                                               : 0;
    const auto ramp = notice_text_ramp(*art.box, surface, box_text_base(kNoticeKindBase, group));
    BoxLayout layout = lay_out(art, look);
    const render::Point box = draw_notice_frame_at(surface, *art.box, frame_of(layout.body, look)).at;
    for (std::size_t k = 0; k < layout.places.size(); ++k) {
        PagePlace& place = layout.places[k];
        const HelpPage& page = art.pages[k];
        place.title.style.colours[0] = ramp;
        place.text.style.colours[0] = ramp;
        draw_paragraph(surface.pixels(), *art.fonts, place.title, {box.x + kTextLeft, box.y + place.title_y}, nullptr);
        draw_paragraph(surface.pixels(), *art.fonts, place.text, {box.x + kTextLeft, box.y + place.text_y}, nullptr);
        render::TextStyle words;
        words.font = layout.font;
        words.colours = ramp;
        for (WrappedLine& w : place.wrapped) {
            w.layout.style.colours[0] = ramp;
            draw_paragraph(surface.pixels(), *art.fonts, w.layout, {box.x + kTextLeft, box.y + place.text_y + w.y},
                           nullptr);
        }
        for (const Words& w : place.table) {
            draw_text(surface.pixels(), *art.fonts, words, {box.x + kTextLeft + w.at.x, box.y + place.text_y + w.at.y},
                      w.text, nullptr);
        }
        if (page.picture) {
            surface.draw(*page.picture,
                         {box.x + kPictureRight - (page.shown.x + page.shown.w), box.y + place.title_y - page.shown.y});
        }
    }
}

// Where the box stands.
render::Rect HelpWindow::box() const {
    const std::int32_t body = lay_out(*art_, look_).body;
    const render::Point at = frame_of(body, look_).at;
    return {at.x, at.y, kNoticeBoxWidth, body + kNoticeExtra};
}

// Place of the More button below, else above the box.
std::optional<render::Rect> HelpWindow::more_rect() const {
    if (!more_) {
        return std::nullopt;
    }
    constexpr std::int32_t kWidth = 160;
    constexpr std::int32_t kGap = 6;
    const render::Rect frame = box();
    const std::int32_t below = frame.y + frame.h + kGap;
    const bool fits = below + kMetalButtonHeight <= kScreenSize.h - 2;
    return render::Rect{frame.x + (frame.w - kWidth) / 2,
                        fits ? below : std::max(frame.y - kGap - kMetalButtonHeight, 2), kWidth, kMetalButtonHeight};
}

// The More button opens the encyclopedia; any other click or key closes.
Transition HelpWindow::handle(const InputEvent& event) {
    if (const auto button = more_rect(); button && event.type == InputEvent::Type::mouse_down &&
                                         event.button == MouseButton::left && button->contains(event.pos)) {
        OPENMOO2_LOG_DEBUG("ui", "help box: More for record {}", record_);
        return more_();
    }
    const bool used = event.type == InputEvent::Type::key_down || event.type == InputEvent::Type::mouse_down;
    return used ? Transition::pop() : Transition::stay();
}

// The box and, in the Remake, the More button.
void HelpWindow::draw(Surface& surface) {
    if (art_ && art_->box && art_->fonts) {
        draw_help_window(surface, *art_, look_);
        if (const auto button = more_rect(); button && metal_) {
            NativePainter painter(surface, metal_->palette, metal_->fonts.get());
            draw_socket(painter, *metal_, *button);
            draw_button(painter, metal_->button, *button, label_, false, true);
        }
    }
}

// See the header.
std::unique_ptr<Screen> open_help_window(Assets& assets, std::size_t record, HelpLook look, bool remake,
                                         bool drop_new_game_buttons) {
    auto art = load_help_window(assets, record, remake, drop_new_game_buttons);
    if (!art) {
        OPENMOO2_LOG_WARN("ui", "no help box: {}", art.error());
        return nullptr;
    }
    return std::make_unique<HelpWindow>(std::move(*art), look);
}

}  // namespace openmoo2::ui
