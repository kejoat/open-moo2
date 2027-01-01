// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The chart of the campaign editor (docs/design/campaign-editor-steps.md section 3.13, #1948; Remake only): the
// stations of a campaign as cards with the ways between them, a panel for the chosen one, and ready-made stories. On a
// canvas below 960 columns the chart is a list in the order of the way.
//
// Like the other pages it holds nothing of the campaign: it shows and changes editor::Work. Everything that can be
// done has a spot (EditorScreen::Spot), so the mouse, the keys, the drawing and the tests use the same places; the
// cards and the lines are inside the one spot of the chart, where the arrows walk from card to card.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include "openmoo2/editor/work.hpp"
#include "openmoo2/ui/editor_screen.hpp"
#include "openmoo2/ui/key_map.hpp"
#include "openmoo2/ui/live_language.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

struct ChartLine;
namespace editor_chart {
struct Places;
struct View;
}  // namespace editor_chart

class ChartScreen final : public Screen {
public:
    using Spot = EditorScreen::Spot;
    using Tab = ChartPlace::Tab;

    ChartScreen(std::shared_ptr<const EditorArt> art, std::shared_ptr<const EditorNames> names,
                std::shared_ptr<EditorDesk> desk, Language language, EditorHost host);
    ~ChartScreen() override;
    ChartScreen(const ChartScreen&) = delete;
    ChartScreen& operator=(const ChartScreen&) = delete;
    ChartScreen(ChartScreen&&) = delete;
    ChartScreen& operator=(ChartScreen&&) = delete;

    [[nodiscard]] std::string_view name() const noexcept override { return kEditorName; }
    [[nodiscard]] bool wide() const noexcept override { return true; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kConsoleLargest; }
    [[nodiscard]] bool shows_more(render::Size /*canvas*/, render::Size /*than*/) const override { return true; }
    [[nodiscard]] std::optional<OwnSize> own_size() const override;
    void own_size_room(bool larger, bool finer, std::int32_t steps) override;
    [[nodiscard]] bool takes_text() const noexcept override;
    [[nodiscard]] bool takes_umlauts() const noexcept override { return true; }
    Transition handle(const InputEvent& event) override;
    // "Once more" leaves or starts though nothing is saved: a double click is not that (#2272).
    [[nodiscard]] std::optional<std::int64_t> binding_question() const override {
        // Each warning is a question of its own.
        return leave_anyway_  ? std::optional<std::int64_t>{1}
               : play_anyway_ ? std::optional<std::int64_t>{2}
                              : std::nullopt;
    }
    Transition tick() override;
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] bool drag_from(render::Point press) const override;
    void other_opens() override;
    void press_lost() override { other_opens(); }
    [[nodiscard]] MarkFields mark_fields() const override;
    [[nodiscard]] std::int64_t shown_page() const override;
    [[nodiscard]] std::optional<std::size_t> stepped_line() const override;
    void draw(Surface& surface) override;

    // For tests and the drawing.
    [[nodiscard]] std::vector<Spot> spots() const;
    [[nodiscard]] int focus() const noexcept { return place_->focus; }
    [[nodiscard]] std::string status() const;
    [[nodiscard]] std::size_t text_rows() const;  // lines of the open text in sight
    [[nodiscard]] std::optional<std::pair<std::string, std::string>> help_of(int id) const;
    // What a card says under its title, and what the page of a map says about it.
    [[nodiscard]] std::string line_of(const editor::ChartStation& station) const;
    [[nodiscard]] std::string facts_of(const editor::ChartStation& station) const;
    [[nodiscard]] const editor::Work& work() const noexcept { return *desk_->work; }
    [[nodiscard]] const std::string& station() const noexcept { return place_->chart.station; }
    [[nodiscard]] const std::optional<editor::WayRef>& picking() const noexcept { return place_->chart.pick; }
    // Where the card (or line of the list) of a station is, and the word on a way; none = not in sight.
    [[nodiscard]] std::optional<render::Rect> card(std::string_view station) const;
    // Where the words of a station are drawn that is carried from its button onto the chart; none = there is no such.
    [[nodiscard]] std::optional<render::Point> carried() const;
    [[nodiscard]] std::optional<render::Rect> plate(const editor::WayRef& way) const;
    // Where the line of a way is taken hold of.
    [[nodiscard]] std::optional<render::Point> socket(const editor::WayRef& way) const;
    using Heard = std::function<void(std::string_view text, std::int32_t width, std::int32_t room)>;
    void set_heard(Heard heard) { heard_ = std::move(heard); }

private:
    enum class Drag : std::uint8_t { none, card, way, view };
    struct Typed {
        editor::Path named{};  // where the file names it; empty = a title (`station`, "" = that of the campaign)
        bool title = false;
        std::string station{};
        std::string text{};
        editor::Words own{};  // what it gets when it is left empty
        std::size_t most = 0;
        bool lines = false;
    };

    [[nodiscard]] std::string say(Bilingual words) const { return std::string{words.in(language_)}; }
    [[nodiscard]] std::string said(const editor::Words& words) const { return german() ? words.de : words.en; }
    [[nodiscard]] bool german() const { return language_ == Language::german; }
    [[nodiscard]] const editor::Chart& chart() const { return desk_->work->chart(); }
    [[nodiscard]] const editor::ChartStation* chosen() const { return chart().find(place_->chart.station); }
    [[nodiscard]] std::string title_of(std::string_view station) const;
    [[nodiscard]] std::string race_name(int race) const;
    // The same for whoever asks for many of them.
    [[nodiscard]] render::Rect card_at(const editor_chart::Places& at, std::size_t station) const;
    [[nodiscard]] render::Rect plate_at(const editor_chart::Places& at, const ChartLine& line) const;
    // ---- places (editor_chart_places.cpp) ----
    [[nodiscard]] editor_chart::Places places() const;
    [[nodiscard]] const editor_chart::View& view(const editor_chart::Places& at) const;
    void station_spots(std::vector<Spot>& out, const editor_chart::Places& at) const;
    void campaign_spots(std::vector<Spot>& out, const editor_chart::Places& at) const;
    void award_spots(std::vector<Spot>& out, render::Rect row, int id, Bilingual word, int value) const;
    void press_award(const std::string& station, int id);
    void status_spots(std::vector<Spot>& out, const editor_chart::Places& at) const;
    void key_spots(std::vector<Spot>& out, const editor_chart::Places& at) const;
    // ---- words ----
    [[nodiscard]] std::string way_name(const editor::ChartWay& way, bool brief) const;
    // The word on its plate in the picture, as it fits into so many pixels; "" = no plate.
    [[nodiscard]] std::string plate_word(const editor::WayRef& ref, std::int32_t room) const;
    [[nodiscard]] std::string way_target(const editor::ChartWay& way) const;
    [[nodiscard]] std::string way_sentence(const editor::WayRef& ref) const;
    [[nodiscard]] editor::Advice::Kind lamp_of(std::string_view station) const;
    [[nodiscard]] const editor::Point* point() const;  // the one that is told at the bottom
    // ---- input ----
    Transition key(const InputEvent& event);
    Transition chart_key(const InputEvent& event);
    Transition press(int id);
    void put_focus(int id);
    void show_way(std::size_t number);  // in the panel
    void step_focus(int by);
    bool move_focus(int right, int down);
    void keep_in_sight();
    void choose(std::string_view station);
    void show_station();  // scrolls so that its card is in sight
    void walk(int right, int down);
    Transition open_station();
    void begin_pick(const editor::WayRef& way);
    void end_pick();
    void lead_to(const editor::WayRef& way, std::string_view station);
    void add(editor::StationKind kind, std::optional<render::Point> at = std::nullopt);
    void after(const editor::Work::Did& did, bool look = true);
    void zoom_cards(int by, std::optional<render::Point> about = std::nullopt);
    void next_tab(int by);
    void show_tab(Tab tab);
    void next_point();
    void show_point_station(std::string station);
    Transition show(const editor::Target& target);   // here, or on the page that can change it
    void show_target(const editor::Target& target);  // on this page
    void tell(std::string text);
    [[nodiscard]] Transition change_screen(EditorPage page);
    Transition open_map(EditorPage page);
    Transition back();
    Transition play();
    void canvas_changed() override;
    void follow_look();
    // The mouse on the chart.
    void press_on_chart(render::Point at, int clicks);
    void drag_on_chart(render::Point at);
    Transition drop_on_chart(render::Point at);
    [[nodiscard]] std::optional<std::string> station_under(render::Point at) const;
    [[nodiscard]] std::optional<editor::WayRef> way_under(render::Point at) const;
    [[nodiscard]] bool crowded(const editor_chart::Places& at, std::string_view station) const;
    [[nodiscard]] std::optional<editor::WayRef> plate_under(render::Point at) const;
    // ---- texts ----
    [[nodiscard]] std::optional<Typed> typed() const;
    [[nodiscard]] editor_parts::TypedField field_of(int id, const editor_chart::Places& at) const;
    void store(const Typed& typed);
    void show_cursor();
    // ---- drawing (editor_chart_draw.cpp) ----
    void draw_chart_area(Surface& surface, NativePainter& painter, const editor_chart::Places& at);
    void draw_card(Surface& surface, NativePainter& painter, const editor_chart::Places& at,
                   const editor::ChartStation& station, render::Rect r);
    void draw_list(Surface& surface, NativePainter& painter, const editor_chart::Places& at);
    void draw_station(NativePainter& painter, const editor_chart::Places& at);
    void draw_campaign(NativePainter& painter, const editor_chart::Places& at);
    void draw_status(NativePainter& painter, const editor_chart::Places& at);
    void draw_spot(NativePainter& painter, NativePainter& metal, const editor_chart::Places& at, const Spot& spot);
    void draw_lamp(Surface& surface, NativePainter& painter, editor::Advice::Kind kind, render::Point at,
                   const render::Rect& clip);
    [[nodiscard]] const PixelImage& picture_of(const editor::ChartStation& station, render::Size size);
    void heard(std::string_view text, std::int32_t width, std::int32_t room) const;

    std::shared_ptr<const EditorArt> art_;
    std::shared_ptr<const EditorNames> names_;
    std::shared_ptr<EditorDesk> desk_;
    EditorPlace* place_;
    LiveLanguage language_;
    EditorHost host_;
    std::array<bool, 2> size_room_{};
    std::unique_ptr<editor_parts::Backdrop> backdrop_;
    mutable std::unique_ptr<editor_chart::View> view_;  // the drawing as it was worked out last
    std::map<std::tuple<int, bool, std::size_t, int, int, int>, PixelImage> pictures_{};
    bool large_letters_ = false;  // as they were at the last input or picture
    Heard heard_{};
    bool keys_ = false;
    std::optional<int> held_{};
    bool inside_ = false;
    Drag drag_ = Drag::none;
    bool moved_ = false;  // the pointer has gone so far that it is a drag
    render::Point pressed_{}, pointer_{};
    std::string dragged_{};
    std::optional<editor::WayRef> pulled_{};
    std::optional<editor::WayRef> seen_way_{};  // under the pointer
    std::size_t point_ = 0;                     // the one F8 has come to
    bool leave_anyway_ = false, play_anyway_ = false;
    std::string note_{};
    int note_ticks_ = 0;
    std::uint32_t ticks_ = 0;
};

// The numbers of its spots; the keys of the frame have those of the other pages (editor_spot).
namespace chart_spot {
inline constexpr int kChart = 300;
inline constexpr int kAdd = 310;       // map, scene, choice, ending
inline constexpr int kOverview = 314;  // smaller cards, and back
inline constexpr int kArrange = 315;
inline constexpr int kPart = 320;                                      // chart, station, campaign
inline constexpr int kShowMe = 325, kListAll = 326;                    // the last: every mistake at once
inline constexpr int kStationTitle = 330, kPage = 331, kResult = 332;  // the text; good or bad end: + 0, + 1
inline constexpr int kPageBefore = 340, kPageAfter = 341, kPageMore = 342, kPageLess = 343;
inline constexpr int kAnswerMore = 344, kAnswerLess = 345;
inline constexpr int kMapPage = 350;    // who plays, the galaxy, goals, words
inline constexpr int kReply = 360;      // + its number: the words
inline constexpr int kWay = 370;        // + its number: where it leads
inline constexpr int kMapPlayOn = 354;  // whether the player may stay on the map he has won
inline constexpr int kMapBring = 355;   // whether something comes along into the map
inline constexpr int kLeaderBefore = 356, kMapReserve = 357, kLeaderAfter = 358;
inline constexpr int kBringShips = 390, kBringDesigns = 391;
// Silver and gold of a map, each with its lamp, less and more; the same for the points of an ending (#2929).
inline constexpr int kSilver = 392, kGold = 395, kPoints = 450;
inline constexpr int kOwnLine = 398;  // a line of the author on the page after the map or on the card
inline constexpr int kRanks = 403;    // names of his own for the ranks
inline constexpr int kCampaignTitle = 400, kGuide = 401, kPlayOn = 402;  // the last: the same for every map
inline constexpr int kStart = 410;                                       // + its number
inline constexpr int kReadyStory = 430;                                  // + its number
}  // namespace chart_spot

}  // namespace openmoo2::ui
