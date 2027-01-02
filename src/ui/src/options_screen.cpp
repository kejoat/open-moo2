// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/options_screen.hpp"

#include <format>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/access.hpp"

namespace openmoo2::ui {

char menu_key(MenuWord word) noexcept {
    switch (word) {
        case MenuWord::save:
            return 's';
        case MenuWord::load:
            return 'l';
        case MenuWord::new_game:
            return 'n';
        case MenuWord::quit_game:
            return 'q';
        case MenuWord::graphics:
            return 'g';
        case MenuWord::sound:
            return 'u';
        case MenuWord::gameplay:
            return 'p';
        case MenuWord::controls:
            return 'c';
        case MenuWord::interface_word:
            return 'i';
        case MenuWord::accessibility:
            return 'a';
        case MenuWord::mods:
            return 'm';
        case MenuWord::back:
            return 'r';
        default:
            return '\0';
    }
}

std::optional<std::size_t> next_menu_button(std::optional<std::size_t> from, Key arrow, std::size_t count,
                                            bool last_alone, const std::function<bool(std::size_t)>& usable) {
    const bool back = arrow == Key::up || arrow == Key::left;
    const bool rows = arrow == Key::up || arrow == Key::down;
    if (count < 3 || (!back && arrow != Key::down && arrow != Key::right)) {
        return from;
    }
    const auto step = [&](std::size_t at) {
        if (rows && last_alone) {  // the lower button lies between the last row of two and the first one
            const std::size_t last = count - 1;
            if (at == last) {
                return back ? last - 2 : 0;
            }
            if (back ? at < 2 : at + 2 >= last) {
                return last;
            }
        }
        const std::size_t by = rows ? 2 : 1;
        return (at + (back ? count - by : by)) % count;
    };
    std::size_t at = from ? step(*from) : back ? count - 1 : 0;
    for (std::size_t tries = 0; tries < count; ++tries) {
        if (usable(at)) {
            return at;
        }
        at = from ? step(at) : (at + (back ? count - 1 : 1)) % count;
    }
    return from;
}

Expected<std::shared_ptr<const OptionsScreenArt>, std::string> load_options_screen_art(Assets& assets,
                                                                                       Language language) {
    constexpr std::string_view kArchive = "MULTIGM.LBX";
    constexpr std::size_t kConsole = 1, kFirstButton = 2, kCancelButton = 4;
    constexpr render::Size kConsoleSize{482, 335};
    auto base = load_multiplayer_art(assets);
    if (!base) {
        return Unexpected<std::string>{base.error()};
    }
    std::string error;
    const auto image = [&](std::size_t entry, std::size_t frame) {
        auto sprite = assets.sprite(kArchive, entry, frame);
        if (!sprite) {
            error = error.empty() ? sprite.error() : error;
            return PixelImage{};
        }
        return to_pixels(**sprite);
    };
    OptionsSource source;
    source.console = image(kConsole, 0);
    for (std::size_t b = 0; b < source.buttons.size(); ++b) {
        for (std::size_t f = 0; f < kMenuLooks; ++f) {
            const bool has_dimmed = b != kCancelButton;
            source.buttons.at(b).at(f) = image(kFirstButton + b, f == 2 && !has_dimmed ? 0 : f);
        }
    }
    if (error.empty() && !(source.console.size == kConsoleSize)) {
        error = std::format("{} entry {}: picture is {}x{}, expected {}x{}", kArchive, kConsole, source.console.size.w,
                            source.console.size.h, kConsoleSize.w, kConsoleSize.h);
    }
    if (!error.empty()) {
        return Unexpected<std::string>{std::format("options screen: {}", error)};
    }
    auto art = std::make_shared<OptionsScreenArt>();
    art->base = std::move(*base);
    art->language = language;
    const OptionsPictures pictures = make_options_pictures(source, art->base.palette, language);
    art->console = to_sprite(pictures.console);
    for (std::size_t b = 0; b < pictures.buttons.size(); ++b) {
        for (std::size_t f = 0; f < kMenuLooks; ++f) {
            art->buttons.at(b).at(f) = to_sprite(pictures.buttons.at(b).at(f));
        }
    }
    return std::shared_ptr<const OptionsScreenArt>{std::move(art)};
}

OptionsScreen::OptionsScreen(std::shared_ptr<const OptionsScreenArt> art, Open open, Explain explain)
    : art_(std::move(art)),
      open_(std::move(open)),
      explain_(std::move(explain)),
      sides_(pipe_frame_sides(art_->base.console)) {}

std::optional<std::size_t> OptionsScreen::button_at(render::Point at) const {
    for (std::size_t b = 0; b < kOptionsWords.size(); ++b) {
        const render::Point corner = options_button_at(b);
        const auto& face = art_->buttons.at(b).front();
        if (face &&
            render::Rect{kOptionsConsoleAt.x + corner.x, kOptionsConsoleAt.y + corner.y, face->size.w, face->size.h}
                .contains(at)) {
            return b;
        }
    }
    return std::nullopt;
}

std::optional<MenuWord> OptionsScreen::word_at(render::Point at) const {
    const auto button = button_at(at);
    return button ? std::optional{kOptionsWords.at(*button)} : std::nullopt;
}

std::optional<render::Point> OptionsScreen::lit_point() const {
    const auto* const face = chosen_ && !place_taken() ? art_->buttons.at(*chosen_).front().get() : nullptr;
    if (face == nullptr) {
        return std::nullopt;
    }
    const render::Point corner = options_button_at(*chosen_);
    return render::Point{kOptionsConsoleAt.x + corner.x + face->size.w / 2,
                         kOptionsConsoleAt.y + corner.y + face->size.h / 2};
}

// Every change on a page counts at once: CANCEL only leaves.
Transition OptionsScreen::press(std::size_t button) {
    const MenuWord word = kOptionsWords.at(button);
    OPENMOO2_LOG_DEBUG("ui", "options screen: button {} ({})", button, menu_word(word).en);
    if (word == MenuWord::cancel) {
        return Transition::pop().fading(true, true);
    }
    return open_ ? open_(word) : Transition::stay();
}

// Letters press, arrows choose, Enter presses the chosen one, Escape leaves.
Transition OptionsScreen::key(const InputEvent& e) {
    constexpr std::size_t kCancel = kOptionsWords.size() - 1;
    switch (e.key) {
        case Key::escape:
            return press(kCancel);
        case Key::enter:
            return chosen_ ? press(*chosen_) : Transition::stay();
        case Key::up:
        case Key::down:
        case Key::left:
        case Key::right:
            chosen_ = next_menu_button(chosen_, e.key, kOptionsWords.size(), true, [](std::size_t) { return true; });
            return Transition::stay();
        case Key::function:
            return e.number == 10 ? press(kCancel) : Transition::stay();  // F10 opened it, F10 closes it
        case Key::character:
            for (std::size_t b = 0; b < kOptionsWords.size(); ++b) {
                if (e.character != '\0' && menu_key(kOptionsWords.at(b)) == e.character) {
                    return press(b);
                }
            }
            return Transition::stay();
        default:
            return Transition::stay();
    }
}

// A button is held while the pointer is on it and counts when it is let go there.
Transition OptionsScreen::handle(const InputEvent& e) {
    switch (e.type) {
        case InputEvent::Type::key_down:
            return key(e);
        case InputEvent::Type::mouse_move:
            chosen_.reset();
            if (holding_) {
                pressed_ = button_at(e.pos);
            }
            return Transition::stay();
        case InputEvent::Type::mouse_down:
            if (!e.by_mark) {  // Shift + Enter explains, and the light stays
                chosen_.reset();
            }
            if (e.button == MouseButton::left) {
                holding_ = true;
                pressed_ = button_at(e.pos);
            } else if (const auto word = word_at(e.pos);
                       e.button == MouseButton::right && word && explain_ && !menu_word_about(*word).en.empty()) {
                return explain_(*word);
            }
            return Transition::stay();
        case InputEvent::Type::mouse_up:
            if (e.button == MouseButton::left && std::exchange(holding_, false)) {
                pressed_.reset();
                if (const auto button = button_at(e.pos)) {
                    return press(*button);
                }
            }
            return Transition::stay();
        case InputEvent::Type::mouse_wheel:
            break;
    }
    return Transition::stay();
}

ClickSound OptionsScreen::click_sound(render::Point at) const {
    return button_at(at) ? ClickSound::button : ClickSound::none;
}

void OptionsScreen::pictures_changed() {
    if (auto again = source_ ? source_() : nullptr) {
        art_ = std::move(again);
        sides_ = pipe_frame_sides(art_->base.console);  // it holds the picture itself
    }
}

void OptionsScreen::draw(Surface& surface) {
    if (source_ && art_->language != access_language()) {
        if (auto again = source_(); again && again->language == access_language()) {
            art_ = std::move(again);
        }
    }
    surface.set_palette(art_->base.palette);
    surface.set_pointer_images(art_->base.pointer_images);
    surface.clear_clip();
    sides_.paint(surface);
    if (place_taken()) {
        return;  // a page of the settings stands in the console's place
    }
    surface.draw(*art_->console, kOptionsConsoleAt);
    for (std::size_t b = 0; b < kOptionsWords.size(); ++b) {
        const render::Point at = options_button_at(b);
        const auto look = static_cast<std::size_t>(active() == b ? MenuLook::active : MenuLook::plain);
        surface.draw(*art_->buttons.at(b).at(look), {kOptionsConsoleAt.x + at.x, kOptionsConsoleAt.y + at.y});
    }
}

}  // namespace openmoo2::ui
