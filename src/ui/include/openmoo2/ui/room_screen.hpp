// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Somebody speaks in a room of the game (#1937, docs/design/campaign.md section 23; Remake only): the audience room of
// a race, the news studio, the hall of the invaders or the council, with words of a campaign at the bottom. The
// pictures are those of the real screens and move as there. What the player answers (#2101) he chooses in a box over
// the room. A leader speaks in a box with his portrait. Any key and a click go on, Escape leaves everything that would
// follow.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/field_mark.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/titled_box.hpp"

namespace openmoo2::ui {

enum class RoomPlace : std::uint8_t { audience, news, invaders, council };

// The pictures of a room.
struct RoomArt {
    RoomPlace place = RoomPlace::news;
    int race = -1;  // whose audience room, or whose delegate stands in the council; -1 = nobody
    std::optional<formats::PalettePart> palette{};
    // Each is drawn over the picture so far; after the last one those from `loop` on come again. In the council each
    // holds its changes against the first one instead.
    std::vector<std::shared_ptr<const render::Sprite>> frames{};
    std::size_t loop = 0;
    std::vector<std::shared_ptr<const render::Sprite>> figure{};  // the delegate, over the hall
    std::shared_ptr<const render::FontSet> fonts{};
};
// `race`: 0 to 12, needed for the audience. The error names what the player's data lack.
[[nodiscard]] Expected<std::shared_ptr<const RoomArt>, std::string> load_room_art(Assets& assets, RoomPlace place,
                                                                                  int race = -1);

// What somebody says, in the codes of the fonts; `who` may be empty. A name that takes more than one row stands before
// the words, else on a row of its own on every page.
struct SpokenLine {
    std::string who{};
    std::string text{};
    friend bool operator==(const SpokenLine&, const SpokenLine&) = default;
};
// One page of it as it is printed.
struct SpokenPage {
    std::string who{};
    std::vector<std::string> lines{};
};
// The lines as pages of a room: at most kRoomLines rows, the name counted; `larger`: letters of double size, so fewer
// words on each. A line `---` begins a new page.
inline constexpr std::size_t kRoomLines = 4;
[[nodiscard]] std::vector<SpokenPage> spoken_pages(const render::FontSet& fonts, RoomPlace place,
                                                   const std::vector<SpokenLine>& lines, bool larger = false);

// Whether the name of who speaks has room on one row, also in letters of double size; `portrait`: beside a portrait.
[[nodiscard]] bool speaker_fits(const render::FontSet& fonts, bool portrait, std::string_view who);

// Where a talk goes from a window: `then` behind its last page, `leave` with Escape (empty = as `then`).
struct TalkHooks {
    // Tells a room where the talk goes on once the box over it is closed.
    using GoOn = std::function<void(std::function<Transition()>)>;
    std::function<Transition()> then{};
    std::function<Transition()> leave{};
    // A room only: the box with a question, which opens over it behind the last page, also with Escape. The box calls
    // `go_on` and closes. Empty = nothing is asked.
    std::function<std::unique_ptr<Screen>(GoOn go_on)> ask{};
    [[nodiscard]] Transition over(bool left) const;
};

class RoomScreen final : public Screen {
public:
    // `animated` = the settings' animations are on; else the room stands still as the player would see it at the end.
    // `there` = the talk goes on in the room that was seen before: nobody comes in again, and no picture fades. Without
    // `lines` the question comes at once.
    RoomScreen(std::shared_ptr<const RoomArt> art, const std::vector<SpokenLine>& lines, TalkHooks hooks,
               bool animated = true, bool larger = false, bool there = false);

    [[nodiscard]] std::string_view name() const noexcept override;
    [[nodiscard]] bool reads_on() const noexcept override { return true; }
    [[nodiscard]] std::int64_t shown_page() const override { return static_cast<std::int64_t>(page_); }
    // Of the audience: the theme of the race.
    [[nodiscard]] int music_theme() const noexcept override;
    Transition handle(const InputEvent& event) override;
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override { return {held_everywhere()}; }
    Transition tick() override;
    void draw(Surface& surface) override;
    [[nodiscard]] bool framed() const noexcept override { return true; }
    [[nodiscard]] bool fills_height() const noexcept override { return true; }

    [[nodiscard]] const RoomArt& art() const noexcept { return *art_; }
    [[nodiscard]] const std::vector<SpokenPage>& pages() const noexcept { return pages_; }
    [[nodiscard]] std::size_t page() const noexcept { return page_; }
    [[nodiscard]] std::size_t frame() const noexcept { return frame_; }
    [[nodiscard]] bool there_already() const noexcept { return there_; }

private:
    void next_frame();
    void draw_frame();
    Transition open_question();

    std::shared_ptr<const RoomArt> art_;
    TalkHooks hooks_;
    bool animated_ = true;
    bool larger_ = false;
    bool there_ = false;
    bool only_asks_ = false;  // no words before the question
    bool asking_ = false;     // the question lies over the room; it says the last words itself
    std::shared_ptr<std::function<Transition()>> go_on_ = std::make_shared<std::function<Transition()>>();
    std::vector<SpokenPage> pages_{};
    std::size_t page_ = 0;
    render::Framebuffer8 picture_{kScreenSize};
    std::size_t frame_ = 0;
    std::size_t figure_ = 0;
    std::int32_t clock_ = 0;
    std::int32_t rest_ = kMarkRestTicks;  // ticks in which no click counts: nobody has read this page yet
};

// ---- a leader ----

struct PortraitArt {
    std::shared_ptr<const NoticeBoxArt> box{};
    std::shared_ptr<const render::Sprite> portrait{};
    std::optional<formats::PalettePart> palette{};  // the colours the portrait is painted in
    std::shared_ptr<const render::FontSet> fonts{};
};
[[nodiscard]] Expected<std::shared_ptr<const PortraitArt>, std::string> load_portrait_art(Assets& assets, int leader);

// The box with a title, the portrait at its left and the words beside it.
class PortraitBoxScreen final : public Screen {
public:
    PortraitBoxScreen(std::shared_ptr<const PortraitArt> art, std::string title, const std::vector<SpokenLine>& lines,
                      TalkHooks hooks, BoxPlace place = BoxPlace::map);

    [[nodiscard]] std::string_view name() const noexcept override { return "portrait-box"; }
    [[nodiscard]] bool reads_on() const noexcept override { return true; }
    [[nodiscard]] std::int64_t shown_page() const override { return static_cast<std::int64_t>(page_); }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    [[nodiscard]] bool renews_map() const noexcept override { return true; }
    Transition handle(const InputEvent& event) override;
    Transition tick() override;
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override { return {held_everywhere()}; }
    void draw(Surface& surface) override;

    [[nodiscard]] const std::vector<SpokenPage>& pages() const noexcept { return pages_; }
    [[nodiscard]] const std::string& title() const noexcept { return title_; }
    [[nodiscard]] std::size_t page() const noexcept { return page_; }

private:
    std::shared_ptr<const PortraitArt> art_;
    std::string title_;
    TalkHooks hooks_;
    BoxPlace place_;
    std::vector<SpokenPage> pages_{};
    std::size_t page_ = 0;
    std::int32_t rest_ = kMarkRestTicks;  // as in a room
};

}  // namespace openmoo2::ui
