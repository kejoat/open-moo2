// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The page after each map of a campaign and the card at its end (#2929, docs/design/campaign.md section 30; Remake
// only), in the look of the original's dialogs (native-look.md). Both are one metal box: a head, then lines below each
// other, which scroll when there are more than the box holds. What they say comes as finished words; a part without
// words is not there, so a campaign without medals or points has no place for them.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/field_mark.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/star_map.hpp"

namespace openmoo2::ui {

// The medal before its word: a star of our own drawing.
enum class MedalSign : std::uint8_t { none, bronze, silver, gold };

// A word and its value: "Turns" "47".
struct PageFact {
    std::string label{};
    std::string value{};
    MedalSign medal = MedalSign::none;  // stands before the value
};

// The page after a map (UTF-8).
struct CampaignResultPage {
    std::string title{};  // "Victory"
    std::string map{};
    std::vector<std::string> why{};  // of a defeat
    struct Goal {
        enum class State : std::uint8_t { open, reached, missed } state = State::open;
        std::string text{};
        std::string word{};  // "reached"
    };
    std::vector<Goal> goals{};
    std::vector<PageFact> facts{};
    std::string along{};               // what goes along, one sentence
    std::vector<std::string> lines{};  // the author's
    std::string go{};                  // the button
    std::string leave{};               // the second one; empty = there is none
};

// The card (UTF-8).
struct CampaignCardPage {
    std::string title{};  // "The campaign is over"
    std::string campaign{};
    std::string ending{};
    std::string rank{};    // empty = there is none
    std::string points{};  // "802"
    std::string points_about{};
    std::string way_title{};
    // A place he has come to, and whether another one was there instead that he has not seen.
    struct Stop {
        std::string sign{};  // the number of the map as in the table, or a word
        bool other = false;
        bool end = false;
    };
    std::vector<Stop> way{};
    std::string unseen{};
    // The table: one line for each map. A narrow window leaves out columns, those with the highest `rank` first.
    std::string map_head{};
    struct Column {
        std::string head{};
        int rank = 0;
        bool medals = false;
    };
    std::vector<Column> columns{};
    struct Row {
        std::string map{};
        std::vector<std::string> cells{};  // one for each column
        MedalSign medal = MedalSign::none;
    };
    std::vector<Row> rows{};
    Row sums{};
    std::vector<PageFact> facts{};
    std::string with_title{};
    std::vector<std::string> with{};   // who was there on every map
    std::vector<std::string> lines{};  // the author's
    std::string done{};
    std::string again{};  // the second button; empty = there is none
};

// What both have in common: the box, its lines, the scroll bar and one or two buttons.
class CampaignPage : public Screen {
public:
    // The buttons: the first goes on, the second is the other thing to do.
    struct Hooks {
        std::function<Transition()> go{};
        std::function<Transition()> other{};
    };
    Transition handle(const InputEvent& event) override;
    Transition tick() override;
    void press_lost() override {
        scroller_.let_go();
        buttons_.let_go();
    }
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override { return held_list(buttons_, scroller_); }
    [[nodiscard]] bool drag_from(render::Point press) const override { return scroller_.track().contains(press); }
    [[nodiscard]] MarkFields mark_fields() const override;  // the button Enter and Space press, where there are two

    // For the tests: where things stand, known once it was drawn.
    [[nodiscard]] const MetalPanel& panel() const noexcept { return panel_; }
    [[nodiscard]] const ListScroller& scroller() const noexcept { return scroller_; }
    [[nodiscard]] const ButtonRow& buttons() const noexcept { return buttons_; }
    [[nodiscard]] std::size_t columns_shown() const noexcept { return columns_shown_; }
    // Every word as it was drawn last, with its place: nothing leaves the box.
    struct Drawn {
        render::Rect at{};
        std::string text{};
    };
    [[nodiscard]] const std::vector<Drawn>& drawn() const noexcept { return drawn_; }
    // All it has to say, line by line, without its look: for tests and for the log.
    [[nodiscard]] virtual std::string words() const = 0;

protected:
    // One line of the box. Several pieces stand side by side; `x` counts from the left edge of the text.
    struct Piece {
        enum class Look : std::uint8_t { label, value, head, quiet, good, bad, title } look = Look::label;
        std::int32_t x = 0;
        std::int32_t room = 0;  // columns the text may take; a longer one ends in "..."
        bool right = false;     // `x` is the right edge
        std::string text{};
        bool wrapped = false;               // a line of a paragraph: in the codes of the fonts, and it fits
        MedalSign medal = MedalSign::none;  // before the text
    };
    struct Line {
        std::vector<Piece> pieces{};
        bool rule = false;  // a thin line over it
    };

    // `escape`: the button Escape presses.
    CampaignPage(std::shared_ptr<const MetalArt> art, std::array<std::string, 2> buttons, Hooks hooks,
                 std::size_t escape);
    void canvas_changed() override { arranged_ = false; }
    void picture_changed() override { arranged_ = false; }  // whether it has room at twice its size
    // The box for lines `width` columns wide behind a head of `head` rows: as high as they need and the room allows.
    void arrange(NativePainter& painter, std::int32_t pieces_wide, std::int32_t head);
    [[nodiscard]] virtual std::vector<Line> lines_of(const NativePainter& painter, std::int32_t width) = 0;
    void draw_box(NativePainter& painter, Surface& surface, std::string_view title);
    std::int32_t write(const NativePainter& painter, Piece::Look look, render::Point at, std::string_view text,
                       TextPlace place, std::int32_t room);
    [[nodiscard]] TextLook look_of(Piece::Look look) const noexcept;
    [[nodiscard]] std::int32_t pitch() const noexcept;
    // "Larger boxes" gives this page larger letters where the picture has no room for twice its size.
    [[nodiscard]] virtual bool grows() const noexcept { return false; }
    [[nodiscard]] bool large() const noexcept { return large_; }
    // A paragraph in as many lines as it needs, each `x` further right.
    void add_text(const NativePainter& painter, std::vector<Line>& to, Piece::Look look, std::string_view text,
                  std::int32_t x, std::int32_t width) const;
    // Words and values in two columns.
    void add_facts(const NativePainter& painter, std::vector<Line>& to, const std::vector<PageFact>& facts,
                   std::int32_t width, std::size_t columns) const;
    static void add_gap(std::vector<Line>& to);  // an empty line between two parts
    [[nodiscard]] std::int32_t text_left() const noexcept;
    [[nodiscard]] std::int32_t text_width() const noexcept;

    std::shared_ptr<const MetalArt> art_;
    MetalPanel panel_{};
    std::size_t columns_shown_ = 0;
    bool arranged_ = false;
    bool any_click_ = false;  // a click anywhere presses the only button, as in the boxes before and behind it

private:
    void lay_out(const NativePainter& painter, std::int32_t pieces_wide, render::Size room);
    [[nodiscard]] Transition press(std::size_t button) const;
    void place_buttons();
    std::array<std::string, 2> words_;
    Hooks hooks_;
    std::size_t escape_;
    std::size_t chosen_ = 0;  // the button the keys stand on
    std::vector<Line> lines_{};
    std::int32_t head_ = 0;
    bool large_ = false;         // the lines have the larger letters
    bool larger_boxes_ = false;  // the setting, as the page was arranged for it
    ListScroller scroller_;
    ButtonRow buttons_;
    std::vector<Drawn> drawn_{};
    std::int32_t rest_ = kMarkRestTicks;  // ticks in which no click counts: nobody has read this page yet
};

class CampaignResultScreen final : public CampaignPage {
public:
    CampaignResultScreen(std::shared_ptr<const MetalArt> art, CampaignResultPage page, Hooks hooks);
    [[nodiscard]] std::string_view name() const noexcept override { return "campaign-result"; }
    [[nodiscard]] bool reads_on() const noexcept override { return page_.leave.empty(); }  // with one button
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    void draw(Surface& surface) override;
    [[nodiscard]] const CampaignResultPage& page() const noexcept { return page_; }
    [[nodiscard]] std::string words() const override;

private:
    [[nodiscard]] std::vector<Line> lines_of(const NativePainter& painter, std::int32_t width) override;
    [[nodiscard]] bool grows() const noexcept override { return true; }
    CampaignResultPage page_;
};

// The card stands alone before the stars, so it covers no painting.
struct CampaignCardArt {
    std::shared_ptr<const MetalArt> metal{};
    StarMapArt stars{};
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};
};
[[nodiscard]] Expected<std::shared_ptr<const CampaignCardArt>, std::string> load_campaign_card_art(Assets& assets);

class CampaignCardScreen final : public CampaignPage {
public:
    CampaignCardScreen(std::shared_ptr<const CampaignCardArt> art, CampaignCardPage page, Hooks hooks);
    [[nodiscard]] std::string_view name() const noexcept override { return "campaign-card"; }
    [[nodiscard]] bool wide() const noexcept override { return true; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override;
    void draw(Surface& surface) override;
    [[nodiscard]] const CampaignCardPage& page() const noexcept { return page_; }
    [[nodiscard]] std::string words() const override;

private:
    [[nodiscard]] std::vector<Line> lines_of(const NativePainter& painter, std::int32_t width) override;
    void add_table(const NativePainter& painter, std::vector<Line>& to, std::int32_t width);
    void draw_head(NativePainter& painter);
    std::shared_ptr<const CampaignCardArt> all_;
    CampaignCardPage page_;
};

}  // namespace openmoo2::ui
