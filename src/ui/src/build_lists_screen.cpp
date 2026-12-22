// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/build_lists_screen.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <utility>

namespace openmoo2::ui {
namespace {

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

constexpr std::array<Bilingual, kBuildListStartCount> kStarts{{{"no new colony", "keine neue Kolonie"},
                                                               {"every new colony", "jede neue Kolonie"},
                                                               {"new, rich planets", "neue, reiche Planeten"},
                                                               {"new, poor planets", "neue, arme Planeten"}}};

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

// `count` buttons of `width` pixels side by side in the strip below the list.
render::Rect button_at(std::size_t index, std::int32_t count, std::int32_t width) {
    const std::int32_t whole = kPanel.rect().w;
    const std::int32_t pitch = (whole - 40) / count;
    return kPanel.button(20 + pitch / 2 + static_cast<std::int32_t>(index) * pitch, width);
}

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

void draw_frame(NativePainter& painter, const MetalArt& art, std::string_view title, std::int32_t column) {
    draw_metal_panel(painter, art, kPanel, title, column);
    draw_metal_rule(painter, art, kPanel, kPanel.at.y + kRuleDown);
}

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

template <std::size_t N>
void draw_buttons(NativePainter& painter, const MetalArt& art, const ButtonRow& buttons,
                  const std::array<Bilingual, N>& words, Language language) {
    for (std::size_t i = 0; i < N; ++i) {
        draw_socket(painter, art, buttons.rect(i));
        draw_button(painter, art.button, buttons.rect(i), words[i].in(language), buttons.held() == i,
                    buttons.enabled(i));
    }
}

ClickSound button_sound(const ButtonRow& buttons, std::size_t index) {
    return buttons.enabled(index) ? ClickSound::button : ClickSound::none;
}

bool left_press(const InputEvent& e) {
    return e.type == InputEvent::Type::mouse_down && e.button == MouseButton::left;
}
bool leaves(const InputEvent& e) {  // a right click, or a click beside the panel
    return e.type == InputEvent::Type::mouse_down &&
           (e.button == MouseButton::right || (e.button == MouseButton::left && !kPanel.rect().contains(e.pos)));
}

}  // namespace

render::Rect build_lists_row_rect(std::size_t visible_row) noexcept {
    return span_rect(visible_row + 1, kTextLeft - 6, kScrollLeft - 2);
}
render::Rect build_lists_start_rect(std::size_t visible_row) noexcept {
    return span_rect(visible_row + 1, kStartLeft, kScrollLeft - 2);
}
render::Rect build_lists_button_rect(std::size_t index) noexcept {
    // Wider ones for the words that are longer in German.
    constexpr std::array<std::int32_t, 5> kWidths{80, 68, 96, 96, 84};
    constexpr std::int32_t kGap = 12;
    std::int32_t left = (kPanel.rect().w - 424 - 4 * kGap) / 2;  // 424 = all widths
    for (std::size_t i = 0; i < std::min(index, kWidths.size()); ++i) {
        left += kWidths[i] + kGap;
    }
    const std::int32_t width = kWidths[std::min(index, kWidths.size() - 1)];
    return kPanel.button(left + width / 2, width);
}
render::Rect build_edit_all_rect(std::size_t visible_row) noexcept {
    return span_rect(visible_row + 2, kTextLeft - 6, kAllBarLeft - 2);
}
render::Rect build_edit_item_rect(std::size_t visible_row) noexcept {
    return span_rect(visible_row + 2, kItemLeft - 4, kScrollLeft - 2);
}
render::Rect build_edit_button_rect(std::size_t index) noexcept {
    return button_at(index, 4, 104);
}
render::Rect build_targets_button_rect(std::size_t index) noexcept {
    return button_at(index, 4, 104);
}

// ---- the lists --------------------------------------------------------------------------------------------------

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
}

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

void BuildListsScreen::store() {
    scroller_.set_total(rows());
    if (hooks_.changed) {
        hooks_.changed(lists_);
    }
}

void BuildListsScreen::next_start(std::size_t list) {
    const auto next = (static_cast<std::size_t>(lists_[list].start) + 1) % kBuildListStartCount;
    assign_build_list(lists_, list, static_cast<BuildListStart>(next));
    store();
}

Transition BuildListsScreen::edit(std::optional<std::size_t> list) {
    BuildList start;
    if (list) {
        start = lists_[*list];
    } else {
        for (std::size_t n = lists_.size() + 1; start.name.empty(); ++n) {  // the first free number
            const std::string name = std::format("{} {}", art_.language == Language::german ? "Liste" : "List", n);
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
    return Transition::push(
        std::make_unique<BuildListEditScreen>(art_, std::move(start), place_.queue, std::move(done)));
}

Transition BuildListsScreen::press(std::size_t button) {
    const bool sure = std::exchange(sure_, false);
    if (button == 4) {
        return Transition::pop();
    }
    if (!buttons_.enabled(button)) {
        return Transition::stay();
    }
    switch (button) {
        case 0:
            if (forget_row(*selected_)) {
                hooks_.forget();
                place_.waiting.clear();
                scroller_.set_total(rows());
                select(rows() > 0 ? std::optional<std::size_t>{0} : std::nullopt);
                return Transition::stay();
            }
            return hooks_.use(lists_[*selected_]);
        case 1:
            return edit(std::nullopt);
        case 2:
            return edit(selected_);
        case 3:
            if (!sure) {
                sure_ = true;
                break;
            }
            lists_.erase(lists_.begin() + static_cast<std::ptrdiff_t>(*selected_));
            store();
            select(rows() > 0 ? std::optional{std::min(*selected_, rows() - 1)} : std::nullopt);
            break;
        default:
            break;
    }
    return Transition::stay();
}

std::optional<std::size_t> BuildListsScreen::row_at(render::Point at) const noexcept {
    for (std::size_t v = 0; v < kBuildListRows; ++v) {
        const std::size_t row = scroller_.first() + v;
        if (row < rows() && build_lists_row_rect(v).contains(at)) {
            return row;
        }
    }
    return std::nullopt;
}

Transition BuildListsScreen::key(const InputEvent& e) {
    switch (e.key) {
        case Key::escape:
            return Transition::pop();
        case Key::enter:
            return press(0);
        case Key::up:
        case Key::down:
            if (rows() > 0) {
                const std::size_t now = selected_.value_or(0);
                select(e.key == Key::up ? now - (now > 0 ? 1 : 0) : std::min(now + 1, rows() - 1));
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
                next_start(*row);
            }
        }
    }
    return Transition::stay();
}

ClickSound BuildListsScreen::click_sound(render::Point at) const {
    if (const auto b = buttons_.at(at)) {
        return button_sound(buttons_, *b);
    }
    const bool scrolls = scroller_.scrolls() && scroller_.bar().contains(at);
    return row_at(at) || scrolls || !kPanel.rect().contains(at) ? ClickSound::field : ClickSound::none;
}

std::string BuildListsScreen::help_text() const {
    const bool german = art_.language == Language::german;
    const auto row = hover_ && *hover_ < rows() ? hover_ : selected_;
    if (sure_) {
        return german ? "Noch einmal LÖSCHEN entfernt die Liste. Was in den Kolonien gebaut wird, bleibt."
                      : "DELETE once more removes the list. What the colonies build stays.";
    }
    if (!row) {
        return german ? "Eine Bauliste sagt, was eine Kolonie der Reihe nach bauen soll. NEU legt eine an."
                      : "A build list says what a colony shall build, in order. NEW makes one.";
    }
    if (forget_row(*row)) {
        return std::format("{}: {}", german ? "Hier wartet" : "Waiting here", item_names(art_, place_.waiting));
    }
    const std::vector<std::int16_t>& items = lists_[*row].items;
    return items.empty() ? std::string{german ? "Diese Liste ist leer." : "This list is empty."}
                         : item_names(art_, items);
}

void BuildListsScreen::draw(Surface& surface) {
    if (!art_.metal) {
        return;
    }
    surface.clear_clip();
    const MetalArt& art = *art_.metal;
    const bool german = art_.language == Language::german;
    NativePainter painter(surface, art.palette, art.fonts.get());
    draw_frame(painter, art, german ? "Baulisten" : "Build lists", 0);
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
                         german ? std::format("Nichts soll mehr warten ({})", place_.waiting.size())
                                : std::format("Nothing shall wait any more ({})", place_.waiting.size()));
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
        {{"Use", "Geben"}, {"New", "Neu"}, {"Edit", "Ändern"}, {"Delete", "Löschen"}, {"Close", "Zu"}}};
    draw_buttons(painter, art, buttons_, words, art_.language);
}

// ---- one list ---------------------------------------------------------------------------------------------------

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
        return ea != eb ? ea : (ea ? a > b : art_.names.at(a) < art_.names.at(b));
    });
    all_scroller_.set_total(all_.size());
    items_changed();
}

void BuildListEditScreen::items_changed() {
    list_.items = tidy_build_items(list_.items);
    item_scroller_.set_total(list_.items.size());
    picked_.reset();
    buttons_.enable(0, !queue_.empty() && queue_ != list_.items);
    buttons_.enable(1, !list_.items.empty());
    buttons_.enable(2, !tidy_build_list_name(list_.name).empty());
}

void BuildListEditScreen::toggle(std::int16_t code) {
    const auto it = std::ranges::find(list_.items, code);
    if (it != list_.items.end()) {
        list_.items.erase(it);
    } else if (picked_) {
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

Transition BuildListEditScreen::press(std::size_t button) {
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

Transition BuildListEditScreen::type(const InputEvent& e) {
    char c = 0;
    switch (e.key) {
        case Key::escape:
            return Transition::pop();
        case Key::enter:
            return press(2);
        case Key::backspace:
            while (!list_.name.empty()) {  // whole characters
                const auto last = static_cast<unsigned char>(list_.name.back());
                list_.name.pop_back();
                if ((last & 0xC0U) != 0x80U) {
                    break;
                }
            }
            break;
        case Key::space:
            c = ' ';
            break;
        case Key::character:
            c = e.shift && e.character >= 'a' && e.character <= 'z' ? static_cast<char>(e.character - 'a' + 'A')
                                                                    : e.character;
            break;
        default:
            break;
    }
    if (c != 0 && list_.name.size() < kBuildListNameMax) {
        list_.name.push_back(c);
    }
    buttons_.enable(2, !tidy_build_list_name(list_.name).empty());
    return Transition::stay();
}

Transition BuildListEditScreen::handle(const InputEvent& e) {
    if (e.type == InputEvent::Type::key_down) {
        return type(e);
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

void BuildListEditScreen::draw(Surface& surface) {
    if (!art_.metal) {
        return;
    }
    surface.clear_clip();
    const MetalArt& art = *art_.metal;
    const bool german = art_.language == Language::german;
    NativePainter painter(surface, art.palette, art.fonts.get());
    draw_frame(painter, art, german ? "Bauliste" : "Build list", 0);
    const std::int32_t left = kPanel.at.x + kTextLeft;
    const std::int32_t right = kPanel.at.x + kItemLeft;
    painter.text(kLit, {left, line_top(0) + kTextDown}, std::format("Name: {}_", list_.name));
    painter.text(kHeading, {left, line_top(1) + kTextDown}, german ? "Alles, was es gibt" : "All there is");
    painter.text(kHeading, {right, line_top(1) + kTextDown},
                 german ? "Diese Liste, der Reihe nach" : "This list, in order");
    for (std::size_t v = 0; v < kBuildEditRows; ++v) {
        if (const std::size_t i = all_scroller_.first() + v; i < all_.size()) {
            const render::Rect r = build_edit_all_rect(v);
            const bool on = std::ranges::find(list_.items, all_[i]) != list_.items.end();
            painter.lamp(art.switches[on ? 1 : 0], {r.x + 2, r.y + 3});
            painter.text(kLabel, {r.x + kLampText, r.y + kTextDown},
                         shortened(painter, kLabel, item_name(art_, all_[i]), r.w - kLampText - 2));
        }
        if (const std::size_t i = item_scroller_.first() + v; i < list_.items.size()) {
            const render::Rect r = build_edit_item_rect(v);
            const TextLook& look = picked_ == i ? kLit : kLabel;
            painter.text(look, {right + 14, r.y + kTextDown}, std::format("{}", i + 1), TextPlace::right);
            painter.text(look, {right + 22, r.y + kTextDown},
                         shortened(painter, look, item_name(art_, list_.items[i]), r.w - 30));
        }
    }
    draw_scroll_bar(surface, art.scroll, all_scroller_);
    draw_scroll_bar(surface, art.scroll, item_scroller_);
    draw_help(painter,
              picked_ ? (german ? "Klick auf einen anderen Eintrag: dorthin. Noch ein Klick auf denselben: weg damit."
                                : "Click another entry to move it there. Click the same one again to take it out.")
                      : (german ? "Klick links nimmt ein Gebäude auf oder heraus, Klick rechts nimmt einen Eintrag zum "
                                  "Verschieben. Den Namen einfach tippen. Was noch nicht gebaut werden kann, wartet."
                                : "Click on the left to add or remove a building, on the right to move an entry. Just "
                                  "type the name. What cannot be built yet waits."));
    constexpr std::array<Bilingual, 4> kWords{
        {{"From queue", "Aufträge"}, {"Clear", "Leeren"}, {"Accept", "Annehmen"}, {"Cancel", "Abbruch"}}};
    draw_buttons(painter, art, buttons_, kWords, art_.language);
}

// ---- the colonies -----------------------------------------------------------------------------------------------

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
    choose_all(false);
}

std::vector<std::uint16_t> BuildTargetsScreen::chosen() const {
    std::vector<std::uint16_t> out;
    for (std::size_t i = 0; i < colonies_.size(); ++i) {
        if (on_[i]) {
            out.push_back(colonies_[i].colony);
        }
    }
    return out;
}

void BuildTargetsScreen::choose(std::size_t row, bool on) {
    on_[row] = on;
    buttons_.enable(2, std::ranges::find(on_, true) != on_.end());
}

void BuildTargetsScreen::choose_all(bool on) {
    on_.assign(on_.size(), on);
    buttons_.enable(2, on && !on_.empty());
}

std::optional<std::size_t> BuildTargetsScreen::row_at(render::Point at) const noexcept {
    for (std::size_t v = 0; v < kBuildTargetRows; ++v) {
        const std::size_t row = scroller_.first() + v;
        if (row < colonies_.size() && build_lists_row_rect(v).contains(at)) {
            return row;
        }
    }
    return std::nullopt;
}

Transition BuildTargetsScreen::press(std::size_t button) {
    if (button == 3) {
        return Transition::pop();
    }
    if (button < 2) {
        choose_all(button == 0);
        return Transition::stay();
    }
    return buttons_.enabled(2) && done_ ? done_(chosen()) : Transition::stay();
}

Transition BuildTargetsScreen::handle(const InputEvent& e) {
    if (e.type == InputEvent::Type::key_down) {
        if (e.key == Key::escape) {
            return Transition::pop();
        }
        if (e.key == Key::enter) {
            return press(2);
        }
        if (e.key == Key::character && (e.character == 'a' || e.character == 'n')) {
            choose_all(e.character == 'a');
        } else if (e.key == Key::up || e.key == Key::down) {
            scroller_.scroll_by(e.key == Key::up ? -1 : 1);
        }
        return Transition::stay();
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

ClickSound BuildTargetsScreen::click_sound(render::Point at) const {
    if (const auto b = buttons_.at(at)) {
        return button_sound(buttons_, *b);
    }
    const bool scrolls = scroller_.scrolls() && scroller_.bar().contains(at);
    return row_at(at) || scrolls || !kPanel.rect().contains(at) ? ClickSound::field : ClickSound::none;
}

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
        painter.text(kLabel, {r.x + kLampText, r.y + kTextDown},
                     shortened(painter, kLabel, colonies_[row].name, kStartLeft - kTextLeft - kLampText - 2));
        painter.text(kLabel, {start, r.y + kTextDown},
                     shortened(painter, kLabel, colonies_[row].note, kScrollLeft - kStartLeft - 6));
    }
    draw_scroll_bar(surface, art.scroll, scroller_);
    draw_help(painter, german ? "Die Bauliste kommt hinter das, was dort schon gebaut wird. Was steht oder schon "
                                "bestellt ist, wird ausgelassen."
                              : "The list goes behind what is already ordered there. What stands or is ordered already "
                                "is left out.");
    constexpr std::array<Bilingual, 4> kWords{
        {{"All", "Alle"}, {"None", "Keine"}, {"Put on", "Geben"}, {"Cancel", "Abbruch"}}};
    draw_buttons(painter, art, buttons_, kWords, art_.language);
}

}  // namespace openmoo2::ui
