// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/research_screen.hpp"

#include <algorithm>
#include <format>
#include <iterator>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/guide_places.hpp"
#include "openmoo2/ui/more_overlays.hpp"
#include "openmoo2/ui/units.hpp"

namespace openmoo2::ui {
namespace {

// Archive entries, text numbers and the slot's outline.
constexpr std::string_view kTechSel = "TECHSEL.LBX";
constexpr std::size_t kBackgroundEntry = 14;  // + 1..8 the headers; the advisor dialog's from entry 0
constexpr std::size_t kCancelEntry = 27;
constexpr std::size_t kPlaceholderMessage = 62;      // BILLTEXT.LBX: the "nothing to pick" line
constexpr std::size_t kRepeatableTitleString = 644;  // E strings: the title of a repeatable field
constexpr std::size_t kListTitleMessage = 63;        // BILLTEXT.LBX: follows the branch name; + 1 + branch: the name
constexpr char kListBullet = 0x5E;
constexpr std::int32_t kTimerTicks4 = 13;  // four ticks of the original's 18.2 Hz timer in screen clock ticks
constexpr std::size_t kFirstAppName = 83;  // tech name table: app a is string 83 + a
constexpr std::int32_t kSlotBoxDx = -2;
constexpr std::int32_t kSlotBoxDy = 18;
constexpr std::int32_t kSlotBoxW = 218;
constexpr std::int32_t kSlotBoxH = 82;
constexpr std::int32_t kBracketTopDy = 37;
constexpr std::int32_t kBracketRowDy = 45;
constexpr std::int32_t kBracketLength = 8;

// Numerals of the repeatable fields.
constexpr std::array<std::string_view, 21> kRoman{"",    "I",    "II",  "III",  "IV",    "V",   "VI",
                                                  "VII", "VIII", "IX",  "X",    "XI",    "XII", "XIII",
                                                  "XIV", "XV",   "XVI", "XVII", "XVIII", "XIX", "XX"};

// A text style with a colour set.
render::TextStyle text_style(std::size_t font, const ResearchColours& colours) {
    render::TextStyle style;
    style.font = font;
    style.colours = colours;
    return style;
}

}  // namespace

std::string_view research_unit_text(unsigned language) noexcept {
    constexpr unsigned kGerman = 1, kItalian = 4;  // only these two differ from the English words in this box
    return research_unit(language == kGerman || language == kItalian ? language : 0);
}

std::string_view research_roman_numeral(std::uint32_t counter) noexcept {
    return counter < kRoman.size() ? kRoman[counter] : std::string_view{};
}

// The place of a line for the mark, from the slot's origin: the text with room round it.
constexpr std::int32_t kMarkLineDx = 7, kMarkLineDy = 39, kMarkLineWidth = 206, kMarkLineGap = 3;

render::Rect research_slot_box(render::Point origin) noexcept {
    return {origin.x + kSlotBoxDx, origin.y + kSlotBoxDy, kSlotBoxW, kSlotBoxH};
}

std::size_t research_line_at(render::Point origin, std::size_t lines, render::Point at) noexcept {
    constexpr std::array<std::int32_t, 4> kTop{21, 55, 70, 85},
        kBottom{54, 69, 84, 99};  // the first takes the title in
    for (std::size_t i = 0; i < lines && i < kTop.size(); ++i) {
        if (at.x >= origin.x && at.y >= origin.y + kTop[i] && at.y <= origin.y + kBottom[i]) {
            return i;
        }
    }
    return lines == 0 ? 0 : lines - 1;
}

formats::Vga6 research_pulse(std::uint32_t frame) noexcept {
    // The red part goes up and down in steps of 8; the others follow it from (8, 32, 0) to (40, 63, 8).
    constexpr std::array<std::uint8_t, 8> kRed{9, 17, 25, 33, 39, 31, 23, 15};
    const std::uint64_t step =
        access_look().calm ? 4U : std::uint64_t{frame} * 910 / 6000;  // two timer ticks of 1/18.2 s at 60 Hz
    const std::uint8_t red = kRed[step % kRed.size()];
    const int above = red - 8;
    return {red, static_cast<std::uint8_t>(32 + above * 31 / 32), static_cast<std::uint8_t>(above * 8 / 32)};
}

Expected<std::shared_ptr<const ResearchBoxArt>, std::string> load_research_box_art(
    Assets& assets, const sim::ResearchBoxView& view, std::shared_ptr<const ResearchAdvisorArt> scientist) {
    auto art = std::make_shared<ResearchBoxArt>();
    art->advisor = std::move(scientist);
    const bool advisor = art->advisor != nullptr;
    std::string error;
    const auto fail = [&](const std::string& what) {
        if (error.empty()) {
            error = std::format("research screen: {}", what);
        }
    };
    const auto load = [&](std::string_view archive, std::size_t entry,
                          std::size_t frame) -> std::shared_ptr<const render::Sprite> {
        auto s = assets.sprite(archive, entry, frame);
        if (!s) {
            fail(s.error());
            return nullptr;
        }
        return *s;
    };
    const auto load_palette = [&](std::string_view archive, std::size_t entry) -> std::optional<formats::PalettePart> {
        auto pic = assets.picture(archive, entry);
        if (!pic) {
            fail(pic.error());
            return std::nullopt;
        }
        return (*pic)->palette;
    };
    // Palette, background and the column headers.
    const std::size_t background = advisor ? 0 : kBackgroundEntry;
    art->palette = load_palette(kTechSel, background);
    art->background = load(kTechSel, background, 0);
    for (std::size_t p = 0; p < sim::kResearchColumns; ++p) {
        for (std::size_t f = 0; f < 2; ++f) {
            art->headers[p][f] = load(kTechSel, background + 1 + p, f);
        }
    }
    // The advisor's dialog has no cancel button.
    if (!advisor) {
        for (std::size_t f = 0; f < 2; ++f) {
            art->cancel[f] = load(kTechSel, kCancelEntry, f);
        }
    }
    // List pictures, fonts and names.
    if (auto pictures = load_research_list_pictures(assets, art->mode())) {
        art->list_pictures = std::move(*pictures);
    } else {
        fail(pictures.error());
    }
    if (auto fonts = assets.fonts()) {
        art->fonts = *fonts;
    } else {
        fail(fonts.error());
    }
    auto names = assets.shown_tech_names();
    if (!names) {
        fail(names.error());
    }
    // Texts: field and application names; a repeatable field has its own title and a numeral.
    const std::string_view unit = research_unit_text(assets.language());
    const auto name_of = [&](std::size_t index) -> std::string {
        if (index >= (*names)->size()) {
            fail(std::format("TECHNAME.LBX has {} names, name {} is missing", (*names)->size(), index));
            return {};
        }
        return (*names)->at(index);
    };
    const auto message_of = [&](std::size_t number) -> std::string {
        auto message = assets.language_message("BILLTEXT.LBX", number);
        if (!message) {
            fail(message.error());
            return {};
        }
        return std::move(*message);
    };
    const auto field_name = [&](std::uint8_t field, bool repeatable) -> std::string {
        if (!repeatable) {
            return name_of(field);
        }
        auto strings = assets.e_strings();
        if (!strings) {
            fail(strings.error());
            return {};
        }
        auto title = (*strings)->at(kRepeatableTitleString);
        if (!title) {
            fail(title.error().message);
            return {};
        }
        return std::string{*title};
    };
    const auto app_name = [&](std::uint16_t app, bool repeatable, std::uint32_t number) {
        std::string text = name_of(kFirstAppName + app);
        if (repeatable) {
            text += ' ';
            text += research_roman_numeral(number);
        }
        return text;
    };
    // The slots: cost, title and lines.
    for (std::size_t p = 0; p < sim::kResearchColumns && names; ++p) {
        const sim::ResearchSlot& in = view.slots[p];
        ResearchSlotArt& out = art->slots[p];
        if (!in.present) {
            continue;
        }
        out.present = true;
        out.target = in.target;
        out.all_lines = in.all_lines;
        out.cost = std::format("{} {}", in.remaining, unit);
        out.title = field_name(in.field, in.repeatable);
        for (const sim::ResearchLine& line : in.lines) {
            out.lines.push_back({line.placeholder ? message_of(kPlaceholderMessage)
                                                  : app_name(line.app, in.repeatable, in.repeat_number),
                                 line.bright});
        }
    }
    // The lists behind the column headers.
    for (std::size_t p = 0; p < sim::kResearchColumns && names; ++p) {
        ResearchListArt& list = art->lists[p];
        if (view.columns[p] == 0) {
            continue;
        }
        list.title = message_of(kListTitleMessage + 1 + view.columns[p]) + message_of(kListTitleMessage);
        for (const sim::ResearchListGroup& in : view.lists[p]) {
            ResearchListGroupArt group;
            group.title = field_name(in.field, in.repeatable);
            group.state = in.state;
            group.cost = in.cost;
            for (const sim::ResearchListEntry& entry : in.entries) {
                group.entries.push_back(
                    {kListBullet + app_name(entry.app, in.repeatable, in.repeat_number), entry.app, entry.state});
            }
            list.groups.push_back(std::move(group));
        }
        lay_out_research_list(list);
    }
    if (!error.empty()) {
        return Unexpected<std::string>{error};
    }
    // Right-click help for every application shown.
    if (auto help = load_research_help(assets)) {
        for (std::size_t p = 0; p < sim::kResearchColumns; ++p) {
            for (const sim::ResearchLine& line : view.slots[p].lines) {
                add_research_help(assets, **help, line.app);
            }
            for (const sim::ResearchListGroup& group : view.lists[p]) {
                for (const sim::ResearchListEntry& entry : group.entries) {
                    add_research_help(assets, **help, entry.app);
                }
            }
        }
        art->help = std::move(*help);
    } else {
        OPENMOO2_LOG_WARN("ui", "research screen without the help of the technologies: {}", help.error());
    }
    return std::shared_ptr<const ResearchBoxArt>{std::move(art)};
}

namespace {

// Gives the highlight colour its step of the pulse.
void set_pulse(Surface& surface, std::uint8_t colour, std::uint32_t frame) {
    auto palette = surface.palette();
    palette[colour] = research_pulse(frame);
    surface.set_palette(palette);
}

// The hovered slot: title, cost and current line in the hover colours, the outline and the bracket(s) in the pulsing
// highlight colour.
void draw_slot_highlight(Surface& surface, const ResearchBoxArt& art, const ResearchBoxState& state,
                         const auto& draw_text, const auto& draw_cost) {
    const std::size_t p = *state.slot;
    const ResearchSlotArt& slot = art.slots[p];
    const render::Point o = research_slot_origin(art.mode(), p);
    const ResearchColours& hover = research_colours(art.mode()).hover;
    draw_text(kResearchTitleFont, hover, {o.x, o.y + kResearchTitleDy}, slot.title, kResearchTitleWidth);
    draw_cost(o, hover, slot.cost);
    const std::size_t current = std::min(state.line[p], slot.lines.empty() ? 0 : slot.lines.size() - 1);
    if (!slot.lines.empty()) {
        draw_text(
            kResearchTextFont, hover,
            {o.x + kResearchLineDx, o.y + kResearchLineDy + kResearchLinePitch * static_cast<std::int32_t>(current)},
            slot.lines[current].text, kResearchLineWidth);
    }
    const std::uint8_t c = research_highlight_colour(art.mode());
    set_pulse(surface, c, state.frame);
    render::Framebuffer8& fb = surface.pixels();
    const render::Rect box = research_slot_box(o);
    fb.fill_rect({box.x, box.y, box.w, 1}, c);
    fb.fill_rect({box.x, box.y + box.h - 1, box.w, 1}, c);
    fb.fill_rect({box.x, box.y, 1, box.h}, c);
    fb.fill_rect({box.x + box.w - 1, box.y, 1, box.h}, c);
    if (!state.marks) {
        return;
    }
    const std::size_t first = slot.all_lines ? 0 : current;
    const std::size_t last = slot.all_lines ? slot.lines.size() : current + 1;
    for (std::size_t i = first; i < last && i < slot.lines.size(); ++i) {
        const std::int32_t row = o.y + kBracketRowDy + kResearchLinePitch * static_cast<std::int32_t>(i);
        draw_research_mark(fb, o.x + 1, o.y + kBracketTopDy, row, kBracketLength, c);
    }
}

}  // namespace

void draw_research_box(Surface& surface, const ResearchBoxArt& art, const ResearchBoxState& state) {
    surface.clear_clip();
    if (art.advisor) {
        draw_research_scientist(surface, *art.advisor);
    }
    if (art.palette) {
        surface.apply(*art.palette);
    }
    if (art.background) {
        // Black under the picture, but not under its corners: single pixels at its right edge are see-through.
        const std::int32_t x = research_dialog_x(art.mode());
        surface.pixels().fill_rect({x + 4, kResearchBoxAt.y + 4, 468, 469}, 0);
        surface.draw(*art.background, {x, kResearchBoxAt.y});
    }
    // Column headers and cancel button.
    for (std::size_t p = 0; p < sim::kResearchColumns; ++p) {
        if (const auto& header = art.headers[p][state.header_pressed == p ? 1 : 0]) {
            const render::Point o = research_slot_origin(art.mode(), p);
            surface.draw(*header, {o.x + kResearchHeaderDx, o.y});
        }
    }
    if (const auto& cancel = art.cancel[state.cancel_pressed ? 1 : 0]) {
        surface.draw(*cancel, kResearchCancelAt);
    }
    if (!art.fonts) {
        return;
    }
    const render::FontSet& fonts = *art.fonts;
    const ResearchColourSets& sets = research_colours(art.mode());
    const auto draw_text = [&](std::size_t font, const ResearchColours& colours, render::Point at,
                               std::string_view text, std::int32_t width) {
        render::draw_squeezed_text(surface.pixels(), fonts, text_style(font, colours), at, text, width);
    };
    const auto draw_cost = [&](render::Point o, const ResearchColours& colours, std::string_view text) {
        const render::TextStyle style = text_style(kResearchTextFont, colours);
        const std::int32_t w = render::text_width(fonts, style, text);
        render::draw_text(surface.pixels(), fonts, style, {o.x + kResearchCostRight - (w - 1), o.y + kResearchCostDy},
                          text, nullptr);
    };
    // The slots' texts.
    for (std::size_t p = 0; p < sim::kResearchColumns; ++p) {
        const ResearchSlotArt& slot = art.slots[p];
        if (!slot.present) {
            continue;
        }
        const render::Point o = research_slot_origin(art.mode(), p);
        const ResearchColours& head = slot.target ? sets.target : sets.normal;
        draw_text(kResearchTitleFont, head, {o.x, o.y + kResearchTitleDy}, slot.title, kResearchTitleWidth);
        draw_cost(o, head, slot.cost);
        for (std::size_t i = 0; i < slot.lines.size(); ++i) {
            const ResearchLineArt& line = slot.lines[i];
            draw_text(
                kResearchTextFont, line.bright ? sets.target : sets.normal,
                {o.x + kResearchLineDx, o.y + kResearchLineDy + kResearchLinePitch * static_cast<std::int32_t>(i)},
                line.text, kResearchLineWidth);
        }
    }
    // The pointed slot, then an open list.
    if (state.slot && *state.slot < sim::kResearchColumns && art.slots[*state.slot].present) {
        draw_slot_highlight(surface, art, state, draw_text, draw_cost);
    }
    if (state.list && state.list->slot < art.lists.size()) {
        if (state.list->marked) {
            set_pulse(surface, research_highlight_colour(art.mode()), state.frame);
        }
        draw_research_list(surface, fonts, art.list_pictures, art.lists[state.list->slot], art.mode(), *state.list);
    }
}

ResearchBoxScreen::ResearchBoxScreen(std::shared_ptr<const ResearchBoxArt> art, sim::ResearchBoxView view)
    : art_(std::move(art)), view_(std::move(view)) {
    OPENMOO2_LOG_DEBUG("ui", "research screen: opened, advisor {}", advisor());
}

// The original's headers, arrows and CANCEL are buttons; the fields of research and what closes a list have no sound.
ClickSound ResearchBoxScreen::click_sound(render::Point at) const {
    const bool button = state_.list ? research_list_up_rect(mode(), state_.list->slot).contains(at) ||
                                          research_list_down_rect(mode(), state_.list->slot).contains(at)
                                    : header_at(at).has_value() || (!advisor() && kResearchCancelRect.contains(at));
    return button ? ClickSound::button : ClickSound::none;
}

std::optional<std::size_t> ResearchBoxScreen::header_at(render::Point at) const noexcept {
    for (std::size_t p = 0; art_ && p < sim::kResearchColumns; ++p) {
        const render::Point o = research_slot_origin(mode(), p);
        const auto& picture = art_->headers[p][0];
        if (picture && render::Rect{o.x + kResearchHeaderDx, o.y, picture->size.w, picture->size.h}.contains(at)) {
            return p;
        }
    }
    return std::nullopt;
}

// The slot under the pointer and its line.
void ResearchBoxScreen::hover(render::Point at) noexcept {
    state_.slot.reset();
    for (std::size_t p = 0; p < sim::kResearchColumns; ++p) {
        const render::Point origin = research_slot_origin(mode(), p);
        if (view_.slots[p].present && research_slot_box(origin).contains(at)) {
            state_.slot = p;
            state_.line[p] = research_line_at(origin, view_.slots[p].lines.size(), at);
            return;
        }
    }
}

render::Rect ResearchBoxScreen::line_words(std::size_t slot, std::size_t line) const {
    if (!art_ || !art_->fonts || slot >= sim::kResearchColumns || line >= art_->slots[slot].lines.size()) {
        return {};
    }
    ResearchColours ink{};
    ink.fill(1);
    const render::Point o = research_slot_origin(mode(), slot);
    return letters_place(
        {kResearchLineWidth + 2, art_->fonts->faces[kResearchTextFont].height + 2},
        {o.x + kResearchLineDx, o.y + kResearchLineDy + kResearchLinePitch * static_cast<std::int32_t>(line)},
        [&](render::Framebuffer8& on) {
            render::draw_squeezed_text(on, *art_->fonts, text_style(kResearchTextFont, ink), {0, 0},
                                       art_->slots[slot].lines[line].text, kResearchLineWidth);
        });
}

MarkFields ResearchBoxScreen::mark_fields() const {
    MarkFields out;
    out.light = MarkLight::green;
    if (pick_ticks_ > 0 || list_close_ticks_ > 0 || !art_) {
        return out;  // the end of the last click plays
    }
    if (state_.list) {
        const ResearchListState& list = *state_.list;
        if (list.page > 0) {
            out.page_up = research_list_up_rect(mode(), list.slot);
            out.places.push_back(*out.page_up);
        }
        if (list.page + 1 < art_->lists[list.slot].pages) {
            out.page_down = research_list_down_rect(mode(), list.slot);
            out.places.push_back(*out.page_down);
        }
        for (const auto& arrow : {out.page_up, out.page_down}) {
            if (arrow) {
                out.steps.push_back(*arrow);
            }
        }
        // Enter does nothing on an entry, Shift + Enter explains it (#2561). The arrows stay first (release_list).
        std::ranges::copy(research_list_fields(art_->lists[list.slot], mode(), list), std::back_inserter(out.places));
        return out;
    }
    std::optional<std::size_t> first;
    for (std::size_t p = 0; p < sim::kResearchColumns; ++p) {
        const render::Point o = research_slot_origin(mode(), p);
        if (const auto& head = art_->headers[p][0]) {
            out.places.push_back({o.x + kResearchHeaderDx, o.y, head->size.w, head->size.h});
        }
        const sim::ResearchSlot& slot = view_.slots[p];
        if (!slot.present || slot.lines.empty() || !pick_) {
            continue;
        }
        first = first.value_or(out.places.size());
        // A project that gives all its lines is one place.
        const auto lines = static_cast<std::int32_t>(slot.lines.size());
        const std::int32_t high = kResearchLinePitch * (slot.all_lines ? lines : 1);
        const render::Rect box = research_slot_box(o);
        for (std::int32_t i = 0; i < (slot.all_lines ? 1 : lines); ++i) {
            out.places.push_back(
                {o.x + kMarkLineDx, o.y + kMarkLineDy + kResearchLinePitch * i, kMarkLineWidth, high - kMarkLineGap});
            out.lit_rows.push_back({box.x + 1, out.places.back().y, box.w - 2, out.places.back().h});
        }
    }
    if (!advisor()) {
        out.places.push_back(kResearchCancelRect);
    }
    out.first = first.value_or(out.places.empty() ? 0 : out.places.size() - 1);
    return out;
}

// The left button is not held any more, and nothing was clicked.
void ResearchBoxScreen::press_lost() {
    if (state_.list) {
        state_.list->pressed = ResearchListState::Part::none;
    } else {
        state_.header_pressed.reset();
    }
    state_.cancel_pressed = pick_armed_ = list_outside_ = left_down_ = false;
}

// Escape closes the list or the screen; hover, press, release, help.
Transition ResearchBoxScreen::handle(const InputEvent& event) {
    if (event.type == InputEvent::Type::mouse_up && event.button == MouseButton::left) {
        left_down_ = false;  // also while a list closes, which takes nothing else
    }
    if (pick_ticks_ > 0 || list_close_ticks_ > 0 || !art_) {
        return Transition::stay();  // the dialog only plays the end of the last click
    }
    if (event.type == InputEvent::Type::key_down) {
        if (event.key == Key::escape && state_.list) {
            OPENMOO2_LOG_DEBUG("ui", "research screen: list closed by Escape");
            close_list();
        } else if (event.key == Key::escape && !advisor()) {
            OPENMOO2_LOG_DEBUG("ui", "research screen: closed by Escape");
            return Transition::pop();
        }
        return Transition::stay();
    }
    if (event.type == InputEvent::Type::mouse_wheel) {
        return Transition::stay();
    }
    pointer_ = event.pos;
    if (event.button == MouseButton::left && event.type != InputEvent::Type::mouse_move) {
        left_down_ = event.type == InputEvent::Type::mouse_down;
    }
    if (event.type == InputEvent::Type::mouse_move) {
        if (left_down_ && !remake_input()) {  // Classic: what is held changes with the pointer (#2437)
            let_go();
            press(event.pos);
            return Transition::stay();
        }
        if (state_.list) {
            state_.list->hover =
                research_list_entry_at(art_->lists[state_.list->slot], mode(), *state_.list, event.pos);
        } else {
            hover(event.pos);
        }
    } else if (event.button == MouseButton::left) {
        if (event.type == InputEvent::Type::mouse_up) {
            return release(event.pos);
        }
        press(event.pos);
    } else if (event.button == MouseButton::right && event.type == InputEvent::Type::mouse_down) {
        return open_help(event.pos);
    }
    return Transition::stay();
}

// Help on the pointed application.
Transition ResearchBoxScreen::open_help(render::Point at) {
    if (!art_->help) {
        return Transition::stay();
    }
    std::uint16_t app = 0;
    std::int32_t cost = 0;
    if (state_.list) {
        ResearchListState& list = *state_.list;
        list.hover = research_list_entry_at(art_->lists[list.slot], mode(), list, at);
        if (list.hover) {
            const ResearchListGroupArt& group = art_->lists[list.slot].groups[list.hover->first];
            app = group.entries[list.hover->second].app;
            cost = group.cost;
        }
    } else {
        hover(at);
        if (state_.slot && !view_.slots[*state_.slot].lines.empty()) {
            const sim::ResearchSlot& slot = view_.slots[*state_.slot];
            app = slot.lines[std::min(state_.line[*state_.slot], slot.lines.size() - 1)].app;
            cost = slot.cost;
        }
    }
    if (!art_->help->texts.contains(app)) {
        OPENMOO2_LOG_DEBUG("ui", "research screen: no help for application {}", app);
        return Transition::stay();  // the line of a field without a technology to choose
    }
    if (state_.list) {
        state_.list->marked = true;
    }
    OPENMOO2_LOG_DEBUG("ui", "research screen: help on application {}", app);
    return Transition::push(
        std::make_unique<ResearchHelpBox>(art_->help, app, cost, advisor() ? BoxPlace::map : BoxPlace::screen));
}

void ResearchBoxScreen::let_go() noexcept {
    if (state_.list) {
        state_.list->pressed = ResearchListState::Part::none;
        list_outside_ = false;
        return;
    }
    state_.header_pressed.reset();
    state_.cancel_pressed = pick_armed_ = false;
}

// Arms a header, cancel or a pick; the release acts.
void ResearchBoxScreen::press(render::Point at) noexcept {
    if (state_.list) {
        press_list(at);
        return;
    }
    hover(at);
    if (const auto header = header_at(at)) {
        state_.header_pressed = header;
    } else if (!advisor() && kResearchCancelRect.contains(at)) {
        state_.cancel_pressed = true;
    } else if (state_.slot && pick_ && !view_.slots[*state_.slot].lines.empty()) {
        pick_armed_ = true;
    } else {
        OPENMOO2_LOG_DEBUG("ui", "research screen: nothing to choose at {},{}, the click is ignored", at.x, at.y);
    }
}

// Acts on what the press armed.
Transition ResearchBoxScreen::release(render::Point at) {
    if (state_.list) {
        release_list(at);
        return Transition::stay();
    }
    if (std::exchange(state_.cancel_pressed, false) && kResearchCancelRect.contains(at)) {
        OPENMOO2_LOG_DEBUG("ui", "research screen: closed by cancel");
        return Transition::pop();
    }
    if (std::exchange(pick_armed_, false)) {
        hover(at);  // the line under the pointer now counts, not the one where the button went down
        if (state_.slot && pick_ && !view_.slots[*state_.slot].lines.empty()) {
            OPENMOO2_LOG_DEBUG("ui", "research screen: column {} chosen, line {}", *state_.slot,
                               state_.line[*state_.slot]);
            picked_ = *state_.slot;
            pick_ticks_ = 3 * kTimerTicks4;
            state_.slot.reset();
            state_.marks = false;
        }
    }
    if (state_.header_pressed) {
        if (header_at(at) == state_.header_pressed) {
            state_.slot.reset();
            OPENMOO2_LOG_DEBUG("ui", "research screen: list of column {} opened", *state_.header_pressed);
            state_.list = ResearchListState{.slot = *state_.header_pressed};
            list_outside_ = false;
            head_mark_ = marked();
            forget_mark();
        } else {
            state_.header_pressed.reset();
        }
    }
    return Transition::stay();
}

// Arms an arrow, or notes a press beside the list.
void ResearchBoxScreen::press_list(render::Point at) noexcept {
    using Part = ResearchListState::Part;
    ResearchListState& list = *state_.list;
    const ResearchListArt& art = art_->lists[list.slot];
    list.hover = research_list_entry_at(art, mode(), list, at);
    const bool up = research_list_up_rect(mode(), list.slot).contains(at);
    const bool down = research_list_down_rect(mode(), list.slot).contains(at);
    if (up && list.page > 0) {
        list.pressed = Part::up;
    } else if (down && list.page + 1 < art.pages) {
        list.pressed = Part::down;
    } else {
        list_outside_ = !up && !down && !list.hover;
    }
}

// Turns the page or closes the list.
void ResearchBoxScreen::release_list(render::Point at) noexcept {
    using Part = ResearchListState::Part;
    ResearchListState& list = *state_.list;
    const Part pressed = std::exchange(list.pressed, Part::none);
    if (pressed == Part::up && research_list_up_rect(mode(), list.slot).contains(at)) {
        --list.page;
        set_marked(0);  // on the arrow that was pressed, which comes first; on page 1 it is the one that goes on
        OPENMOO2_LOG_DEBUG("ui", "research screen: list turned to page {}", list.page);
    } else if (pressed == Part::down && research_list_down_rect(mode(), list.slot).contains(at)) {
        ++list.page;
        set_marked(list.page + 1 < art_->lists[list.slot].pages ? 1 : 0);  // the same arrow; on the last page the other
        OPENMOO2_LOG_DEBUG("ui", "research screen: list turned to page {}", list.page);
    } else if (std::exchange(list_outside_, false)) {
        OPENMOO2_LOG_DEBUG("ui", "research screen: list closed by a click beside it");
        close_list();
    }
}

// The list shows its closing picture before it goes.
void ResearchBoxScreen::close_list() noexcept {
    state_.list->pressed = ResearchListState::Part::back;
    list_close_ticks_ = kTimerTicks4;
}

// Pulse, list closing, and the blink before the pick is handed on.
Transition ResearchBoxScreen::tick() {
    // The highlight pulses at half speed while a line is pressed and stands still while the picked slot blinks.
    half_tick_ = pick_armed_ && !half_tick_;
    if (pick_ticks_ == 0 && !half_tick_) {
        ++state_.frame;
    }
    if (state_.list) {
        state_.list->marked = false;  // the help box has closed
    }
    if (list_close_ticks_ > 0 && --list_close_ticks_ == 0) {
        state_.list.reset();
        state_.header_pressed.reset();
        if (const auto head = std::exchange(head_mark_, std::nullopt)) {
            set_marked(*head);  // back on the head the list was opened from
        } else {
            forget_mark();
        }
        hover(pointer_);
    }
    if (advisor() && std::ranges::none_of(view_.slots, &sim::ResearchSlot::present)) {
        OPENMOO2_LOG_DEBUG("ui", "research screen: nothing left to choose, closed");
        return Transition::pop();  // nothing left to choose
    }
    if (pick_ticks_ > 0) {
        --pick_ticks_;
        // Plain, highlighted, plain, each for four timer ticks; then the choice is made. In the calm look lit all the
        // time.
        state_.slot = access_look().calm || pick_ticks_ / kTimerTicks4 == 1 ? std::optional{picked_} : std::nullopt;
        if (pick_ticks_ == 0) {
            state_.marks = true;
            const sim::ResearchSlot& slot = view_.slots[picked_];
            OPENMOO2_LOG_DEBUG("ui", "research screen: field {} picked", static_cast<int>(slot.field));
            return pick_(slot.field, slot.lines[std::min(state_.line[picked_], slot.lines.size() - 1)].app);
        }
    }
    return Transition::stay();
}

void ResearchBoxScreen::draw(Surface& surface) {
    if (art_) {
        draw_research_box(surface, *art_, state_);
        if (chances_shown_ != nullptr && *chances_shown_ && art_->fonts && !state_.list) {
            draw_research_chances(surface, *art_, state_, chances_);
        }
        if (overlays_ != nullptr && overlays_->research_turns && art_->fonts && !state_.list) {
            draw_research_turns(surface, *art_->fonts, turns_, language_, mode());
        }
    }
}

}  // namespace openmoo2::ui
