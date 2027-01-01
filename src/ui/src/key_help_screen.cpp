// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/key_help_screen.hpp"

#include <algorithm>
#include <array>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/key_map.hpp"
#include "openmoo2/ui/native_look.hpp"

namespace openmoo2::ui {

// The help lines of the keys whose comfort feature is on.
std::vector<KeyHelp> active_key_help(const ComfortFeatures& on, bool campaign, bool mod_pages) {
    std::vector<KeyHelp> out;
    for (const KeyHelp& line : key_help()) {
        const bool strip = line.on == &ComfortFeatures::campaign_goals;  // works with the keys for the screens only
        const bool of_mods = !strip && (line.action == kModPagesKeyLine || line.action == kModPanelsKeyLine);
        if ((line.on == nullptr || on.*(line.on)) && (campaign || (line.action != kCampaignKeyLine && !strip)) &&
            (mod_pages || !of_mods) && (on.screen_keys || !strip)) {
            out.push_back(line);
        }
    }
    return out;
}

namespace {

constexpr std::int32_t kColumnGap = 8;

// Shortens a key text that would push the meanings too far right.
std::string shorter_keys(std::string keys) {
    constexpr std::array<std::pair<std::string_view, std::string_view>, 5> kShorter{
        {{"Umschalt", "Umsch."}, {" + ", "+"}, {" / ", "/"}, {"  oder  ", " oder "}, {"  or  ", " or "}}};
    for (const auto& [from, to] : kShorter) {
        for (std::size_t at = keys.find(from); at != std::string::npos; at = keys.find(from, at + to.size())) {
            keys.replace(at, from.size(), to);
        }
    }
    return keys;
}

}  // namespace

// Places the meaning column; meanings that still do not fit end in dots.
std::vector<KeyHelpRow> key_help_rows(std::vector<KeyHelpRow> lines, std::int32_t room,
                                      const std::function<std::int32_t(std::string_view)>& width_of) {
    std::int32_t widest_meaning = 0;
    for (const KeyHelpRow& line : lines) {
        widest_meaning = std::max(widest_meaning, width_of(line.meaning));
    }
    const auto wanted = [&] {
        std::int32_t column = kKeyHelpMeaningX;
        for (const KeyHelpRow& line : lines) {
            column = std::max(column, width_of(line.keys) + kColumnGap);
        }
        return column;
    };
    std::int32_t column = wanted();
    if (column + widest_meaning > room) {
        for (KeyHelpRow& line : lines) {
            if (width_of(line.keys) + kColumnGap > kKeyHelpMeaningX) {
                line.keys = shorter_keys(std::move(line.keys));
            }
        }
        column = std::max(kKeyHelpMeaningX, std::min(wanted(), room - widest_meaning));
    }
    for (KeyHelpRow& line : lines) {
        line.meaning_x = std::max(column, width_of(line.keys) + kColumnGap);
        const std::int32_t left = room - line.meaning_x;
        if (width_of(line.meaning) <= left) {
            continue;
        }
        while (!line.meaning.empty() && width_of(line.meaning + "...") > left) {
            drop_last_character(line.meaning);
        }
        line.meaning += "...";
    }
    return lines;
}

KeyHelpScreen::KeyHelpScreen(std::shared_ptr<const NoticeBoxArt> art, std::shared_ptr<const render::FontSet> fonts,
                             const ComfortFeatures& on, Language language, const KeyBindings& keys, bool campaign,
                             bool mod_pages)
    : KeyHelpScreen(std::move(art), std::move(fonts), active_key_help(on, campaign, mod_pages), language, keys) {}

KeyHelpScreen::KeyHelpScreen(std::shared_ptr<const NoticeBoxArt> art, std::shared_ptr<const render::FontSet> fonts,
                             std::vector<KeyHelp> lines, Language language, const KeyBindings& keys)
    : art_(std::move(art)), fonts_(std::move(fonts)), lines_(std::move(lines)), keys_(keys), language_(language) {}

// Scrolls the list, stopping at both ends.
void KeyHelpScreen::scroll(std::int32_t rows) noexcept {
    const std::size_t last = lines_.size() > kKeyHelpRows ? lines_.size() - kKeyHelpRows : 0;
    const auto to = static_cast<std::int64_t>(first_) + rows;
    first_ = static_cast<std::size_t>(std::clamp<std::int64_t>(to, 0, static_cast<std::int64_t>(last)));
}

// A long list scrolls; any other key or click closes.
Transition KeyHelpScreen::handle(const InputEvent& event) {
    if (lines_.size() > kKeyHelpRows) {
        constexpr std::int32_t kPage = kKeyHelpRows - 1;
        if (event.type == InputEvent::Type::mouse_wheel) {
            scroll(-event.wheel * ListScroller::kWheelRows);
            return Transition::stay();
        }
        if (event.type == InputEvent::Type::key_down) {
            switch (event.key) {
                case Key::up:
                    scroll(-1);
                    return Transition::stay();
                case Key::down:
                    scroll(1);
                    return Transition::stay();
                case Key::page_up:
                    scroll(-kPage);
                    return Transition::stay();
                case Key::page_down:
                    scroll(kPage);
                    return Transition::stay();
                default:
                    break;
            }
        }
    }
    if (event.type == InputEvent::Type::key_down || event.type == InputEvent::Type::mouse_down) {
        OPENMOO2_LOG_DEBUG("ui", "key help: closed");
        return Transition::pop();
    }
    return Transition::stay();
}

void KeyHelpScreen::draw(Surface& surface) {
    if (!art_ || !fonts_) {
        return;
    }
    constexpr Bilingual kShort{"Keys", "Tasten"};
    constexpr Bilingual kLong{"Keys (wheel, arrows: more)", "Tasten (Mausrad, Pfeile: mehr)"};
    const Bilingual& title = lines_.size() > kKeyHelpRows ? kLong : kShort;
    const std::size_t shown = std::min(lines_.size(), kKeyHelpRows);
    const NativePainter painter(surface, surface.palette(), fonts_.get());
    render::Point at = draw_help_box(surface, painter, *art_, title.in(language_), shown);
    std::vector<KeyHelpRow> rows;  // all of them: the columns stay when the list is scrolled
    for (const KeyHelp& line : lines_) {
        rows.push_back({.keys = bound_help_keys(Bilingual{line.keys_english, line.keys_german}.in(language_), keys_,
                                                language_, line.action),
                        .meaning = std::string{Bilingual{line.english, line.german}.in(language_)}});
    }
    rows = key_help_rows(std::move(rows), kHelpBoxTextWidth,
                         [&painter](std::string_view t) { return painter.width(kHelpBoxText, t); });
    for (const KeyHelpRow& row : std::span(rows).subspan(first_, shown)) {
        painter.text(kHelpBoxText, at, row.keys);
        painter.text(kHelpBoxText, {at.x + row.meaning_x, at.y}, row.meaning);
        at.y += kHelpBoxPitch;
    }
}

}  // namespace openmoo2::ui
