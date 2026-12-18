// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/rules_screen.hpp"

#include <algorithm>
#include <format>

#include "openmoo2/ui/colour_finder.hpp"
#include "openmoo2/ui/new_game_screens.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::size_t kPalette = 9;
constexpr std::size_t kBodyFont = 2;
constexpr std::size_t kTitleFont = 4;
constexpr std::int32_t kLeft = 40;
constexpr std::int32_t kWidth = 560;
constexpr std::int32_t kListHeight = 11 * kRulesRowHeight + 8;
static_assert(kRulesRowsVisible == 11);
// The wanted colours in 6-bit VGA values, same order as RulesColour.
constexpr std::array<formats::Vga6, rc_count> kWanted{
    {{3, 4, 10}, {8, 10, 20}, {16, 20, 36}, {58, 60, 63}, {30, 34, 46}, {20, 46, 63}, {10, 24, 46}, {46, 36, 16}}};

constexpr std::int32_t kScrollBarWidth = 12;
constexpr std::int32_t kRowWidth = kWidth - kScrollBarWidth - 6;  // the rows leave room for the scroll bar

// The window's texts in both languages (UTF-8; drawn through render::utf8_to_font_text).
struct Texts {
    std::string_view title, preset, none, all, recommended, custom, fixes, changes, not_implemented, changes_gameplay,
        point_at, not_selectable, original_rules, modified_rules, back, accept;
};
constexpr Texts kEnglish{"Game rules",
                         "Preset",
                         "None",
                         "All",
                         "Recommended",
                         "Custom",
                         "Bug fixes",
                         "Rule changes",
                         "not yet implemented",
                         "changes gameplay",
                         "Point at an option to read what it changes.",
                         "Not yet implemented: this option cannot be switched on yet.",
                         "Original 1.31 rules",
                         "Modified rules: {} option(s) on",
                         "Back",
                         "Accept"};
constexpr Texts kGerman{"Spielregeln",
                        "Voreinstellung",
                        "Keine",
                        "Alle",
                        "Empfohlen",
                        "Eigene",
                        "Fehlerbehebungen",
                        "Regeländerungen",
                        "noch nicht umgesetzt",
                        "ändert das Spiel",
                        "Zeige auf eine Option, um zu lesen, was sie ändert.",
                        "Noch nicht umgesetzt: Diese Option lässt sich noch nicht einschalten.",
                        "Originalregeln 1.31",
                        "Geänderte Regeln: {} Option(en) an",
                        "Zurück",
                        "Übernehmen"};
const Texts& texts_of(Language l) {
    return l == Language::german ? kGerman : kEnglish;
}

void text(Surface& s, const RulesArt& art, std::size_t font, std::uint8_t colour, render::Point at,
          std::string_view str) {
    if (!art.fonts) {
        return;
    }
    render::TextStyle style;
    style.font = font;
    style.colours.fill(colour);
    render::draw_text(s.pixels(), *art.fonts, style, at, render::utf8_to_font_text(str), nullptr);
}

std::int32_t width_of(const RulesArt& art, std::size_t font, std::string_view str) {
    if (!art.fonts) {
        return 0;
    }
    render::TextStyle style;
    style.font = font;
    return render::text_width(*art.fonts, style, render::utf8_to_font_text(str));
}

// A flat box: border colour, then the panel colour inside.
void box(Surface& s, render::Rect r, std::uint8_t fill, std::uint8_t border) {
    s.pixels().fill_rect(r, border);
    s.pixels().fill_rect({r.x + 1, r.y + 1, r.w - 2, r.h - 2}, fill);
}

bool has(const std::vector<std::string>& v, std::string_view id) {
    return std::find(v.begin(), v.end(), id) != v.end();
}

}  // namespace

render::Rect rules_preset_rect(std::size_t index) {
    return {kLeft + 100 + static_cast<std::int32_t>(index) * 112, 50, 104, 24};
}
render::Rect rules_tab_rect(std::size_t index) {
    return {kLeft + static_cast<std::int32_t>(index) * 132, 82, 128, 22};
}
render::Rect rules_row_rect(std::size_t visible_row) {
    return {kLeft, kRulesRowTop + 4 + static_cast<std::int32_t>(visible_row) * kRulesRowHeight, kRowWidth,
            kRulesRowHeight - 2};
}
render::Rect rules_scroll_track_rect() {
    return {kLeft + kWidth - kScrollBarWidth - 2, kRulesRowTop + 2, kScrollBarWidth, kListHeight - 4};
}
render::Rect rules_scroll_thumb_rect(std::size_t first, std::size_t total) {
    const render::Rect track = rules_scroll_track_rect();
    if (total <= kRulesRowsVisible) {
        return track;
    }
    const auto t = static_cast<std::int32_t>(total);
    const std::int32_t h = std::max<std::int32_t>(16, track.h * static_cast<std::int32_t>(kRulesRowsVisible) / t);
    const std::int32_t span = track.h - h;
    const auto max_first = static_cast<std::int32_t>(total - kRulesRowsVisible);
    const std::int32_t top = track.y + span * std::min(static_cast<std::int32_t>(first), max_first) / max_first;
    return {track.x, top, track.w, h};
}
std::size_t rules_first_for_thumb_top(std::int32_t thumb_top, std::size_t total) {
    if (total <= kRulesRowsVisible) {
        return 0;
    }
    const render::Rect track = rules_scroll_track_rect();
    const render::Rect thumb = rules_scroll_thumb_rect(0, total);
    const std::int32_t span = track.h - thumb.h;
    const auto max_first = static_cast<std::int32_t>(total - kRulesRowsVisible);
    const std::int32_t rel = std::clamp(thumb_top - track.y, 0, span);
    return static_cast<std::size_t>((rel * max_first + span / 2) / span);
}
render::Rect rules_button_rect(std::size_t index) {
    return {index == 0 ? kLeft : kLeft + kWidth - 140, 440, 140, 26};
}

Expected<std::shared_ptr<const RulesArt>, std::string> load_rules_art(Assets& assets) {
    auto art = std::make_shared<RulesArt>();
    auto pal = assets.font_palette(kPalette);
    if (!pal) {
        return Unexpected<std::string>{std::format("rules window: {}", pal.error())};
    }
    art->base_palette = (*pal)->colours;
    art->pointer_images = *pal;
    const ColourFinder finder(art->base_palette);
    for (std::size_t i = 0; i < rc_count; ++i) {
        art->colours[i] = finder.closest(kWanted[i]);
    }
    auto fonts = assets.fonts();
    if (!fonts) {
        return Unexpected<std::string>{std::format("rules window: {}", fonts.error())};
    }
    art->fonts = std::make_shared<const render::FontSet>(render::with_composed_umlauts(**fonts));
    return std::shared_ptr<const RulesArt>{std::move(art)};
}

RulesScreen::RulesScreen(std::shared_ptr<const RulesArt> art, std::span<const sim::RuleOptionDef> registry,
                         sim::RuleMode mode, std::vector<std::string> initial, Accept accept, Language language)
    : art_(std::move(art)), registry_(registry), accept_(std::move(accept)), language_(language) {
    state_.mode = mode;
    std::sort(initial.begin(), initial.end());
    state_.enabled = std::move(initial);
}

std::vector<const sim::RuleOptionDef*> RulesScreen::page_rows() const {
    std::vector<const sim::RuleOptionDef*> rows;
    const sim::RuleOptionKind want =
        state_.page == RulesPage::fixes ? sim::RuleOptionKind::fix : sim::RuleOptionKind::opt;
    for (const sim::RuleOptionDef& d : registry_) {
        if (d.kind == want && sim::available_in(d, state_.mode)) {
            rows.push_back(&d);
        }
    }
    return rows;
}

void RulesScreen::set_preset(sim::RulePreset preset) {
    if (preset == sim::RulePreset::custom) {
        return;
    }
    if (preset == sim::RulePreset::all && state_.mode != sim::RuleMode::classic) {
        return;
    }
    state_.enabled = sim::preset_options(registry_, state_.mode, preset);
    state_.note.clear();
}

void RulesScreen::toggle(const sim::RuleOptionDef& def) {
    if (!sim::selectable_in(def, state_.mode)) {
        state_.note = std::string{texts_of(language_).not_selectable};
        return;
    }
    state_.note.clear();
    auto it = std::find(state_.enabled.begin(), state_.enabled.end(), def.id);
    if (it != state_.enabled.end()) {
        state_.enabled.erase(it);
    } else {
        state_.enabled.emplace_back(def.id);
        std::sort(state_.enabled.begin(), state_.enabled.end());
    }
}

void RulesScreen::scroll_by(std::int32_t rows) {
    const std::size_t total = page_rows().size();
    const std::size_t max_first = total > kRulesRowsVisible ? total - kRulesRowsVisible : 0;
    const auto next =
        std::clamp(static_cast<std::int32_t>(state_.first) + rows, 0, static_cast<std::int32_t>(max_first));
    state_.first = static_cast<std::size_t>(next);
}

Transition RulesScreen::click(render::Point p) {
    // The scroll bar: a press on the thumb starts dragging it, a press on the track elsewhere centres it there.
    const std::size_t total_rows = page_rows().size();
    if (total_rows > kRulesRowsVisible && rules_scroll_track_rect().contains(p)) {
        const render::Rect thumb = rules_scroll_thumb_rect(state_.first, total_rows);
        state_.drag_offset = thumb.contains(p) ? p.y - thumb.y : thumb.h / 2;
        state_.dragging_thumb = true;
        state_.first = rules_first_for_thumb_top(p.y - state_.drag_offset, total_rows);
        return Transition::stay();
    }
    constexpr std::size_t presets = 4;
    const std::array<sim::RulePreset, 4> order{sim::RulePreset::none, sim::RulePreset::all,
                                               sim::RulePreset::recommended, sim::RulePreset::custom};
    for (std::size_t i = 0; i < presets; ++i) {
        // Remake has no "All" preset (ADR 0006): its place in the row stays empty.
        const bool absent = order[i] == sim::RulePreset::all && state_.mode != sim::RuleMode::classic;
        if (!absent && rules_preset_rect(i).contains(p)) {
            set_preset(order[i]);
            return Transition::stay();
        }
    }
    const std::size_t tabs = state_.mode == sim::RuleMode::remake ? 2 : 1;
    for (std::size_t i = 0; i < tabs; ++i) {
        if (rules_tab_rect(i).contains(p)) {
            state_.page = i == 0 ? RulesPage::fixes : RulesPage::changes;
            state_.first = 0;
            state_.cursor.reset();
            state_.note.clear();
            return Transition::stay();
        }
    }
    const auto rows = page_rows();
    for (std::size_t v = 0; v < kRulesRowsVisible; ++v) {
        const std::size_t idx = state_.first + v;
        if (idx < rows.size() && rules_row_rect(v).contains(p)) {
            state_.cursor = idx;
            toggle(*rows[idx]);
            return Transition::stay();
        }
    }
    if (rules_button_rect(0).contains(p)) {
        return Transition::pop();
    }
    if (rules_button_rect(1).contains(p)) {
        return accept_ ? accept_(state_.enabled) : Transition::stay();
    }
    return Transition::stay();
}

Transition RulesScreen::handle(const InputEvent& e) {
    if (e.type == InputEvent::Type::mouse_move) {
        state_.pressed_button.reset();
        const auto rows = page_rows();
        if (state_.dragging_thumb) {
            state_.first = rules_first_for_thumb_top(e.pos.y - state_.drag_offset, rows.size());
            return Transition::stay();
        }
        for (std::size_t v = 0; v < kRulesRowsVisible; ++v) {
            if (state_.first + v < rows.size() && rules_row_rect(v).contains(e.pos)) {
                state_.cursor = state_.first + v;
            }
        }
        return Transition::stay();
    }
    if (e.type == InputEvent::Type::mouse_down && e.button == MouseButton::left) {
        return click(e.pos);
    }
    if (e.type == InputEvent::Type::mouse_up) {
        state_.dragging_thumb = false;
        return Transition::stay();
    }
    if (e.type == InputEvent::Type::mouse_wheel) {
        scroll_by(-e.wheel * kRulesWheelRows);  // wheel up shows earlier rows
        return Transition::stay();
    }
    if (e.type != InputEvent::Type::key_down) {
        return Transition::stay();
    }
    const auto rows = page_rows();
    const auto move = [&](std::int32_t d) {
        if (rows.empty()) {
            return;
        }
        const auto cur = static_cast<std::int32_t>(state_.cursor.value_or(0));
        const auto next = std::clamp(cur + (state_.cursor ? d : 0), 0, static_cast<std::int32_t>(rows.size()) - 1);
        state_.cursor = static_cast<std::size_t>(next);
        if (state_.cursor < state_.first) {
            state_.first = *state_.cursor;
        } else if (*state_.cursor >= state_.first + kRulesRowsVisible) {
            state_.first = *state_.cursor + 1 - kRulesRowsVisible;
        }
    };
    switch (e.key) {
        case Key::escape:
            return Transition::pop();
        case Key::enter:
            return accept_ ? accept_(state_.enabled) : Transition::stay();
        case Key::up:
            move(-1);
            break;
        case Key::down:
            move(1);
            break;
        case Key::space:
            if (state_.cursor && *state_.cursor < rows.size()) {
                toggle(*rows[*state_.cursor]);
            }
            break;
        case Key::tab:
            if (state_.mode == sim::RuleMode::remake) {
                state_.page = state_.page == RulesPage::fixes ? RulesPage::changes : RulesPage::fixes;
                state_.first = 0;
                state_.cursor.reset();
                state_.note.clear();
            }
            break;
        default:
            break;
    }
    return Transition::stay();
}

void RulesScreen::draw(Surface& s) {
    const RulesArt& art = *art_;
    s.set_palette(art.base_palette);
    s.set_pointer_images(art.pointer_images);
    s.clear_clip();
    const auto& c = art.colours;
    s.pixels().fill(c[rc_back]);

    const Texts& tx = texts_of(language_);
    text(s, art, kTitleFont, c[rc_text], {kLeft, 16}, tx.title);
    const std::string_view mode = state_.mode == sim::RuleMode::classic ? "Classic" : "Remake";
    text(s, art, kBodyFont, c[rc_accent], {kLeft + kWidth - width_of(art, kBodyFont, mode), 20}, mode);

    // Preset row.
    text(s, art, kBodyFont, c[rc_dim], {kLeft, 56}, tx.preset);
    const sim::RulePreset current = sim::detect_preset(registry_, state_.mode, state_.enabled);
    const std::array<std::pair<sim::RulePreset, std::string_view>, 4> presets{
        {{sim::RulePreset::none, tx.none},
         {sim::RulePreset::all, tx.all},
         {sim::RulePreset::recommended, tx.recommended},
         {sim::RulePreset::custom, tx.custom}}};
    for (std::size_t i = 0; i < presets.size(); ++i) {
        if (presets[i].first == sim::RulePreset::all && state_.mode != sim::RuleMode::classic) {
            continue;  // Remake has no "All" preset
        }
        const render::Rect r = rules_preset_rect(i);
        const bool on = presets[i].first == current;
        box(s, r, on ? c[rc_select] : c[rc_panel], on ? c[rc_accent] : c[rc_border]);
        text(s, art, kBodyFont, on ? c[rc_text] : c[rc_dim],
             {r.x + (r.w - width_of(art, kBodyFont, presets[i].second)) / 2, r.y + 6}, presets[i].second);
    }

    // Pages.
    const std::array<std::string_view, 2> tabs{tx.fixes, tx.changes};
    const std::size_t tab_count = state_.mode == sim::RuleMode::remake ? 2 : 1;
    for (std::size_t i = 0; i < tab_count; ++i) {
        const bool on = (i == 0) == (state_.page == RulesPage::fixes);
        const render::Rect r = rules_tab_rect(i);
        box(s, r, on ? c[rc_select] : c[rc_panel], on ? c[rc_accent] : c[rc_border]);
        text(s, art, kBodyFont, on ? c[rc_text] : c[rc_dim],
             {r.x + (r.w - width_of(art, kBodyFont, tabs[i])) / 2, r.y + 4}, tabs[i]);
    }

    // List.
    box(s, {kLeft, kRulesRowTop, kWidth, kListHeight}, c[rc_panel], c[rc_border]);
    const auto rows = page_rows();
    if (rows.size() > kRulesRowsVisible) {
        const render::Rect track = rules_scroll_track_rect();
        const render::Rect thumb = rules_scroll_thumb_rect(state_.first, rows.size());
        s.pixels().fill_rect(track, c[rc_back]);
        box(s, thumb, state_.dragging_thumb ? c[rc_accent] : c[rc_select], c[rc_dim]);
    }
    for (std::size_t v = 0; v < kRulesRowsVisible && state_.first + v < rows.size(); ++v) {
        const std::size_t idx = state_.first + v;
        const sim::RuleOptionDef& d = *rows[idx];
        const render::Rect r = rules_row_rect(v);
        const bool selectable = sim::selectable_in(d, state_.mode);
        if (state_.cursor == idx) {
            s.pixels().fill_rect(r, c[rc_select]);
        }
        const bool on = has(state_.enabled, d.id);
        const render::Rect cb{r.x + 8, r.y + 4, 12, 12};
        box(s, cb, on ? c[rc_accent] : c[rc_panel], selectable ? c[rc_dim] : c[rc_border]);
        text(s, art, kBodyFont, selectable ? c[rc_text] : c[rc_dim], {r.x + 30, r.y + 4},
             language_ == Language::german ? d.name_de : d.name_en);
        if (!selectable) {
            const std::string_view tag = tx.not_implemented;
            text(s, art, kBodyFont, c[rc_stub], {r.x + r.w - width_of(art, kBodyFont, tag) - 8, r.y + 4}, tag);
        } else if (state_.mode == sim::RuleMode::classic && !d.recommended) {
            const std::string_view tag = tx.changes_gameplay;
            text(s, art, kBodyFont, c[rc_stub], {r.x + r.w - width_of(art, kBodyFont, tag) - 8, r.y + 4}, tag);
        }
    }

    // Help line.
    const std::int32_t help_top = kRulesRowTop + kListHeight + 8;
    box(s, {kLeft, help_top, kWidth, 62}, c[rc_panel], c[rc_border]);
    if (art.fonts && state_.cursor && *state_.cursor < rows.size()) {
        const auto lines =
            wrap_text(*art.fonts, kBodyFont,
                      render::utf8_to_font_text(language_ == Language::german ? rows[*state_.cursor]->help_de
                                                                              : rows[*state_.cursor]->help_en),
                      kWidth - 20);
        for (std::size_t i = 0; i < lines.size() && i < 4; ++i) {
            if (art.fonts) {
                render::TextStyle style;
                style.font = kBodyFont;
                style.colours.fill(c[rc_text]);
                render::draw_text(s.pixels(), *art.fonts, style,
                                  {kLeft + 10, help_top + 6 + static_cast<std::int32_t>(i) * 13}, lines[i], nullptr);
            }
        }
    } else {
        text(s, art, kBodyFont, c[rc_dim], {kLeft + 10, help_top + 6}, tx.point_at);
    }
    if (!state_.note.empty()) {
        text(s, art, kBodyFont, c[rc_stub], {kLeft + 10, help_top + 46}, state_.note);
    }

    // Status and buttons.
    const std::size_t on_count = state_.enabled.size();
    const std::string status = sim::rules_modified(state_.enabled)
                                   ? std::vformat(tx.modified_rules, std::make_format_args(on_count))
                                   : std::string{tx.original_rules};
    text(s, art, kBodyFont, sim::rules_modified(state_.enabled) ? c[rc_accent] : c[rc_dim], {kLeft + 160, 446}, status);
    const std::array<std::string_view, 2> labels{tx.back, tx.accept};
    for (std::size_t i = 0; i < 2; ++i) {
        const render::Rect r = rules_button_rect(i);
        box(s, r, i == 1 ? c[rc_select] : c[rc_panel], i == 1 ? c[rc_accent] : c[rc_border]);
        text(s, art, kBodyFont, c[rc_text], {r.x + (r.w - width_of(art, kBodyFont, labels[i])) / 2, r.y + 6},
             labels[i]);
    }
}

}  // namespace openmoo2::ui
