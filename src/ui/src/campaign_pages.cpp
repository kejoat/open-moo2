// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/campaign_pages.hpp"

#include <algorithm>
#include <format>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/render/scaling.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/box_zoom.hpp"
#include "openmoo2/ui/console_frame.hpp"

namespace openmoo2::ui {
namespace {

// Distances, in pixels: the same everywhere, so nothing comes near an edge.
constexpr std::int32_t kEdge = 14, kTopSpace = 9, kPitch = 15, kPieceGap = 12;
constexpr std::int32_t kLargePitch = 18;   // with the larger letters, as in the window of the goals
constexpr std::int32_t kSmallest = -3;     // pieces of its height the box can be lower than the original's dialog
constexpr std::int32_t kResultPieces = 3;  // the page after a map is as wide as the list of the campaigns
constexpr std::int32_t kMostPieces = 10;   // the card gets no wider: a line must stay one line for the eye
constexpr std::int32_t kAround = 16;       // free between the card and the edge of the picture, at least
constexpr std::int32_t kMedalRoom = 16;    // the star and the space before its word
constexpr std::int32_t kResultHead = 25;   // rows of the heads
constexpr std::int32_t kCardHead = 42, kWayRows = 62;

// The looks of the original's settings dialog, and lighter ones for what is counted.
constexpr TextLook metal_look(std::size_t font, formats::Vga6 shade, formats::Vga6 body) {
    return {.font = font, .shade = shade, .body = body, .outline = 4, .shade_outline = shade, .hspace = 1};
}
constexpr TextLook kLabel = metal_look(2, {15, 5, 0}, {63, 34, 0});
constexpr TextLook kValue = metal_look(2, {12, 13, 15}, {54, 56, 60});
constexpr TextLook kHead = metal_look(2, {10, 10, 12}, {41, 41, 44});
constexpr TextLook kQuiet = metal_look(2, {8, 8, 9}, {34, 34, 36});
constexpr TextLook kGood = metal_look(2, {2, 11, 2}, {22, 46, 18});
constexpr TextLook kBad = metal_look(2, {14, 4, 3}, {60, 26, 18});
constexpr TextLook kTitle = metal_look(3, {12, 13, 15}, {58, 59, 62});
constexpr TextLook kPoints = metal_look(4, {20, 9, 0}, {63, 46, 12});

// Our own star, eleven pixels wide: `#` its light half, `+` its dark one.
constexpr std::int32_t kStarSize = 11;
constexpr std::array<std::string_view, 11> kStar{".....#.....", ".....#.....", "....###....", "....###....",
                                                 "#######++++", ".######+++.", "..####+++..", "..####+++..",
                                                 ".####.++++.", ".##.....++.", "..........."};
struct MedalColours {
    formats::Vga6 light{}, dark{};
};
constexpr std::array<MedalColours, 4> kMedalColours{
    {{}, {{52, 29, 14}, {31, 15, 6}}, {{58, 59, 62}, {33, 35, 40}}, {{63, 54, 14}, {44, 29, 2}}}};

void draw_medal(NativePainter& painter, render::Point at, MedalSign medal) {
    const MedalColours& colours = kMedalColours.at(static_cast<std::size_t>(medal));
    render::Framebuffer8& pixels = painter.surface().pixels();
    for (std::int32_t y = 0; y < kStarSize; ++y) {
        for (std::int32_t x = 0; x < kStarSize; ++x) {
            const char c = kStar.at(static_cast<std::size_t>(y)).at(static_cast<std::size_t>(x));
            if (c != '.') {
                pixels.fill_rect({at.x + x, at.y + y, 1, 1}, painter.colour(c == '#' ? colours.light : colours.dark));
            }
        }
    }
}

// A small plate of the way through the story.
void draw_plate(NativePainter& painter, render::Rect r, formats::Vga6 ground, formats::Vga6 edge) {
    render::Framebuffer8& pixels = painter.surface().pixels();
    pixels.fill_rect({r.x + 1, r.y, r.w - 2, r.h}, painter.colour(edge));
    pixels.fill_rect({r.x, r.y + 1, r.w, r.h - 2}, painter.colour(edge));
    pixels.fill_rect({r.x + 1, r.y + 1, r.w - 2, r.h - 2}, painter.colour(ground));
}

std::string joined(const std::vector<PageFact>& facts) {
    std::string out;
    for (const PageFact& f : facts) {
        out += std::format("{}: {}\n", f.label, f.value);
    }
    return out;
}

}  // namespace

// ---- what both have in common ----

CampaignPage::CampaignPage(std::shared_ptr<const MetalArt> art, std::array<std::string, 2> buttons, Hooks hooks,
                           std::size_t escape)
    : art_(std::move(art)),
      words_(std::move(buttons)),
      hooks_(std::move(hooks)),
      escape_(escape),
      scroller_({}, 1),
      buttons_(std::vector<render::Rect>(words_[1].empty() ? std::size_t{1} : std::size_t{2})) {
    panel_ = {{}, {kResultPieces * kMetalPieceWidth, 0}};  // until the first picture knows how much there is to say
    panel_.at = {(kScreenSize.w - panel_.rect().w) / 2, (kScreenSize.h - panel_.rect().h) / 2};
    place_buttons();
}

void CampaignPage::place_buttons() {
    constexpr std::int32_t kButton = 170, kApart = 103;
    const std::int32_t middle = panel_.rect().w / 2;
    for (std::size_t i = 0; i < buttons_.count(); ++i) {
        const std::int32_t at = buttons_.count() == 1 ? middle : i == 0 ? middle - kApart : middle + kApart;
        buttons_.move(i, panel_.button(at, kButton));
    }
}

Transition CampaignPage::press(std::size_t button) const {
    const auto& hook = button == 0 ? hooks_.go : hooks_.other;
    OPENMOO2_LOG_DEBUG("ui", "{}: button {} pressed", name(), button);
    return hook ? hook() : Transition::pop();
}

Transition CampaignPage::tick() {
    rest_ = std::max(rest_ - 1, 0);
    return Transition::stay();
}

// The light stands on a button: Enter and Space press it, Tab, Left and Right move it where there are two. Escape
// presses the one that leaves. Up, Down and the pages turn the lines.
Transition CampaignPage::handle(const InputEvent& e) {
    const auto page = static_cast<std::int32_t>(std::max<std::size_t>(scroller_.visible(), 2)) - 1;
    if (e.type == InputEvent::Type::key_down) {
        switch (e.key) {
            case Key::enter:
            case Key::space:
                return press(chosen_);
            case Key::tab:
                chosen_ = (chosen_ + 1) % buttons_.count();
                break;
            case Key::left:
                chosen_ = 0;
                break;
            case Key::right:
                chosen_ = buttons_.count() - 1;
                break;
            case Key::escape:
                return press(escape_);
            case Key::up:
                scroller_.scroll_by(-1);
                break;
            case Key::down:
                scroller_.scroll_by(1);
                break;
            case Key::page_up:
                scroller_.scroll_by(-page);
                break;
            case Key::page_down:
                scroller_.scroll_by(page);
                break;
            default:
                break;
        }
        return Transition::stay();
    }
    if (rest_ > 0 && e.type == InputEvent::Type::mouse_down) {
        return Transition::stay();
    }
    const bool held = buttons_.active();
    if (const auto clicked = buttons_.handle(e)) {
        return press(*clicked);
    }
    if (held || buttons_.active() || scroller_.handle(e) || e.type != InputEvent::Type::mouse_down) {
        return Transition::stay();
    }
    return any_click_ && buttons_.count() == 1 ? press(0) : Transition::stay();
}

MarkFields CampaignPage::mark_fields() const {
    MarkFields out;
    out.light = MarkLight::orange;
    if (buttons_.count() > 1) {
        out.chosen = buttons_.rect(chosen_);
    }
    return out;
}

ClickSound CampaignPage::click_sound(render::Point at) const {
    if (buttons_.at(at)) {
        return ClickSound::button;
    }
    return scroller_.scrolls() && scroller_.bar().contains(at) ? ClickSound::field : ClickSound::none;
}

std::int32_t CampaignPage::text_left() const noexcept {
    return panel_.list().x + kEdge;
}

std::int32_t CampaignPage::text_width() const noexcept {
    return panel_.list().w - 2 * kEdge;
}

void CampaignPage::arrange(NativePainter& painter, std::int32_t pieces_wide, std::int32_t head) {
    const bool larger = access_look().large_boxes;
    if (std::exchange(arranged_, true) && larger == larger_boxes_) {
        return;
    }
    larger_boxes_ = larger;
    head_ = head;
    large_ = false;
    const render::Size room = wide() ? render::Size{canvas_width(), canvas_height()} : kScreenSize;
    lay_out(painter, pieces_wide, room);
    // Where the whole box finds room at twice its size the stack enlarges it; else its letters grow.
    if (larger && grows() && !zoom_for(panel_.rect(), on_boxes() ? box_scale().picture : whole_picture())) {
        large_ = true;
        lay_out(painter, pieces_wide, room);
    }
}

// The lines, and a box as high as they need.
void CampaignPage::lay_out(const NativePainter& painter, std::int32_t pieces_wide, render::Size room) {
    panel_ = {{}, {pieces_wide * kMetalPieceWidth, kSmallest * kMetalPieceHeight}};
    lines_ = lines_of(painter, text_width());
    const auto rows = [&] { return std::max(panel_.list().h - 2 * kTopSpace - head_, pitch()) / pitch(); };
    const auto enough = [&] { return static_cast<std::size_t>(rows()) >= lines_.size(); };
    while (!enough() && panel_.rect().h + kMetalPieceHeight <= room.h - 2 * kAround) {
        panel_.extra.h += kMetalPieceHeight;
    }
    if (!enough()) {  // the bar takes some columns
        lines_ = lines_of(painter, text_width() - kScrollBarWidth);
    }
    panel_.at = {(room.w - panel_.rect().w) / 2, (room.h - panel_.rect().h) / 2};
    const render::Rect list = panel_.list();
    const std::int32_t top = list.y + kTopSpace + head_ - 3;
    scroller_.set_place({list.x + list.w - kScrollBarWidth - 2, top, kScrollBarWidth, list.y + list.h - 4 - top},
                        static_cast<std::size_t>(rows()));
    scroller_.set_total(lines_.size());
    place_buttons();
}

std::int32_t CampaignPage::pitch() const noexcept {
    return large_ ? kLargePitch : kPitch;
}

// The colours of a piece; its letters are those of the next larger font where the page has grown.
TextLook CampaignPage::look_of(Piece::Look look) const noexcept {
    const auto grown = [this](TextLook how) {
        how.font = large_ ? 3 : how.font;
        return how;
    };
    switch (look) {
        case Piece::Look::label:
            return grown(kLabel);
        case Piece::Look::head:
            return grown(kHead);
        case Piece::Look::quiet:
            return grown(kQuiet);
        case Piece::Look::good:
            return grown(kGood);
        case Piece::Look::bad:
            return grown(kBad);
        case Piece::Look::title:
            return kTitle;
        case Piece::Look::value:
            break;
    }
    return grown(kValue);
}

std::int32_t CampaignPage::write(const NativePainter& painter, Piece::Look look, render::Point at,
                                 std::string_view text, TextPlace place, std::int32_t room) {
    const TextLook how = look_of(look);
    const std::string shown = shortened(painter, how, std::string{text}, room);
    const std::int32_t width = painter.text(how, at, shown, place);
    const std::int32_t left = place == TextPlace::right    ? at.x - width
                              : place == TextPlace::centre ? at.x - width / 2
                                                           : at.x;
    drawn_.push_back({{left, at.y, width, pitch()}, shown});
    return width;
}

void CampaignPage::add_gap(std::vector<Line>& to) {
    if (!to.empty() && !to.back().pieces.empty()) {
        to.emplace_back();
    }
}

void CampaignPage::add_text(const NativePainter& painter, std::vector<Line>& to, Piece::Look look,
                            std::string_view text, std::int32_t x, std::int32_t width) const {
    for (const std::string& line : wrap_paragraphs(painter, look_of(look), text, width - x, true)) {
        to.push_back({.pieces = {{.look = look, .x = x, .room = width - x, .text = line, .wrapped = true}}});
    }
}

void CampaignPage::add_facts(const NativePainter& painter, std::vector<Line>& to, const std::vector<PageFact>& facts,
                             std::int32_t width, std::size_t columns) const {
    constexpr std::int32_t kBetween = 28, kWidest = 270;
    const auto across = static_cast<std::int32_t>(columns);
    const std::int32_t column = large_ ? width : std::min((width - (across - 1) * kBetween) / across, kWidest);
    const std::size_t rows = (facts.size() + columns - 1) / columns;
    for (std::size_t row = 0; row < rows; ++row) {
        Line line;
        for (std::size_t c = 0; c < columns && c * rows + row < facts.size(); ++c) {  // read from above to below
            const PageFact& f = facts[c * rows + row];
            const std::int32_t x = static_cast<std::int32_t>(c) * (column + kBetween);
            const std::int32_t medal = f.medal == MedalSign::none ? 0 : kMedalRoom;
            const std::int32_t value = std::min(painter.width(look_of(Piece::Look::value), f.value) + medal, column);
            line.pieces.push_back(
                {.look = Piece::Look::label, .x = x, .room = column - value - kPieceGap, .text = f.label});
            line.pieces.push_back({.look = Piece::Look::value,
                                   .x = x + column,
                                   .room = column,
                                   .right = true,
                                   .text = f.value,
                                   .medal = f.medal});
        }
        to.push_back(std::move(line));
    }
}

void CampaignPage::draw_box(NativePainter& painter, Surface& surface, std::string_view title) {
    drawn_.clear();
    draw_metal_panel(painter, *art_, panel_, title, 0);
    const render::Rect list = panel_.list();
    const std::int32_t left = text_left(), top = list.y + kTopSpace + head_;
    for (std::size_t v = 0; v < scroller_.visible() && scroller_.first() + v < lines_.size(); ++v) {
        const Line& line = lines_[scroller_.first() + v];
        const std::int32_t y = top + static_cast<std::int32_t>(v) * pitch();
        if (line.rule) {
            const std::int32_t right = list.x + list.w - kEdge - (scroller_.scrolls() ? kScrollBarWidth : 0);
            surface.pixels().fill_rect({left, y - 2, right - left, 1}, painter.colour({24, 24, 27}));
        }
        for (const Piece& p : line.pieces) {
            const std::int32_t medal = p.medal == MedalSign::none ? 0 : kMedalRoom;
            std::int32_t star = left + p.x;
            if (p.wrapped) {
                painter.line(look_of(p.look), {star, y + 1}, p.text);
                drawn_.push_back({{star, y + 1, painter.line_width(look_of(p.look), p.text), pitch()}, p.text});
            } else if (p.right) {
                const std::int32_t w =
                    write(painter, p.look, {left + p.x, y + 1}, p.text, TextPlace::right, p.room - medal);
                star -= w + kMedalRoom;
            } else {
                (void)write(painter, p.look, {left + p.x + medal, y + 1}, p.text, TextPlace::left, p.room - medal);
            }
            if (medal > 0) {
                draw_medal(painter, {star, y + (pitch() - kPitch) / 2}, p.medal);
            }
        }
    }
    draw_scroll_bar(surface, art_->scroll, scroller_);
    for (std::size_t i = 0; i < buttons_.count(); ++i) {
        draw_socket(painter, *art_, buttons_.rect(i));
        draw_button(painter, art_->button, buttons_.rect(i), words_.at(i), buttons_.held() == i, true);
    }
}

// ---- the page after a map ----

CampaignResultScreen::CampaignResultScreen(std::shared_ptr<const MetalArt> art, CampaignResultPage page, Hooks hooks)
    : CampaignPage(std::move(art), {page.go, page.leave}, std::move(hooks),
                   page.leave.empty() ? std::size_t{0} : std::size_t{1}),
      page_(std::move(page)) {
    any_click_ = true;
    OPENMOO2_LOG_DEBUG("ui", "campaign: the page after a map opens with {} goals and {} numbers", page_.goals.size(),
                       page_.facts.size());
}

std::vector<CampaignPage::Line> CampaignResultScreen::lines_of(const NativePainter& painter, std::int32_t width) {
    std::vector<Line> out;
    for (const std::string& why : page_.why) {
        add_text(painter, out, Piece::Look::bad, why, 0, width);
    }
    if (!page_.goals.empty()) {
        add_gap(out);
    }
    for (const CampaignResultPage::Goal& g : page_.goals) {
        using State = CampaignResultPage::Goal::State;
        const Piece::Look look = g.state == State::reached  ? Piece::Look::good
                                 : g.state == State::missed ? Piece::Look::bad
                                                            : Piece::Look::quiet;
        const std::size_t first = out.size();
        const std::int32_t word = painter.width(look_of(Piece::Look::value), g.word);
        add_text(painter, out, Piece::Look::value, g.text, 0, width - word - 2 * kPieceGap);
        if (out.size() > first) {
            out[first].pieces.push_back(
                {.look = look, .x = width, .room = word + kPieceGap, .right = true, .text = g.word});
        }
    }
    if (!page_.facts.empty()) {
        add_gap(out);
        add_facts(painter, out, page_.facts, width, large() ? 1 : 2);
    }
    if (!page_.along.empty()) {
        add_gap(out);
        add_text(painter, out, Piece::Look::value, page_.along, 0, width);
    }
    for (const std::string& line : page_.lines) {
        add_gap(out);
        add_text(painter, out, Piece::Look::good, line, 0, width);
    }
    return out;
}

void CampaignResultScreen::draw(Surface& surface) {
    if (!art_) {
        return;
    }
    surface.clear_clip();
    NativePainter painter(surface, art_->palette, art_->fonts.get());
    arrange(painter, kResultPieces, kResultHead);
    draw_box(painter, surface, page_.title);
    const render::Rect list = panel_.list();
    (void)write(painter, Piece::Look::title, {text_left(), list.y + kTopSpace - 1}, page_.map, TextPlace::left,
                text_width());
    draw_metal_rule(painter, *art_, panel_, list.y + kTopSpace + kResultHead - 9);
}

std::string CampaignResultScreen::words() const {
    std::string out = page_.title + "\n" + page_.map + "\n";
    for (const std::string& why : page_.why) {
        out += why + "\n";
    }
    for (const CampaignResultPage::Goal& g : page_.goals) {
        out += std::format("{} ({})\n", g.text, g.word);
    }
    out += joined(page_.facts) + page_.along + "\n";
    for (const std::string& line : page_.lines) {
        out += line + "\n";
    }
    return out;
}

// ---- the card ----

Expected<std::shared_ptr<const CampaignCardArt>, std::string> load_campaign_card_art(Assets& assets) {
    auto metal = load_metal_art(assets);
    if (!metal) {
        return Unexpected<std::string>{metal.error()};
    }
    auto stars = load_star_map_art(assets);
    if (!stars) {
        return Unexpected<std::string>{stars.error()};
    }
    auto frame = load_console_frame_art(assets);  // whose pointer fits to these colours
    if (!frame) {
        return Unexpected<std::string>{frame.error()};
    }
    auto out = std::make_shared<CampaignCardArt>();
    out->metal = std::move(*metal);
    out->stars = std::move(*stars);
    out->pointer_images = (*frame)->pointer_images;
    return std::shared_ptr<const CampaignCardArt>{std::move(out)};
}

CampaignCardScreen::CampaignCardScreen(std::shared_ptr<const CampaignCardArt> art, CampaignCardPage page, Hooks hooks)
    : CampaignPage(art ? art->metal : nullptr, {page.done, page.again}, std::move(hooks), 0),
      all_(std::move(art)),
      page_(std::move(page)) {
    OPENMOO2_LOG_DEBUG("ui", "campaign: the card opens with {} maps and {} columns", page_.rows.size(),
                       page_.columns.size());
}

render::Size CampaignCardScreen::largest_canvas() const noexcept {
    constexpr std::int32_t kAnyHeight = 1 << 14;
    return {render::kMaxWideWidth, kAnyHeight};
}

// The table: the name of the map, then what there is a column for and room.
void CampaignCardScreen::add_table(const NativePainter& painter, std::vector<Line>& to, std::int32_t width) {
    constexpr std::int32_t kBetween = 16, kCloser = 12, kWiderAtMost = 30, kMapAtLeast = 140, kMapEnough = 260;
    std::vector<std::int32_t> wide(page_.columns.size());
    for (std::size_t c = 0; c < wide.size(); ++c) {
        wide[c] = painter.width(kLabel, page_.columns[c].head);
        const auto fit = [&](const CampaignCardPage::Row& row, const TextLook& look) {
            if (c < row.cells.size()) {
                const bool medal = page_.columns[c].medals && !row.cells[c].empty();
                wide[c] = std::max(wide[c], painter.width(look, row.cells[c]) + (medal ? kMedalRoom : 0));
            }
        };
        for (const CampaignCardPage::Row& row : page_.rows) {
            fit(row, kValue);
        }
        fit(page_.sums, kLabel);
    }
    std::int32_t between = kBetween;
    std::vector<std::size_t> shown;
    const auto taken = [&] {
        std::int32_t sum = 0;
        for (const std::size_t c : shown) {
            sum += wide[c] + between;
        }
        return sum;
    };
    const auto choose = [&](std::int32_t apart) {
        between = apart;
        shown.clear();
        for (std::size_t c = 0; c < wide.size(); ++c) {
            shown.push_back(c);
        }
        while (!shown.empty() && width - taken() < kMapAtLeast) {
            shown.erase(std::ranges::max_element(shown, {}, [&](std::size_t c) { return page_.columns[c].rank; }));
        }
        return shown.size();
    };
    // A little closer together only where that saves a column: long German heads in a narrow window.
    if (const std::size_t closer = choose(kCloser); choose(kBetween) < closer) {
        (void)choose(kCloser);
    }
    columns_shown_ = shown.size();
    // Where there is much room the columns stand further apart, so the eye finds the way from a name to its numbers.
    const auto count = static_cast<std::int32_t>(shown.size());
    const std::int32_t wider =
        count == 0 ? 0 : std::clamp((width - taken() - kMapEnough) / count, std::int32_t{0}, kWiderAtMost);
    const std::int32_t map = width - taken() - wider * count;
    const auto line = [&](const CampaignCardPage::Row& row, Piece::Look name, Piece::Look cell, bool rule) {
        Line out{.pieces = {{.look = name, .x = 0, .room = map, .text = row.map}}, .rule = rule};
        std::int32_t x = map;
        for (const std::size_t c : shown) {
            x += between + wider;
            if (c < row.cells.size() && !row.cells[c].empty()) {
                const bool medals = page_.columns[c].medals;
                out.pieces.push_back({.look = cell,
                                      .x = medals ? x : x + wide[c],
                                      .room = wide[c] + between / 2,
                                      .right = !medals,
                                      .text = row.cells[c],
                                      .medal = medals ? row.medal : MedalSign::none});
            }
            x += wide[c];
        }
        to.push_back(std::move(out));
    };
    CampaignCardPage::Row head{.map = page_.map_head};
    for (const CampaignCardPage::Column& c : page_.columns) {
        head.cells.push_back(c.head);
    }
    line(head, Piece::Look::head, Piece::Look::head, false);
    for (std::size_t i = 0; i < page_.rows.size(); ++i) {
        line(page_.rows[i], Piece::Look::value, Piece::Look::value, i == 0);
    }
    if (!page_.sums.cells.empty()) {
        line(page_.sums, Piece::Look::label, Piece::Look::label, true);
    }
}

std::vector<CampaignPage::Line> CampaignCardScreen::lines_of(const NativePainter& painter, std::int32_t width) {
    std::vector<Line> out;
    if (!page_.rows.empty()) {
        add_table(painter, out, width);
    }
    std::vector<Line> right;
    constexpr std::int32_t kNumbers = 250, kBetween = 34;
    const std::int32_t at = std::min(kNumbers, (width - kBetween) / 2) + kBetween;
    if (!page_.with.empty()) {
        right.push_back(
            {.pieces = {{.look = Piece::Look::label, .x = 0, .room = width - at, .text = page_.with_title}}});
        for (const std::string& name : page_.with) {
            add_text(painter, right, Piece::Look::value, name, 0, width - at);
        }
    }
    for (const std::string& line : page_.lines) {
        add_gap(right);
        add_text(painter, right, Piece::Look::good, line, 0, width - at);
    }
    std::vector<Line> left;
    add_facts(painter, left, page_.facts, right.empty() ? width : at - kBetween,
              right.empty() ? std::size_t{2} : std::size_t{1});
    if (!left.empty() || !right.empty()) {
        add_gap(out);
    }
    for (std::size_t i = 0; i < std::max(left.size(), right.size()); ++i) {
        Line line;
        if (i < left.size()) {
            line = std::move(left[i]);
        }
        if (i < right.size()) {
            for (Piece& p : right[i].pieces) {
                p.x += at;
                line.pieces.push_back(std::move(p));
            }
        }
        out.push_back(std::move(line));
    }
    return out;
}

// Campaign and ending at the left, rank and points at the right; below them the way.
void CampaignCardScreen::draw_head(NativePainter& painter) {
    const render::Rect list = panel_.list();
    const std::int32_t left = text_left(), right = left + text_width(), top = list.y + kTopSpace;
    const std::int32_t points = page_.points.empty() ? 0 : painter.width(kPoints, page_.points);
    const std::int32_t half = page_.points.empty() ? text_width() : (text_width() - points - 3 * kPieceGap) / 2;
    (void)write(painter, Piece::Look::label, {left, top}, page_.campaign, TextPlace::left, half);
    (void)write(painter, Piece::Look::title, {left, top + 15}, page_.ending, TextPlace::left, half);
    if (!page_.points.empty()) {
        painter.text(kPoints, {right, top + 6}, page_.points, TextPlace::right);
        const std::int32_t beside = right - points - kPieceGap;
        (void)write(painter, Piece::Look::title, {beside, top}, page_.rank, TextPlace::right, half);
        (void)write(painter, Piece::Look::quiet, {beside, top + 17}, page_.points_about, TextPlace::right, half);
    }
    draw_metal_rule(painter, *art_, panel_, top + kCardHead - 9);

    const std::int32_t way = top + kCardHead;
    const std::int32_t word =
        write(painter, Piece::Look::label, {left, way}, page_.way_title, TextPlace::left, text_width() / 2);
    (void)write(painter, Piece::Look::quiet, {right, way}, page_.unseen, TextPlace::right,
                text_width() - word - 2 * kPieceGap);
    draw_metal_rule(painter, *art_, panel_, way + kWayRows - 9);
    if (page_.way.empty()) {
        return;
    }
    constexpr std::int32_t kPlateHeight = 15, kPlateWidth = 24, kFarthest = 72, kNearest = 38, kLower = 20;
    constexpr formats::Vga6 kGround{3, 5, 12}, kPlateEdge{24, 27, 36}, kLine{16, 24, 44}, kLastGround{8, 12, 36},
        kUnseenGround{2, 3, 5}, kUnseenEdge{13, 14, 17};
    const auto wide = [&](const CampaignCardPage::Stop& s) {
        return std::max(kPlateWidth, painter.width(kValue, s.sign) + 2 * 8);
    };
    // A very long way shows its last part.
    const std::int32_t room = text_width() - wide(page_.way.back());
    const auto places = static_cast<std::size_t>(std::max(room / kNearest, 1)) + 1;
    const std::size_t from = page_.way.size() > places ? page_.way.size() - places : 0;
    const auto steps = static_cast<std::int32_t>(page_.way.size() - from) - 1;
    const std::int32_t step = steps == 0 ? 0 : std::min(room / steps, kFarthest);
    render::Framebuffer8& pixels = painter.surface().pixels();
    const std::int32_t y = way + 16, middle = y + kPlateHeight / 2;
    for (std::size_t i = from; i < page_.way.size(); ++i) {
        const CampaignCardPage::Stop& stop = page_.way[i];
        const std::int32_t x = left + static_cast<std::int32_t>(i - from) * step;
        const std::int32_t w = wide(stop);
        if (i > from) {
            pixels.fill_rect({x - step + kPlateWidth, middle, step - kPlateWidth, 2}, painter.colour(kLine));
        } else if (from > 0) {
            pixels.fill_rect({x - 8, middle, 8, 2}, painter.colour(kLine));
        }
        if (stop.other) {  // the other way leaves the line halfway before this place
            const render::Rect unseen{x, y + kLower, kPlateWidth, kPlateHeight};
            const std::int32_t branch = i > from ? x - (step - kPlateWidth) / 2 : x - 6;
            pixels.fill_rect({branch, middle, 1, kLower + 1}, painter.colour(kLine));
            pixels.fill_rect({branch, middle + kLower, x - branch, 1}, painter.colour(kLine));
            draw_plate(painter, unseen, kUnseenGround, kUnseenEdge);
            (void)write(painter, Piece::Look::quiet, {unseen.x + unseen.w / 2, unseen.y + 3}, "?", TextPlace::centre,
                        unseen.w);
        }
        draw_plate(painter, {x, y, w, kPlateHeight}, stop.end ? kLastGround : kGround, kPlateEdge);
        (void)write(painter, Piece::Look::value, {x + w / 2, y + 3}, stop.sign, TextPlace::centre, w);
    }
}

void CampaignCardScreen::draw(Surface& surface) {
    if (!all_ || !art_) {
        return;
    }
    surface.clear_clip();
    surface.set_palette(all_->stars.colours);
    surface.set_pointer_images(all_->pointer_images);
    surface.fill(0);
    NativePainter sky(surface, all_->stars.colours, art_->fonts.get());
    draw_star_sky(sky, all_->stars, {0, 0, surface.width(), surface.height()});
    NativePainter painter(surface, art_->palette, art_->fonts.get());
    const std::int32_t most = (surface.width() - 2 * kAround - kMetalPanelSize.w) / kMetalPieceWidth;
    // As wide as its columns need: with a few of them a name and its numbers must not stand too far apart.
    constexpr std::int32_t kWithoutColumns = 4, kFewest = 5;
    constexpr std::size_t kLongWay = 12;
    const std::int32_t wanted =
        page_.way.size() > kLongWay
            ? kMostPieces
            : std::clamp(kWithoutColumns + static_cast<std::int32_t>(page_.columns.size()), kFewest, kMostPieces);
    arrange(painter, std::min(most, wanted), kCardHead + kWayRows);
    draw_box(painter, surface, page_.title);
    draw_head(painter);
}

std::string CampaignCardScreen::words() const {
    std::string out = std::format("{}\n{}\n{}\n{} {} {}\n{}: ", page_.title, page_.campaign, page_.ending, page_.rank,
                                  page_.points, page_.points_about, page_.way_title);
    for (const CampaignCardPage::Stop& s : page_.way) {
        out += s.sign + (s.other ? " ? " : " ");
    }
    out += "\n" + page_.unseen + "\n" + page_.map_head;
    for (const CampaignCardPage::Column& c : page_.columns) {
        out += " | " + c.head;
    }
    out += "\n";
    const auto row = [&](const CampaignCardPage::Row& r) {
        out += r.map;
        for (const std::string& cell : r.cells) {
            out += " | " + cell;
        }
        out += "\n";
    };
    for (const CampaignCardPage::Row& r : page_.rows) {
        row(r);
    }
    if (!page_.sums.cells.empty()) {
        row(page_.sums);
    }
    out += joined(page_.facts);
    for (const std::string& name : page_.with) {
        out += name + "\n";
    }
    for (const std::string& line : page_.lines) {
        out += line + "\n";
    }
    return out;
}

}  // namespace openmoo2::ui
