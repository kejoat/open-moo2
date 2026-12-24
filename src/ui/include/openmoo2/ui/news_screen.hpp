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
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// One story of the news: what happened and its texts.
struct NewsStory {
    int kind = 0;         // event kind: which picture is on the monitor
    std::string intro{};  // the opening line
    std::string text{};   // the story, placeholders filled
    friend bool operator==(const NewsStory&, const NewsStory&) = default;
};

// Pictures and stories of one broadcast.
struct NewsArt {
    std::optional<formats::PalettePart> palette{};                // EVENTS.LBX 0
    std::vector<std::shared_ptr<const render::Sprite>> frames{};  // 1: the studio
    std::size_t loop = 0;                                         // the frames from here on repeat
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
    Transition handle(const InputEvent& event) override;
    Transition tick() override;
    // Enter turns the page without the wait of the mouse button; the original's pages have no other key.
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return key.key == Key::enter ? KeyUse::own : KeyUse::nothing;
    }
    // The original looks at the mouse button once per picture of the studio (9.1 times a second): a shorter click
    // between two looks is lost, a seen one counts when the button is let go. Off (Remake): every press counts at once.
    void set_original_clicks(bool on) noexcept { original_clicks_ = on; }
    void draw(Surface& surface) override;
    [[nodiscard]] const render::Framebuffer8* side_picture() const override { return &side_; }
    [[nodiscard]] bool side_picture_at_top() const noexcept override { return true; }  // the monitor hangs there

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
    render::Framebuffer8 side_{kScreenSize};  // the picture whose mirror image stands beside the studio
    std::int32_t clock_ = 0;
};

// The studio as its mirror image on a wide canvas needs it (issue #164): the picture's right edge cuts off a screen on
// the wall, and a plain mirror image would make one screen of double width with two halves of a picture from it. Here
// only the screen's last columns are left beside the edge, then comes the bare wall between the two screens.
void prepare_news_side(render::Framebuffer8& studio);

// The page over the studio's picture (the surface holds it already): the monitor picture and the text.
void draw_news_page(Surface& surface, const NewsArt& art, std::size_t page);

}  // namespace openmoo2::ui
