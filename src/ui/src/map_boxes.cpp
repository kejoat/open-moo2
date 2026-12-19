// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/map_boxes.hpp"

#include <algorithm>
#include <charconv>
#include <utility>

#include "openmoo2/render/paragraph.hpp"
#include "openmoo2/ui/colour_finder.hpp"
#include "openmoo2/ui/picture_remap.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kPopupArchive = "MAINPUPS.LBX";
constexpr std::size_t kTaxFrameEntry = 69;
constexpr std::size_t kTaxRateEntry = 62;  // six pictures
constexpr std::size_t kTaxAcceptEntry = 68;
constexpr std::size_t kFreighterBoxEntry = 52;
constexpr std::size_t kFreighterButtonEntry = 74;  // less, more, CANCEL, ACCEPT

constexpr std::array<render::Rect, 4> kFreighterButtons{
    {{190, 291, 19, 11}, {431, 291, 20, 11}, {190, 311, 65, 20}, {383, 311, 67, 19}}};
// The three numbers: smallest, chosen, largest (middle of the number, top of the digits).
constexpr std::array<render::Point, 3> kFreighterNumbers{{{207, 269}, {320, 267}, {432, 269}}};
constexpr formats::Vga6 kNumberColour{0, 24, 0};  // green, the corners of the digits darker
constexpr formats::Vga6 kNumberCorner{0, 5, 0};
constexpr std::array<std::uint8_t, 5> kMarkerColours{0x20, 0x24, 0x28, 0x24, 0x20};
constexpr std::int32_t kMarkerTop = 290;
constexpr std::int32_t kMarkerBottom = 301;

constexpr std::int32_t kBoxTextX = 20;  // from the left edge of a text box
constexpr std::int32_t kBoxTitleCentre = 190;
constexpr std::int32_t kBoxTitleTop = 11;
constexpr std::int32_t kBoxTextTop = 42;
constexpr std::size_t kTitleFont = 5;
constexpr std::int32_t kTitleSpacing = 2;
constexpr std::int32_t kTitleWidthMost = 380;
constexpr std::size_t kHelpTitleFont = 4;
constexpr std::size_t kHelpFont = 2;
constexpr std::int32_t kHelpTitleGap = 4;
constexpr std::int32_t kHelpPageGap = 8;
constexpr char kNoTitle = 20;
constexpr char kColumnCode = 7;  // followed by X, a number and a full stop: go on in this column

bool closes(const InputEvent& event) {
    return event.type == InputEvent::Type::key_down || event.type == InputEvent::Type::mouse_down;
}
bool is_key(const InputEvent& event, Key key) {
    return event.type == InputEvent::Type::key_down && event.key == key;
}
bool is_right_click(const InputEvent& event) {
    return event.type == InputEvent::Type::mouse_down && event.button == MouseButton::right;
}

using Frames = std::array<std::shared_ptr<const render::Sprite>, 2>;

Expected<Frames, std::string> frames_of(Assets& assets, std::size_t entry) {
    Frames out{};
    for (std::size_t frame = 0; frame < out.size(); ++frame) {
        auto sprite = assets.sprite(kPopupArchive, entry, frame);
        if (!sprite) {
            return Unexpected<std::string>{sprite.error()};
        }
        out[frame] = *sprite;
    }
    return out;
}

void draw_sprite(Surface& surface, const std::shared_ptr<const render::Sprite>& sprite, render::Point at) {
    if (sprite) {
        surface.draw(*sprite, at);
    }
}

// Height of a printed paragraph without the empty row below its last line.
std::int32_t printed_height(const render::ParagraphLayout& layout) {
    return static_cast<std::int32_t>(layout.lines.size()) * layout.pitch - 1;
}

struct PlacedText {
    render::Point at{};  // from the top-left corner of the box
    std::size_t font = 0;
    std::string text{};
};

// The lines of a help text in font kHelpFont from `top` on; returns the row below them. A table (a text with column
// codes) is printed line by line, everything else is wrapped.
std::int32_t place_help_text(std::vector<PlacedText>& out, const render::FontSet& fonts, std::string_view text,
                             std::int32_t top) {
    if (text.find(kColumnCode) == std::string_view::npos) {
        render::ParagraphStyle style;
        style.font = kHelpFont;
        const render::ParagraphLayout layout = render::layout_paragraph(fonts, style, text, kNoticeTextWidth);
        for (std::size_t i = 0; i < layout.lines.size(); ++i) {
            const std::int32_t y = top + static_cast<std::int32_t>(i) * layout.pitch;
            for (const render::ParagraphRun& run : layout.lines[i].runs) {
                out.push_back({{kBoxTextX + run.x, y}, kHelpFont, run.text});
            }
        }
        return top + printed_height(layout) + 1;
    }
    const render::FontFace& face = fonts.faces[kHelpFont];
    std::int32_t y = top;
    while (!text.empty()) {
        const std::size_t end = std::min(text.find('\n'), text.size());
        std::string_view line = text.substr(0, end);
        text.remove_prefix(std::min(end + 1, text.size()));
        std::int32_t x = 0;
        while (!line.empty()) {
            if (line.front() == kColumnCode) {
                line.remove_prefix(std::min<std::size_t>(2, line.size()));
                const auto number = std::from_chars(line.data(), line.data() + line.size(), x);
                line.remove_prefix(static_cast<std::size_t>(number.ptr - line.data()));
                if (!line.empty() && line.front() == '.') {
                    line.remove_prefix(1);
                }
                continue;
            }
            const std::string_view words = line.substr(0, std::min(line.find(kColumnCode), line.size()));
            out.push_back({{kBoxTextX + x, y}, kHelpFont, std::string{words}});
            line.remove_prefix(words.size());
        }
        y += face.height + face.vspace;
    }
    return y;
}

}  // namespace

// ---- the tax box ------------------------------------------------------------------------------------------------

Expected<std::shared_ptr<const TaxBoxArt>, std::string> load_tax_box_art(Assets& assets) {
    auto art = std::make_shared<TaxBoxArt>();
    auto frame = assets.sprite(kPopupArchive, kTaxFrameEntry);
    if (!frame) {
        return Unexpected<std::string>{frame.error()};
    }
    art->frame = *frame;
    for (std::size_t k = 0; k < kTaxChoices; ++k) {
        auto rate = frames_of(assets, kTaxRateEntry + k);
        if (!rate) {
            return Unexpected<std::string>{rate.error()};
        }
        art->rates[k] = *rate;
    }
    auto accept = frames_of(assets, kTaxAcceptEntry);
    if (!accept) {
        return Unexpected<std::string>{accept.error()};
    }
    art->accept = *accept;
    return std::shared_ptr<const TaxBoxArt>{std::move(art)};
}

namespace {
std::vector<render::Rect> tax_buttons() {
    std::vector<render::Rect> rects(kTaxChoiceFields.begin(), kTaxChoiceFields.end());
    rects.push_back(kTaxAcceptField);
    return rects;
}
}  // namespace

TaxBoxScreen::TaxBoxScreen(std::shared_ptr<const TaxBoxArt> art, int percent, Choose choose, HelpOpener help)
    : art_(std::move(art)),
      percent_(percent),
      choose_(std::move(choose)),
      help_(std::move(help)),
      buttons_(tax_buttons()) {}

ClickSound TaxBoxScreen::click_sound(render::Point at) const {
    return buttons_.at(at) ? ClickSound::button : ClickSound::none;
}

void TaxBoxScreen::pick(std::size_t choice) {
    const int percent = static_cast<int>(choice) * 10;
    if (!choose_ || choose_(percent)) {
        percent_ = percent;
    }
}

Transition TaxBoxScreen::handle(const InputEvent& event) {
    if (is_key(event, Key::escape)) {
        return Transition::pop();
    }
    if (is_key(event, Key::character) && event.character >= '0' &&
        event.character < static_cast<char>('0' + kTaxChoices)) {
        pick(static_cast<std::size_t>(event.character - '0'));
        return Transition::stay();
    }
    if (is_right_click(event)) {
        return help_ ? help_(kTaxHelpRecord) : Transition::stay();
    }
    if (const auto button = buttons_.handle(event)) {
        if (*button == kTaxChoices) {
            return Transition::pop();
        }
        pick(*button);
    }
    return Transition::stay();
}

void TaxBoxScreen::draw(Surface& surface) {
    if (!art_) {
        return;
    }
    surface.clear_clip();
    draw_sprite(surface, art_->frame, {0, 0});
    for (std::size_t k = 0; k < kTaxChoices; ++k) {
        const bool chosen = percent_ == static_cast<int>(k) * 10;
        draw_sprite(surface, art_->rates[k][chosen ? 1 : 0], {kTaxChoiceFields[k].x, kTaxChoiceFields[k].y});
    }
    draw_sprite(surface, art_->accept[buttons_.held() == kTaxChoices ? 1 : 0], {kTaxAcceptField.x, kTaxAcceptField.y});
}

// ---- the freighter box ------------------------------------------------------------------------------------------

Expected<std::shared_ptr<const FreighterBoxArt>, std::string> load_freighter_box_art(
    Assets& assets, const formats::Vga6Palette& screen_palette) {
    auto art = std::make_shared<FreighterBoxArt>();
    auto picture = assets.picture(kPopupArchive, kFreighterBoxEntry);
    if (!picture) {
        return Unexpected<std::string>{picture.error()};
    }
    auto box = assets.sprite(kPopupArchive, kFreighterBoxEntry);
    if (!box) {
        return Unexpected<std::string>{box.error()};
    }
    auto fonts = assets.fonts();
    if (!fonts) {
        return Unexpected<std::string>{fonts.error()};
    }
    art->box = std::make_shared<const render::Sprite>(
        remapped_sprite(**box, make_picture_remap((*picture)->palette, screen_palette)));
    art->fonts = *fonts;
    for (std::size_t k = 0; k < art->buttons.size(); ++k) {
        auto button = frames_of(assets, kFreighterButtonEntry + k);
        if (!button) {
            return Unexpected<std::string>{button.error()};
        }
        art->buttons[k] = *button;
    }
    return std::shared_ptr<const FreighterBoxArt>{std::move(art)};
}

FreighterBoxScreen::FreighterBoxScreen(std::shared_ptr<const FreighterBoxArt> art, Options options, Done done,
                                       HelpOpener help)
    : art_(std::move(art)),
      options_(std::move(options)),
      done_(std::move(done)),
      help_(std::move(help)),
      buttons_(std::vector<render::Rect>(kFreighterButtons.begin(), kFreighterButtons.end())) {}

ClickSound FreighterBoxScreen::click_sound(render::Point at) const {
    if (buttons_.at(at)) {
        return ClickSound::button;
    }
    return kFreighterSlider.contains(at) ? ClickSound::field : ClickSound::none;
}

void FreighterBoxScreen::set_value(int value) noexcept {
    value_ = std::clamp(value, 0, std::max(options_.most, 0));
}

void FreighterBoxScreen::slide_to(std::int32_t x) noexcept {
    // The marker is five columns wide: its middle follows the pointer (so do the original's numbers).
    const std::int32_t along = std::clamp(x - 2 - kFreighterSlider.x, 0, kFreighterSlider.w);
    set_value(static_cast<int>(along * options_.most / kFreighterSlider.w));
}

Transition FreighterBoxScreen::handle(const InputEvent& event) {
    if (event.type == InputEvent::Type::key_down) {
        if (event.key == Key::escape) {
            return Transition::pop();
        }
        if (event.key == Key::character && (event.character == '+' || event.character == '-')) {
            set_value(value_ + ((event.character == '+') != options_.swapped_keys ? 1 : -1));
        }
        return Transition::stay();
    }
    if (is_right_click(event)) {
        return help_ ? help_(kFreighterHelpRecord) : Transition::stay();
    }
    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left &&
        kFreighterSlider.contains(event.pos)) {
        sliding_ = true;
        slide_to(event.pos.x);
        return Transition::stay();
    }
    if (sliding_) {
        if (event.type == InputEvent::Type::mouse_move) {
            slide_to(event.pos.x);
        } else if (event.type == InputEvent::Type::mouse_up) {
            sliding_ = false;
        }
        return Transition::stay();
    }
    if (const auto button = buttons_.handle(event)) {
        switch (*button) {
            case 0:
                set_value(value_ - 1);
                break;
            case 1:
                set_value(value_ + 1);
                break;
            case 2:
                return Transition::pop();
            default:
                return done_ ? done_(value_) : Transition::pop();
        }
    }
    return Transition::stay();
}

void FreighterBoxScreen::draw(Surface& surface) {
    if (!art_ || !art_->fonts) {
        return;
    }
    surface.clear_clip();
    draw_sprite(surface, art_->box, kFreighterBoxAt);
    const render::FontSet& fonts = *art_->fonts;

    render::TextStyle text_style = options_.text_style;
    text_style.outline_slot0.reset();
    render::ParagraphStyle paragraph;
    paragraph.font = options_.text_style.font;
    paragraph.hspace = options_.text_style.hspace;
    const render::ParagraphLayout layout =
        render::layout_paragraph(fonts, paragraph, options_.text, kFreighterTextArea.w);
    const std::int32_t top = kFreighterTextArea.y + (kFreighterTextArea.h - layout.height()) / 2;
    for (std::size_t i = 0; i < layout.lines.size(); ++i) {
        const std::int32_t y = top + static_cast<std::int32_t>(i) * layout.pitch;
        for (const render::ParagraphRun& run : layout.lines[i].runs) {
            const std::int32_t width = render::text_width(fonts, text_style, run.text);
            render::draw_text(surface.pixels(), fonts, text_style,
                              {kFreighterTextArea.x + (kFreighterTextArea.w + 3 - width) / 2, y}, run.text, nullptr);
        }
    }

    render::TextStyle digits;
    digits.font = 2;
    const ColourFinder finder(surface.palette());
    digits.colours.fill(finder.closest(kNumberColour));
    digits.colours[0] = finder.closest(kNumberCorner);
    const std::array<int, 3> numbers{0, value_, options_.most};
    for (std::size_t k = 0; k < numbers.size(); ++k) {
        const std::string text = std::to_string(numbers[k]);
        const std::int32_t width = render::text_width(fonts, digits, text);
        render::draw_text(surface.pixels(), fonts, digits, {kFreighterNumbers[k].x - width / 2, kFreighterNumbers[k].y},
                          text, nullptr);
    }
    const std::int32_t marker =
        kFreighterSlider.x + (options_.most > 0 ? value_ * kFreighterSlider.w / options_.most : 0);
    for (std::size_t k = 0; k < kMarkerColours.size(); ++k) {
        for (std::int32_t y = kMarkerTop; y <= kMarkerBottom; ++y) {
            surface.pixels().put({marker + static_cast<std::int32_t>(k), y}, kMarkerColours[k]);
        }
    }
    for (std::size_t k = 0; k < kFreighterButtons.size(); ++k) {
        draw_sprite(surface, art_->buttons[k][buttons_.held() == k ? 1 : 0],
                    {kFreighterButtons[k].x, kFreighterButtons[k].y});
    }
}

// ---- text boxes over the map --------------------------------------------------------------------------------------

SummaryBoxScreen::SummaryBoxScreen(std::shared_ptr<const NoticeBoxArt> art,
                                   std::shared_ptr<const render::FontSet> fonts, std::string title, std::string text)
    : art_(std::move(art)), fonts_(std::move(fonts)), title_(std::move(title)), text_(std::move(text)) {}

Transition SummaryBoxScreen::handle(const InputEvent& event) {
    return closes(event) && !is_right_click(event) ? Transition::pop() : Transition::stay();
}

void SummaryBoxScreen::draw(Surface& surface) {
    if (!art_ || !fonts_) {
        return;
    }
    render::ParagraphStyle style;
    style.font = kNoticeFont;
    style.colours[0] = notice_text_ramp(*art_, surface, kNoticeTextBaseMap);
    style.outline_style = 0;
    const render::ParagraphLayout layout = render::layout_paragraph(*fonts_, style, text_, kNoticeTextWidth);
    const NoticeLayout box = draw_notice_frame(surface, *art_, printed_height(layout));
    // The heading: font 5, smaller when it is wider than the box.
    render::TextStyle title;
    title.font = kTitleFont;
    title.hspace = kTitleSpacing;
    title.colours = notice_title_ramp(*art_, surface, kNoticeTextBaseMap);
    while (title.font > 0 && render::text_width(*fonts_, title, title_) > kTitleWidthMost) {
        --title.font;
    }
    const std::int32_t width = render::text_width(*fonts_, title, title_);
    render::draw_text(surface.pixels(), *fonts_, title,
                      {box.at.x + kBoxTitleCentre - width / 2, box.at.y + kBoxTitleTop}, title_, nullptr);
    render::draw_paragraph(surface.pixels(), *fonts_, layout, {box.at.x + kBoxTextX, box.at.y + kBoxTextTop}, nullptr);
}

Expected<std::vector<HelpPage>, std::string> load_help_pages(Assets& assets, std::size_t record) {
    std::vector<HelpPage> out;
    while (out.size() < kHelpPagesMost) {
        auto page = assets.help_record(record);
        if (!page) {
            return Unexpected<std::string>{page.error()};
        }
        const bool titled = !page->title.empty() && page->title.front() != kNoTitle;
        out.push_back({titled ? std::move(page->title) : std::string{}, std::move(page->text)});
        if (page->next == 0) {
            break;
        }
        record = page->next;
    }
    return out;
}

HelpWindowScreen::HelpWindowScreen(std::shared_ptr<const NoticeBoxArt> art,
                                   std::shared_ptr<const render::FontSet> fonts, std::vector<HelpPage> pages)
    : art_(std::move(art)), fonts_(std::move(fonts)), pages_(std::move(pages)) {}

Transition HelpWindowScreen::handle(const InputEvent& event) {
    return closes(event) ? Transition::pop() : Transition::stay();
}

void HelpWindowScreen::draw(Surface& surface) {
    if (!art_ || !fonts_) {
        return;
    }
    std::vector<PlacedText> texts;
    std::int32_t y = kBoxTitleTop;
    for (std::size_t k = 0; k < pages_.size(); ++k) {
        if (!pages_[k].title.empty()) {
            texts.push_back({{kBoxTextX, y}, kHelpTitleFont, pages_[k].title});
            const render::FontFace& face = fonts_->faces[kHelpTitleFont];
            y += face.height + face.vspace - 1;
        }
        y += kHelpTitleGap;
        if (k == 0) {
            y = std::max(y, kBoxTextTop);
        }
        y = place_help_text(texts, *fonts_, pages_[k].text, y) + kHelpPageGap;
    }
    const NoticeLayout box = draw_notice_frame_at(surface, *art_, map_box_layout(y - kBoxTextTop));
    render::TextStyle style;
    style.colours = notice_text_ramp(*art_, surface, kNoticeTextBaseMap);
    for (const PlacedText& text : texts) {
        style.font = text.font;
        render::draw_text(surface.pixels(), *fonts_, style, {box.at.x + text.at.x, box.at.y + text.at.y}, text.text,
                          nullptr);
    }
}

}  // namespace openmoo2::ui
