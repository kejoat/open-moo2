// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/own_files_screen.hpp"

#include <algorithm>
#include <array>
#include <utility>

#include "metal_list.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/book_buttons.hpp"

namespace openmoo2::ui {
namespace {

// The window on its canvas: wider lines than that are hard to follow from the name to the file.
constexpr std::int32_t kMargin = 8, kPanelTop = 4, kMostPanel = 760;
constexpr std::int32_t kInset = 14;    // from the edge of the dark field to what is read
constexpr std::int32_t kRule = 3;      // height of a line of the frame
constexpr std::int32_t kBeside = 7;    // above and below a text that stands between two lines of the frame
constexpr std::int32_t kTextDown = 4;  // of a line of the list
constexpr std::int32_t kIndent = 14;   // of the lines below a heading
constexpr std::int32_t kColumnGap = 16;
constexpr std::size_t kTextLines = 5;

constexpr TextLook kHeading{.font = 3, .shade = {22, 22, 25}, .body = {41, 41, 44}, .outline = 4};

// The same look in larger letters.
constexpr TextLook sized(TextLook look, bool large) {
    constexpr std::size_t kLarge = 3;
    look.font = large ? kLarge : look.font;
    return look;
}

constexpr std::array<Bilingual, 2> kTitles{
    {{"Own music and sounds", "Eigene Musik und Töne"}, {"Own pictures", "Eigene Bilder"}}};

}  // namespace

render::Rect OwnFilesLayout::row(std::size_t visible_row) const noexcept {
    return {rows.x, rows.y + static_cast<std::int32_t>(visible_row) * pitch, rows.w, pitch};
}

OwnFilesLayout own_files_layout(render::Size canvas, bool large_letters) {
    OwnFilesLayout l;
    if (large_letters) {
        constexpr std::int32_t kLargePitch = 22, kLargeTextPitch = 18;
        l.pitch = kLargePitch;
        l.text_pitch = kLargeTextPitch;
    }
    const std::int32_t width = std::min(canvas.w - 2 * kMargin, kMostPanel);
    l.panel = {{(canvas.w - width) / 2, kPanelTop},
               {width - kMetalPanelSize.w, canvas.h - 2 * kPanelTop - kMetalPanelSize.h}};
    const render::Rect field = l.panel.list();
    const std::int32_t left = field.x + kInset, right = field.x + field.w - kInset;
    // From the top: the sum, a line of the frame, the list.
    l.sum = {left, field.y + kBeside};
    l.upper_rule = l.sum.y + l.text_pitch + kBeside - 3;
    const std::int32_t top = l.upper_rule + kRule + kBeside;
    // From the bottom: the text, the folder above it, a line of the frame.
    l.text_lines = kTextLines;
    const std::int32_t text_height = static_cast<std::int32_t>(l.text_lines) * l.text_pitch;
    l.text = {left, field.y + field.h - kBeside - text_height, right - left, text_height};
    l.folder = {left, l.text.y - l.text_pitch - 3};
    l.lower_rule = l.folder.y - kBeside - kRule;
    l.visible = static_cast<std::size_t>(std::max((l.lower_rule - kBeside - top) / l.pitch, 1));
    const std::int32_t height = static_cast<std::int32_t>(l.visible) * l.pitch;
    l.bar = {right - kScrollBarWidth + kInset / 2, top, kScrollBarWidth, height};
    l.rows = {left, top, l.bar.x - kInset / 2 - left, height};
    const BookButtons buttons = book_buttons(l.panel);
    l.buttons = {buttons.back, buttons.centre, buttons.close};
    return l;
}

OwnFilesScreen::OwnFilesScreen(std::shared_ptr<const MetalArt> art, OwnFilesPage page, Language language, Source source)
    : art_(std::move(art)),
      page_(page),
      language_(language),
      source_(std::move(source)),
      large_(access_look().large_boxes),
      layout_(own_files_layout(kScreenSize, large_)),
      scroller_(layout_.bar, layout_.visible),
      buttons_(layout_.buttons) {
    take(source_ ? source_(page_, true) : OwnFileList{});
    OPENMOO2_LOG_DEBUG("ui", "own files: page {} with {} lines", static_cast<int>(page_), list_.rows.size());
}

render::Size OwnFilesScreen::largest_canvas() const noexcept {
    constexpr render::Size kLargest{1720, 720};
    return kLargest;
}

void OwnFilesScreen::canvas_changed() {
    place_parts();
}

// Another size of the canvas or of the letters: the same line stays chosen and in sight.
void OwnFilesScreen::place_parts() {
    layout_ = own_files_layout(frame_size(), large_);
    buttons_ = ButtonRow{layout_.buttons};
    scroller_.set_place(layout_.bar, layout_.visible);
    if (chosen_) {
        scroller_.show(*chosen_);
    }
}

// The language and the size of the letters can be changed over this window (F10).
void OwnFilesScreen::look_at_access() {
    if (large_ != access_look().large_boxes) {
        large_ = !large_;
        place_parts();
    }
    if (shown_language_ != language_) {
        shown_language_ = language_;
        if (source_) {
            take(source_(page_, false));
        }
    }
}

// Other lines: the place in the list stays as far as there is one.
void OwnFilesScreen::take(OwnFileList list) {
    list_ = std::move(list);
    scroller_.set_total(list_.rows.size());
    const std::size_t wanted = chosen_.value_or(0);
    chosen_.reset();
    const auto can = [this](std::size_t i) { return list_.rows[i].kind != OwnFileRow::Kind::heading; };
    for (std::size_t i = wanted; i < list_.rows.size() && !chosen_; ++i) {
        chosen_ = can(i) ? std::optional{i} : std::nullopt;
    }
    for (std::size_t i = std::min(wanted, list_.rows.size()); i-- > 0 && !chosen_;) {
        chosen_ = can(i) ? std::optional{i} : std::nullopt;
    }
    if (chosen_) {
        choose(*chosen_);
    }
}

void OwnFilesScreen::choose(std::size_t row) {
    chosen_ = row;
    if (row > 0 && list_.rows[row - 1].kind == OwnFileRow::Kind::heading) {
        scroller_.show(row - 1);  // the name of its group comes into sight with it
    }
    scroller_.show(row);
}

// Moves the chosen line, past the headings.
void OwnFilesScreen::step(std::int32_t lines) {
    if (!chosen_) {
        return;
    }
    const auto count = static_cast<std::int32_t>(list_.rows.size());
    const std::int32_t way = lines < 0 ? -1 : 1;
    std::int32_t at = std::clamp(static_cast<std::int32_t>(*chosen_) + lines, 0, count - 1);
    const auto heading = [this](std::int32_t i) {
        return list_.rows[static_cast<std::size_t>(i)].kind == OwnFileRow::Kind::heading;
    };
    while (at >= 0 && at < count && heading(at)) {
        at += way;
    }
    if (at < 0 || at >= count) {  // nothing behind it: the last one on the way there
        at = std::clamp(at, 0, count - 1);
        while (heading(at)) {
            at -= way;
        }
    }
    choose(static_cast<std::size_t>(at));
}

Transition OwnFilesScreen::read_all() const {
    return cut_ && read_ && chosen_ ? read_(list_.rows[*chosen_].title, list_.rows[*chosen_].text) : Transition::stay();
}

Transition OwnFilesScreen::press(std::size_t button) {
    switch (button) {
        case 0:
            page_ = page_ == OwnFilesPage::sounds ? OwnFilesPage::pictures : OwnFilesPage::sounds;
            chosen_.reset();
            scroller_.scroll_to(0);
            take(source_ ? source_(page_, true) : OwnFileList{});
            break;
        case 1:
            take(source_ ? source_(page_, true) : OwnFileList{});
            break;
        default:
            return Transition::pop();
    }
    return Transition::stay();
}

// Arrows and pages walk through the list, Tab shows the other page, L looks again, R and Enter open a long text, Escape
// closes.
Transition OwnFilesScreen::key(const InputEvent& e) {
    const auto page = static_cast<std::int32_t>(layout_.visible) - 1;
    const auto all = static_cast<std::int32_t>(list_.rows.size());
    switch (e.key) {
        case Key::escape:
            return Transition::pop();
        case Key::enter:
            return read_all();
        case Key::up:
            step(-1);
            break;
        case Key::down:
            step(1);
            break;
        case Key::page_up:
            step(-page);
            break;
        case Key::page_down:
        case Key::space:
            step(page);
            break;
        case Key::home:
            step(-all);
            break;
        case Key::end:
            step(all);
            break;
        case Key::tab:
            return e.repeat ? Transition::stay() : press(0);
        case Key::character:
            if (e.character == 'r') {
                return read_all();
            }
            if (e.character == 'l' && !e.repeat) {
                return press(1);
            }
            break;
        default:
            break;
    }
    return Transition::stay();
}

std::optional<std::size_t> OwnFilesScreen::row_at(render::Point at) const noexcept {
    for (std::size_t v = 0; v < layout_.visible; ++v) {
        const std::size_t i = scroller_.first() + v;
        if (i < list_.rows.size() && list_.rows[i].kind != OwnFileRow::Kind::heading && layout_.row(v).contains(at)) {
            return i;
        }
    }
    return std::nullopt;
}

Transition OwnFilesScreen::handle(const InputEvent& e) {
    look_at_access();
    if (e.type == InputEvent::Type::key_down) {
        return key(e);
    }
    const bool button_held = buttons_.active();
    if (const auto clicked = buttons_.handle(e)) {
        return press(*clicked);
    }
    if (button_held || buttons_.active() || scroller_.handle(e) || e.type != InputEvent::Type::mouse_down) {
        return Transition::stay();
    }
    // A right click leaves, and so does a click beside the window, as with the other dialogs.
    if (e.button == MouseButton::right || (e.button == MouseButton::left && !layout_.panel.rect().contains(e.pos))) {
        return Transition::pop();
    }
    if (e.button == MouseButton::left) {
        if (cut_ && layout_.text.contains(e.pos)) {
            return read_all();
        }
        if (const auto row = row_at(e.pos)) {
            choose(*row);
        }
    }
    return Transition::stay();
}

ClickSound OwnFilesScreen::click_sound(render::Point at) const {
    if (buttons_.at(at)) {
        return ClickSound::button;
    }
    const bool field = row_at(at).has_value() || (scroller_.scrolls() && scroller_.bar().contains(at)) ||
                       (cut_ && layout_.text.contains(at));
    return field ? ClickSound::field : ClickSound::none;
}

MarkFields OwnFilesScreen::mark_fields() const {
    MarkFields out;
    out.light = MarkLight::orange;
    if (chosen_ && *chosen_ >= scroller_.first() && *chosen_ - scroller_.first() < scroller_.visible()) {
        out.chosen = metal_line(layout_.panel, layout_.row(*chosen_ - scroller_.first()), &scroller_);
    }
    return out;
}

// The visible lines: a name at the left, its file at the right.
void OwnFilesScreen::draw_rows(NativePainter& painter) const {
    for (std::size_t v = 0; v < layout_.visible && scroller_.first() + v < list_.rows.size(); ++v) {
        const std::size_t i = scroller_.first() + v;
        const OwnFileRow& row = list_.rows[i];
        const render::Rect r = layout_.row(v);
        const std::int32_t y = r.y + kTextDown;
        const bool heading = row.kind == OwnFileRow::Kind::heading;
        const bool dim = row.kind == OwnFileRow::Kind::game;
        const TextLook name = heading        ? kHeading
                              : chosen_ == i ? sized(metal_list::kLit, large_)
                              : dim          ? sized(metal_list::kDim, large_)
                                             : sized(metal_list::kLabel, large_);
        const TextLook side = sized(chosen_ == i ? metal_list::kLit : metal_list::kDim, large_);
        const std::int32_t left = r.x + (heading ? 0 : kIndent), right = r.x + r.w;
        // The file may take half of the line, the name has the rest.
        const std::string file = shortened(painter, side, row.side, (right - left - kColumnGap) / 2);
        const std::int32_t taken =
            file.empty() ? 0 : painter.text(side, {right, y}, file, TextPlace::right) + kColumnGap;
        painter.text(name, {left, y - (heading && !large_ ? 1 : 0)},
                     shortened(painter, name, row.title, right - taken - left));
    }
}

// What there is to say about the chosen line. One that is too long says so in its last line.
void OwnFilesScreen::draw_text(NativePainter& painter) {
    cut_ = false;
    if (!chosen_) {
        return;
    }
    const TextLook look = sized(metal_list::kLabel, large_);
    const render::Rect& room = layout_.text;
    const auto at = [&](std::size_t i) {
        return render::Point{room.x, room.y + static_cast<std::int32_t>(i) * layout_.text_pitch};
    };
    auto lines = wrap_paragraphs(painter, look, list_.rows[*chosen_].text, room.w);
    cut_ = lines.size() > layout_.text_lines;
    if (cut_) {
        lines.resize(layout_.text_lines - 1);
        std::string& last = lines.back();
        while (!last.empty() && painter.line_width(look, last + " ...") > room.w) {
            last.pop_back();
        }
        last += " ...";
        constexpr Bilingual kMore{"Click here or press R to read all of it.",
                                  "Ein Klick hier oder die Taste R zeigt alles."};
        painter.text(sized(metal_list::kHint, large_), at(layout_.text_lines - 1), kMore.in(language_));
    }
    for (std::size_t i = 0; i < lines.size(); ++i) {
        painter.line(look, at(i), lines[i]);
    }
}

void OwnFilesScreen::draw(Surface& surface) {
    look_at_access();
    if (!art_) {
        return;
    }
    surface.clear_clip();
    const MetalArt& art = *art_;
    NativePainter painter(surface, art.palette, art.fonts.get());
    draw_metal_panel(painter, art, layout_.panel, kTitles.at(static_cast<std::size_t>(page_)).in(language_), 0);
    draw_metal_rule(painter, art, layout_.panel, layout_.upper_rule);
    draw_metal_rule(painter, art, layout_.panel, layout_.lower_rule);
    const TextLook label = sized(metal_list::kLabel, large_), dim = sized(metal_list::kDim, large_);
    painter.text(label, layout_.sum, shortened(painter, label, list_.sum, layout_.text.w));
    draw_rows(painter);
    if (scroller_.scrolls()) {
        draw_scroll_bar(surface, art.scroll, scroller_);
    }
    painter.text(dim, layout_.folder, tail_fitting(painter, dim, list_.folder, layout_.text.w));
    draw_text(painter);
    const std::array<Bilingual, kOwnFilesButtons> words{
        {page_ == OwnFilesPage::sounds ? Bilingual{"Pictures", "Bilder"} : Bilingual{"Sounds", "Töne"},
         {"Look again", "Neu suchen"},
         {"Close", "Schließen"}}};
    for (std::size_t b = 0; b < words.size(); ++b) {
        draw_socket(painter, art, buttons_.rect(b));
        draw_button(painter, art.button, buttons_.rect(b), words[b].in(language_), buttons_.held() == b, true);
    }
}

}  // namespace openmoo2::ui
