// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/game_scripts_screen.hpp"

#include <algorithm>
#include <array>
#include <utility>

#include "metal_list.hpp"
#include "openmoo2/core/log.hpp"

namespace openmoo2::ui {
namespace {

// Places in the panel, in pixels, as in the window Mods.
constexpr std::int32_t kLeft = 38, kTextDown = 4;
constexpr std::int32_t kRuleDown = kMetalFirstRow + static_cast<std::int32_t>(kGameScriptRows) * kMetalRowPitch + 5;
constexpr std::int32_t kAboutDown = kRuleDown + 11, kLinePitch = 14;
constexpr std::size_t kLines = 7;
constexpr std::int32_t kStateRoom = 150;
// The switches of the panels stand below the text, which then has three lines.
constexpr std::size_t kLinesBesideSwitches = 3;
constexpr std::int32_t kPanelsDown = kAboutDown + 3 * kLinePitch + 4;
constexpr std::int32_t kPanelsX = 88, kPanelPitch = 90, kPanelWidth = 84;
constexpr std::array<Bilingual, kModPanelScreens.size()> kPanelWords{
    {{"1 Map", "1 Karte"}, {"2 Colony", "2 Kolonie"}, {"3 Colonies", "3 Kolonien"}, {"4 Fleets", "4 Flotten"}}};

constexpr std::array<Bilingual, 2> kOrderWords{
    {{"5 May give orders when I press its button", "5 Darf Befehle geben, wenn ich seinen Knopf drücke"},
     {"6 May give orders by itself at the start of my turn",
      "6 Darf zu Beginn meines Spielzugs von selbst Befehle geben"}}};

constexpr std::array<Bilingual, kGameScriptsButtons> kButtonWords{
    {{"Page", "Seite"}, {"End script", "Beenden"}, {"All mods", "Alle Mods"}, {"Back", "Zurück"}}};

}  // namespace

render::Rect game_script_row_rect(std::size_t row) noexcept {
    const render::Rect list = kGameScriptsPanel.list();
    return {list.x, kGameScriptsPanel.at.y + kMetalFirstRow + static_cast<std::int32_t>(row) * kMetalRowPitch, list.w,
            kMetalRowPitch};
}

render::Rect game_scripts_button_rect(GameScriptsButton button) noexcept {
    constexpr std::int32_t kFirst = 88, kPitch = 113, kWidth = 104;
    return kGameScriptsPanel.button(kFirst + static_cast<std::int32_t>(button) * kPitch, kWidth);
}

render::Rect game_scripts_panel_rect(std::size_t screen) noexcept {
    return {kGameScriptsPanel.at.x + kLeft + kPanelsX + static_cast<std::int32_t>(screen) * kPanelPitch,
            kGameScriptsPanel.at.y + kPanelsDown, kPanelWidth, kMetalRowPitch};
}

render::Rect game_scripts_orders_rect(std::size_t which) noexcept {
    const render::Rect list = kGameScriptsPanel.list();
    return {kGameScriptsPanel.at.x + kLeft,
            kGameScriptsPanel.at.y + kPanelsDown + static_cast<std::int32_t>(which + 1) * kMetalRowPitch,
            list.w - 2 * (kGameScriptsPanel.at.x + kLeft - list.x), kMetalRowPitch};
}

GameScriptsScreen::GameScriptsScreen(std::shared_ptr<const MetalArt> art, Language language, Actions actions)
    : art_(std::move(art)),
      language_(language),
      actions_(std::move(actions)),
      buttons_({game_scripts_button_rect(GameScriptsButton::page), game_scripts_button_rect(GameScriptsButton::end),
                game_scripts_button_rect(GameScriptsButton::mods), game_scripts_button_rect(GameScriptsButton::back)}) {
    look();
    OPENMOO2_LOG_DEBUG("ui", "scripts of this game: {}", rows_.size());
}

// How the scripts stand now: one may have been ended in the question above, or by its own fault in its page.
void GameScriptsScreen::look() {
    if (actions_.rows) {
        rows_ = actions_.rows();
    }
    rows_.resize(std::min(rows_.size(), kGameScriptRows));
    chosen_ = rows_.empty() ? 0 : std::min(chosen_, rows_.size() - 1);
    const GameScriptRow none;
    const GameScriptRow& row = rows_.empty() ? none : rows_[chosen_];
    buttons_.enable(static_cast<std::size_t>(GameScriptsButton::page), row.page && actions_.open);
    buttons_.enable(static_cast<std::size_t>(GameScriptsButton::end), row.runs && actions_.end);
    buttons_.enable(static_cast<std::size_t>(GameScriptsButton::mods), static_cast<bool>(actions_.mods));
}

Transition GameScriptsScreen::tick() {
    look();
    return Transition::stay();
}

void GameScriptsScreen::switch_panel(std::size_t screen) {
    look();
    if (!rows_.empty() && actions_.panel && rows_[chosen_].panels.at(screen)) {
        actions_.panel(chosen_, screen);
        look();
    }
}

Transition GameScriptsScreen::switch_orders(std::size_t which) {
    look();
    if (rows_.empty() || !actions_.orders || !rows_[chosen_].orders.at(which)) {
        return Transition::stay();
    }
    Transition next = actions_.orders(chosen_, which);
    look();
    return next;
}

Transition GameScriptsScreen::press(GameScriptsButton button) {
    look();
    if (!buttons_.enabled(static_cast<std::size_t>(button))) {
        return Transition::stay();
    }
    switch (button) {
        case GameScriptsButton::page:
            return actions_.open(chosen_);
        case GameScriptsButton::end:
            return actions_.end(chosen_);
        case GameScriptsButton::mods:
            return actions_.mods();
        case GameScriptsButton::back:
            break;
    }
    return Transition::pop();
}

// Arrows choose, Enter opens the page, 1 to 4 switch the panels, 5 and 6 the orders, E ends the script, M opens the
// window Mods, Escape and the key of the pages go back.
Transition GameScriptsScreen::key(const InputEvent& e) {
    switch (e.key) {
        case Key::escape:
            return Transition::pop();
        case Key::enter:
        case Key::space:
            return press(GameScriptsButton::page);
        case Key::up:
            chosen_ -= chosen_ > 0 ? std::size_t{1} : std::size_t{0};
            look();
            break;
        case Key::down:
            ++chosen_;
            look();
            break;
        case Key::character:
            if (e.character == 'x' && !e.repeat) {
                return Transition::pop();
            }
            if (e.character >= '1' && e.character <= '4' && !e.repeat) {
                switch_panel(static_cast<std::size_t>(e.character - '1'));
            }
            if ((e.character == '5' || e.character == '6') && !e.repeat) {
                return switch_orders(static_cast<std::size_t>(e.character - '5'));
            }
            if (e.character == 'e') {
                return press(GameScriptsButton::end);
            }
            if (e.character == 'm') {
                return press(GameScriptsButton::mods);
            }
            break;
        default:
            break;
    }
    return Transition::stay();
}

Transition GameScriptsScreen::handle(const InputEvent& e) {
    if (e.type == InputEvent::Type::key_down) {
        return key(e);
    }
    const bool button_held = buttons_.active();
    if (const auto clicked = buttons_.handle(e)) {
        return press(static_cast<GameScriptsButton>(*clicked));
    }
    if (button_held || buttons_.active() || e.type != InputEvent::Type::mouse_down) {
        return Transition::stay();
    }
    if (e.button == MouseButton::right) {
        return Transition::pop();
    }
    for (std::size_t i = 0; e.button == MouseButton::left && i < rows_.size(); ++i) {
        if (game_script_row_rect(i).contains(e.pos)) {
            chosen_ = i;
            look();
        }
    }
    for (std::size_t p = 0; e.button == MouseButton::left && p < kModPanelScreens.size(); ++p) {
        if (game_scripts_panel_rect(p).contains(e.pos)) {
            switch_panel(p);
        }
    }
    for (std::size_t w = 0; e.button == MouseButton::left && w < kOrderWords.size(); ++w) {
        if (game_scripts_orders_rect(w).contains(e.pos)) {
            return switch_orders(w);
        }
    }
    return Transition::stay();
}

ClickSound GameScriptsScreen::click_sound(render::Point at) const {
    if (const auto b = buttons_.at(at)) {
        return buttons_.enabled(*b) ? ClickSound::button : ClickSound::none;
    }
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        if (game_script_row_rect(i).contains(at)) {
            return ClickSound::field;
        }
    }
    for (std::size_t p = 0; !rows_.empty() && p < kModPanelScreens.size(); ++p) {
        if (rows_[chosen_].panels[p] && game_scripts_panel_rect(p).contains(at)) {
            return ClickSound::field;
        }
    }
    for (std::size_t w = 0; !rows_.empty() && w < kOrderWords.size(); ++w) {
        if (rows_[chosen_].orders[w] && game_scripts_orders_rect(w).contains(at)) {
            return ClickSound::field;
        }
    }
    return ClickSound::none;
}

// The line the keys stand on.
MarkFields GameScriptsScreen::mark_fields() const {
    MarkFields out;
    out.light = MarkLight::orange;
    if (!rows_.empty()) {
        out.chosen = metal_line(kGameScriptsPanel, game_script_row_rect(chosen_));
    }
    return out;
}

void GameScriptsScreen::draw(Surface& surface) {
    if (!art_) {
        return;
    }
    surface.clear_clip();
    const MetalArt& art = *art_;
    NativePainter painter(surface, art.palette, art.fonts.get());
    const MetalPanel& panel = kGameScriptsPanel;
    constexpr Bilingual kHead{"Mods in this game", "Mods in diesem Spiel"};
    draw_metal_panel(painter, art, panel, kHead.in(language_), 0);
    draw_metal_rule(painter, art, panel, panel.at.y + kRuleDown);
    const render::Rect list = panel.list();
    const std::int32_t left = panel.at.x + kLeft;
    const std::int32_t right = list.x + list.w - (left - list.x);
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        const render::Rect r = game_script_row_rect(i);
        const TextLook& look = i == chosen_ ? metal_list::kLit : rows_[i].runs ? metal_list::kLabel : metal_list::kDim;
        const std::int32_t taken =
            painter.text(metal_list::kDim, {right, r.y + kTextDown},
                         shortened(painter, metal_list::kDim, rows_[i].state, kStateRoom), TextPlace::right);
        painter.text(look, {left, r.y + kTextDown},
                     shortened(painter, look, rows_[i].title, right - taken - 12 - left));
    }
    if (!rows_.empty()) {
        std::vector<std::string> lines =
            wrap_paragraphs(painter, metal_list::kLabel, rows_[chosen_].about, right - left);
        const bool panels = rows_[chosen_].has_panels();
        const bool orders = rows_[chosen_].has_orders();
        lines.resize(std::min(lines.size(), panels || orders ? kLinesBesideSwitches : kLines));
        for (std::size_t i = 0; i < lines.size(); ++i) {
            painter.line(metal_list::kLabel,
                         {left, panel.at.y + kAboutDown + static_cast<std::int32_t>(i) * kLinePitch}, lines[i]);
        }
        if (panels) {
            constexpr Bilingual kPanels{"Panels beside:", "Tafeln neben:"};
            painter.text(metal_list::kLabel, {left, panel.at.y + kPanelsDown + kTextDown}, kPanels.in(language_));
        }
        for (std::size_t p = 0; panels && p < kModPanelScreens.size(); ++p) {
            const std::optional<bool>& on = rows_[chosen_].panels[p];
            const render::Rect r = game_scripts_panel_rect(p);
            painter.lamp(art.switches[on.value_or(false) ? 1 : 0], {r.x, r.y + 1});
            painter.text(!on   ? metal_list::kDim
                         : *on ? metal_list::kLit
                               : metal_list::kLabel,
                         {r.x + art.switches[0].size.w + 6, r.y + kTextDown}, kPanelWords[p].in(language_));
        }
        for (std::size_t w = 0; orders && w < kOrderWords.size(); ++w) {
            const std::optional<bool>& on = rows_[chosen_].orders[w];
            const render::Rect r = game_scripts_orders_rect(w);
            painter.lamp(art.switches[on.value_or(false) ? 1 : 0], {r.x, r.y + 1});
            painter.text(!on   ? metal_list::kDim
                         : *on ? metal_list::kLit
                               : metal_list::kLabel,
                         {r.x + art.switches[0].size.w + 6, r.y + kTextDown}, kOrderWords[w].in(language_));
        }
    }
    for (std::size_t i = 0; i < kGameScriptsButtons; ++i) {
        draw_socket(painter, art, buttons_.rect(i));
        draw_button(painter, art.button, buttons_.rect(i), kButtonWords.at(i).in(language_), buttons_.held() == i,
                    buttons_.enabled(i));
    }
}

}  // namespace openmoo2::ui
