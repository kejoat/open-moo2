// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/map_boxes.hpp"

#include <algorithm>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/render/paragraph.hpp"
#include "openmoo2/ui/colour_finder.hpp"
#include "openmoo2/ui/picture_remap.hpp"

namespace openmoo2::ui {
namespace {

// Archive entries, button places and text stops of the boxes.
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
constexpr std::int32_t kValueStop = 15;  // the tab stops of the tables: a number and what it is for
constexpr std::int32_t kNameStop = 65;
constexpr std::size_t kTitleFont = 5;
constexpr std::int32_t kTitleSpacing = 2;
constexpr std::int32_t kTitleWidthMost = 380;

// Which inputs count.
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

// Both frames of a button of the popup archive.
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

// Draws a picture that may be missing.
void draw_sprite(Surface& surface, const std::shared_ptr<const render::Sprite>& sprite, render::Point at) {
    if (sprite) {
        surface.draw(*sprite, at);
    }
}

// Height of a printed paragraph without the empty row below it.
// Height of a printed paragraph without the empty row below its last line.
std::int32_t printed_height(const render::ParagraphLayout& layout) {
    return static_cast<std::int32_t>(layout.lines.size()) * layout.pitch - 1;
}

}  // namespace

// ---- the tax box ------------------------------------------------------------------------------------------------

// The tax box: frame, six rate buttons and ACCEPT.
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

// The fields of the six rates and ACCEPT.
namespace {
std::vector<render::Rect> tax_buttons() {
    std::vector<render::Rect> rects(kTaxChoiceFields.begin(), kTaxChoiceFields.end());
    rects.push_back(kTaxAcceptField);
    return rects;
}
}  // namespace

// The box over the map that sets the tax rate.
TaxBoxScreen::TaxBoxScreen(std::shared_ptr<const TaxBoxArt> art, int percent, Choose choose)
    : art_(std::move(art)), percent_(percent), choose_(std::move(choose)), buttons_(tax_buttons()) {
    OPENMOO2_LOG_DEBUG("ui", "tax box: opened at {} percent", percent_);
}

ClickSound TaxBoxScreen::click_sound(render::Point at) const {
    const auto on = buttons_.at(at);  // the rates, then ACCEPT
    return !on ? ClickSound::none : *on == kTaxChoices ? ClickSound::button : ClickSound::field;
}

// A rate takes effect at once, unless the caller refuses it.
void TaxBoxScreen::pick(std::size_t choice) {
    const int percent = static_cast<int>(choice) * 10;
    if (!choose_ || choose_(percent)) {
        percent_ = percent;
        OPENMOO2_LOG_DEBUG("ui", "tax box: rate now {} percent", percent_);
    }
}

std::vector<HeldButton> TaxBoxScreen::held_buttons() const {
    if (!art_) {
        return {};
    }
    std::vector<HeldButton> out;
    const auto place = [](std::size_t k) { return render::Point{kTaxChoiceFields[k].x, kTaxChoiceFields[k].y}; };
    const auto chosen = static_cast<std::size_t>(percent_ / 10);
    for (std::size_t k = 0; k < kTaxChoices; ++k) {
        out.push_back(chosen < kTaxChoices
                          ? held_choice(art_->rates[k][1], place(k), art_->rates[chosen][0], place(chosen))
                          : held_button(art_->rates[k][1], place(k)));
    }
    out.push_back(held_button(art_->accept[1], {kTaxAcceptField.x, kTaxAcceptField.y}));
    return out;
}

MarkFields TaxBoxScreen::mark_fields() const {
    MarkFields out;
    for (const render::Rect& rate : kTaxChoiceFields) {
        out.add_button(rate);
    }
    out.add_button(kTaxAcceptField);
    out.first = static_cast<std::size_t>(std::clamp(percent_ / 10, 0, static_cast<int>(kTaxChoices) - 1));
    return out;
}

// Escape and ACCEPT close; digits and buttons choose a rate.
Transition TaxBoxScreen::handle(const InputEvent& event) {
    if (is_key(event, Key::escape)) {
        OPENMOO2_LOG_DEBUG("ui", "tax box: closed by Escape");
        return Transition::pop();
    }
    if (is_key(event, Key::character) && event.character >= '0' &&
        event.character < static_cast<char>('0' + kTaxChoices)) {
        pick(static_cast<std::size_t>(event.character - '0'));
        return Transition::stay();
    }
    if (is_right_click(event)) {
        return Transition::stay();
    }
    if (const auto button = buttons_.handle(event)) {
        if (*button == kTaxChoices) {
            OPENMOO2_LOG_DEBUG("ui", "tax box: closed by accept");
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

// The freighter box in the colours of the screen below.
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

// The box that asks for a number of freighters.
FreighterBoxScreen::FreighterBoxScreen(std::shared_ptr<const FreighterBoxArt> art, Options options, Done done)
    : art_(std::move(art)),
      options_(std::move(options)),
      done_(std::move(done)),
      buttons_(std::vector<render::Rect>(kFreighterButtons.begin(), kFreighterButtons.end())) {
    OPENMOO2_LOG_DEBUG("ui", "freighter box: opened, at most {}", options_.most);
}

ClickSound FreighterBoxScreen::click_sound(render::Point at) const {
    if (buttons_.at(at)) {
        return ClickSound::button;
    }
    return kFreighterSlider.contains(at) ? ClickSound::field : ClickSound::none;
}

// The value stays in 0 .. most.
void FreighterBoxScreen::set_value(int value) noexcept {
    value_ = std::clamp(value, 0, std::max(options_.most, 0));
}

void FreighterBoxScreen::slide_to(std::int32_t x) noexcept {
    // The original divides the bar into most + 1 equal parts, one for each number.
    const std::int32_t along = std::clamp(x - kFreighterSlider.x, 0, kFreighterSlider.w);
    set_value(static_cast<int>(along * (options_.most + 1) / kFreighterSlider.w));
}

PressUse FreighterBoxScreen::press_use(render::Point at, MouseButton button) const {
    const bool on_bar = button == MouseButton::left && kFreighterSlider.contains(at);
    return on_bar ? PressUse::follows : PressUse::waits;
}

std::vector<HeldButton> FreighterBoxScreen::held_buttons() const {
    if (!art_) {
        return {};
    }
    std::vector<HeldButton> out;
    for (std::size_t k = 0; k < kFreighterButtons.size(); ++k) {
        out.push_back(held_button(art_->buttons[k][1], {kFreighterButtons[k].x, kFreighterButtons[k].y}));
    }
    return out;
}

MarkFields FreighterBoxScreen::mark_fields() const {
    constexpr int kPage = 10;
    MarkFields out;
    out.add_step(kFreighterButtons[0]);
    out.add_step(kFreighterButtons[1]);
    out.add_button(kFreighterButtons[2]);
    out.add_button(kFreighterButtons[3]);
    out.first = 1;
    // The first column of the bar that stands for a number (slide_to).
    const auto on_bar = [this](int value) {
        const std::int32_t parts = std::max(options_.most, 0) + 1;
        const std::int32_t wanted = std::clamp(value, 0, parts - 1);
        const std::int32_t along = std::min((wanted * kFreighterSlider.w + parts - 1) / parts, kFreighterSlider.w - 1);
        return render::Rect{kFreighterSlider.x + along, kFreighterSlider.y + kFreighterSlider.h / 2, 1, 1};
    };
    out.page_up = on_bar(value_ + kPage);
    out.page_down = on_bar(value_ - kPage);
    return out;
}

// Esc and CANCEL leave, plus and minus and the bar change the number, ACCEPT hands it on.
Transition FreighterBoxScreen::handle(const InputEvent& event) {
    if (event.type == InputEvent::Type::key_down) {
        if (event.key == Key::escape) {
            OPENMOO2_LOG_DEBUG("ui", "freighter box: cancelled by Escape");
            return Transition::pop();
        }
        if (event.key == Key::character && (event.character == '+' || event.character == '-')) {
            set_value(value_ + ((event.character == '+') != options_.swapped_keys ? 1 : -1));
        }
        return Transition::stay();
    }
    if (is_right_click(event)) {
        return Transition::stay();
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
        } else if (event.type == InputEvent::Type::mouse_up && (event.button == MouseButton::left || !remake_input())) {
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
                OPENMOO2_LOG_DEBUG("ui", "freighter box: cancelled");
                return Transition::pop();
            default:
                OPENMOO2_LOG_DEBUG("ui", "freighter box: accepted {}", value_);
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

    // The question, then the three numbers and the marker on the bar.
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

// A titled text box over the map.
SummaryBoxScreen::SummaryBoxScreen(std::shared_ptr<const NoticeBoxArt> art,
                                   std::shared_ptr<const render::FontSet> fonts, std::string title, std::string text,
                                   std::uint8_t text_base)
    : art_(std::move(art)),
      fonts_(std::move(fonts)),
      title_(std::move(title)),
      text_(std::move(text)),
      text_base_(text_base) {}

// Any key or left click closes.
Transition SummaryBoxScreen::handle(const InputEvent& event) {
    // Classic: the right button closes it as well (seen in the original on the command summary, #2437).
    const bool explains = remake_input() && is_right_click(event);
    return closes(event) && !explains ? Transition::pop() : Transition::stay();
}

void SummaryBoxScreen::draw(Surface& surface) {
    if (!art_ || !fonts_) {
        return;
    }
    render::ParagraphStyle style;
    style.font = kNoticeFont;
    style.colours[0] = notice_text_ramp(*art_, surface, text_base_);
    style.outline_style = 0;
    style.tabs = {kValueStop, kNameStop};
    const render::ParagraphLayout layout = render::fitted_paragraph(*fonts_, style, text_, kNoticeTextWidth);
    const NoticeLayout box = draw_notice_frame(surface, *art_, printed_height(layout));
    // The heading: font 5, smaller when it is wider than the box.
    render::TextStyle title;
    title.font = kTitleFont;
    title.hspace = kTitleSpacing;
    title.colours = notice_title_ramp(*art_, surface, text_base_);
    while (title.font > 0 && render::text_width(*fonts_, title, title_) > kTitleWidthMost) {
        --title.font;
    }
    const std::int32_t width = render::text_width(*fonts_, title, title_);
    render::draw_text(surface.pixels(), *fonts_, title,
                      {box.at.x + kBoxTitleCentre - width / 2, box.at.y + kBoxTitleTop}, title_, nullptr);
    render::draw_paragraph(surface.pixels(), *fonts_, layout, {box.at.x + kBoxTextX, box.at.y + kBoxTextTop}, nullptr);
}

}  // namespace openmoo2::ui
