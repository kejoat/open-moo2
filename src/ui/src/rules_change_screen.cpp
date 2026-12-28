// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/rules_change_screen.hpp"

#include <algorithm>
#include <format>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/page_buttons.hpp"
#include "openmoo2/ui/rules_screen.hpp"

namespace openmoo2::ui {
namespace {

// The columns of the Rules window; the list has the whole width.
constexpr std::int32_t kLeft = 60;
constexpr std::int32_t kLabelOffset = 20;
constexpr std::int32_t kHeadingOffset = -2;
constexpr std::int32_t kTop = 49;
constexpr std::int32_t kLinePitch = 16;
constexpr std::int32_t kScrollX = 577;
constexpr std::int32_t kWarningTop = 284;
constexpr std::int32_t kTextPitch = kRulesChangePitch;
constexpr render::Point kNameBarAt{131, 0};
constexpr render::Point kTitleAt{321, 15};

std::size_t lines_visible(std::int32_t rows) noexcept {
    return kRulesChangeLines + static_cast<std::size_t>(std::max(rows - kScreenSize.h, 0) / kLinePitch);
}
render::Rect scroll_rect(std::int32_t rows) noexcept {
    return {kScrollX, kTop + 2, kScrollBarWidth, static_cast<std::int32_t>(lines_visible(rows)) * kLinePitch - 4};
}

}  // namespace

render::Rect rules_change_button(bool change, std::int32_t rows) noexcept {
    return rules_button_rect(change ? 1 : 0, {kScreenSize.w, rows});
}

// Makes the list; the names come from the registry in the player's language.
RulesChangeScreen::RulesChangeScreen(std::shared_ptr<const ConsoleArt> art,
                                     std::span<const sim::RuleOptionDef> registry, const sim::RuleChanges& changes,
                                     RulesChangeFacts facts, Change change, Language language)
    : art_(std::move(art)),
      facts_(std::move(facts)),
      change_(std::move(change)),
      language_(language),
      scroller_(scroll_rect(kScreenSize.h), kRulesChangeLines),
      buttons_({rules_change_button(false), rules_change_button(true)}),
      sides_(
          [this](Surface& s) {
              if (art_) {
                  s.set_palette(art_->palette);
                  NativePainter(s, art_->palette, art_->fonts.get()).image(art_->backdrop, {0, 0});
              }
          },
          [](const render::Framebuffer8& bare, render::Size size) { return make_large_pipe_frame(bare, size); }) {
    const bool german = language_ == Language::german;
    const auto list = [&](const std::vector<std::string>& ids, bool on, std::string_view heading) {
        if (ids.empty()) {
            return;
        }
        lines_.push_back({.heading = true, .on = on, .text = std::format("{} ({})", heading, ids.size())});
        for (const std::string& id : ids) {
            const sim::RuleOptionDef* d = sim::find_rule_option(registry, id);
            const std::string_view name = d == nullptr ? std::string_view{id} : german ? d->name_de : d->name_en;
            lines_.push_back({.on = on, .text = std::string{name}});
        }
    };
    list(changes.on, true, german ? "Wird eingeschaltet" : "Switched on");
    list(changes.off, false, german ? "Wird ausgeschaltet" : "Switched off");
    scroller_.set_total(lines_.size());
    OPENMOO2_LOG_DEBUG("ui", "rules change: {} on, {} off, the copy is {}", changes.on.size(), changes.off.size(),
                       facts_.copy);
}

std::vector<std::string> RulesChangeScreen::warning() const {
    const bool german = language_ == Language::german;
    std::vector<std::string> out;
    out.emplace_back(german ? "Regeln mitten im Spiel zu ändern kann zu unvorhergesehenen Problemen führen."
                            : "Changing rules in the middle of a game can lead to unforeseen problems.");
    out.push_back(german
                      ? std::format("Das Spiel wird davor so gespeichert, wie es jetzt ist: als {}. Willst du zurück: "
                                    "Klicke in der Ladeliste auf Ordner, dann auf \"Sicherungen\", und lade es dort.",
                                    facts_.copy)
                      : std::format("The game is saved first as it is now: as {}. To go back, click Folder "
                                    "in the load list, then \"Backups\", and load it there.",
                                    facts_.copy));
    out.emplace_back(german
                         ? "Die neuen Regeln gelten ab sofort. Was schon geschehen ist, bleibt. Die Befehle dieses "
                           "Spielzugs lassen sich danach nicht mehr zurücknehmen."
                         : "The new rules count from now on. What has happened stays. The orders of this turn cannot "
                           "be taken back afterwards.");
    if (facts_.several) {
        out.emplace_back(german
                             ? "Sie gelten für alle an diesem Computer: Ändere sie nur, wenn alle einverstanden sind."
                             : "They count for everybody at this computer: change them only when all agree.");
    }
    return out;
}

void RulesChangeScreen::canvas_changed() {
    const std::int32_t rows = canvas_height();
    scroller_.set_place(scroll_rect(rows), lines_visible(rows));
    buttons_.move(0, rules_change_button(false, rows));
    buttons_.move(1, rules_change_button(true, rows));
}

// Done: the window closes. Else it stays and says why.
Transition RulesChangeScreen::change() {
    problem_ = change_ ? change_() : std::string{};
    if (problem_.empty()) {
        return Transition::pop();
    }
    OPENMOO2_LOG_WARN("ui", "rules change: nothing was changed: {}", problem_);
    return Transition::stay();
}

// Enter changes, Escape changes nothing, the arrows scroll.
Transition RulesChangeScreen::on_key(Key pressed) {
    const auto page = static_cast<std::int32_t>(scroller_.visible()) - 1;
    switch (pressed) {
        case Key::escape:
            return Transition::pop();
        case Key::enter:
            return change();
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

// Keys, buttons, the bar; a right click changes nothing, as Cancel.
Transition RulesChangeScreen::handle(const InputEvent& event) {
    if (event.type == InputEvent::Type::key_down) {
        return on_key(event.key);
    }
    const bool held = buttons_.active();
    if (const auto clicked = buttons_.handle(event)) {
        return *clicked == 0 ? Transition::pop() : change();
    }
    if (held || buttons_.active() || scroller_.handle(event)) {
        return Transition::stay();
    }
    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::right) {
        return Transition::pop();
    }
    return Transition::stay();
}

ClickSound RulesChangeScreen::click_sound(render::Point at) const {
    if (buttons_.at(at)) {
        return ClickSound::button;
    }
    return scroller_.scrolls() && scroller_.bar().contains(at) ? ClickSound::field : ClickSound::none;
}

// The list above, the warning below it.
void RulesChangeScreen::draw(Surface& s) {
    if (!art_) {
        return;
    }
    const ConsoleArt& art = *art_;
    s.set_palette(art.palette);
    s.set_pointer_images(art.pointer_images);
    s.clear_clip();
    s.fill(0);
    NativePainter painter(s, art.palette, art.fonts.get());
    sides_.paint(s);
    painter.image(art.name_bar, kNameBarAt);
    const bool german = language_ == Language::german;
    const TextLook heading = rules_heading_look(art.palette);
    TextLook title = heading;
    title.outline = 0;
    painter.text(title, kTitleAt, german ? "Regeln ändern" : "Change the rules", TextPlace::centre);
    for (std::size_t v = 0; v < scroller_.visible() && scroller_.first() + v < lines_.size(); ++v) {
        const Line& line = lines_[scroller_.first() + v];
        const std::int32_t y = kTop + static_cast<std::int32_t>(v) * kLinePitch;
        if (line.heading) {
            painter.text(heading, {kLeft + kHeadingOffset, y}, line.text);
            continue;
        }
        painter.image(art.boxes[line.on ? 1 : 0], {kLeft, y + 2});
        painter.text(rules_option_look(art.palette, line.on, false), {kLeft + kLabelOffset, y + 2}, line.text);
    }
    // The warning; after a failure what went wrong stands in its place.
    std::int32_t y = kWarningTop + canvas_height() - kScreenSize.h;
    painter.text(heading, {kLeft + kHeadingOffset, y},
                 problem_.empty() ? (german ? "Bitte beachten" : "Please note")
                                  : (german ? "Nichts geändert" : "Nothing was changed"));
    y += kTextPitch + 8;
    // The first paragraph is the warning itself: bright, as what went wrong.
    bool first = true;
    for (const std::string& paragraph : problem_.empty() ? warning() : std::vector<std::string>{problem_}) {
        const TextLook text = rules_option_look(art.palette, first, false);
        for (const std::string& line : painter.wrap(text, paragraph, kRulesChangeTextWidth)) {
            painter.line(text, {kLeft + kHeadingOffset, y}, line);
            y += kTextPitch;
        }
        y += kRulesChangeGap;
        first = false;
    }
    draw_scroll_bar(s, art.scroll, scroller_);
    for (std::size_t i = 0; i < buttons_.count(); ++i) {
        const std::string_view label = i == 0   ? page_button_word(PageButton::cancel).in(language_)
                                       : german ? std::string_view{"Ändern"}
                                                : std::string_view{"Change"};
        draw_button(painter, art.button, buttons_.rect(i), label, buttons_.held() == i, true);
    }
}

}  // namespace openmoo2::ui
