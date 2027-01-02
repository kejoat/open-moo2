// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/choice_box.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/render/paragraph.hpp"
#include "openmoo2/ui/colour_finder.hpp"

namespace openmoo2::ui {
namespace {

// Places in the box, from its corner; the text stands where that of every titled box does.
constexpr render::Point kBodyAt{20, 42};
constexpr std::int32_t kIndent = 20;  // of an option, behind its number
constexpr std::int32_t kFieldLeft = 14, kFieldWidth = 352;
constexpr std::int32_t kTurnWidth = 80;
constexpr std::size_t kTurnLines = 2;  // an empty one and the one with "Back" and "Next"
// Clicks this soon after a page has come were meant for the one before (as with the keys, kMarkRestTicks).
constexpr std::int32_t kRestTicks = 15;

// The lines a text takes in a width, as the box prints them.
std::vector<std::string> wrapped(const render::FontSet& fonts, std::string_view text, std::int32_t width) {
    render::ParagraphStyle style;
    style.font = kNoticeFont;
    style.outline_style = 0;
    std::vector<std::string> out;
    for (const render::ParagraphLine& line : render::layout_paragraph(fonts, style, text, width).lines) {
        std::string& printed = out.emplace_back();
        for (const render::ParagraphRun& run : line.runs) {
            printed += run.text;
        }
    }
    return out;
}

// The button is painted into the lower edge of the box as well: the ornament at its left goes on over it.
void cover_close(Surface& surface, const NoticeLayout& box, render::Size button) {
    constexpr std::int32_t kRim = 4;            // the button's own frame
    constexpr std::int32_t kOrnamentLeft = 34;  // from the corner of the box
    const std::int32_t from = box.at.x + kOrnamentLeft, to = box.close_at.x - kRim;
    for (std::int32_t y = box.close_at.y; y < box.close_at.y + button.h; ++y) {
        for (std::int32_t x = 0; x < button.w + 2 * kRim; ++x) {
            surface.pixels().put({to + x, y}, surface.pixels().at({from + x, y}));
        }
    }
}

// The pages with so many lines each.
std::vector<ChoicePage> parted_pages(const render::FontSet& fonts, std::string_view text,
                                     const std::vector<ChoiceOption>& options, std::size_t lines) {
    std::vector<ChoicePage> pages;
    if (!text.empty()) {
        for (const std::string& page : titled_box_pages(fonts, text, lines)) {
            ChoicePage& out = pages.emplace_back();
            for (std::string& line : wrapped(fonts, page, kNoticeTextWidth)) {
                out.push_back({.text = std::move(line)});
            }
        }
    }
    // Every option with its lines.
    std::vector<ChoicePage> blocks;
    std::size_t all = 0;
    for (std::size_t i = 0; i < options.size(); ++i) {
        ChoicePage& block = blocks.emplace_back();
        const auto add = [&](std::string_view part, bool reason) {
            for (std::string& line : wrapped(fonts, part, kNoticeTextWidth - kIndent)) {
                block.push_back({.text = std::move(line), .option = static_cast<int>(i), .reason = reason});
            }
        };
        add(options[i].text, false);
        if (!options[i].open && !options[i].reason.empty()) {
            add(options[i].reason, true);
        }
        if (block.empty()) {
            block.push_back({.option = static_cast<int>(i)});
        }
        block.front().first = true;
        all += block.size();
    }
    // Under the end of the text when they fit there, with an empty line between them when there is room for it.
    const std::size_t gaps = blocks.empty() ? 0 : blocks.size() - 1;
    if (pages.empty() || pages.back().size() + 1 + all > lines) {
        pages.emplace_back();
    } else {
        pages.back().emplace_back();
    }
    const bool airy = pages.back().size() + all + gaps <= lines;
    for (std::size_t i = 0; i < blocks.size(); ++i) {
        if (airy && i > 0) {
            pages.back().emplace_back();
        }
        if (!pages.back().empty() && pages.back().size() + blocks[i].size() > lines) {
            pages.emplace_back();
        }
        for (ChoiceLine& line : blocks[i]) {
            if (pages.back().size() == lines) {
                pages.emplace_back();
            }
            pages.back().push_back(std::move(line));
        }
    }
    return pages;
}

// The pages with what is to say about the options (ChoiceBoxScreen::Words::note).
std::vector<ChoicePage> pages_with_note(const render::FontSet& fonts, const std::string& text,
                                        const std::vector<ChoiceOption>& options, const std::string& note) {
    if (note.empty()) {
        return choice_pages(fonts, text, options);
    }
    const std::vector<std::string> lines = wrapped(fonts, note, kNoticeTextWidth);
    const std::size_t needed = lines.size() + 1;  // with an empty line before it
    if (needed < kTitledBoxLines) {
        std::vector<ChoicePage> pages = choice_pages(fonts, text, options, kTitledBoxLines - needed);
        if (pages.size() == 1) {
            pages.front().emplace_back();
            for (const std::string& line : lines) {
                pages.front().push_back({.text = line, .note = true});
            }
            return pages;
        }
    }
    std::vector<ChoicePage> pages = choice_pages(fonts, note + "\n\n" + text, options);
    for (std::size_t i = 0; i < std::min(lines.size(), pages.front().size()); ++i) {
        pages.front()[i].note = true;
    }
    return pages;
}

}  // namespace

LetterRamp shaded(const Surface& surface, const LetterRamp& ramp, int percent) {
    const ColourFinder finder(surface.palette());
    LetterRamp out{};
    for (std::size_t i = 0; i < ramp.size(); ++i) {
        formats::Vga6 c = surface.palette()[ramp[i]];
        for (std::uint8_t* part : {&c.r, &c.g, &c.b}) {
            constexpr int kBrightest = 63;
            *part = static_cast<std::uint8_t>(std::min(*part * percent / 100, kBrightest));
        }
        out[i] = finder.closest(c);
    }
    return out;
}

LetterRamp note_letters(const Surface& surface, const LetterRamp& ramp) {
    const ColourFinder finder(surface.palette());
    LetterRamp out{};
    for (std::size_t i = 0; i < ramp.size(); ++i) {
        constexpr int kPercent = 125, kBrightest = 56;
        const formats::Vga6 c = surface.palette()[ramp[i]];
        const auto grey =
            static_cast<std::uint8_t>(std::min(int{std::max({c.r, c.g, c.b})} * kPercent / 100, kBrightest));
        out[i] = finder.closest({grey, grey, grey});
    }
    return out;
}

std::vector<ChoicePage> choice_pages(const render::FontSet& fonts, std::string_view text,
                                     const std::vector<ChoiceOption>& options, std::size_t lines) {
    const auto parted = [&](std::size_t most) { return parted_pages(fonts, text, options, most); };
    std::vector<ChoicePage> pages = parted(std::max<std::size_t>(lines, 1));
    return pages.size() == 1 ? pages : parted(std::max(lines, kTurnLines + 1) - kTurnLines);
}

ChoiceBoxScreen::ChoiceBoxScreen(std::shared_ptr<const NoticeBoxArt> art, std::shared_ptr<const render::FontSet> fonts,
                                 Words words, std::vector<ChoiceOption> options, Hooks hooks, BoxPlace place)
    : art_(std::move(art)),
      fonts_(std::move(fonts)),
      words_(std::move(words)),
      options_(std::move(options)),
      hooks_(std::move(hooks)),
      place_(place),
      rest_(rest_ticks()) {
    const render::FontSet none{};
    const render::FontSet& measured = fonts_ ? *fonts_ : none;
    pages_ = pages_with_note(measured, words_.text, options_, words_.note);
    render::ParagraphStyle style;
    style.font = kNoticeFont;
    style.outline_style = 0;
    if (const std::int32_t pitch = render::layout_paragraph(measured, style, "A", kNoticeTextWidth).pitch; pitch > 0) {
        pitch_ = pitch;
    }
}

std::int32_t ChoiceBoxScreen::rest_ticks() const noexcept {
    return hooks_.leave_answers ? kLongRestTicks : kRestTicks;
}

// Escape and CLOSE.
Transition ChoiceBoxScreen::leave() {
    return !hooks_.leave || (hooks_.leave_answers && rest_ > 0) ? Transition::stay() : hooks_.leave();
}

// All pages have the height of the longest, so "Next" and "Back" stay where they are.
NoticeLayout ChoiceBoxScreen::layout() const {
    std::size_t most = 1;
    for (const ChoicePage& page : pages_) {
        most = std::max(most, page.size());
    }
    most += pages_.size() > 1 ? kTurnLines : 0;
    return titled_box_layout(static_cast<std::int32_t>(most) * pitch_ - 1 + words_.air, place_);
}

bool ChoiceBoxScreen::only_text() const {
    return std::ranges::none_of(pages_[page_], [](const ChoiceLine& l) { return l.option >= 0; });
}

std::optional<render::Rect> ChoiceBoxScreen::option_rect(std::size_t option) const {
    const ChoicePage& page = pages_[page_];
    const auto is = [&](const ChoiceLine& l) { return l.option == static_cast<int>(option); };
    const auto first = std::ranges::find_if(page, is);
    if (first == page.end()) {
        return std::nullopt;
    }
    const auto count = static_cast<std::int32_t>(std::ranges::count_if(page, is));
    const auto before = static_cast<std::int32_t>(first - page.begin());
    const render::Point at = layout().at;
    return render::Rect{at.x + kFieldLeft, at.y + kBodyAt.y + words_.air - 1 + before * pitch_, kFieldWidth,
                        count * pitch_};
}

std::optional<render::Rect> ChoiceBoxScreen::back_rect() const {
    return page_ == 0 ? std::nullopt : std::optional{turn_rect(false)};
}

std::optional<render::Rect> ChoiceBoxScreen::next_rect() const {
    return page_ + 1 >= pages_.size() ? std::nullopt : std::optional{turn_rect(true)};
}

std::optional<render::Rect> ChoiceBoxScreen::close_rect() const {
    if (!art_ || !art_->close[0] || !hooks_.leave) {
        return std::nullopt;
    }
    const render::Point at = layout().close_at;
    return render::Rect{at.x, at.y, art_->close[0]->size.w, art_->close[0]->size.h};
}

// The two fields stand in the last line of the text, at its edges.
render::Rect ChoiceBoxScreen::turn_rect(bool forward) const {
    const NoticeLayout box = layout();
    return {box.at.x + kFieldLeft + (forward ? kFieldWidth - kTurnWidth : 0),
            box.at.y + kBodyAt.y + box.body_height - pitch_, kTurnWidth, pitch_};
}

bool ChoiceBoxScreen::open_here(std::size_t option) const {
    return option < options_.size() && options_[option].open && option_rect(option).has_value();
}

std::vector<HeldButton> ChoiceBoxScreen::held_buttons() const {
    std::vector<HeldButton> out;
    for (const render::Rect& place : mark_fields().places) {
        out.push_back({.field = place});
    }
    if (only_text()) {
        out.push_back(held_everywhere());
    }
    return out;
}

// The open options of the page, then "Next", "Back" and CLOSE.
MarkFields ChoiceBoxScreen::mark_fields() const {
    MarkFields out;
    for (std::size_t i = 0; i < options_.size(); ++i) {
        if (open_here(i)) {
            const render::Rect field = *option_rect(i);
            out.places.push_back(field);
            out.lit_rows.push_back({field.x, field.y - 1, field.w, field.h});  // the letters in its middle (#2432)
        }
    }
    out.page_up = back_rect();
    out.page_down = next_rect();
    for (const auto& field : {out.page_down, out.page_up, close_rect()}) {
        if (field) {
            out.places.push_back(*field);
        }
    }
    return out;
}

void ChoiceBoxScreen::turn(bool forward) {
    if (forward ? page_ + 1 < pages_.size() : page_ > 0) {
        page_ = forward ? page_ + 1 : page_ - 1;
        rest_ = rest_ticks();
        forget_mark();
        OPENMOO2_LOG_DEBUG("ui", "choice box: page {} of {}", page_ + 1, pages_.size());
    }
}

Transition ChoiceBoxScreen::choose(std::size_t option) {
    if (rest_ > 0 || !open_here(option)) {
        return Transition::stay();
    }
    OPENMOO2_LOG_DEBUG("ui", "choice box: option {} of {}", option + 1, options_.size());
    Transition next = hooks_.choose ? hooks_.choose(option) : Transition::pop();
    if (next.kind == Transition::Kind::push && next.next) {
        return Transition::replace(std::move(next.next));
    }
    return next.kind == Transition::Kind::restart ? std::move(next) : Transition::pop();
}

Transition ChoiceBoxScreen::click(render::Point at, bool again) {
    const auto hit = [&](const std::optional<render::Rect>& field) { return field && field->contains(at); };
    if (hit(back_rect())) {
        turn(false);
        return Transition::stay();
    }
    if (hit(close_rect())) {
        return leave();
    }
    if (hit(next_rect()) || only_text()) {
        if (page_ == 0 && again && !hit(next_rect())) {
            return Transition::stay();  // the second click of a double click on the box before
        }
        turn(true);
        return Transition::stay();
    }
    for (std::size_t i = 0; i < options_.size(); ++i) {
        if (hit(option_rect(i))) {
            return choose(i);
        }
    }
    return Transition::stay();
}

Transition ChoiceBoxScreen::tick() {
    rest_ = std::max(rest_ - 1, 0);
    return Transition::stay();
}

Transition ChoiceBoxScreen::handle(const InputEvent& event) {
    using Type = InputEvent::Type;
    if (event.type == Type::key_down) {
        if (event.key == Key::escape) {
            return leave();
        }
        const bool number = event.key == Key::character && event.character >= '1' && event.character <= '9';
        return number && !event.ctrl && !event.alt ? choose(static_cast<std::size_t>(event.character - '1'))
                                                   : Transition::stay();
    }
    if (event.type == Type::mouse_wheel) {
        if (event.wheel != 0) {
            turn(event.wheel < 0);
        }
        return Transition::stay();
    }
    pointer_ = event.pos;
    return event.type == Type::mouse_down && event.button == MouseButton::left ? click(event.pos, event.clicks > 1)
                                                                               : Transition::stay();
}

void ChoiceBoxScreen::draw(Surface& surface) {
    if (!art_ || !fonts_) {
        return;
    }
    const NoticeLayout box = layout();
    draw_notice_frame_at(surface, *art_, box);
    if (!hooks_.leave && art_->close[0]) {
        cover_close(surface, box, art_->close[0]->size);
    }
    const LetterRamp plain = notice_text_ramp(*art_, surface, kNoticeTextBaseMap);
    draw_own_box_title(surface, *fonts_, plain, box.at, words_.title);
    constexpr int kReason = 84;
    const LetterRamp bright = shaded(surface, plain, kBrightLetters), dim = shaded(surface, plain, kDimLetters),
                     reason = shaded(surface, plain, kReason), note = note_letters(surface, plain);
    const auto pointed = [&](const std::optional<render::Rect>& field) {
        return field && pointer_ && field->contains(*pointer_);
    };
    render::TextStyle style;
    style.font = kNoticeFont;
    style.outline_style = 0;
    const auto print = [&](render::Point at, const LetterRamp& ramp, std::string_view text) {
        style.colours = ramp;
        render::draw_text(surface.pixels(), *fonts_, style, at, text, nullptr);
    };
    std::int32_t y = box.at.y + kBodyAt.y + words_.air;
    for (const ChoiceLine& line : pages_[page_]) {
        const std::int32_t x = box.at.x + kBodyAt.x;
        if (line.option < 0) {
            print({x, y}, line.note ? note : plain, line.text);
        } else {
            const auto option = static_cast<std::size_t>(line.option);
            const bool open = options_[option].open;
            const LetterRamp& ramp = line.reason ? reason : !open ? dim : pointed(option_rect(option)) ? bright : plain;
            if (line.first) {
                print({x, y}, ramp, open ? std::format("{}.", option + 1) : std::string{"-"});
            }
            print({x + kIndent, y}, ramp, line.text);
        }
        y += pitch_;
    }
    const auto field = [&](const std::optional<render::Rect>& place, std::string_view word) {
        if (place) {
            const std::int32_t width = render::text_width(*fonts_, style, word);
            print({place->x + (place->w - width) / 2, place->y + 1}, pointed(place) ? bright : plain, word);
        }
    };
    field(back_rect(), words_.back);
    field(next_rect(), words_.next);
    if (pages_.size() > 1) {
        const std::string number = std::format("{} / {}", page_ + 1, pages_.size());
        print({box.at.x + (kNoticeBoxWidth - render::text_width(*fonts_, style, number)) / 2, turn_rect(true).y + 1},
              plain, number);
    }
}

}  // namespace openmoo2::ui
