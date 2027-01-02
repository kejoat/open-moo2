// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The note behind the orders of a mod (mod_orders_screen.hpp).
#include "openmoo2/ui/mod_orders_screen.hpp"

#include <algorithm>
#include <array>
#include <utility>

#include "book_look.hpp"
#include "openmoo2/core/log.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::int32_t kLeft = 38;       // from the edge of the panel to what is read, as in the list of the scripts
constexpr std::int32_t kWhoseDown = 41;  // from the top of the panel
constexpr std::int32_t kRuleDown = kWhoseDown + 20;
constexpr std::int32_t kWordsDown = kRuleDown + 14;
constexpr std::int32_t kPitch = 15;
constexpr std::int32_t kBelow = 12;                                         // free above the lower edge of the field
constexpr std::int32_t kRest = 15;                                          // ticks, a quarter of a second
constexpr TextLook kRefused = book_look::text({29, 29, 31}, {10, 10, 12});  // an order that was not given

render::Rect button_rect(const MetalPanel& panel, std::size_t button) noexcept {
    constexpr std::int32_t kFirst = 88, kStep = 113, kWidth = 104;
    return panel.button(kFirst + static_cast<std::int32_t>(button) * kStep, kWidth);
}

// The rows of the list and its bar.
struct ListPlace {
    render::Rect rows{}, bar{};
    std::size_t visible = 1;
};
ListPlace list_place() noexcept {
    const render::Rect field = kModOrdersList.list();
    const std::int32_t left = kModOrdersList.at.x + kLeft;
    const std::int32_t top = kModOrdersList.at.y + kWordsDown;
    ListPlace out;
    out.visible = static_cast<std::size_t>(std::max((field.y + field.h - kBelow - top) / kPitch, 1));
    const std::int32_t height = static_cast<std::int32_t>(out.visible) * kPitch;
    out.bar = {field.x + field.w - kScrollBarWidth - 8, top, kScrollBarWidth, height};
    out.rows = {left, top, out.bar.x - 10 - left, height};
    return out;
}

}  // namespace

ModOrdersScreen::ModOrdersScreen(std::shared_ptr<const MetalArt> art, ModOrdersNote note, Language language,
                                 Hooks hooks)
    : art_(std::move(art)),
      note_(std::move(note)),
      language_(language),
      hooks_(std::move(hooks)),
      rest_(kRest),
      buttons_({button_rect(kModOrdersPanel, 0), button_rect(kModOrdersPanel, 1), button_rect(kModOrdersPanel, 2),
                button_rect(kModOrdersPanel, 3)}),
      scroller_(list_place().bar, list_place().visible) {
    place_parts();
    OPENMOO2_LOG_DEBUG("ui", "orders of a mod: {} lines", note_.lines.size());
}

void ModOrdersScreen::place_parts() {
    for (std::size_t b = 0; b < kModOrdersButtons; ++b) {
        buttons_.move(b, button_rect(panel(), b));
    }
    buttons_.enable(static_cast<std::size_t>(ModOrdersButton::show), !note_.lines.empty());
    buttons_.enable(static_cast<std::size_t>(ModOrdersButton::back), note_.can_go_back && hooks_.back);
    buttons_.enable(static_cast<std::size_t>(ModOrdersButton::stop), note_.can_stop && hooks_.stop);
    scroller_.set_total(list_ ? note_.lines.size() : 0);
}

Transition ModOrdersScreen::tick() {
    rest_ = std::max(rest_ - 1, 0);
    return Transition::stay();
}

Transition ModOrdersScreen::press(ModOrdersButton button) {
    if (!buttons_.enabled(static_cast<std::size_t>(button))) {
        return Transition::stay();
    }
    switch (button) {
        case ModOrdersButton::show:
            list_ = !list_;
            scroller_.scroll_to(0);
            break;
        case ModOrdersButton::back:
            note_ = hooks_.back();
            note_.can_go_back = false;  // once, whatever comes back
            list_ = false;
            break;
        case ModOrdersButton::stop:
            note_ = hooks_.stop();
            note_.can_stop = false;
            list_ = list_ && !note_.lines.empty();
            break;
        case ModOrdersButton::close:
            return Transition::pop();
    }
    place_parts();
    return Transition::stay();
}

// S shows the orders, Page Up, Page Down, Home and End move them as in every list of ours. U takes them back as
// everywhere, Enter and Escape close. STOP has no letter of its own: the arrows lead to it.
Transition ModOrdersScreen::handle(const InputEvent& e) {
    if (rest_ > 0 && (e.type == InputEvent::Type::key_down || e.type == InputEvent::Type::mouse_down)) {
        return Transition::stay();
    }
    if (e.type == InputEvent::Type::key_down) {
        switch (e.key) {
            case Key::escape:
            case Key::enter:
                return e.repeat ? Transition::stay() : Transition::pop();
            case Key::page_up:
            case Key::page_down:
                scroller_.scroll_by((e.key == Key::page_up ? -1 : 1) *
                                    std::max(static_cast<std::int32_t>(scroller_.visible()) - 1, 1));
                break;
            case Key::home:
                scroller_.scroll_to(0);
                break;
            case Key::end:
                scroller_.scroll_by(static_cast<std::int32_t>(note_.lines.size()));
                break;
            case Key::character:
                if (!e.repeat && (e.character == 's' || e.character == 'u')) {
                    return press(e.character == 's' ? ModOrdersButton::show : ModOrdersButton::back);
                }
                break;
            default:
                break;
        }
        return Transition::stay();
    }
    const bool held = buttons_.active();
    if (const auto clicked = buttons_.handle(e)) {
        return press(static_cast<ModOrdersButton>(*clicked));
    }
    if (held || buttons_.active() || (list_ && scroller_.handle(e))) {
        return Transition::stay();
    }
    return e.type == InputEvent::Type::mouse_down && e.button == MouseButton::right ? Transition::pop()
                                                                                    : Transition::stay();
}

std::int32_t ModOrdersScreen::scroll_list(std::int32_t lines) {
    const auto before = static_cast<std::int32_t>(scroller_.first());
    scroller_.scroll_by(lines);
    return static_cast<std::int32_t>(scroller_.first()) - before;
}

ClickSound ModOrdersScreen::click_sound(render::Point at) const {
    if (rest_ > 0) {
        return ClickSound::none;
    }
    if (const auto b = buttons_.at(at)) {
        return buttons_.enabled(*b) ? ClickSound::button : ClickSound::none;
    }
    return list_ && scroller_.scrolls() && scroller_.bar().contains(at) ? ClickSound::field : ClickSound::none;
}

// The mark begins on the button that only closes.
MarkFields ModOrdersScreen::mark_fields() const {
    MarkFields out;
    for (std::size_t b = 0; b < kModOrdersButtons; ++b) {
        if (buttons_.enabled(b)) {
            out.add_button(buttons_.rect(b));
        }
    }
    out.first = out.places.size() - 1;
    return out;
}

void ModOrdersScreen::draw(Surface& surface) {
    if (!art_) {
        return;
    }
    surface.clear_clip();
    const MetalArt& art = *art_;
    NativePainter painter(surface, art.palette, art.fonts.get());
    constexpr Bilingual kHead{"Orders of a mod", "Befehle eines Mods"};
    draw_metal_panel(painter, art, panel(), kHead.in(language_), 0);
    const render::Rect field = panel().list();
    const std::int32_t left = panel().at.x + kLeft;
    const std::int32_t right = field.x + field.w - (left - field.x);
    const std::int32_t top = panel().at.y;
    const std::int32_t taken =
        painter.text(book_look::kLabel, {right, top + kWhoseDown}, note_.when, TextPlace::right) + 12;
    painter.text(book_look::kOpen, {left, top + kWhoseDown},
                 shortened(painter, book_look::kOpen, note_.whose, right - taken - left));
    draw_metal_rule(painter, art, panel(), top + kRuleDown);
    if (list_) {
        const ListPlace place = list_place();
        for (std::size_t v = 0; v < place.visible && scroller_.first() + v < note_.lines.size(); ++v) {
            const ModOrdersNote::Line& line = note_.lines[scroller_.first() + v];
            const TextLook& look = line.given ? book_look::kText : kRefused;
            painter.text(look, {place.rows.x, place.rows.y + static_cast<std::int32_t>(v) * kPitch},
                         shortened(painter, look, line.text, place.rows.w));
        }
        if (scroller_.scrolls()) {
            draw_scroll_bar(surface, art.scroll, scroller_);
        }
    } else {
        const auto room =
            static_cast<std::size_t>(std::max((field.y + field.h - kBelow - (top + kWordsDown)) / kPitch, 1));
        std::vector<std::string> lines = wrap_paragraphs(painter, book_look::kText, note_.words, right - left);
        left_out_ = lines.size() - std::min(lines.size(), room);
        lines.resize(lines.size() - left_out_);
        for (std::size_t i = 0; i < lines.size(); ++i) {
            // Wrapped lines are in the signs of the fonts already: line(), not text().
            painter.line(book_look::kText, {left, top + kWordsDown + static_cast<std::int32_t>(i) * kPitch}, lines[i]);
        }
    }
    constexpr std::array<Bilingual, kModOrdersButtons> kWords{
        {{"Show", "Zeigen"}, {"Take back", "Zurücknehmen"}, {"Stop", "Stopp"}, {"Close", "Schließen"}}};
    for (std::size_t b = 0; b < kModOrdersButtons; ++b) {
        draw_socket(painter, art, buttons_.rect(b));
        draw_button(painter, art.button, buttons_.rect(b), kWords.at(b).in(language_),
                    buttons_.held() == b || (b == 0 && list_), buttons_.enabled(b));
    }
}

}  // namespace openmoo2::ui
