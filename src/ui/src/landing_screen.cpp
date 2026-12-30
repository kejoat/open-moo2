// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/landing_screen.hpp"

#include <algorithm>
#include <format>
#include <string_view>
#include <utility>

#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/colony_screen.hpp"
#include "openmoo2/ui/planet_words.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::size_t kColonyPalette = 1;  // FONTS.LBX palette 1, as the colony screen
constexpr std::string_view kColony = "COLONY.LBX";
constexpr std::string_view kColony2 = "COLONY2.LBX";
constexpr std::string_view kPlanets = "PLANETS.LBX";
constexpr std::size_t kLandersEntry = 6;
constexpr std::size_t kStarsEntry = 49;
constexpr std::size_t kSceneryCount = 3;
constexpr std::size_t kTextFont = 4;
constexpr std::uint8_t kShadowColour = 0x50;
// The colony screen's text colours (a table of the original's data, colour slots 0..2; the rest stay 0).
constexpr std::array<std::uint8_t, formats::kFontColourSlots> kTextColours{0xF5, 0xFD, 0xFC, 0, 0, 0, 0, 0};
// Sounds by the frame just drawn (the original tests the following frame number: 1, 2, 57, 62); frame 0's sound
// plays when the scene opens.
constexpr std::size_t kDescentSecond = 1;
constexpr std::size_t kTouchdownFirst = 56;
constexpr std::size_t kTouchdownSecond = 61;
// Both landers have come in through the top edge after the first of these frames; from the second one on they are close
// to their shadows and fly at the original's height.
constexpr std::int64_t kLiftFrom = 16;
constexpr std::int64_t kLiftTo = 36;

constexpr std::size_t kETitle = 0xE5;
constexpr std::size_t kEColony = 0x28;
constexpr std::size_t kEClimate = 0x2D;
constexpr std::size_t kEPopulation = 0x1F;
constexpr std::size_t kEMinerals = 0x176;
constexpr std::size_t kEPlain = 0x46;

// The part of a picture with the translucent pixels (the shadows on the ground), or the part without them.
render::Sprite part_of(const render::Sprite& picture, bool translucent) {
    const auto wanted = [translucent](std::uint8_t v) { return (v >= formats::kBlendFirst) == translucent; };
    render::Sprite out = picture;
    if (picture.coding == render::Sprite::Coding::raw) {
        std::ranges::replace_if(out.bytes, [&](std::uint8_t v) { return !wanted(v); }, std::uint8_t{0});
        return out;
    }
    out.runs.clear();
    for (const render::SpriteRun& run : picture.runs) {
        for (std::uint32_t from = 0; from < run.count;) {
            std::uint32_t end = from;
            while (end < run.count && wanted(picture.bytes[run.offset + end])) {
                ++end;
            }
            if (end > from) {
                render::SpriteRun part = run;
                part.column += static_cast<std::int32_t>(from);
                part.offset += from;
                part.count = end - from;
                out.runs.push_back(part);
            }
            from = std::max(end, from + 1);
        }
    }
    return out;
}

}  // namespace

// The title and fact lines of a new colony's scene.
LandingTexts landing_texts(const formats::StringTable& e_strings, const LandingFacts& facts) {
    const auto text = [&](std::size_t number) {
        auto s = e_strings.at(number);
        return s ? std::string{*s} : std::string{};
    };
    const auto word = [&](const auto& table, std::size_t index) {
        return index < table.size() ? text(table[index]) : std::string{};
    };
    LandingTexts out;
    out.title = format_game_text(text(kETitle), std::array<FormatArg, 1>{std::string_view{facts.planet_name}});
    out.facts.push_back(format_game_text(
        text(kEColony), std::array<FormatArg, 2>{std::string_view{facts.planet_name}, std::string_view{facts.race}}));
    const std::string size_word = word(kPlanetSizeWords, facts.size);
    const std::string climate_word = word(kPlanetClimateWords, facts.climate);
    out.facts.push_back(
        format_game_text(facts.comma ? std::string{"%s, %s"} : text(kEClimate),
                         std::array<FormatArg, 2>{std::string_view{size_word}, std::string_view{climate_word}}));
    out.facts.push_back(format_game_text(text(kEPopulation), std::array<FormatArg, 1>{facts.max_population}));
    const std::string mineral_word = word(kPlanetMineralWords, facts.richness);
    out.facts.push_back(format_game_text(text(kEMinerals), std::array<FormatArg, 1>{std::string_view{mineral_word}}));
    out.facts.push_back(word(kPlanetGravityWords, facts.gravity));
    if (facts.special != 0) {
        const std::string special = text(kPlanetSpecialWordBase + facts.special);
        out.facts.push_back(format_game_text(text(kEPlain), std::array<FormatArg, 1>{std::string_view{special}}));
    }
    return out;
}

// Loads the pictures of the landing scene for a planet type and scenery.
Expected<std::shared_ptr<const LandingArt>, std::string> load_landing_art(Assets& assets, std::uint8_t planet_type,
                                                                          std::uint8_t scenery) {
    auto art = std::make_shared<LandingArt>();
    std::string error;
    const auto fail = [&](const std::string& what) {
        if (error.empty()) {
            error = std::format("landing scene: {}", what);
        }
    };
    const auto load = [&](std::string_view archive, std::size_t entry,
                          std::size_t frame) -> std::shared_ptr<const render::Sprite> {
        auto s = assets.sprite(archive, entry, frame);
        if (!s) {
            fail(s.error());
            return nullptr;
        }
        return *s;
    };
    const auto palette_part = [&](std::string_view archive, std::size_t entry) -> std::optional<formats::PalettePart> {
        auto p = assets.picture(archive, entry);
        if (!p) {
            fail(p.error());
            return std::nullopt;
        }
        return (*p)->palette;
    };
    auto palette = assets.font_palette(kColonyPalette);
    if (!palette) {
        return Unexpected<std::string>{std::format("landing scene: {}", palette.error())};
    }
    art->base_palette = (*palette)->colours;
    art->pointer_images = *palette;
    if (auto blends = assets.blend_colours()) {
        art->blend_colours = *blends;
    } else {
        fail(blends.error());
    }
    art->stars_palette = palette_part(kColony2, kStarsEntry);
    art->stars = load(kColony2, kStarsEntry, 0);
    const std::size_t backdrop = static_cast<std::size_t>(planet_type) * kSceneryCount + scenery;
    art->backdrop_palette = palette_part(kPlanets, backdrop);
    art->backdrop = load(kPlanets, backdrop, 0);
    if (auto landers = assets.picture(kColony, kLandersEntry)) {
        const std::size_t count = (*landers)->frame_count;
        if (count == 0) {
            fail(std::format("{} entry {} has no frames", kColony, kLandersEntry));
        }
        art->loop_frame = std::min<std::size_t>((*landers)->loop_frame, count == 0 ? 0 : count - 1);
        for (std::size_t f = 0; f < count; ++f) {
            art->landers.push_back(load(kColony, kLandersEntry, f));
        }
    } else {
        fail(landers.error());
    }
    if (auto fonts = assets.fonts()) {
        art->fonts = *fonts;
    } else {
        fail(fonts.error());
    }
    if (!error.empty()) {
        return Unexpected<std::string>{error};
    }
    return std::shared_ptr<const LandingArt>{std::move(art)};
}

// The animation frame after so many screen ticks.
std::size_t landing_frame_at(const LandingArt& art, std::int64_t screen_ticks) noexcept {
    if (art.landers.empty() || screen_ticks <= 0) {
        return 0;
    }
    const std::int64_t timer_ticks = screen_ticks * kTimerTicksPer100Seconds / (kScreenTicksPerSecond * 100);
    const auto count = static_cast<std::int64_t>(art.landers.size());
    if (timer_ticks < count) {
        return static_cast<std::size_t>(timer_ticks);
    }
    return art.loop_frame;  // a loop frame of the last frame: the scene stands still
}

// The text style of the scene.
render::TextStyle landing_text_style() noexcept {
    render::TextStyle style;
    style.font = kTextFont;
    style.colours = kTextColours;
    style.outline_style = 1;  // shadow below
    style.outline_colour = kShadowColour;
    return style;
}

// The larger pictures of the landscape, as far as the canvas needs them.
LandingLandscape landing_landscape(const LandingArt& art, const ScenePlaces& places) {
    ColonyScreenArt colony;
    colony.base_palette = art.base_palette;
    colony.stars_palette = art.stars_palette;
    colony.backdrop_palette = art.backdrop_palette;
    colony.backdrop = art.backdrop;
    const std::shared_ptr<const ColonyScreenArt> placed = colony_landscape_art(colony, places.landscape());
    return {.wide = placed->wide_backdrop, .sky = placed->high_sky};
}

// Slow at both ends, so that the flight has no kink.
std::int32_t lander_lift(std::size_t frame, std::int32_t rows) noexcept {
    constexpr std::int64_t kSpan = kLiftTo - kLiftFrom;
    const std::int64_t left = std::clamp<std::int64_t>(kLiftTo - static_cast<std::int64_t>(frame), 0, kSpan);
    return static_cast<std::int32_t>(rows * left * left * (3 * kSpan - 2 * left) / (kSpan * kSpan * kSpan));
}

// Draws stars, backdrop, title, lander frame and, later, the facts.
void draw_landing_scene(Surface& surface, const LandingArt& art, const LandingTexts& texts, std::size_t frame,
                        const ScenePlaces& places, const LandingLandscape& landscape) {
    surface.clear_clip();
    surface.fill(0);
    surface.set_palette(art.base_palette);
    surface.set_blend_colours(art.blend_colours);
    surface.set_pointer_images(art.pointer_images);
    if (art.stars_palette) {
        surface.apply(*art.stars_palette);
    }
    if (art.stars) {
        draw_landscape_stars(surface, *art.stars, places.landscape());
    }
    if (art.backdrop_palette) {
        surface.apply(*art.backdrop_palette);
    }
    draw_landscape_pictures(surface, {art.backdrop.get(), landscape.wide.get(), landscape.sky.get()},
                            places.landscape());
    const render::TextStyle style = landing_text_style();
    if (art.fonts) {
        const std::int32_t width = render::text_width(*art.fonts, style, texts.title);
        render::draw_text(surface.pixels(), *art.fonts, style,
                          {kLandingTitleCentreX + places.middle() - width / 2, kLandingTitleY}, texts.title, nullptr);
    }
    if (frame < art.landers.size() && art.landers[frame]) {
        if (const std::int32_t lift = lander_lift(frame, places.rows); lift > 0) {
            surface.draw(part_of(*art.landers[frame], true), places.landscape());
            surface.draw(part_of(*art.landers[frame], false), {places.middle(), places.rows - lift});
        } else {
            surface.draw(*art.landers[frame], places.landscape());
        }
    }
    if (frame >= kLandingFactsFrame && art.fonts) {
        std::int32_t y = kLandingFactsFirstY;
        for (const std::string& line : texts.facts) {
            render::draw_text(surface.pixels(), *art.fonts, style, {kLandingFactsX, y}, line, nullptr);
            y += kLandingFactsPitch;
        }
    }
}

LandingScreen::LandingScreen(std::shared_ptr<const LandingArt> art, LandingTexts texts, Done done, Done after,
                             Sound sound)
    : art_(std::move(art)),
      texts_(std::move(texts)),
      done_(std::move(done)),
      after_(std::move(after)),
      sound_(std::move(sound)) {
    if (sound_) {
        sound_({.effect = audio::Effect::colony_landing});  // frame 0 is drawn first
    }
}

void LandingScreen::canvas_changed() {
    places_ = ScenePlaces::for_canvas({canvas_width(), canvas_height()});
    landscape_ = landing_landscape(*art_, places_);
    if (overlay_) {
        overlay_->set_canvas({canvas_width(), canvas_height()});
    }
}

// What an overlay returns: its end ends the scene too.
Transition LandingScreen::pass_on(Transition t) {
    if (t.kind == Transition::Kind::pop) {
        overlay_.reset();
        return after_ ? after_() : Transition::pop();
    }
    return t;
}

std::vector<HeldButton> LandingScreen::held_buttons() const {
    if (!overlay_) {
        return {held_everywhere()};
    }
    if (!remake_input()) {
        return {};
    }
    std::vector<HeldButton> out = overlay_->held_buttons();
    for (HeldButton& b : out) {
        b.field = overlay_->in_picture(b.field);
        b.at = overlay_->in_picture(b.at);
    }
    return out;
}

// The left button is not held any more, and nothing was clicked.
void LandingScreen::press_lost() {
    if (overlay_) {
        overlay_->press_lost();
    }
}

Transition LandingScreen::handle(const InputEvent& event) {
    if (overlay_) {
        overlay_->set_text_tools(text_tools());
        // The end of the click that closed the scene is no click beside the name: Classic would take no letter then.
        if (event.type != InputEvent::Type::mouse_move && std::exchange(scene_click_, false) &&
            event.type == InputEvent::Type::mouse_up) {
            return Transition::stay();
        }
        InputEvent in_frame = event;
        if (in_frame.type != InputEvent::Type::key_down) {
            in_frame.pos = overlay_->in_frame(event.pos);
        }
        return pass_on(overlay_->handle(in_frame));
    }
    // A left or right click ends the scene; a key does nothing (verified in the original 2026-12-18, #219 and #224),
    // so the first key typed afterwards edits the star name instead of being swallowed here.
    const bool ends = event.type == InputEvent::Type::mouse_down &&
                      (event.button == MouseButton::left || event.button == MouseButton::right);
    if (!ends || finished_) {
        return Transition::stay();
    }
    OPENMOO2_LOG_DEBUG("ui", "landing scene closed by a click");
    finished_ = true;
    if (sound_) {  // all four voices fade, those that have ended already as well (docs/re/colonise-question.md)
        for (const audio::Effect e : {audio::Effect::colony_landing, audio::Effect::colony_landing,
                                      audio::Effect::colony_touchdown, audio::Effect::colony_touchdown}) {
            sound_({.effect = e, .kind = audio::EffectOrder::Kind::fade});
        }
    }
    Transition next = done_ ? done_() : Transition::pop();
    if (next.kind == Transition::Kind::push && next.next) {
        overlay_ = std::move(next.next);
        scene_click_ = event.button == MouseButton::left;
        overlay_->set_canvas({canvas_width(), canvas_height()});
        overlay_->set_remake_input(remake_input());
        return Transition::stay();
    }
    return next;
}

// Advances the landing and plays its sounds.
Transition LandingScreen::tick() {
    if (overlay_) {
        return pass_on(overlay_->tick());  // the scene stands still under the prompt
    }
    ++ticks_;
    const std::size_t next = landing_frame_at(*art_, ticks_);
    if (next != frame_ && sound_) {
        if (next == kDescentSecond) {
            sound_({.effect = audio::Effect::colony_landing});
        } else if (next == kTouchdownFirst || next == kTouchdownSecond) {
            sound_({.effect = audio::Effect::colony_landing, .kind = audio::EffectOrder::Kind::fade});
            sound_({.effect = audio::Effect::colony_touchdown});
        }
    }
    frame_ = next;
    return Transition::stay();
}

void LandingScreen::draw(Surface& surface) {
    draw_landing_scene(surface, *art_, texts_, frame_, places_, landscape_);
    if (overlay_ && surface.pixels().size() != kScreenSize) {
        const render::Point corner{overlay_->frame_x(), overlay_->frame_y()};
        box_.take_frame(surface, corner);
        overlay_->draw(box_);
        box_.give_frame(surface, corner);
    } else if (overlay_) {
        overlay_->draw(surface);
    }
}

}  // namespace openmoo2::ui
