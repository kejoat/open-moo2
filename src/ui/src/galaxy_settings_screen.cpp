// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/galaxy_settings_screen.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <string>
#include <string_view>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/council.hpp"
#include "openmoo2/ui/empire_room.hpp"
#include "openmoo2/ui/page_buttons.hpp"
#include "openmoo2/ui/rules_screen.hpp"

namespace openmoo2::ui {
namespace {

// Places of the rows, values, buttons and help text.
constexpr std::int32_t kNameX = 58;
constexpr std::int32_t kRowRight = 596;
constexpr std::int32_t kRowTop = 56;
constexpr std::int32_t kRowPitch = 23;
constexpr std::int32_t kRowHeight = 18;
constexpr std::int32_t kDotStep = 4;  // of the dots between a name and its value, as in the Rules window
constexpr std::int32_t kHelpTop = 343;
constexpr std::int32_t kHelpPitch = 13;
constexpr std::int32_t kHelpWidth = 528;
constexpr std::size_t kHelpLines = 6;
constexpr render::Size kArrow{kScrollArrowHeight, kScrollBarWidth};  // the scroll bar's, lying
constexpr std::int32_t kValueWidth = 106;                            // between the arrows
constexpr render::Point kNameBarAt{131, 0};
constexpr render::Point kTitleAt{321, 15};

// Texts of the Remake in both languages.
constexpr Bilingual kTitle{"Galaxy", "Galaxie"};
constexpr Bilingual kOriginal{"Original", "Original"};
constexpr Bilingual kRules{"Rules", "Regeln"};
constexpr std::size_t kRulesAt = 3;   // the button Rules
constexpr std::size_t kArrowsAt = 4;  // behind it the arrows of the number of empires
constexpr Bilingual kLongGalaxy{"32:9 is a long galaxy: with few empires many have only one neighbour.",
                                "32:9 ist eine lange Galaxie: Bei wenigen Reichen haben viele nur einen Nachbarn."};

// How far the names move to the left edge of a wider canvas, as in the Rules window, and the rows down in a higher one.
std::int32_t closer(render::Size canvas) noexcept {
    constexpr std::int32_t kCloser = 10;
    return std::clamp((canvas.w - kScreenSize.w) / 2, 0, kCloser);
}
std::int32_t down(render::Size canvas) noexcept {
    return (canvas.h - kScreenSize.h) / 2;
}

// The scroll bar's arrow, turned from up / down to left / right.
PixelImage lying(const PixelImage& upright) {
    PixelImage out({upright.size.h, upright.size.w});
    for (std::int32_t y = 0; y < upright.size.h; ++y) {
        for (std::int32_t x = 0; x < upright.size.w; ++x) {
            out.set(y, x, upright.at(x, y));
        }
    }
    return out;
}

}  // namespace

// Rectangles of a row, its value, its arrows, the text and a button. On a wider canvas the names stand as far from the
// left edge as those of the Rules window, and the values at the right edge.
render::Rect galaxy_row_rect(std::size_t setting, render::Size canvas) noexcept {
    const std::int32_t left = kNameX - 2 - closer(canvas), right = kRowRight + canvas.w - kScreenSize.w;
    return {left, kRowTop + down(canvas) + static_cast<std::int32_t>(setting) * kRowPitch, right - left, kRowHeight};
}
render::Rect galaxy_row_arrow_rect(std::size_t setting, std::size_t index, render::Size canvas) noexcept {
    const render::Rect row = galaxy_row_rect(setting, canvas);
    const std::int32_t right = row.x + row.w - kArrow.w;
    return {index == 0 ? right - kValueWidth - kArrow.w : right, row.y + 1, kArrow.w, kArrow.h};
}
render::Rect galaxy_value_rect(std::size_t setting, render::Size canvas) noexcept {
    const render::Rect row = galaxy_row_rect(setting, canvas);
    return {row.x + row.w - kArrow.w - kValueWidth, row.y, kValueWidth, row.h};
}
render::Rect galaxy_arrow_rect(std::size_t index, render::Size canvas) noexcept {
    return galaxy_row_arrow_rect(sim::galaxy_settings().size(), index, canvas);
}
render::Rect galaxy_help_rect(render::Size canvas) noexcept {
    return {kNameX - closer(canvas), kHelpTop + down(canvas), kHelpWidth + closer(canvas) + canvas.w - kScreenSize.w,
            (static_cast<std::int32_t>(kHelpLines) + 1) * kHelpPitch + 3};
}
render::Rect galaxy_button_rect(std::size_t index, render::Size canvas) noexcept {
    // Where the Rules window has the same ones; Rules stands in the place of its button Galaxy.
    constexpr std::array<std::size_t, 4> kThere{kRulesLeave, kRulesOriginal, kRulesAccept, kRulesGalaxy};
    return rules_button_rect(index < kThere.size() ? kThere[index] : std::size_t{kRulesLeave}, canvas);
}

// The galaxy settings of a new game, starting from the enabled rule changes.
GalaxySettingsScreen::GalaxySettingsScreen(std::shared_ptr<const ConsoleArt> art, std::vector<std::string> enabled,
                                           Accept accept, Language language)
    : art_(std::move(art)),
      enabled_(std::move(enabled)),
      accept_(std::move(accept)),
      language_(language),
      buttons_({galaxy_button_rect(0), galaxy_button_rect(1), galaxy_button_rect(2), galaxy_button_rect(kRulesAt)}),
      sides_(
          [this](Surface& s) {
              if (art_) {
                  s.set_palette(art_->palette);
                  NativePainter(s, art_->palette, art_->fonts.get()).image(art_->backdrop, {0, 0});
              }
          },
          [](const render::Framebuffer8& bare, render::Size size) { return make_large_pipe_frame(bare, size); }) {
    std::sort(enabled_.begin(), enabled_.end());
    leave_word_ = rules_leave_word(RulesUse::new_game);
    buttons_.enable(kRulesAt, false);
}

void GalaxySettingsScreen::canvas_changed() {
    for (std::size_t i = 0; i < buttons_.count(); ++i) {
        buttons_.move(i, i < kArrowsAt ? galaxy_button_rect(i, place()) : galaxy_arrow_rect(i - kArrowsAt, place()));
    }
}

void GalaxySettingsScreen::offer_rules(Accept rules, Bilingual leave_word,
                                       std::function<void(const std::vector<std::string>&)> changed) {
    changed_ = std::move(changed);
    rules_ = std::move(rules);
    leave_word_ = leave_word;
    buttons_.enable(kRulesAt, rules_ != nullptr);
}

// Chooses a step of one setting, unless the setting is idle.
void GalaxySettingsScreen::set_step(std::size_t setting, std::size_t step) {
    const auto settings = sim::galaxy_settings();
    if (setting < settings.size()) {
        cursor_ = setting;
    }
    if (setting < settings.size() && step < settings[setting].count &&
        !sim::galaxy_setting_idle(settings[setting], enabled_)) {
        sim::set_galaxy_setting(enabled_, settings[setting], step);
        OPENMOO2_LOG_DEBUG("ui", "galaxy settings: setting {} step {}", setting, step);
        fit_empires();
    }
}

// One step on (+1) or back (-1), which ends at the first and the last one.
void GalaxySettingsScreen::step_by(std::size_t setting, int by) {
    set_step(setting, sim::next_galaxy_step(sim::galaxy_settings()[setting], enabled_, by, false, open_));
}

// The next step, after the last one the first.
void GalaxySettingsScreen::next_step(std::size_t setting) {
    set_step(setting, sim::next_galaxy_step(sim::galaxy_settings()[setting], enabled_, 1, true, open_));
}

// The number of empires as one more row.
void GalaxySettingsScreen::offer_empires(const sim::EmpireRoom& room, std::uint8_t size,
                                         std::function<void(const sim::EmpireRoom&)> keep) {
    room_ = room;
    size_ = size;
    keep_ = std::move(keep);
    buttons_ = ButtonRow({galaxy_button_rect(0), galaxy_button_rect(1), galaxy_button_rect(2),
                          galaxy_button_rect(kRulesAt), galaxy_arrow_rect(0), galaxy_arrow_rect(1)});
    canvas_changed();
    buttons_.enable(kRulesAt, rules_ != nullptr);
    fit_empires();
}

std::size_t GalaxySettingsScreen::rows() const noexcept {
    return sim::galaxy_settings().size() + (room_ ? 1U : 0U);
}

void GalaxySettingsScreen::fit_empires() {
    if (room_) {
        room_->fit(size_, sim::galaxy_options_from(enabled_));
        step_empires(0);
    }
}

// One empire more or fewer; 0 only sets which arrows go on.
void GalaxySettingsScreen::step_empires(int by) {
    if (by != 0) {
        room_->step(by);
        OPENMOO2_LOG_DEBUG("ui", "galaxy settings: {} empires, random {}", room_->players(), room_->random);
    }
    buttons_.enable(kArrowsAt, !room_->random);
    buttons_.enable(kArrowsAt + 1, room_->random || room_->players() < room_->most);
}

// The galaxies the settings can give.
std::vector<sim::GalaxyDimensions> GalaxySettingsScreen::galaxies() const {
    std::vector<sim::GalaxyDimensions> out;
    if (!dimensions_) {
        return out;
    }
    const sim::GalaxyOptions options = sim::galaxy_options_from(enabled_);
    for (std::uint8_t size = 0; size < sim::kGalaxySizes; ++size) {
        if (!room_ || size == size_) {
            out.push_back(dimensions_(size, options));
        }
    }
    return out;
}

// "110 stars"; "254 of 331 stars" when the galaxy cannot hold them all; "20 / 36 / 54 / 71 stars" without a size.
std::string GalaxySettingsScreen::stars_words() const {
    const std::vector<sim::GalaxyDimensions> all = galaxies();
    const bool de = language_ == Language::german;
    if (all.size() == 1 && all.front().stars < all.front().stars_wanted) {
        return std::format("{} {} {} {}", all.front().stars, de ? "von" : "of", all.front().stars_wanted,
                           de ? "Sternen" : "stars");
    }
    std::string numbers;
    for (const sim::GalaxyDimensions& d : all) {
        numbers += std::format("{}{}", numbers.empty() ? "" : " / ", d.stars);
    }
    return numbers.empty() ? numbers : numbers + (de ? " Sterne" : " stars");
}

// A long strip is another game and says so.
std::string GalaxySettingsScreen::shape_note() const {
    return sim::galaxy_options_from(enabled_).shape == sim::GalaxyShape::wide_32_9
               ? std::string{kLongGalaxy.in(language_)}
               : std::string{};
}

// Nothing is left out in silence: the number that was asked for stands beside the one there is.
std::string GalaxySettingsScreen::full_note() const {
    const std::vector<sim::GalaxyDimensions> all = galaxies();
    const auto full = std::ranges::find_if(all, [](const auto& d) { return d.stars < d.stars_wanted; });
    if (full == all.end()) {
        return {};
    }
    const bool de = language_ == Language::german;
    if (all.size() > 1) {
        return de ? std::format("Mehr als {} Sterne fasst keine Galaxie; sie wird dann kleiner, die Abstände bleiben.",
                                sim::kMostStars)
                  : std::format("No galaxy holds more than {} stars; it is smaller then, the distances stay.",
                                sim::kMostStars);
    }
    return de ? std::format(
                    "Eine Galaxie fasst höchstens {} Sterne. Diese hat darum {} statt {} und ist kleiner; die "
                    "Abstände bleiben.",
                    sim::kMostStars, full->stars, full->stars_wanted)
              : std::format(
                    "A galaxy holds at most {} stars. So this one has {} instead of {} and is smaller; the "
                    "distances stay.",
                    sim::kMostStars, full->stars, full->stars_wanted);
}

// With more stars than the original's it depends on opt.council.as_early_as_usual, which stands in the same list of
// rules; with the original's number both ways are the same.
std::string GalaxySettingsScreen::council_note() const {
    const std::vector<sim::GalaxyDimensions> all = galaxies();
    // Three living empires are needed; a random number is told nowhere, so then the sentence stays.
    constexpr int kFewestEmpires = 3;
    if (!council_ || all.empty() || (room_ && !room_->random && room_->players() < kFewestEmpires)) {
        return {};
    }
    const bool early = std::ranges::find(enabled_, "opt.council.as_early_as_usual") != enabled_.end();
    const bool de = language_ == Language::german;
    if (all.size() > 1) {
        if (early) {
            return de ? "Der Rat tagt so früh wie bei den Sternen des Originals."
                      : "The council meets as early as with the original's stars.";
        }
        return de ? "Der Rat tagt, wenn die Hälfte aller Sterne besiedelt ist."
                  : "The council meets when half of all stars are settled.";
    }
    const int needed = sim::council_stars_needed(all.front().stars, size_, early);
    return de ? std::format("Der Rat tagt, wenn {} Sterne besiedelt sind.", needed)
              : std::format("The council meets when {} stars are settled.", needed);
}

std::string GalaxySettingsScreen::mod_note() const {
    const auto settings = sim::galaxy_settings();
    if (!by_mods_ || cursor_ >= settings.size()) {
        return {};
    }
    const sim::GalaxySetting& s = settings[cursor_];
    if (sim::galaxy_setting_idle(s, enabled_)) {  // another step is shown than the one the mod has set
        return {};
    }
    const sim::ModLine* const line = by_mods_->line_of(s.steps[s.original() == 0 ? 1 : 0].id);
    return line != nullptr && sim::ModSwitches::as_wanted(*line, enabled_) ? set_by_mod(*line, language_)
                                                                           : std::string{};
}

void GalaxySettingsScreen::take_mods(std::vector<std::string> enabled, std::shared_ptr<const sim::ModSwitches> by_mods,
                                     sim::DimensionsOf dimensions) {
    enabled_ = std::move(enabled);
    by_mods_ = std::move(by_mods);
    dimensions_ = std::move(dimensions);
    fit_empires();
}

Transition GalaxySettingsScreen::tick() {
    if (look_at_mods_) {
        look_at_mods_(*this);
    }
    return Transition::stay();
}

// Back to the original's values, with what mods have set over them.
void GalaxySettingsScreen::reset() {
    OPENMOO2_LOG_TRACE("ui", "galaxy settings: all back to the original");
    for (const sim::GalaxySetting& s : sim::galaxy_settings()) {
        sim::set_galaxy_setting(enabled_, s, s.original());
    }
    for (const sim::ModLine& line : by_mods_ ? by_mods_->lines() : std::vector<sim::ModLine>{}) {
        if (const sim::GalaxySetting* const s = sim::galaxy_setting_of(line.id); s != nullptr && line.on) {
            const auto step = std::ranges::find(s->steps, std::string_view{line.id}, &sim::GalaxySettingStep::id);
            sim::set_galaxy_setting(enabled_, *s, static_cast<std::size_t>(step - s->steps.begin()));
        }
    }
    if (was_reset_) {
        was_reset_(enabled_);
    }
    fit_empires();
}

// Whether a setting has a step in this direction: 0 back, 1 on. An idle one has none.
bool GalaxySettingsScreen::goes_on(std::size_t setting, std::size_t direction) const {
    const sim::GalaxySetting& s = sim::galaxy_settings()[setting];
    return !sim::galaxy_setting_idle(s, enabled_) &&
           sim::next_galaxy_step(s, enabled_, direction == 0 ? -1 : 1, false, open_) !=
               sim::galaxy_setting_step(s, enabled_);
}

// What a click there does: an arrow steps, the rest of the row takes the next step; nothing on an idle row and where
// an arrow is missing.
std::optional<GalaxySettingsScreen::Place> GalaxySettingsScreen::place_at(render::Point p) const {
    const auto row = row_at(p);
    if (!row || *row >= sim::galaxy_settings().size() ||
        sim::galaxy_setting_idle(sim::galaxy_settings()[*row], enabled_)) {
        return std::nullopt;
    }
    for (std::size_t i = 0; i < 2; ++i) {
        if (galaxy_row_arrow_rect(*row, i, place()).contains(p)) {
            return goes_on(*row, i) ? std::optional{Place{*row, i == 0 ? -1 : 1}} : std::nullopt;
        }
    }
    return Place{*row, 0};
}

// The row under a point.
std::optional<std::size_t> GalaxySettingsScreen::row_at(render::Point p) const noexcept {
    for (std::size_t s = 0; s < rows(); ++s) {
        if (galaxy_row_rect(s, place()).contains(p)) {
            return s;
        }
    }
    return std::nullopt;
}

// ACCEPT: hands the chosen changes on.
Transition GalaxySettingsScreen::done() const {
    OPENMOO2_LOG_DEBUG("ui", "galaxy settings accepted: {} rule changes enabled", enabled_.size());
    if (room_ && keep_) {
        keep_(*room_);
    }
    return accept_ ? accept_(enabled_) : Transition::stay();
}

// The Rules window takes the place of this one, with the number of empires as it is now.
Transition GalaxySettingsScreen::to_rules() const {
    if (!rules_) {
        return Transition::stay();
    }
    OPENMOO2_LOG_DEBUG("ui", "galaxy settings: goes over to the rules");
    if (room_ && keep_) {
        keep_(*room_);
    }
    return rules_(enabled_);
}

// Opens the help box of a setting, the marked one.
Transition GalaxySettingsScreen::help_at(std::size_t setting) const {
    if (!art_ || !art_->help) {
        return Transition::stay();
    }
    if (setting >= sim::galaxy_settings().size()) {
        return Transition::push(std::make_unique<HelpBoxScreen>(art_->help, std::string{kEmpireTitle.in(language_)},
                                                                std::string{kEmpireHelp.in(language_)}));
    }
    const sim::GalaxySetting& s = sim::galaxy_settings()[setting];
    const bool de = language_ == Language::german;
    const std::string by = mod_note().empty() ? std::string{} : mod_note() + " ";
    return Transition::push(std::make_unique<HelpBoxScreen>(art_->help, std::string{de ? s.name_de : s.name_en},
                                                            by + std::string{de ? s.help_de : s.help_en}));
}

// Arrows move and change, Home and O reset, R leads to the rules, Enter accepts, Escape leaves without a change.
Transition GalaxySettingsScreen::key(const InputEvent& e) {
    const auto settings = sim::galaxy_settings();
    const bool empires = cursor_ >= settings.size();
    if (empires && (e.key == Key::left || e.key == Key::right || e.key == Key::space)) {
        step_empires(e.key == Key::left ? -1 : 1);
        return Transition::stay();
    }
    switch (e.key) {
        case Key::escape:
            OPENMOO2_LOG_DEBUG("ui", "galaxy settings: left by escape");
            return Transition::pop();
        case Key::enter:
            return done();
        case Key::up:
            cursor_ = cursor_ == 0 ? 0 : cursor_ - 1;
            break;
        case Key::down:
            cursor_ = std::min(cursor_ + 1, rows() - 1);
            break;
        case Key::left:
            step_by(cursor_, -1);
            break;
        case Key::right:
            step_by(cursor_, 1);
            break;
        case Key::space:
            next_step(cursor_);
            break;
        case Key::home:
            reset();
            break;
        case Key::character:
            if (e.character == 'r') {
                return to_rules();
            }
            if (e.character == 'o') {
                reset();
            }
            break;
        default:
            break;
    }
    return Transition::stay();
}

// Whatever changes a setting, the other window hears of it at once: a change here is a choice of the player's as one
// there.
Transition GalaxySettingsScreen::handle(const InputEvent& e) {
    const std::vector<std::string> before = enabled_;
    Transition out = answer(e);
    if (changed_ && enabled_ != before) {
        changed_(enabled_);
    }
    return out;
}

// Buttons and clicks; a right click shows help or goes back.
Transition GalaxySettingsScreen::answer(const InputEvent& e) {
    look_at_language();
    if (e.type == InputEvent::Type::key_down) {
        return key(e);
    }
    const bool button_held = buttons_.active();
    if (const auto clicked = buttons_.handle(e)) {
        if (*clicked == 1) {
            reset();
            OPENMOO2_LOG_DEBUG("ui", "galaxy settings: ORIGINAL pressed");
            return Transition::stay();
        }
        OPENMOO2_LOG_DEBUG("ui", "galaxy settings: button {}", *clicked);
        if (*clicked == kRulesAt) {
            return to_rules();
        }
        if (*clicked >= kArrowsAt) {
            cursor_ = sim::galaxy_settings().size();
            step_empires(*clicked == kArrowsAt ? -1 : 1);
            return Transition::stay();
        }
        return *clicked == 0 ? Transition::pop() : done();
    }
    if (button_held || buttons_.active()) {
        return Transition::stay();
    }
    if (e.type == InputEvent::Type::mouse_move) {
        if (const auto row = row_at(e.pos)) {
            cursor_ = *row;
        }
    } else if (e.type == InputEvent::Type::mouse_wheel) {
        // Over a row: one step on or back.
        if (const auto row = row_at(e.pos); row && e.wheel != 0) {
            const int by = e.wheel > 0 ? 1 : -1;
            cursor_ = *row;
            if (*row < sim::galaxy_settings().size()) {
                step_by(*row, by);
            } else {
                step_empires(by);
            }
        }
    } else if (e.type == InputEvent::Type::mouse_down && e.button == MouseButton::left) {
        if (const auto place = place_at(e.pos)) {
            if (place->by == 0) {
                next_step(place->setting);
            } else {
                step_by(place->setting, place->by);
            }
        } else if (const auto row = row_at(e.pos)) {
            cursor_ = *row;
        }
    } else if (e.type == InputEvent::Type::mouse_down && e.button == MouseButton::right) {
        // On a setting: its help box. Anywhere else: back, as in the original's screens.
        if (const auto row = row_at(e.pos)) {
            cursor_ = *row;
            return help_at(*row);
        }
        OPENMOO2_LOG_DEBUG("ui", "galaxy settings: left by right click");
        return Transition::pop();
    }
    return Transition::stay();
}

// Which sound a click there makes.
ClickSound GalaxySettingsScreen::click_sound(render::Point at) const {
    if (buttons_.at(at)) {
        return ClickSound::button;
    }
    return place_at(at) ? ClickSound::field : ClickSound::none;
}

// Dots from the end of a name to the left arrow, then the value in the middle between the arrows.
void GalaxySettingsScreen::draw_value(NativePainter& painter, const TextLook& look, std::size_t row, std::int32_t from,
                                      std::string_view value) const {
    const std::int32_t y = galaxy_row_rect(row, place()).y + 2;
    for (std::int32_t x = from + 2; x + kDotStep + 2 < galaxy_row_arrow_rect(row, 0, place()).x; x += kDotStep) {
        painter.text(look, {x, y}, ".");
    }
    const render::Rect at = galaxy_value_rect(row, place());
    painter.text(look, {at.x + at.w / 2, y}, value, TextPlace::centre);
}

// A setting: name, dots and the chosen step between its arrows; all of it dark while the setting is idle.
void GalaxySettingsScreen::draw_setting(NativePainter& painter, std::size_t row) const {
    const ConsoleArt& art = *art_;
    const bool de = language_ == Language::german;
    const sim::GalaxySetting& s = sim::galaxy_settings()[row];
    const std::size_t shown = sim::galaxy_setting_shown(s, enabled_);
    const bool idle = sim::galaxy_setting_idle(s, enabled_);
    // As in the Rules window: a value of the player's own is bright, so is the row that is explained below.
    const TextLook look =
        idle ? rules_dark_look(art.palette) : rules_option_look(art.palette, shown != s.original(), row == cursor_);
    const std::int32_t y = galaxy_row_rect(row, place()).y + 2;
    const std::int32_t left = kNameX - closer(place());
    const std::int32_t end = left + painter.text(look, {left, y}, de ? s.name_de : s.name_en);
    draw_value(painter, look, row, end, de ? s.steps[shown].name_de : s.steps[shown].name_en);
    NativePainter arrows(painter.surface(), art.scroll.palette, art.fonts.get());
    for (std::size_t i = 0; i < 2; ++i) {
        if (goes_on(row, i)) {  // no arrow at the end
            const render::Rect at = galaxy_row_arrow_rect(row, i, place());
            arrows.lamp(lying(art.scroll.arrows[i][0]), {at.x, at.y});
        }
    }
}

// The row of the number of empires: how many have room, and the number between its arrows.
void GalaxySettingsScreen::draw_empires(NativePainter& painter) const {
    const ConsoleArt& art = *art_;
    const std::size_t row = sim::galaxy_settings().size();
    const std::int32_t y = galaxy_row_rect(row, place()).y + 2;
    const TextLook look = rules_option_look(art.palette, false, row == cursor_);
    const std::string name = std::format("{} ({})", kEmpireTitle.in(language_), empire_room_words(*room_, language_));
    const std::int32_t left = kNameX - closer(place());
    const std::int32_t end = left + painter.text(look, {left, y}, name);
    NativePainter arrows(painter.surface(), art.scroll.palette, art.fonts.get());
    for (std::size_t i = 0; i < 2; ++i) {
        const render::Rect at = galaxy_arrow_rect(i, place());
        if (buttons_.enabled(kArrowsAt + i)) {  // no arrow at the end
            arrows.lamp(lying(art.scroll.arrows[i][buttons_.held() == kArrowsAt + i ? 1 : 0]), {at.x, at.y});
        }
    }
    draw_value(painter, look, row, end, empire_number(*room_));
}

// The line the keys stand on, for the mark's light.
MarkFields GalaxySettingsScreen::mark_fields() const {
    MarkFields out;
    out.light = MarkLight::green;
    out.chosen = galaxy_row_rect(cursor_, place());
    return out;
}

// Draws the rows, the help of the marked one and the buttons.
void GalaxySettingsScreen::draw(Surface& surface) {
    look_at_language();
    if (!art_) {
        return;
    }
    const ConsoleArt& art = *art_;
    surface.set_palette(art.palette);
    surface.set_pointer_images(art.pointer_images);
    surface.clear_clip();
    surface.fill(0);
    NativePainter painter(surface, art.palette, art.fonts.get());
    sides_.fit(place(), frame_rows());
    if (place() == kScreenSize) {
        sides_.paint(surface);
    } else {
        sides_.put_around(surface, {});  // the whole frame, the window draws the rest at its places
    }
    const std::int32_t middle = (place().w - kScreenSize.w) / 2;
    painter.image(art.name_bar, {kNameBarAt.x + middle, kNameBarAt.y});
    TextLook title = rules_heading_look(art.palette);
    title.outline = 0;
    painter.text(title, {kTitleAt.x + middle, kTitleAt.y}, kTitle.in(language_), TextPlace::centre);
    const bool de = language_ == Language::german;
    const auto settings = sim::galaxy_settings();
    for (std::size_t row = 0; row < settings.size(); ++row) {
        draw_setting(painter, row);
    }
    if (room_) {
        draw_empires(painter);
    }
    const bool empires = cursor_ >= settings.size();
    const sim::GalaxySetting& shown = settings[empires ? 0 : cursor_];
    TextLook head = rules_option_look(art.palette, true, false);
    head.font = 3;
    const render::Rect below = galaxy_help_rect(place());
    painter.text(head, {below.x, below.y}, empires ? kEmpireTitle.in(language_) : (de ? shown.name_de : shown.name_en));
    painter.text(head, {below.x + below.w, below.y}, stars_words(), TextPlace::right);
    const TextLook text = rules_option_look(art.palette, false, false);
    std::string words = mod_note();
    words += words.empty() ? "" : " ";
    words += std::string_view{empires ? kEmpireHelp.in(language_) : (de ? shown.help_de : shown.help_en)};
    const bool shape = !empires && &shown == sim::galaxy_setting_of(sim::shape_option(sim::GalaxyShape::wide_16_9));
    const bool stars = !empires && &shown == sim::galaxy_setting_of("opt.galaxy.double_stars");
    const bool idle = !empires && sim::galaxy_setting_idle(shown, enabled_);
    for (const std::string& about :
         {idle ? std::string{kGalaxyIdle.in(language_)} : std::string{}, shape ? shape_note() : std::string{},
          shape || stars ? full_note() : std::string{}, shape || stars ? council_note() : std::string{}}) {
        words += about.empty() ? about : ' ' + about;
    }
    const auto lines = painter.wrap(text, words, below.w);
    const std::int32_t first = below.y + kHelpPitch + 3;
    // The last line belongs to the sentence about the number of empires, when there is one.
    const std::string note = room_ ? empire_note(*room_, language_) : std::string{};
    const std::size_t room = kHelpLines - (note.empty() ? 0U : 1U);
    for (std::size_t i = 0; i < lines.size() && i < room; ++i) {
        painter.line(text, {below.x, first + static_cast<std::int32_t>(i) * kHelpPitch}, lines[i]);
    }
    painter.text(rules_option_look(art.palette, true, false),
                 {below.x, first + static_cast<std::int32_t>(room) * kHelpPitch}, note);
    draw_console_slot(painter, {middle, place().h - kScreenSize.h});
    const std::array<Bilingual, 4> labels{leave_word_, kOriginal, page_button_word(PageButton::accept), kRules};
    for (std::size_t i = 0; i < labels.size(); ++i) {
        draw_button(painter, art.button, buttons_.rect(i), labels[i].in(language_), buttons_.held() == i,
                    buttons_.enabled(i));
    }
}

}  // namespace openmoo2::ui
