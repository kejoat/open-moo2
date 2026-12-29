// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The news of the turn's random events as a broadcast (docs/re/turn-reports.md section 2, issue #259): the animated
// studio over the whole screen, for every event a page with an opening line and one with the story and its picture on
// the monitor. A click or key goes to the next page; in Classic only a button that is still down when the studio's next
// picture comes, as in the original (#425). With the settings' news switch off a box shows the story only.
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/own_scene.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// One story of the news: what happened and its texts.
struct NewsStory {
    int kind = 0;         // event kind: which picture is on the monitor
    std::string intro{};  // the opening line
    std::string text{};   // the story, placeholders filled
    friend bool operator==(const NewsStory&, const NewsStory&) = default;
};

// A story with a ranking (kind 31): the headline, then lines of three names, each behind a tab. The text stays one
// string, so it travels through a save like every other story. No names: the headline alone.
[[nodiscard]] std::string with_ranking(std::string_view headline, std::span<const std::string> names);

// Such a text in its parts; a text without a ranking is all headline.
struct RankedText {
    std::string headline{};
    std::vector<std::vector<std::string>> rows{};
};
[[nodiscard]] RankedText ranked_text(std::string_view text);

// The columns of a ranking stand this far apart; a name that would run into the next one, cut off with a full stop.
inline constexpr std::int32_t kRankingStep = 125;
[[nodiscard]] std::string ranking_cell(const render::FontSet& fonts, const render::TextStyle& style, std::string cell);

// Draws the lines of a ranking, the first name at `at`. `cut`: a name that would run into the next one is cut off with
// a full stop (Remake); the original prints them over each other.
void draw_ranking(render::Framebuffer8& pixels, const render::FontSet& fonts, const render::TextStyle& style,
                  render::Point at, std::int32_t pitch, const RankedText& text, bool cut);

// Where an animation held in memory goes on after its last picture (flag 0x20, docs/re/formats/lbx-images.md): a loop
// number that names the last picture, or none at all, means from the beginning. The studio and the hall are such.
[[nodiscard]] constexpr std::size_t round_start(std::size_t loop, std::size_t count) noexcept {
    return loop + 1 < count ? loop : 0;
}

// Pictures and stories of one broadcast.
struct NewsArt {
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};  // the mouse pointer in this screen's colours
    std::optional<formats::PalettePart> palette{};                  // EVENTS.LBX 0
    std::vector<std::shared_ptr<const render::Sprite>> frames{};    // 1: the studio
    std::size_t loop = 0;                                           // the frames from here on repeat
    std::vector<NewsStory> stories{};
    std::vector<std::shared_ptr<const render::Sprite>> pictures{};        // one per story: entry 2 + kind
    std::vector<std::optional<formats::PalettePart>> picture_palettes{};  // the colours each of them brings
    std::shared_ptr<const render::FontSet> fonts{};
};
[[nodiscard]] Expected<std::shared_ptr<const NewsArt>, std::string> load_news_art(Assets& assets,
                                                                                  std::vector<NewsStory> stories);

// Page and frame of the broadcast.
struct NewsState {
    std::size_t page = 0;  // 2 n = the opening line of story n, 2 n + 1 = the story
    std::size_t frame = 0;
    bool bare = false;  // the first picture of every page but the first: the studio without text and monitor picture
};

// The news broadcast about an event.
class NewsScreen final : public Screen {
public:
    // `animated` = the settings' animations are on; otherwise the studio stays on its first picture.
    NewsScreen(std::shared_ptr<const NewsArt> art, bool animated);

    [[nodiscard]] std::string_view name() const noexcept override { return "news"; }
    [[nodiscard]] bool reads_on() const noexcept override { return true; }
    // The original's field has no sound (docs/re/game-audio.md).
    [[nodiscard]] ClickSound click_sound(render::Point /*at*/) const override { return ClickSound::none; }
    Transition handle(const InputEvent& event) override;
    // Classic: it looks at the button once a picture (docs/re/turn-reports.md).
    [[nodiscard]] PressUse press_use(render::Point /*at*/, MouseButton button) const override {
        return button == MouseButton::left ? PressUse::own : PressUse::waits;
    }
    void press_lost() override { press_ = Press::none; }
    Transition tick() override;
    // Enter turns the page without the wait of the mouse button; the original's pages have no other key.
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return key.key == Key::enter ? KeyUse::own : KeyUse::nothing;
    }
    // The original looks at the mouse button once per picture of the studio (9.1 times a second): a shorter click
    // between two looks is lost, a seen one counts when the button is let go. Off (Remake): every press counts at once.
    void set_original_clicks(bool on) noexcept { original_clicks_ = on; }
    // Pictures of the studio of the player's own (Remake, #1021); null = none.
    void set_own_pictures(std::shared_ptr<const OwnHalls> pictures) { own_.set_pictures(std::move(pictures)); }
    [[nodiscard]] TrueScene true_scene(const SceneFrame& frame) override;
    void set_scene_hole(std::uint8_t colour) override { own_.set_hole(colour); }
    void draw(Surface& surface) override;
    [[nodiscard]] bool framed() const noexcept override { return true; }
    [[nodiscard]] bool fills_height() const noexcept override { return true; }

    [[nodiscard]] const NewsState& state() const noexcept { return state_; }

private:
    void draw_frame();
    Transition next_page();

    // The left button in Classic: up, down, or down and seen by the original's look at it.
    enum class Press : std::uint8_t { none, down, seen };

    std::shared_ptr<const NewsArt> art_;
    bool animated_ = true;
    bool original_clicks_ = false;
    Press press_ = Press::none;
    NewsState state_{};
    render::Framebuffer8 picture_{kScreenSize};
    OwnScene own_{"news"};
    std::int32_t clock_ = 0;
};

// The page over the studio's picture (the surface holds it already): the monitor picture and the text; `cut_names`: as
// in draw_ranking. `whole_outline`: the outline above the text on every page (Remake); the original draws it on the
// first page alone, and there it stays (draw_news_rest).
void draw_news_page(Surface& surface, const NewsArt& art, std::size_t page, bool cut_names = false,
                    bool whole_outline = true);

// What Classic still shows of the first page while `pages` pages have been drawn: the pixel row above its text. A page
// whose text begins higher draws over it as far to the right as it reaches (docs/re/turn-reports.md "Look of the
// pages", #1653).
void draw_news_rest(Surface& surface, const NewsArt& art, std::size_t pages);

}  // namespace openmoo2::ui
