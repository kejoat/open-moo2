// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The Remake's build-list windows: the lists, the editor of one list, and the choice of colonies to give it to.
#include "openmoo2/ui/build_lists_screen.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/field_mark.hpp"
#include "openmoo2/ui/text_input.hpp"
#include "text_edit_draw.hpp"

namespace openmoo2::ui {
namespace {

// Places on the metal panel: rows, columns, the help text under the rule.
constexpr const MetalPanel& kPanel = kBuildListsPanel;
constexpr std::int32_t kTextDown = 4;
constexpr std::int32_t kScrollLeft = kPanel.extra.w + 238;  // the bar at the right edge, from the panel's left
constexpr std::int32_t kRuleDown = kMetalFirstRow + static_cast<std::int32_t>(kBuildListsLines) * kMetalRowPitch + 5;
constexpr std::int32_t kHelpDown = kRuleDown + 6;
constexpr std::int32_t kHelpLeft = 32;
constexpr std::int32_t kHelpWidth = kPanel.extra.w + 212;
constexpr std::int32_t kHelpPitch = 13;
constexpr std::size_t kHelpLines = 3;
constexpr std::int32_t kTextLeft = 34;     // of a plain line, from the panel's left
constexpr std::int32_t kStartLeft = 270;   // the column "new colonies" of the lists
constexpr std::int32_t kLampText = 28;     // from a switch to its word
constexpr std::int32_t kAllBarLeft = 238;  // the editor: the bar of all buildings; the list is right of it
constexpr std::int32_t kItemLeft = 262;

// The text looks: orange labels, grey headings, green for the selected.
constexpr TextLook kLabel{.font = 2,
                          .shade = {15, 5, 0},
                          .body = {63, 34, 0},
                          .outline = 4,
                          .shade_outline = formats::Vga6{15, 5, 0},
                          .hspace = 1};
constexpr TextLook kHeading{.font = 2,
                            .shade = {8, 8, 9},
                            .body = {41, 41, 44},
                            .outline = 4,
                            .shade_outline = formats::Vga6{8, 8, 9},
                            .hspace = 1};
constexpr TextLook kLit{.font = 2, .shade = {0, 14, 0}, .body = {18, 36, 14}};
// The row the keyboard stands on.
constexpr TextLook kMarked{.font = 2,
                           .shade = {20, 14, 0},
                           .body = {63, 58, 30},
                           .outline = 4,
                           .shade_outline = formats::Vga6{20, 14, 0},
                           .hspace = 1};

// The words of the four "by itself" settings of a list.
constexpr std::array<Bilingual, kBuildListStartCount> kStarts{{{"no new colony", "keine neue Kolonie"},
                                                               {"every new colony", "jede neue Kolonie"},
                                                               {"new, rich planets", "neue, reiche Planeten"},
                                                               {"new, poor planets", "neue, arme Planeten"}}};

// Top pixel of a list line, a span of a line, and the place of a scroll bar.
std::int32_t line_top(std::size_t line) {
    return kPanel.at.y + kMetalFirstRow + static_cast<std::int32_t>(line) * kMetalRowPitch;
}

render::Rect span_rect(std::size_t line, std::int32_t left, std::int32_t right) {
    return {kPanel.at.x + left, line_top(line), right - left, kMetalRowPitch};
}

// A scroll bar beside `rows` lines from line `first` on.
render::Rect bar_rect(std::size_t first, std::size_t rows, std::int32_t left) {
    return {kPanel.at.x + left, line_top(first), kScrollBarWidth, static_cast<std::int32_t>(rows) * kMetalRowPitch};
}

// Buttons of different widths side by side, centred in the strip below the list: words differ in length.
template <std::size_t N>
render::Rect button_of(std::size_t index, const std::array<std::int32_t, N>& widths) {
    constexpr std::int32_t kGap = 12;
    std::int32_t whole = kGap * static_cast<std::int32_t>(N - 1);
    for (const std::int32_t w : widths) {
        whole += w;
    }
    std::int32_t left = (kPanel.rect().w - whole) / 2;
    for (std::size_t i = 0; i < std::min(index, N); ++i) {
        left += widths[i] + kGap;
    }
    const std::int32_t width = widths[std::min(index, N - 1)];
    return kPanel.button(left + width / 2, width);
}

// `count` buttons of `width` pixels side by side in the strip below the list.
render::Rect button_at(std::size_t index, std::int32_t count, std::int32_t width) {
    const std::int32_t whole = kPanel.rect().w;
    const std::int32_t pitch = (whole - 40) / count;
    return kPanel.button(20 + pitch / 2 + static_cast<std::int32_t>(index) * pitch, width);
}

// An item's name, "#code" when unknown; several names joined by commas.
std::string item_name(const BuildListsArt& art, std::int16_t code) {
    const auto it = art.names.find(code);
    return it != art.names.end() ? it->second : std::format("#{}", code);
}

std::string item_names(const BuildListsArt& art, const std::vector<std::int16_t>& items) {
    std::string out;
    for (const std::int16_t code : items) {
        out += out.empty() ? "" : ", ";
        out += item_name(art, code);
    }
    return out;
}

// The panel with its title and the rule above the help text.
void draw_frame(NativePainter& painter, const MetalArt& art, std::string_view title, std::int32_t column) {
    draw_metal_panel(painter, art, kPanel, title, column);
    draw_metal_rule(painter, art, kPanel, kPanel.at.y + kRuleDown);
}

// Up to three lines of help, cut with "...".
void draw_help(const NativePainter& painter, std::string_view text) {
    std::vector<std::string> lines = painter.wrap(kLit, text, kHelpWidth);
    if (lines.size() > kHelpLines) {
        lines.resize(kHelpLines);
        lines.back() += "...";
    }
    for (std::size_t i = 0; i < lines.size(); ++i) {
        painter.line(kLit,
                     {kPanel.at.x + kHelpLeft, kPanel.at.y + kHelpDown + static_cast<std::int32_t>(i) * kHelpPitch},
                     lines[i]);
    }
}

// The buttons in their sockets with their words.
template <std::size_t N>
void draw_buttons(NativePainter& painter, const MetalArt& art, const ButtonRow& buttons,
                  const std::array<Bilingual, N>& words, Language language) {
    for (std::size_t i = 0; i < N; ++i) {
        draw_socket(painter, art, buttons.rect(i));
        draw_button(painter, art.button, buttons.rect(i), words[i].in(language), buttons.held() == i,
                    buttons.enabled(i));
    }
}

// No click sound for a dim button.
ClickSound button_sound(const ButtonRow& buttons, std::size_t index) {
    return buttons.enabled(index) ? ClickSound::button : ClickSound::none;
}

// The row an arrow or paging key leads to from `row` in a list of `total`, of which `visible` are shown.
std::size_t row_after(Key key, std::size_t row, std::size_t total, std::size_t visible) {
    const std::size_t last = total > 0 ? total - 1 : 0;
    switch (key) {
        case Key::up:
            return row - std::min<std::size_t>(row, 1);
        case Key::down:
            return std::min(row + 1, last);
        case Key::page_up:
            return row - std::min(row, visible - 1);
        case Key::page_down:
            return std::min(row + visible - 1, last);
        case Key::home:
            return 0;
        case Key::end:
            return last;
        default:
            return row;
    }
}
bool moves_row(Key key) {
    return key == Key::up || key == Key::down || key == Key::page_up || key == Key::page_down || key == Key::home ||
           key == Key::end;
}

// A left click; `leaves` also counts a click beside the panel.
bool left_press(const InputEvent& e) {
    return e.type == InputEvent::Type::mouse_down && e.button == MouseButton::left;
}
bool leaves(const InputEvent& e) {  // a right click, or a click beside the panel
    return e.type == InputEvent::Type::mouse_down &&
           (e.button == MouseButton::right || (e.button == MouseButton::left && !kPanel.rect().contains(e.pos)));
}

}  // namespace

// The mouse fields of the three windows.
render::Rect build_lists_row_rect(std::size_t visible_row) noexcept {
    return span_rect(visible_row + 1, kTextLeft - 6, kScrollLeft - 2);
}
render::Rect build_lists_start_rect(std::size_t visible_row) noexcept {
    return span_rect(visible_row + 1, kStartLeft, kScrollLeft - 2);
}
render::Rect build_lists_button_rect(std::size_t index) noexcept {
    // Wider ones for the words that are longer in German.
    return button_of(index, std::array<std::int32_t, 5>{80, 68, 96, 96, 96});
}
render::Rect build_edit_all_rect(std::size_t visible_row) noexcept {
    return span_rect(visible_row + 2, kTextLeft - 6, kAllBarLeft - 2);
}
render::Rect build_edit_item_rect(std::size_t visible_row) noexcept {
    return span_rect(visible_row + 2, kItemLeft - 4, kScrollLeft - 2);
}
render::Rect build_edit_button_rect(std::size_t index) noexcept {
    // "From queue" and "Übernehmen" need the room.
    return button_of(index, std::array<std::int32_t, 4>{134, 92, 120, 100});
}
render::Rect build_targets_button_rect(std::size_t index) noexcept {
    return button_at(index, 4, 104);
}

// ---- the lists --------------------------------------------------------------------------------------------------

// Starts with the first row selected.
BuildListsScreen::BuildListsScreen(BuildListsArt art, std::vector<BuildList> lists, Place place, Hooks hooks)
    : art_(std::move(art)),
      lists_(std::move(lists)),
      place_(std::move(place)),
      hooks_(std::move(hooks)),
      scroller_(bar_rect(1, kBuildListRows, kScrollLeft), kBuildListRows),
      buttons_({build_lists_button_rect(0), build_lists_button_rect(1), build_lists_button_rect(2),
                build_lists_button_rect(3), build_lists_button_rect(4)}) {
    scroller_.set_total(rows());
    select(rows() > 0 ? std::optional<std::size_t>{0} : std::nullopt);
    OPENMOO2_LOG_DEBUG("ui", "build lists open: {} lists, {} waiting items", lists_.size(), place_.waiting.size());
}

// Selects a row and enables the buttons it allows.
void BuildListsScreen::select(std::optional<std::size_t> row) {
    sure_ = false;
    selected_ = row && *row < rows() ? row : std::nullopt;
    if (selected_) {
        scroller_.show(*selected_);
    }
    const bool list = selected_ && !forget_row(*selected_);
    buttons_.enable(0, selected_ && (list ? hooks_.use && !lists_[*selected_].items.empty() : bool{hooks_.forget}));
    buttons_.enable(1, lists_.size() < kMaxBuildLists);
    buttons_.enable(2, list);
    buttons_.enable(3, list);
}

// After a change: new row count and the app saves the lists.
void BuildListsScreen::store() {
    scroller_.set_total(rows());
    if (hooks_.changed) {
        hooks_.changed(lists_);
        OPENMOO2_LOG_DEBUG("ui", "build lists stored: {} lists", lists_.size());
    }
}

// Cycles a list's "by itself for" setting.
void BuildListsScreen::next_start(std::size_t list) {
    const auto next = (static_cast<std::size_t>(lists_[list].start) + 1) % kBuildListStartCount;
    assign_build_list(lists_, list, static_cast<BuildListStart>(next));
    OPENMOO2_LOG_DEBUG("ui", "build lists: list {} by itself for setting {}", list, next);
    store();
}

// Opens the editor on a list, or on a new one with the first free default name.
Transition BuildListsScreen::edit(std::optional<std::size_t> list) {
    BuildList start;
    if (list) {
        start = lists_[*list];
    } else {
        for (std::size_t n = lists_.size() + 1; start.name.empty(); ++n) {  // the first free number
            const std::string name = std::format("{} {}", art_.language == Language::german ? "Vorlage" : "List", n);
            if (std::ranges::find(lists_, name, &BuildList::name) == lists_.end()) {
                start.name = name;
            }
        }
    }
    // The editor lies over this window, which stays until it is gone.
    auto done = [this, list](BuildList changed) {
        std::size_t at = lists_.size();
        if (list && *list < lists_.size()) {
            at = *list;
            lists_[at] = std::move(changed);
        } else {
            lists_.push_back(std::move(changed));
        }
        store();
        select(at);
    };
    OPENMOO2_LOG_DEBUG("ui", "build lists: editor opens: list {} of {} (the count = a new one)",
                       list.value_or(lists_.size()), lists_.size());
    // FROM QUEUE takes what is ordered and what waits now: the waiting items may have been forgotten since (#2022).
    auto queue = place_.queue;
    queue.insert(queue.end(), place_.waiting.begin(), place_.waiting.end());
    return Transition::push(
        std::make_unique<BuildListEditScreen>(art_, std::move(start), std::move(queue), std::move(done)));
}

// Buttons: USE (or forget), NEW, EDIT, DELETE (twice to confirm) and CLOSE.
Transition BuildListsScreen::press(std::size_t button) {
    clicked_.reset();
    const bool sure = std::exchange(sure_, false);
    if (button == 4) {
        OPENMOO2_LOG_DEBUG("ui", "build lists close");
        return Transition::pop();
    }
    if (!buttons_.enabled(button)) {
        OPENMOO2_LOG_DEBUG("ui", "build lists: button {} is not enabled", button);
        return Transition::stay();
    }
    switch (button) {
        case 0:
            if (forget_row(*selected_)) {
                OPENMOO2_LOG_DEBUG("ui", "build lists: the waiting items are forgotten");
                hooks_.forget();
                place_.waiting.clear();
                scroller_.set_total(rows());
                select(rows() > 0 ? std::optional<std::size_t>{0} : std::nullopt);
                return Transition::stay();
            }
            OPENMOO2_LOG_DEBUG("ui", "build lists: list {} used, {} items", *selected_,
                               lists_[*selected_].items.size());
            return hooks_.use(lists_[*selected_]);
        case 1:
            return edit(std::nullopt);
        case 2:
            return edit(selected_);
        case 3:
            if (!sure) {
                OPENMOO2_LOG_DEBUG("ui", "build lists: DELETE of list {} asks again", *selected_);
                sure_ = true;
                ++asked_;
                break;
            }
            OPENMOO2_LOG_DEBUG("ui", "build lists: list {} deleted", *selected_);
            lists_.erase(lists_.begin() + static_cast<std::ptrdiff_t>(*selected_));
            store();
            select(rows() > 0 ? std::optional{std::min(*selected_, rows() - 1)} : std::nullopt);
            break;
        default:
            break;
    }
    return Transition::stay();
}

// The row under a point.
std::optional<std::size_t> BuildListsScreen::row_at(render::Point at) const noexcept {
    for (std::size_t v = 0; v < kBuildListRows; ++v) {
        const std::size_t row = scroller_.first() + v;
        if (row < rows() && build_lists_row_rect(v).contains(at)) {
            return row;
        }
    }
    return std::nullopt;
}

// Escape or q close, Enter uses, arrows select, space cycles, Del deletes, n new, e edit.
Transition BuildListsScreen::key(const InputEvent& e) {
    clicked_.reset();
    switch (e.key) {
        case Key::escape:
            return Transition::pop();
        case Key::enter:
            return press(0);
        case Key::up:
        case Key::down:
        case Key::page_up:
        case Key::page_down:
        case Key::home:
        case Key::end:
            if (rows() > 0) {
                select(row_after(e.key, selected_.value_or(0), rows(), kBuildListRows));
                hover_.reset();
            }
            break;
        case Key::space:
            if (selected_ && !forget_row(*selected_)) {
                next_start(*selected_);
            }
            break;
        case Key::del:
            return press(3);
        case Key::character:
            if (e.character == 'q') {
                return Transition::pop();
            }
            if (e.character == 'n') {
                return press(1);
            }
            if (e.character == 'e') {
                return press(2);
            }
            break;
        default:
            break;
    }
    return Transition::stay();
}

// Buttons, scroll bar, pointer, and clicks on rows or beside the panel.
Transition BuildListsScreen::handle(const InputEvent& e) {
    if (e.type == InputEvent::Type::key_down) {
        return key(e);
    }
    const bool held = buttons_.active();
    if (const auto clicked = buttons_.handle(e)) {
        return press(*clicked);
    }
    if (held || buttons_.active()) {
        return Transition::stay();
    }
    if (scroller_.handle(e)) {
        hover_ = e.type == InputEvent::Type::mouse_wheel ? row_at(e.pos) : std::nullopt;  // another row is there now
        return Transition::stay();
    }
    if (e.type == InputEvent::Type::mouse_move) {
        hover_ = row_at(e.pos);
        return Transition::stay();
    }
    if (leaves(e)) {
        return Transition::pop();
    }
    if (left_press(e)) {
        if (const auto row = row_at(e.pos)) {
            select(row);
            if (!forget_row(*row) && build_lists_start_rect(*row - scroller_.first()).contains(e.pos)) {
                clicked_.reset();
                next_start(*row);
            } else if (!forget_row(*row)) {
                const bool again = e.clicks == 2 && clicked_ == row;
                clicked_ = row;
                if (again) {
                    return press(0);  // a double click on a list is USE (#2203)
                }
            }
        }
    }
    return Transition::stay();
}

// A button, a row or the bar sounds; the panel itself is silent.
ClickSound BuildListsScreen::click_sound(render::Point at) const {
    if (const auto b = buttons_.at(at)) {
        return button_sound(buttons_, *b);
    }
    const bool scrolls = scroller_.scrolls() && scroller_.bar().contains(at);
    return row_at(at) || scrolls || !kPanel.rect().contains(at) ? ClickSound::field : ClickSound::none;
}

// What the help lines say: the confirmation, the waiting items or the list's items.
std::string BuildListsScreen::help_text() const {
    const bool german = art_.language == Language::german;
    const auto row = hover_ && *hover_ < rows() ? hover_ : selected_;
    if (sure_) {
        return german ? "Noch einmal LÖSCHEN entfernt die Vorlage. Was in den Kolonien gebaut wird, bleibt."
                      : "DELETE once more removes the list. What the colonies build stays.";
    }
    if (!row) {
        return german ? "Eine Bauvorlage sagt, was eine Kolonie der Reihe nach bauen soll. NEU legt eine an."
                      : "A build list says what a colony should build, in order. NEW makes one.";
    }
    if (forget_row(*row)) {
        return std::format("{}: {}", german ? "Hier wartet" : "Waiting here", item_names(art_, place_.waiting));
    }
    const std::vector<std::int16_t>& items = lists_[*row].items;
    return items.empty() ? std::string{german ? "Diese Vorlage ist leer." : "This list is empty."}
                         : item_names(art_, items);
}

// The line the keys stand on, for the mark's light.
MarkFields BuildListsScreen::mark_fields() const {
    MarkFields out;
    out.light = MarkLight::orange;
    if (selected_ && *selected_ >= scroller_.first() && *selected_ - scroller_.first() < scroller_.visible()) {
        out.chosen = metal_line(kPanel, build_lists_row_rect(*selected_ - scroller_.first()), &scroller_);
    }
    return out;
}

// The window with its rows, help and buttons.
void BuildListsScreen::draw(Surface& surface) {
    if (!art_.metal) {
        return;
    }
    surface.clear_clip();
    const MetalArt& art = *art_.metal;
    const bool german = art_.language == Language::german;
    NativePainter painter(surface, art.palette, art.fonts.get());
    draw_frame(painter, art, german ? "Bauvorlagen" : "Build lists", 0);
    const std::int32_t left = kPanel.at.x + kTextLeft;
    const std::int32_t start = kPanel.at.x + kStartLeft;
    painter.text(kHeading, {left, line_top(0) + kTextDown},
                 shortened(painter, kHeading,
                           place_.where.empty() ? std::string{german ? "Für deine Kolonien" : "For your colonies"}
                                                : std::format("{} {}", german ? "Für" : "For", place_.where),
                           kStartLeft - kTextLeft - 8));
    painter.text(kHeading, {start, line_top(0) + kTextDown}, german ? "Von selbst für" : "By itself for");
    for (std::size_t v = 0; v < kBuildListRows; ++v) {
        const std::size_t row = scroller_.first() + v;
        if (row >= rows()) {
            break;
        }
        const std::int32_t y = build_lists_row_rect(v).y + kTextDown;
        const TextLook& look = selected_ == row ? kLit : kLabel;
        if (forget_row(row)) {
            painter.text(look, {left, y},
                         german ? std::format("Wartende Aufträge vergessen ({})", place_.waiting.size())
                                : std::format("Forget the waiting items ({})", place_.waiting.size()));
            continue;
        }
        const BuildList& list = lists_[row];
        const std::string count = std::format(" ({})", list.items.size());
        painter.text(
            look, {left, y},
            shortened(painter, look, list.name, kStartLeft - kTextLeft - 8 - painter.width(look, count)) + count);
        painter.text(look, {start, y}, kStarts[static_cast<std::size_t>(list.start)].in(art_.language));
    }
    draw_scroll_bar(surface, art.scroll, scroller_);
    draw_help(painter, help_text());
    const std::array<Bilingual, 5> words{
        {{"Assign", "Zuweisen"}, {"New", "Neu"}, {"Edit", "Ändern"}, {"Delete", "Löschen"}, {"Close", "Schließen"}}};
    draw_buttons(painter, art, buttons_, words, art_.language);
}

// ---- one list ---------------------------------------------------------------------------------------------------

// Starts with every item that can be in a list: endless ones first, the others by name.
BuildListEditScreen::BuildListEditScreen(BuildListsArt art, BuildList list, std::vector<std::int16_t> queue, Done done)
    : art_(std::move(art)),
      list_(std::move(list)),
      queue_(tidy_build_items(queue)),
      done_(std::move(done)),
      all_scroller_(bar_rect(2, kBuildEditRows, kAllBarLeft), kBuildEditRows),
      item_scroller_(bar_rect(2, kBuildEditRows, kScrollLeft), kBuildEditRows),
      buttons_({build_edit_button_rect(0), build_edit_button_rect(1), build_edit_button_rect(2),
                build_edit_button_rect(3)}) {
    for (const auto& [code, name] : art_.names) {
        if (build_list_item(code) && !name.empty()) {
            all_.push_back(code);
        }
    }
    std::ranges::stable_sort(all_, [&](std::int16_t a, std::int16_t b) {
        const bool ea = endless_item(a), eb = endless_item(b);
        return ea != eb
                   ? ea
                   : (ea ? a > b : fold_for_search(art_.names.at(a), false) < fold_for_search(art_.names.at(b), false));
    });
    all_scroller_.set_total(all_.size());
    OPENMOO2_LOG_DEBUG("ui", "build list editor opens: {} items, queue of {}, {} to choose from", list_.items.size(),
                       queue_.size(), all_.size());
    items_changed();
}

// Tidies the items, drops the pick and enables the buttons.
void BuildListEditScreen::items_changed() {
    list_.items = tidy_build_items(list_.items);
    item_scroller_.set_total(list_.items.size());
    picked_.reset();
    item_focus_ = std::min(item_focus_, list_.items.empty() ? 0 : list_.items.size() - 1);
    buttons_.enable(0, !queue_.empty() && queue_ != list_.items);
    buttons_.enable(1, !list_.items.empty());
    buttons_.enable(2, !tidy_build_list_name(list_.name).empty());
    if (part_ == Part::buttons && !buttons_.enabled(button_focus_)) {  // the lit button is dead: on to what it did
        part_ = list_.items.empty() ? Part::all : Part::items;
        space_rests_ = kMarkRestTicks;
    }
}

// A click on the left list: takes the item out, or puts it in (at the picked place).
void BuildListEditScreen::toggle(std::int16_t code) {
    const auto it = std::ranges::find(list_.items, code);
    OPENMOO2_LOG_DEBUG("ui", "build list editor: item {} toggled", code);
    if (it != list_.items.end()) {
        list_.items.erase(it);
    } else if (picked_ && !endless_item(code)) {  // an endless one is always the last, and the newest one wins
        list_.items.insert(list_.items.begin() + static_cast<std::ptrdiff_t>(*picked_), code);
    } else {
        list_.items.push_back(code);
    }
    items_changed();
    if (const auto at = std::ranges::find(list_.items, code); at != list_.items.end()) {
        item_scroller_.show(static_cast<std::size_t>(at - list_.items.begin()));
    }
}

// As in the original's build queue: the first click picks an item up, a click on another one puts it there, a second
// click on the same one takes it out.
void BuildListEditScreen::click_item(std::size_t index) {
    if (!picked_) {
        picked_ = index;
        return;
    }
    const std::size_t from = *picked_;
    const std::int16_t code = list_.items[from];
    list_.items.erase(list_.items.begin() + static_cast<std::ptrdiff_t>(from));
    if (from != index) {
        list_.items.insert(list_.items.begin() + static_cast<std::ptrdiff_t>(index), code);
    }
    items_changed();
}

// FROM QUEUE, CLEAR, ACCEPT and CANCEL.
Transition BuildListEditScreen::press(std::size_t button) {
    OPENMOO2_LOG_DEBUG("ui", "build list editor: button {}, {} items", button, list_.items.size());
    if (button == 3) {
        return Transition::pop();
    }
    if (!buttons_.enabled(button)) {
        return Transition::stay();
    }
    if (button == 2) {
        list_.name = tidy_build_list_name(list_.name);
        if (done_) {
            done_(list_);
        }
        return Transition::pop();
    }
    list_.items = button == 0 ? queue_ : std::vector<std::int16_t>{};
    items_changed();
    return Transition::stay();
}

// The keyboard on one of the two lists: the arrows move the mark, Space does what a click on the row does.
void BuildListEditScreen::step(const InputEvent& e) {
    const bool left = part_ == Part::all;
    const std::size_t total = left ? all_.size() : list_.items.size();
    std::size_t& focus = left ? all_focus_ : item_focus_;
    if (moves_row(e.key)) {
        focus = row_after(e.key, focus, total, kBuildEditRows);
    } else if (focus < total) {
        if (left) {
            toggle(all_[focus]);
        } else {
            click_item(focus);
        }
    }
    (left ? all_scroller_ : item_scroller_).show(focus);
}

// The line the name is typed into, behind its word.
static constexpr std::string_view kNameWord = "Name: ";
static FieldPlace name_place(const TextWidth& width) {
    const std::int32_t word = width(kNameWord);
    return {{kPanel.at.x + kTextLeft + word, line_top(0) + kTextDown}, kPanel.rect().w - 2 * kTextLeft - word};
}

// The keyboard on the buttons (#2559): the arrows go round those that can be pressed, Enter and Space press the lit
// one.
std::optional<Transition> BuildListEditScreen::button_key(const InputEvent& e) {
    const std::size_t count = buttons_.count();
    switch (e.key) {
        case Key::right:
        case Key::down:
        case Key::left:
        case Key::up: {
            const std::size_t by = e.key == Key::right || e.key == Key::down ? 1 : count - 1;
            do {
                button_focus_ = (button_focus_ + by) % count;
            } while (!buttons_.enabled(button_focus_));  // CANCEL is always there
            return Transition::stay();
        }
        case Key::enter:
        case Key::space:
            return press(button_focus_);
        default:
            return std::nullopt;
    }
}

// Typing the name; Tab goes on to the two lists, the buttons and back; Escape puts a picked entry back, else cancels;
// Enter accepts.
Transition BuildListEditScreen::type(const InputEvent& e) {
    // An empty list has no marked row, so Shift + Enter can reach us here.
    if (mark_explains(e) && part_ != Part::name) {
        return Transition::stay();
    }
    // Outside of the name Space presses: once for each press, and not the line the light has just jumped to by itself.
    if (e.key != Key::space) {
        space_rests_ = 0;
    } else if (part_ != Part::name && (e.repeat || space_rests_ > 0)) {
        space_rests_ = space_rests_ > 0 ? kMarkRestTicks : 0;
        return Transition::stay();
    }
    if (part_ == Part::buttons) {
        if (auto done = button_key(e)) {
            return std::move(*done);
        }
    }
    if ((part_ == Part::all || part_ == Part::items) && (moves_row(e.key) || e.key == Key::space)) {
        step(e);
        return Transition::stay();
    }
    switch (e.key) {
        case Key::tab:
            part_ = static_cast<Part>((static_cast<int>(part_) + (e.shift ? kParts - 1 : 1)) % kParts);
            for (button_focus_ = 0; !buttons_.enabled(button_focus_);) {
                ++button_focus_;  // CANCEL is always there
            }
            all_focus_ = all_scroller_.nearest_seen(all_focus_);  // the wheel may have moved the lists
            item_focus_ = item_scroller_.nearest_seen(item_focus_);
            return Transition::stay();
        case Key::escape:
            if (picked_) {  // the entry goes back first, as on the build screen (#2556)
                picked_.reset();
                return Transition::stay();
            }
            return Transition::pop();
        case Key::enter:
            return press(2);
        default:
            edit_.key(list_.name, e, own_text_rule(text_tools(), kBuildListNameMax), text_tools());
            break;
    }
    buttons_.enable(2, !tidy_build_list_name(list_.name).empty());
    if (part_ == Part::buttons && !buttons_.enabled(button_focus_)) {
        part_ = Part::name;  // ACCEPT went with the last letter of the name
    }
    return Transition::stay();
}

// Keys, buttons, wheel, scroll bars and clicks on the two lists.
Transition BuildListEditScreen::handle(const InputEvent& e) {
    if (e.type == InputEvent::Type::key_down) {
        return type(e);
    }
    if (part_ == Part::buttons && !e.rests) {
        part_ = Part::name;  // the mouse has put the light out: Enter is ACCEPT again and presses nothing unlit
    }
    const render::FontSet* fonts = art_.metal ? art_.metal->fonts.get() : nullptr;
    const FieldPlace line = name_place(look_width(fonts, kLit));
    if (edit_.mouse(e, line.field(), list_.name, [&](render::Point at) {
            return typed_line_at(line, list_.name, edit_, look_width(fonts, kLit), at);
        })) {
        part_ = Part::name;
        return Transition::stay();
    }
    const bool held = buttons_.active();
    if (const auto clicked = buttons_.handle(e)) {
        return press(*clicked);
    }
    if (held || buttons_.active()) {
        return Transition::stay();
    }
    if (e.type == InputEvent::Type::mouse_wheel) {
        (e.pos.x < kPanel.at.x + kItemLeft - 4 ? all_scroller_ : item_scroller_).handle(e);
        return Transition::stay();
    }
    if (all_scroller_.handle(e) || item_scroller_.handle(e)) {
        return Transition::stay();
    }
    if (leaves(e)) {
        return e.button == MouseButton::right ? Transition::pop() : Transition::stay();  // no work lost by a slip
    }
    if (left_press(e)) {
        for (std::size_t v = 0; v < kBuildEditRows; ++v) {
            if (const std::size_t i = all_scroller_.first() + v;
                i < all_.size() && build_edit_all_rect(v).contains(e.pos)) {
                toggle(all_[i]);
                break;
            }
            if (const std::size_t i = item_scroller_.first() + v;
                i < list_.items.size() && build_edit_item_rect(v).contains(e.pos)) {
                click_item(i);
                break;
            }
        }
    }
    return Transition::stay();
}

// Rows, bars and buttons sound.
ClickSound BuildListEditScreen::click_sound(render::Point at) const {
    if (const auto b = buttons_.at(at)) {
        return button_sound(buttons_, *b);
    }
    for (std::size_t v = 0; v < kBuildEditRows; ++v) {
        if ((all_scroller_.first() + v < all_.size() && build_edit_all_rect(v).contains(at)) ||
            (item_scroller_.first() + v < list_.items.size() && build_edit_item_rect(v).contains(at))) {
            return ClickSound::field;
        }
    }
    const auto on_bar = [&](const ListScroller& s) { return s.scrolls() && s.bar().contains(at); };
    return on_bar(all_scroller_) || on_bar(item_scroller_) ? ClickSound::field : ClickSound::none;
}

// The line the keys stand on, for the mark's light.
MarkFields BuildListEditScreen::mark_fields() const {
    MarkFields out;
    out.light = MarkLight::orange;
    if (part_ == Part::buttons) {
        out.chosen = buttons_.rect(button_focus_);
        return out;
    }
    const bool left = part_ == Part::all;
    const ListScroller& scroller = left ? all_scroller_ : item_scroller_;
    const std::size_t focus = left ? all_focus_ : item_focus_;
    if (part_ == Part::name || focus >= (left ? all_.size() : list_.items.size()) || focus < scroller.first() ||
        focus - scroller.first() >= scroller.visible()) {
        return out;
    }
    // Two lists side by side: the left one begins at the panel's edge, the right one ends there or at its bar.
    const std::size_t seen = focus - scroller.first();
    const render::Rect own = left ? build_edit_all_rect(seen) : build_edit_item_rect(seen);
    const render::Rect whole = metal_line(kPanel, own, &scroller);
    const render::Rect bar = all_scroller_.bar();
    const std::int32_t start = all_scroller_.scrolls() ? bar.x + bar.w : own.x;
    out.chosen = left ? render::Rect{whole.x, own.y, bar_edge(all_scroller_, own) - whole.x, own.h}
                      : render::Rect{start, own.y, whole.x + whole.w - start, own.h};
    return out;
}

// The editor with both lists and the help line.
void BuildListEditScreen::draw(Surface& surface) {
    if (!art_.metal) {
        return;
    }
    surface.clear_clip();
    const MetalArt& art = *art_.metal;
    const bool german = art_.language == Language::german;
    NativePainter painter(surface, art.palette, art.fonts.get());
    draw_frame(painter, art, german ? "Bauvorlage" : "Build list", 0);
    const std::int32_t left = kPanel.at.x + kTextLeft;
    const std::int32_t right = kPanel.at.x + kItemLeft;
    painter.text(kLit, {left, line_top(0) + kTextDown}, kNameWord);
    draw_typed_line(painter, kLit, name_place(look_width(art.fonts.get(), kLit)), list_.name, edit_);
    painter.text(kHeading, {left, line_top(1) + kTextDown}, german ? "Alles, was es gibt" : "All there is");
    painter.text(kHeading, {right, line_top(1) + kTextDown},
                 german ? "Diese Vorlage, der Reihe nach" : "This list, in order");
    for (std::size_t v = 0; v < kBuildEditRows; ++v) {
        if (const std::size_t i = all_scroller_.first() + v; i < all_.size()) {
            const render::Rect r = build_edit_all_rect(v);
            const bool on = std::ranges::find(list_.items, all_[i]) != list_.items.end();
            painter.lamp(art.switches[on ? 1 : 0], {r.x + 2, r.y + 3});
            const TextLook& look = part_ == Part::all && all_focus_ == i ? kMarked : kLabel;
            painter.text(look, {r.x + kLampText, r.y + kTextDown},
                         shortened(painter, look, item_name(art_, all_[i]), r.w - kLampText - 2));
        }
        if (const std::size_t i = item_scroller_.first() + v; i < list_.items.size()) {
            const render::Rect r = build_edit_item_rect(v);
            const bool marked = part_ == Part::items && item_focus_ == i;
            const TextLook& look = picked_ == i ? kLit : marked ? kMarked : kLabel;
            painter.text(look, {right + 14, r.y + kTextDown}, std::format("{}", i + 1), TextPlace::right);
            painter.text(look, {right + 22, r.y + kTextDown},
                         shortened(painter, look, item_name(art_, list_.items[i]), r.w - 30));
        }
    }
    draw_scroll_bar(surface, art.scroll, all_scroller_);
    draw_scroll_bar(surface, art.scroll, item_scroller_);
    draw_help(
        painter,
        picked_
            ? (german ? "Klicke einen anderen Eintrag an, um ihn dorthin zu schieben. Klicke denselben noch einmal an, "
                        "um ihn herauszunehmen."
                      : "Click another entry to move it there. Click the same one again to take it out.")
            : (german
                   ? "In der linken Liste nimmt ein Klick ein Gebäude auf oder heraus, in der rechten wählt er einen "
                     "Eintrag zum Verschieben. Den Namen einfach tippen. Was noch nicht gebaut werden kann, wartet. "
                     "Mit Tasten: Tab, Pfeile, Leertaste."
                   : "In the left list a click adds or removes a building, in the right list it picks an entry to "
                     "move. Just type the name. What cannot be built yet waits. With keys: Tab, arrows, Space."));
    constexpr std::array<Bilingual, 4> kWords{
        {{"From queue", "Aufträge"}, {"Clear", "Leeren"}, {"Accept", "Übernehmen"}, {"Cancel", "Abbrechen"}}};
    draw_buttons(painter, art, buttons_, kWords, art_.language);
}

// ---- the colonies -----------------------------------------------------------------------------------------------

// Starts with no colony chosen.
BuildTargetsScreen::BuildTargetsScreen(BuildListsArt art, std::string list_name, std::vector<Colony> colonies,
                                       Done done)
    : art_(std::move(art)),
      list_name_(std::move(list_name)),
      colonies_(std::move(colonies)),
      on_(colonies_.size(), false),
      done_(std::move(done)),
      scroller_(bar_rect(1, kBuildTargetRows, kScrollLeft), kBuildTargetRows),
      buttons_({build_targets_button_rect(0), build_targets_button_rect(1), build_targets_button_rect(2),
                build_targets_button_rect(3)}) {
    scroller_.set_total(colonies_.size());
    OPENMOO2_LOG_DEBUG("ui", "build targets open: {} colonies", colonies_.size());
    choose_all(false);
}

// Colony slots of the chosen rows.
std::vector<std::uint16_t> BuildTargetsScreen::chosen() const {
    std::vector<std::uint16_t> out;
    for (std::size_t i = 0; i < colonies_.size(); ++i) {
        if (on_[i]) {
            out.push_back(colonies_[i].colony);
        }
    }
    return out;
}

// Chooses or drops one row, or all.
void BuildTargetsScreen::choose(std::size_t row, bool on) {
    on_[row] = on;
    buttons_.enable(2, std::ranges::find(on_, true) != on_.end());
}

void BuildTargetsScreen::choose_all(bool on) {
    on_.assign(on_.size(), on);
    buttons_.enable(2, on && !on_.empty());
}

// The row under a point.
std::optional<std::size_t> BuildTargetsScreen::row_at(render::Point at) const noexcept {
    for (std::size_t v = 0; v < kBuildTargetRows; ++v) {
        const std::size_t row = scroller_.first() + v;
        if (row < colonies_.size() && build_lists_row_rect(v).contains(at)) {
            return row;
        }
    }
    return std::nullopt;
}

// ALL, NONE, PUT ON and CANCEL.
Transition BuildTargetsScreen::press(std::size_t button) {
    OPENMOO2_LOG_DEBUG("ui", "build targets: button {}, {} colonies chosen", button, chosen().size());
    if (button == 3) {
        return Transition::pop();
    }
    if (button < 2) {
        choose_all(button == 0);
        return Transition::stay();
    }
    return buttons_.enabled(2) && done_ ? done_(chosen()) : Transition::stay();
}

// Escape leaves, Enter puts the list on, a and n mark all and none, the arrows mark a row and Space switches it.
Transition BuildTargetsScreen::key(const InputEvent& e) {
    if (e.key == Key::escape) {
        return Transition::pop();
    }
    if (e.key == Key::enter) {
        return press(2);
    }
    if (e.key == Key::character && (e.character == 'a' || e.character == 'n')) {
        choose_all(e.character == 'a');
    } else if (moves_row(e.key) && !colonies_.empty()) {
        // The first arrow only marks a row that is seen.
        const bool first = !focus_ && (e.key == Key::up || e.key == Key::down);
        const std::size_t from = scroller_.nearest_seen(focus_.value_or(0));
        focus_ = first ? from : row_after(e.key, from, colonies_.size(), kBuildTargetRows);
        scroller_.show(*focus_);
    } else if (e.key == Key::space && focus_ && *focus_ < colonies_.size()) {
        scroller_.show(*focus_);
        choose(*focus_, !on_[*focus_]);
    }
    return Transition::stay();
}

// Keys, buttons, scrolling and clicks on rows.
Transition BuildTargetsScreen::handle(const InputEvent& e) {
    if (e.type == InputEvent::Type::key_down) {
        return key(e);
    }
    const bool held = buttons_.active();
    if (const auto clicked = buttons_.handle(e)) {
        return press(*clicked);
    }
    if (held || buttons_.active() || scroller_.handle(e)) {
        return Transition::stay();
    }
    if (leaves(e)) {
        return Transition::pop();
    }
    if (left_press(e)) {
        if (const auto row = row_at(e.pos)) {
            choose(*row, !on_[*row]);
        }
    }
    return Transition::stay();
}

// Rows, bar and buttons sound.
ClickSound BuildTargetsScreen::click_sound(render::Point at) const {
    if (const auto b = buttons_.at(at)) {
        return button_sound(buttons_, *b);
    }
    const bool scrolls = scroller_.scrolls() && scroller_.bar().contains(at);
    return row_at(at) || scrolls || !kPanel.rect().contains(at) ? ClickSound::field : ClickSound::none;
}

// The line the keys stand on, for the mark's light.
MarkFields BuildTargetsScreen::mark_fields() const {
    MarkFields out;
    out.light = MarkLight::orange;
    if (focus_ && *focus_ >= scroller_.first() && *focus_ - scroller_.first() < scroller_.visible()) {
        out.chosen = metal_line(kPanel, build_lists_row_rect(*focus_ - scroller_.first()), &scroller_);
    }
    return out;
}

// The colonies with their switches and what they build now.
void BuildTargetsScreen::draw(Surface& surface) {
    if (!art_.metal) {
        return;
    }
    surface.clear_clip();
    const MetalArt& art = *art_.metal;
    const bool german = art_.language == Language::german;
    NativePainter painter(surface, art.palette, art.fonts.get());
    draw_frame(painter, art, german ? "Welche Kolonien?" : "Which colonies?", 0);
    const std::int32_t left = kPanel.at.x + kTextLeft;
    const std::int32_t start = kPanel.at.x + kStartLeft;
    painter.text(kHeading, {left, line_top(0) + kTextDown},
                 shortened(painter, kHeading, list_name_, kStartLeft - kTextLeft - 8));
    painter.text(kHeading, {start, line_top(0) + kTextDown}, german ? "Baut gerade" : "Builds now");
    for (std::size_t v = 0; v < kBuildTargetRows; ++v) {
        const std::size_t row = scroller_.first() + v;
        if (row >= colonies_.size()) {
            break;
        }
        const render::Rect r = build_lists_row_rect(v);
        painter.lamp(art.switches[on_[row] ? 1 : 0], {r.x + 2, r.y + 3});
        const TextLook& look = focus_ == row ? kMarked : kLabel;
        painter.text(look, {r.x + kLampText, r.y + kTextDown},
                     shortened(painter, look, colonies_[row].name, kStartLeft - kTextLeft - kLampText - 2));
        painter.text(look, {start, r.y + kTextDown},
                     shortened(painter, look, colonies_[row].note, kScrollLeft - kStartLeft - 6));
    }
    draw_scroll_bar(surface, art.scroll, scroller_);
    draw_help(painter, german ? "Die Bauvorlage kommt hinter das, was dort schon gebaut wird. Was dort schon steht "
                                "oder bestellt ist, wird ausgelassen. Pfeile und Leertaste wählen eine Kolonie."
                              : "The list goes behind what is already ordered there. What is built or ordered there "
                                "already is left out. Arrows and Space choose a colony.");
    constexpr std::array<Bilingual, 4> kWords{
        {{"All", "Alle"}, {"None", "Keine"}, {"Assign", "Zuweisen"}, {"Cancel", "Abbrechen"}}};
    draw_buttons(painter, art, buttons_, kWords, art_.language);
}

}  // namespace openmoo2::ui
