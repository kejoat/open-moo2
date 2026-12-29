// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/message_log_screen.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <format>
#include <utility>

#include "openmoo2/core/log.hpp"

namespace openmoo2::ui {
namespace {

// Places in the panel, in pixels.
constexpr std::int32_t kWide = kLogPanel.extra.w;
constexpr std::int32_t kScrollLeft = 344 + (kWide - 106);
constexpr std::int32_t kTextDown = 4;
constexpr std::int32_t kRuleDown = kMetalFirstRow + static_cast<std::int32_t>(kLogLinesVisible) * kMetalRowPitch + 5;
constexpr std::int32_t kHelpDown = kRuleDown + 6;
constexpr std::int32_t kHelpLeft = 32;
constexpr std::int32_t kHelpWidth = 318 + (kWide - 106);
constexpr std::int32_t kHelpPitch = 13;
constexpr std::size_t kHelpLines = 3;
constexpr std::int32_t kHelpClosePitch = 12;  // a long one: four lines still end inside the field
constexpr std::size_t kHelpCloseLines = 4;
constexpr std::int32_t kHelpSmallFont = 1;
constexpr std::int32_t kSignX = 34, kTurnRight = 92, kTextX = 100;  // from the panel's left
constexpr std::int32_t kSignDown = -1;  // the letter is a row taller than the text: both stand on the same row
constexpr std::int32_t kMarkRight = kScrollLeft - 6;  // the arrow of a message with a place
constexpr std::int32_t kTextRight = kMarkRight - 12;
constexpr std::int32_t kChipLeft = 30, kChipPitch = 124;  // four switches in the first row, three in the second
constexpr std::size_t kChipsFirstRow = 4;
constexpr std::int32_t kSwitchesRight = 28;  // the switch's width; the number and the word follow
// The word of a kind beside its switch (the tooltip and the explanation say it in full).
constexpr std::array<Bilingual, kEventKindCount> kChipWords{{{"Colonies", "Kolonien"},
                                                             {"Research", "Forschung"},
                                                             {"Fleets", "Flotten"},
                                                             {"Spies", "Spione"},
                                                             {"Diplomacy", "Diplomatie"},
                                                             {"Leaders", "Anführer"},
                                                             {"Events", "Ereignisse"}}};

// Text colours and the signs of the kinds.
constexpr TextLook kLabel{.font = 2,
                          .shade = {15, 5, 0},
                          .body = {63, 34, 0},
                          .outline = 4,
                          .shade_outline = formats::Vga6{15, 5, 0},
                          .hspace = 1};
constexpr TextLook kDim{.font = 2,
                        .shade = {8, 8, 9},
                        .body = {34, 34, 36},
                        .outline = 4,
                        .shade_outline = formats::Vga6{8, 8, 9},
                        .hspace = 1};
constexpr TextLook kHelp{.font = 2, .shade = {0, 14, 0}, .body = {18, 36, 14}};
// The sign of a kind: its own colour, and the letter says it too.
constexpr std::array<TextLook, kEventKindCount> kSigns{{
    {.font = 3, .shade = {4, 18, 4}, .body = {22, 56, 22}, .outline = 4},    // colonies
    {.font = 3, .shade = {10, 14, 30}, .body = {34, 44, 63}, .outline = 4},  // research
    {.font = 3, .shade = {30, 12, 2}, .body = {63, 40, 12}, .outline = 4},   // fleets and battles
    {.font = 3, .shade = {26, 8, 26}, .body = {58, 28, 58}, .outline = 4},   // spies
    {.font = 3, .shade = {30, 30, 4}, .body = {63, 63, 24}, .outline = 4},   // diplomacy
    {.font = 3, .shade = {4, 26, 26}, .body = {24, 60, 60}, .outline = 4},   // leaders
    {.font = 3, .shade = {26, 26, 28}, .body = {56, 56, 58}, .outline = 4},  // events
}};

// What a click does, by the kind of place a message has.
constexpr Bilingual kPlaceHint[]{{"", ""},
                                 {"Click: go to the star.", "Klick: zum Stern."},
                                 {"Click: go to the colony.", "Klick: zur Kolonie."},
                                 {"Click: go to the fleet.", "Klick: zur Flotte."},
                                 {"Click: go to the empire.", "Klick: zum Reich."}};

}  // namespace

// The whole message and what a click does; many texts of the data have no full stop at their end (#1445).
std::string log_message_help(const TurnEvent& event, Language language, bool goes_on) {
    std::string text = event.text;
    const std::string_view hint = kPlaceHint[static_cast<std::size_t>(event.place)].in(language);
    text.erase(text.find_last_not_of(' ') + 1);
    if (goes_on || text.ends_with(',')) {
        text += " ...";  // a part of a long message: it goes on in the next line (#1843, #2224)
    }
    if (hint.empty()) {
        return text;
    }
    if (!text.empty()) {
        text += std::string_view{".!?:"}.find(text.back()) == std::string_view::npos ? ". " : " ";
    }
    return text.append(hint);
}

// The parts of a long message stand below each other; each but the first begins with the dots (message_parts).
bool log_part_goes_on(std::span<const TurnEvent> shown, std::size_t row) noexcept {
    const std::size_t next = row + 1;
    return next < shown.size() && shown[next].turn == shown[row].turn && shown[next].kind == shown[row].kind &&
           shown[next].text.starts_with("... ");
}

LogHelp log_help(const NativePainter& painter, std::string_view text, std::string_view message) {
    LogHelp out{.lines = painter.wrap(kHelp, text, kHelpWidth), .look = kHelp, .pitch = kHelpPitch};
    if (out.lines.size() <= kHelpLines) {
        return out;
    }
    out.pitch = kHelpClosePitch;
    if (out.lines.size() > kHelpCloseLines) {
        out.look.font = kHelpSmallFont;
        out.lines = painter.wrap(out.look, text, kHelpWidth);
    }
    if (out.lines.size() > kHelpCloseLines && !message.empty()) {  // the message counts more than the hint
        out.lines = painter.wrap(out.look, message, kHelpWidth);
    }
    if (out.lines.size() > kHelpCloseLines) {
        out.lines.resize(kHelpCloseLines);
        std::string& last = out.lines.back();
        while (!last.empty() && painter.line_width(out.look, last + " ...") > kHelpWidth) {
            last.pop_back();
        }
        last += " ...";
    }
    return out;
}

render::Rect log_row_rect(std::size_t visible_row) noexcept {
    const render::Rect list = kLogPanel.list();
    return {list.x,
            kLogPanel.at.y + kMetalFirstRow + static_cast<std::int32_t>(visible_row + kLogSwitchRows) * kMetalRowPitch,
            kLogPanel.at.x + kScrollLeft - 2 - list.x, kMetalRowPitch};
}

render::Rect log_chip_rect(std::size_t kind) noexcept {
    const std::size_t row = kind < kChipsFirstRow ? 0 : 1;
    const std::size_t column = kind < kChipsFirstRow ? kind : kind - kChipsFirstRow;
    const render::Rect list = kLogPanel.list();
    const std::int32_t x = kLogPanel.at.x + kChipLeft + static_cast<std::int32_t>(column) * kChipPitch;
    return {x, kLogPanel.at.y + kMetalFirstRow + static_cast<std::int32_t>(row) * kMetalRowPitch,
            std::min(kChipPitch, list.x + list.w - x), kMetalRowPitch};  // the last one ends with the dark field
}

render::Rect log_button_rect(std::size_t index) noexcept {
    return kLogPanel.button(index == 0 ? 160 : 340, 144);
}

render::Rect log_scroll_rect() noexcept {
    const render::Rect list = kLogPanel.list();
    return {kLogPanel.at.x + kScrollLeft, list.y + 2 + static_cast<std::int32_t>(kLogSwitchRows) * kMetalRowPitch,
            kScrollBarWidth,
            kRuleDown - 2 - (list.y - kLogPanel.at.y) - static_cast<std::int32_t>(kLogSwitchRows) * kMetalRowPitch};
}

// The message log: the kinds in `mask` shown; `jump` leads to a message's place.
MessageLogScreen::MessageLogScreen(std::shared_ptr<const MetalArt> art, std::vector<TurnEvent> events,
                                   Language language, std::uint8_t mask, Jump jump,
                                   std::function<void(std::uint8_t)> filter_changed)
    : art_(std::move(art)),
      all_(std::move(events)),
      language_(language),
      mask_(static_cast<std::uint8_t>(mask & kAllEventKinds)),
      jump_(std::move(jump)),
      filter_changed_(std::move(filter_changed)),
      scroller_(log_scroll_rect(), kLogRowsVisible),
      buttons_({log_button_rect(0), log_button_rect(1)}) {
    for (TurnEvent& e : all_) {  // logs of older programs hold texts that begin with a blank (#1445)
        e.text.erase(0, std::min(e.text.find_first_not_of(' '), e.text.size()));
    }
    refilter();
    OPENMOO2_LOG_DEBUG("ui", "message log: opened with {} messages", all_.size());
}

// Keeps the messages of the switched-on kinds.
void MessageLogScreen::refilter() {
    shown_.clear();
    shown_at_.clear();
    for (std::size_t i = 0; i < all_.size(); ++i) {
        if (((static_cast<unsigned>(mask_) >> static_cast<unsigned>(all_[i].kind)) & 1U) != 0) {
            shown_.push_back(all_[i]);
            shown_at_.push_back(i);
        }
    }
    list_sorted();
    scroller_.set_total(shown_.size());
    scroller_.scroll_to(0);
    focus_.reset();
    OPENMOO2_LOG_DEBUG("ui", "message log: {} of {} messages shown, kinds {}", shown_.size(), all_.size(),
                       static_cast<int>(mask_));
    buttons_.enable(0, mask_ != kAllEventKinds);
}

// Switches one kind, or all kinds on.
void MessageLogScreen::toggle(std::size_t kind) {
    mask_ = static_cast<std::uint8_t>(mask_ ^ (1U << kind));
    OPENMOO2_LOG_DEBUG("ui", "message log: kind {} switched", kind);
    refilter();
    if (filter_changed_) {
        filter_changed_(mask_);
    }
}

void MessageLogScreen::show_all() {
    if (mask_ == kAllEventKinds) {
        return;
    }
    mask_ = kAllEventKinds;
    refilter();
    if (filter_changed_) {
        filter_changed_(mask_);
    }
}

Transition MessageLogScreen::close() const {
    return Transition::pop();
}

// Goes to the message's place; the log gives way to it.
Transition MessageLogScreen::go(std::size_t index) {
    if (index >= shown_.size() || shown_[index].place == EventPlace::none || !jump_) {
        OPENMOO2_LOG_DEBUG("ui", "message log: row {} leads nowhere", index);
        return Transition::stay();
    }
    OPENMOO2_LOG_DEBUG("ui", "message log: going to the place of row {}", index);
    Transition target = jump_(shown_[index]);
    if (target.kind == Transition::Kind::push && target.next) {
        return Transition::replace(std::move(target.next));  // the log makes room for the place it led to
    }
    return target;
}

// The message row or kind switch under a point.
std::optional<std::size_t> MessageLogScreen::row_at(render::Point at) const noexcept {
    for (std::size_t v = 0; v < kLogRowsVisible; ++v) {
        const std::size_t i = scroller_.first() + v;
        if (i < shown_.size() && log_row_rect(v).contains(at)) {
            return i;
        }
    }
    return std::nullopt;
}

std::optional<std::size_t> MessageLogScreen::chip_at(render::Point at) const noexcept {
    for (std::size_t k = 0; k < kEventKindCount; ++k) {
        if (log_chip_rect(k).contains(at)) {
            return k;
        }
    }
    return std::nullopt;
}

MarkFields MessageLogScreen::mark_fields() const {
    MarkFields out;
    out.light = MarkLight::orange;
    for (std::size_t v = 0; v < kLogRowsVisible && scroller_.first() + v < shown_.size(); ++v) {
        out.add(log_row_rect(v), static_cast<std::int64_t>(shown_at_[scroller_.first() + v]));
        out.lit_rows.push_back(metal_line(kLogPanel, log_row_rect(v), &scroller_));
    }
    for (std::size_t k = 0; k < kEventKindCount; ++k) {
        out.add_button(log_chip_rect(k));
    }
    for (std::size_t b = 0; b < 2; ++b) {
        if (buttons_.enabled(b)) {
            out.add_button(buttons_.rect(b));
        }
    }
    const render::Rect top = log_row_rect(0);
    out.lines = static_cast<std::int32_t>(kLogRowsVisible);
    out.list = render::Rect{top.x, top.y, top.w, out.lines * top.h};
    return out;
}

std::int32_t MessageLogScreen::scroll_list(std::int32_t lines) {
    const auto before = static_cast<std::int32_t>(scroller_.first());
    scroller_.scroll_by(lines);
    return static_cast<std::int32_t>(scroller_.first()) - before;
}

bool MessageLogScreen::show_entry(std::int64_t name) {
    const auto place = std::ranges::find(shown_at_, name, [](std::size_t i) { return static_cast<std::int64_t>(i); });
    if (place == shown_at_.end()) {
        return false;
    }
    scroller_.show(static_cast<std::size_t>(place - shown_at_.begin()));
    return true;
}

// Moves the marked row; without one the first or the last row that is seen is marked.
void MessageLogScreen::move_focus(int direction) {
    if (shown_.empty()) {
        return;
    }
    const auto last = static_cast<int>(shown_.size()) - 1;
    const int top = static_cast<int>(scroller_.first());
    const int next = focus_          ? static_cast<int>(*focus_) + direction
                     : direction > 0 ? top
                                     : top + static_cast<int>(kLogRowsVisible) - 1;
    focus_ = static_cast<std::size_t>(std::clamp(next, 0, last));
    chip_focus_.reset();
    scroller_.show(*focus_);
}

// Scrolls by `rows` (a page, or beyond the list for its end); the mark goes along and stays in view.
void MessageLogScreen::page(int rows) {
    if (shown_.empty()) {
        return;
    }
    const auto last = static_cast<int>(shown_.size()) - 1;
    scroller_.scroll_by(rows);
    const int next = focus_ ? static_cast<int>(*focus_) + rows : static_cast<int>(scroller_.first());
    focus_ = static_cast<std::size_t>(std::clamp(next, 0, last));
    chip_focus_.reset();
    scroller_.show(*focus_);
}

// Keys: Esc, m and Enter close, arrows and paging, 0 or a shows all, 1 to 7 switch a kind.
Transition MessageLogScreen::key(const InputEvent& e) {
    constexpr int kPage = static_cast<int>(kLogRowsVisible) - 1;
    const int all = static_cast<int>(shown_.size());
    switch (e.key) {
        case Key::escape:
            return close();
        case Key::enter:
        case Key::space:
            if (focus_ && *focus_ < shown_.size() && shown_[*focus_].place != EventPlace::none) {
                return go(*focus_);
            }
            return e.key == Key::enter ? close() : Transition::stay();
        case Key::up:
            move_focus(-1);
            break;
        case Key::down:
            move_focus(1);
            break;
        case Key::page_up:
            page(-kPage);
            break;
        case Key::page_down:
            page(kPage);
            break;
        case Key::home:
            focus_ = focus_.value_or(0);
            page(-all);
            break;
        case Key::end:
            focus_ = focus_.value_or(0);
            page(all);
            break;
        case Key::character:
            if (e.character == 'm') {
                return close();
            }
            if (e.character == '0' || e.character == 'a') {
                show_all();
            } else if (e.character >= '1' && e.character < static_cast<char>('1' + kEventKindCount)) {
                toggle(static_cast<std::size_t>(e.character - '1'));
            }
            break;
        default:
            break;
    }
    return Transition::stay();
}

// Buttons, scroll bar, hover, then clicks on switches and rows.
Transition MessageLogScreen::handle(const InputEvent& e) {
    if (e.type == InputEvent::Type::key_down) {
        return key(e);
    }
    const bool button_held = buttons_.active();
    if (const auto clicked = buttons_.handle(e)) {
        if (*clicked == 1) {
            return close();
        }
        show_all();
        return Transition::stay();
    }
    if (button_held || buttons_.active()) {
        return Transition::stay();
    }
    if (scroller_.handle(e)) {
        if (e.type == InputEvent::Type::mouse_wheel) {
            focus_ = row_at(e.pos);
            chip_focus_.reset();
        } else if (focus_) {
            focus_ = scroller_.nearest_seen(*focus_);  // the bar was pulled: Enter never goes to an unseen message
        }
        return Transition::stay();
    }
    if (e.type == InputEvent::Type::mouse_move) {
        chip_focus_ = chip_at(e.pos);
        focus_ = chip_focus_ ? std::nullopt : row_at(e.pos);
        return Transition::stay();
    }
    if (e.type != InputEvent::Type::mouse_down) {
        return Transition::stay();
    }
    if (e.button == MouseButton::right) {
        return close();
    }
    if (e.button != MouseButton::left) {
        return Transition::stay();
    }
    if (!kLogPanel.rect().contains(e.pos)) {
        return close();
    }
    if (const auto chip = chip_at(e.pos)) {
        toggle(*chip);
        return Transition::stay();
    }
    if (const auto row = row_at(e.pos)) {
        focus_ = row;
        return go(*row);
    }
    return Transition::stay();
}

// Tooltip of a switch or a row.
std::string MessageLogScreen::tooltip(render::Point at) const {
    const bool german = language_ == Language::german;
    if (const auto chip = chip_at(at)) {
        const auto kind = static_cast<EventKind>(*chip);
        const bool on = ((mask_ >> *chip) & 1U) != 0;
        return std::format("{}: {}", event_kind_name(kind, german),
                           german ? (on ? "gezeigt" : "ausgeblendet") : (on ? "shown" : "hidden"));
    }
    if (const auto row = row_at(at)) {
        const TurnEvent& e = shown_[*row];
        return std::format("{} {}: {}", german ? "Spielzug" : "Turn", e.turn, e.text);
    }
    return {};
}

ClickSound MessageLogScreen::click_sound(render::Point at) const {
    if (const auto b = buttons_.at(at)) {
        return buttons_.enabled(*b) ? ClickSound::button : ClickSound::none;
    }
    if (chip_at(at)) {
        return ClickSound::field;
    }
    if (const auto row = row_at(at)) {
        return shown_[*row].place != EventPlace::none ? ClickSound::field : ClickSound::none;
    }
    const bool scrolls = scroller_.scrolls() && scroller_.bar().contains(at);
    return scrolls || !kLogPanel.rect().contains(at) ? ClickSound::field : ClickSound::none;
}

void MessageLogScreen::draw(Surface& surface) {
    if (!art_) {
        return;
    }
    surface.clear_clip();
    const MetalArt& art = *art_;
    const bool german = language_ == Language::german;
    NativePainter painter(surface, art.palette, art.fonts.get());
    const MetalPanel& panel = kLogPanel;
    constexpr Bilingual kTitle{"Message log", "Meldungsprotokoll"};
    draw_metal_panel(painter, art, panel, kTitle.in(language_), 0);
    draw_metal_rule(painter, art, panel, panel.at.y + kRuleDown);

    // The kinds: a switch and the sign of each.
    for (std::size_t k = 0; k < kEventKindCount; ++k) {
        const render::Rect chip = log_chip_rect(k);
        const bool on = ((mask_ >> k) & 1U) != 0;
        painter.lamp(art.switches[on ? 1 : 0], {chip.x, chip.y + 3});
        const auto kind = static_cast<EventKind>(k);
        // The number key, the word in the colour of the kind and, where the sign differs from the word's first letter
        // (German research), the sign in brackets: the row explains the letter in front of a message.
        const std::int32_t y = chip.y + kTextDown;
        const std::string number = std::format("{}", k + 1);
        painter.text(on ? kLabel : kDim, {chip.x + kSwitchesRight, y}, number);
        TextLook word_look = on ? kSigns[k] : kDim;
        word_look.font = 2;
        std::string word{kChipWords[k].in(language_)};
        const char sign = event_kind_sign(kind, german);
        if (word.empty() || std::toupper(static_cast<unsigned char>(word.front())) != sign) {
            word += std::format(" ({})", sign);
        }
        painter.text(word_look, {chip.x + kSwitchesRight + 12, y}, word);
    }

    // The rows: sign, turn, text and a mark for a message with a place.
    for (std::size_t v = 0; v < kLogRowsVisible; ++v) {
        const std::size_t i = scroller_.first() + v;
        if (i >= shown_.size()) {
            break;
        }
        const TurnEvent& e = shown_[i];
        const render::Rect r = log_row_rect(v);
        const std::int32_t y = r.y + kTextDown;
        const bool lit = focus_ && *focus_ == i;
        const TextLook& look = lit ? kHelp : kLabel;
        painter.text(kSigns[static_cast<std::size_t>(e.kind)], {panel.at.x + kSignX, y + kSignDown},
                     std::string(1, event_kind_sign(e.kind, german)));
        painter.text(look, {panel.at.x + kTurnRight, y}, std::format("{}{}", german ? "Z" : "T", e.turn),
                     TextPlace::right);
        painter.text(look, {panel.at.x + kTextX, y},
                     shortened(painter, look, e.text, panel.at.x + kTextRight - (panel.at.x + kTextX)));
        if (e.place != EventPlace::none) {
            painter.text(look, {panel.at.x + kMarkRight, y}, ">", TextPlace::right);
        }
    }
    if (shown_.empty()) {
        constexpr Bilingual kNone{"No messages.", "Keine Meldungen."};
        constexpr Bilingual kNoneShown{"No message of these kinds.", "Keine Meldung dieser Arten."};
        painter.text(kLabel, {panel.at.x + kTextX, log_row_rect(0).y + kTextDown},
                     (all_.empty() ? kNone : kNoneShown).in(language_));
    }
    draw_scroll_bar(surface, art.scroll, scroller_);

    // Below: what is pointed at, or how the log works.
    {
        std::string text;
        std::string message;  // the message alone, for a text too long to stand with the click hint
        if (chip_focus_) {
            const auto kind = static_cast<EventKind>(*chip_focus_);
            text = std::format("{}. {}", event_kind_name(kind, german),
                               german ? "Klick schaltet diese Art ein oder aus." : "A click shows or hides this kind.");
        } else if (focus_ && *focus_ < shown_.size()) {
            const bool goes_on = log_part_goes_on(shown_, *focus_);
            text = log_message_help(shown_[*focus_], language_, goes_on);
            TurnEvent alone = shown_[*focus_];
            alone.place = EventPlace::none;
            message = log_message_help(alone, language_, goes_on);
        } else {
            constexpr Bilingual kHint{
                "Point at a message to read all of it. The keys 1 to 7 and the switches show or hide a kind.",
                "Zeige auf eine Meldung, um sie ganz zu lesen. Die Tasten 1 bis 7 und die Schalter blenden eine Art "
                "ein oder aus."};
            text = std::string{kHint.in(language_)};
        }
        const LogHelp help = log_help(painter, text, message);
        for (std::size_t i = 0; i < help.lines.size(); ++i) {
            painter.line(help.look,
                         {panel.at.x + kHelpLeft, panel.at.y + kHelpDown + static_cast<std::int32_t>(i) * help.pitch},
                         help.lines[i]);
        }
    }

    constexpr std::array<Bilingual, 2> kButtons{{{"All kinds", "Alle Arten"}, {"Close", "Schließen"}}};
    for (std::size_t i = 0; i < kButtons.size(); ++i) {
        draw_socket(painter, art, buttons_.rect(i));
        draw_button(painter, art.button, buttons_.rect(i), kButtons[i].in(language_), buttons_.held() == i,
                    buttons_.enabled(i));
    }
}

}  // namespace openmoo2::ui
