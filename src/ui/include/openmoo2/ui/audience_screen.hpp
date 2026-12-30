// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The audience scene of the diplomacy screen (issue #188, milestone M8), read-only, Classic presentation
// (docs/re/diplomacy-audience.md): the room of the other empire's race (DIPLOMAT.LBX 13 + 2 race, 38 frames played
// once), then its ambassador as a hologram (14 + 2 race, 32 frames in a loop), the header with the race name in the
// empire's colour, the menu at the left and the greeting at the bottom. The menu entries send commands through the
// handlers the app sets (docs/re/diplomacy-actions.md): the treaty and break submenus, the confirmations of war and
// surrender, the counter-offer question and the reply message; without handlers only "good bye" works.
#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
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
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/audience_view.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/own_scene.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

inline constexpr std::size_t kAudienceEntranceFrames = 38;
// The hologram: its 32 frames once, then the frames 1..31 again and again, drawn over what the round before left (frame
// 0, the only whole picture, is never drawn again). So there are 32 pictures of the first and 31 of every later round.
inline constexpr std::size_t kAudienceLoopFrames = 32;
inline constexpr std::size_t kAudienceLoopPictures = 2 * kAudienceLoopFrames - 1;

// The picture of the hologram after `shown` frames since its start (0 = the first one).
[[nodiscard]] constexpr std::size_t audience_loop_picture(std::int32_t shown) noexcept {
    constexpr auto kFirst = static_cast<std::int32_t>(kAudienceLoopFrames);
    return static_cast<std::size_t>(shown < kFirst ? shown : kFirst + (shown - kFirst) % (kFirst - 1));
}

// The texts of one menu level: the question and the entries.
struct AudienceMenuText {
    std::string heading{};
    std::vector<std::string> entries{};
};

using AudienceColumns = std::bitset<static_cast<std::size_t>(kScreenSize.w)>;  // columns of a screen row

// What a frame draws in a screen row: the columns of the first and of the last pixel (last < 0: nothing), and all of
// them (the hologram's pictures have holes).
struct AudienceRowChange {
    std::int32_t first = 0;
    std::int32_t last = -1;
    AudienceColumns pixels{};
};

struct AudienceArt {
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};  // the mouse pointer in this screen's colours
    std::optional<formats::PalettePart>
        palette{};  // the scene's palette: the palette part of picture `race` of DIPLOMAT.LBX
    // The screen after each frame of the entrance and of the loop (the frames are drawn over each other).
    std::vector<render::Framebuffer8> entrance{};
    std::vector<render::Framebuffer8> loop{};
    // With the settings' animations off (docs/re/game-menu.md "Animations"): the room as it starts to build up and the
    // hologram's first frame over it.
    render::Framebuffer8 still{};
    std::vector<std::array<AudienceRowChange, kScreenSize.h>> loop_changes{};      // what each loop frame draws
    std::vector<std::array<AudienceRowChange, kScreenSize.h>> entrance_changes{};  // what each entrance frame draws
    // For every pixel the first loop picture whose hologram covers it (255: none, the room stays visible).
    std::vector<std::uint8_t> hologram_since{};
    std::shared_ptr<const render::FontSet> fonts{};
    std::optional<std::array<formats::BlendColour, formats::kFontBlendCount>>
        blend_colours{};    // the map picker's dimming
    std::string header{};   // "<race> <title>" with the race name filled in
    std::string heading{};  // the menu's question
    std::array<std::string, sim::kAudienceEntries> entries{};
    std::string message{};  // the greeting (or the refusal) with the names filled in
    // The menu levels behind the entries and the reply messages (by their number) of the proposals and answers.
    AudienceMenuText treaty_menu{};
    AudienceMenuText break_menu{};
    AudienceMenuText war_confirm{};
    AudienceMenuText surrender_confirm{};
    AudienceMenuText counter_menu{};
    std::string counter_heading_2{};  // the other wording of its question
    AudienceMenuText demand_menu{};   // the demand and gift menus: heading, entries, cancel
    AudienceMenuText gift_menu{};
    std::array<std::string, 3> demand_pick_headings{};  // "who should ..." of the demands 0, 1, 2
    std::string money_heading{};
    // The exchange of technology: the picker's question, the "is it a trade" question, the offer's wording (codes 0x80
    // the empire's leader, 0x85 the technology it gives, 0x83 the one it gets) and the answer of an agreed exchange.
    // The system pickers' prompts (JIMTEXT2 63 and 55; codes 0x84 / 0x80 = the empire's leader): the original picks on
    // the galaxy map, the remake lists the stars (hypothesis: the wording).
    std::string system_demand_heading{}, system_gift_heading{};
    std::string map_heading{};  // JIMTEXT2 2: the map picker's heading
    // The counter-offer's items (JIMTEXT2 72: tribute treaty, code 0x82 = the percent; 58: a system, code 0x81 = the
    // star).
    std::string offer_tribute_text{}, offer_system_text{};
    std::string exchange_heading{}, exchange_question{}, exchange_offer{}, exchange_agreed{};
    // Talks of two humans (docs/re/hotseat.md): the other human's picker of what he wants (JIMTEXT2 4), what the
    // asker said (48: code 0x80 the asker, 0x83 the technology), the refused exchange (50), the menu of a better offer
    // (JIMTEXT2 54, 52, 53, 64 and cancel; what he cannot give is left out) with its message (51, code 0x80 the one who
    // asked for more) and the question "do you accept" (9).
    std::string exchange_answer_heading{}, exchange_wanted{}, exchange_refused{}, better_wanted{}, accept_heading{};
    AudienceMenuText better_menu{};
    // The request of an empire that came by itself (AudienceView::request): its text and the answers.
    std::string request_text{};
    AudienceMenuText request_menu{};
    std::string previous_page{}, next_page{}, cancel{};
    std::vector<std::string> tech_names{};              // the technology names, application a is entry 83 + a
    std::map<int, std::vector<std::string>> replies{};  // message number -> its wordings
    std::map<int, bool> friendly{};                     // message number -> friendly words, else hostile ones
};

// Which menu is shown.
enum class AudienceLevel : std::uint8_t {
    main,
    treaty,
    break_treaty,
    confirm_war,
    confirm_surrender,
    counter,
    better,        // a human asked for a better offer: what the proposer adds (state.pick: system, technology, money)
    system_ask,    // a system is the better offer: state.system with accept and reject (state.pick)
    demand,        // the demand's entries
    gift,          // the gift's entries
    pick,          // a list to pick from: an empire, a technology, an amount (state.pick)
    exchange_ask,  // "is it a trade": agree or forget it (state.pick)
    request        // the answers to an empire that came by itself (state.pick)
};

// Loads the pictures, texts and names for the audience described by `view`.
[[nodiscard]] Expected<std::shared_ptr<const AudienceArt>, std::string> load_audience_art(
    Assets& assets, const sim::AudienceView& view);

// How many wordings the player's data has for a message of the diplomacy texts (0 = the entry is missing or empty).
[[nodiscard]] std::uint8_t audience_wordings(Assets& assets, std::size_t message);

// A message shown before: it is gone, but parts of the outline above its first line can stay on the screen
// (`audience_outline`). It was shown during the loop frames `first` .. `last` before the present one.
struct AudiencePastMessage {
    std::string message{};
    std::int32_t first = 0;
    std::int32_t last = 0;
};

// The wordings of diplomacy message `number` as the original builds them (0x1D565): the messages about spies that an
// empire was framed for and the threatening demand have no text of their own, they use the message before them; the
// former add an accusation (audience_request.cpp).
[[nodiscard]] Expected<formats::DiplomacyEntry, std::string> load_diplomacy_message(Assets& assets, int number);
// The letter of the data language in the names of the text archives.
[[nodiscard]] std::string_view letter_of_language(unsigned language);

// Adds the texts of `view.request` and of the empire's possible replies to the answer (audience_request.cpp).
// Returns an error text or nothing.
[[nodiscard]] std::optional<std::string> add_audience_request(Assets& assets, const sim::AudienceView& view,
                                                              std::string_view viewer_race, std::string_view other_race,
                                                              AudienceArt& art);

// The pointer stood at `at` `age` loop frames before the present one.
struct AudiencePointer {
    std::int32_t age = 0;
    render::Point at{};
};

// What changes while the scene is open (presentation state).
// A system one human offers another as the better offer, or demands of him (docs/re/hotseat.md): the lines under the
// map of the stars.
struct AudienceSystem {
    std::string name{};                  // JIMTEXT2 58 with the star
    std::string colonists{};             // JIMTEXT2 56 with the number of the owner's colonists there
    std::vector<std::string> planets{};  // "size, climate" of his colonies
    bool home = false;                   // his capital is one of them: brighter lines
    std::string heading{}, accept{}, reject{}, question{};  // JIMTEXT 75, 79, 80, 78
    // fix.ui.system_question_side: the scene of the one who offers it, and the colour of his name. Unset = the
    // original, which leaves the picture the first human had (#1384).
    std::shared_ptr<const AudienceArt> asks{};
    std::uint8_t asks_colour = 0;
};

struct AudienceState {
    std::int32_t frame = 0;  // 0 .. 37: the entrance; then 38 + n: n hologram frames since its start
    std::int32_t room = kAudienceEntranceFrames - 1;  // the last frame the entrance drew: a click ends it early
    bool cut = false;                         // a click ended the entrance (it may have been with its last frame)
    bool still = false;                       // no entrance and no movement: AudienceArt::still
    bool empty_room = false;                  // the empire refuses to talk: the room as it starts, without a hologram
    std::int32_t message_frames = 0;          // how many loop frames came after the one the message appeared with
    std::vector<AudiencePastMessage> past{};  // the newest one last
    std::vector<AudiencePointer> pointer{};   // passes over the messages' rows (only known for captures)
    std::int32_t selected = 0;                // the highlighted menu entry
    AudienceLevel level = AudienceLevel::main;
    std::string message{};        // replaces the greeting once the empire answered something
    AudienceMenuText pick{};      // the list of the pick level (one page)
    bool money_pick = false;      // the pick level shows the money amounts (a tighter line pitch)
    bool second_heading = false;  // the counter-offer's question has its other wording
    bool closing = false;         // the empire's last words: no menu any more
    bool map_pick = false;        // the pick level is the map of the stars (system pickers): draw the box with the dots
    bool restarted = false;  // the sides changed: the whole first picture of the room was drawn before the hologram
    std::optional<AudienceSystem> system{};  // the system offered (level system_ask) or demanded
};

// The other human's answer: the chosen entry and where the pointer is.
using HumanAnswer = std::function<void(int entry, render::Point pointer)>;

// What the app gives the scene: `send` applies a command (or, with `preview`, only says what it would do), `refresh`
// returns the scene's view from the changed game (usable entries, whether the empire still talks).
struct AudienceHandlers {
    std::function<sim::CommandResult(const sim::Command&, bool preview)> send{};
    std::function<std::optional<sim::AudienceView>()> refresh{};
    // The other empire is a human at the same computer (docs/re/hotseat.md "Talks of two humans"): the screen in which
    // he is shown the order and answers it; he calls `answered` before it closes. Unset for a computer player.
    // `choices` are the technologies a technology exchange's answer is picked from; `answered` gets the number of the
    // chosen entry (a proposal: 0 accept, 1 reject, 2 needs a better offer; an exchange: the place in `choices`, -1
    // cancel) and where the pointer is: the menu that opens next lights the entry under it, as here under `pointer`.
    std::function<std::unique_ptr<Screen>(const sim::Command&, const std::vector<std::uint16_t>& choices,
                                          render::Point pointer, HumanAnswer answered)>
        ask_human{};
    // The scene with another human changes sides (also back): the original draws the music for hostile words again. The
    // other side's scene has no words of the empire, so the music that plays goes on there (recorded 2026-12-24).
    std::function<std::uint8_t()> sides_changed{};
    std::function<AudienceSystem(std::int32_t star)> describe_system{};  // what the question about a system shows
    std::function<std::shared_ptr<void>()> other_answers{};  // that question: the other human sits there while it lives
};

// The text of a message with the placeholder codes 0x80 (viewer's leader), 0x81 (viewer's race), 0x82 (the other race)
// and 0x83 (the other leader) replaced; other codes are dropped.
[[nodiscard]] std::string fill_audience_text(std::string_view text, const sim::AudienceView& view,
                                             std::string_view viewer_race, std::string_view other_race);

// A message as one screen row sees it, shown from `last` to `first` loop frames before the present one: it covers the
// row from the column `left` on, or has its outline there, the row above its first line.
struct AudienceRowText {
    std::int32_t first = 0;
    std::int32_t last = 0;
    bool covers = false;
    std::int32_t left = 0;
    AudienceColumns outline{};
};

// The columns of the row where the outline of the messages is on the screen (audience_outline.cpp): the original copies
// per row only the span from the first to the last thing marked as changed, and clears old texts but not their outline.
// `texts`: every message since the scene opened, the oldest first.
[[nodiscard]] AudienceColumns audience_outline(const AudienceArt& art, const AudienceState& state, std::int32_t row,
                                               std::span<const AudienceRowText> texts);

// How wide the light of the mark is in a menu of these lines: a little more than the longest one, so that it covers
// little of the ambassador; at most `most`, the width of the mouse fields.
[[nodiscard]] std::int32_t audience_mark_width(const AudienceArt& art, const std::vector<std::string>& lines,
                                               std::int32_t most);

// The room with the hologram at state.frame, without any text.
void draw_audience_room(render::Framebuffer8& out, const AudienceArt& art, const AudienceState& state);
// The whole scene with its texts; with `hole` that colour stands in place of the room (Screen::set_scene_hole).
void draw_audience(Surface& surface, const AudienceArt& art, const sim::AudienceView& view, const AudienceState& state,
                   std::optional<std::uint8_t> hole = std::nullopt);
// The empty room and the ambassador for a picture of the player's own (ui/own_scene.hpp).
[[nodiscard]] ScenePainting audience_painting(const AudienceArt& art);
// The room of the moment in such a picture; none = there is no picture.
[[nodiscard]] TrueScene audience_scene(OwnScene& own, const SceneFrame& frame, const AudienceArt& art,
                                       const AudienceState& state);

class AudienceScreen final : public Screen {
public:
    // The original shows a picture every 2 ticks of the 18.2 Hz clock (static, the entrance loop: start of the pass,
    // wait for 2 ticks); the screen clock runs at 60 ticks a second, so a frame takes 6.6 of them (at most this many).
    static constexpr std::int32_t kTicksPerFrame = 7;
    // Adds a screen tick to `clock`; true when the next picture is due.
    [[nodiscard]] static bool next_frame(std::int32_t& clock) noexcept;

    // Opens on a greeting, a refusal (empty room) or a request of the other empire.
    AudienceScreen(sim::AudienceView view, std::shared_ptr<const AudienceArt> art);

    [[nodiscard]] std::string_view name() const noexcept override { return "audience"; }
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    // The entrance ends by itself.
    [[nodiscard]] std::int64_t shown_page() const override { return entrance_runs() ? 1 : state_.closing ? 2 : 0; }
    [[nodiscard]] ScreenHelp help() const override;
    Transition handle(const InputEvent& event) override;
    void renewed() override;  // the question about a system, after the fade-out
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    // The lines of the menu that can be chosen and the stars of the small map. Where an answer binds (war, a trade, a
    // request) the mark begins on the refusal, the last line.
    [[nodiscard]] MarkFields mark_fields() const override;
    [[nodiscard]] std::optional<std::int64_t> binding_question() const override;  // the lines that answer or offer
    Transition tick() override;
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return original_letters(key, "", false, entrance_runs() ? KeyUse::nothing : KeyUse::own);
    }
    // Pictures of the room of the player's own (Remake, #1021); null = none.
    void set_own_pictures(std::shared_ptr<const OwnHalls> pictures) {
        asks_own_.set_pictures(pictures);
        own_.set_pictures(std::move(pictures));
    }
    [[nodiscard]] TrueScene true_scene(const SceneFrame& frame) override {
        return audience_scene(own_shown(), frame, art_shown(), state_);
    }
    void set_scene_hole(std::uint8_t colour) override {
        own_.set_hole(colour);
        asks_own_.set_hole(colour);
    }
    void draw(Surface& surface) override;
    void guide_place(const GuideAsk& ask, GuideAnswer& answer) const override;
    [[nodiscard]] bool framed() const noexcept override { return true; }
    [[nodiscard]] bool fills_height() const noexcept override { return true; }
    // While the empire's words are friendly the theme of its race (standard races 0..12 = themes 1..13; any other race
    // has none), with hostile words the dark one the scene has drawn: it changes in the middle of a talk (#1004).
    [[nodiscard]] int music_theme() const noexcept override {
        return hostile_words_ ? view_.hostile_theme : view_.race < 13 ? view_.race + 1 : 0;  // not an empire: a race
    }

    [[nodiscard]] const AudienceState& state() const noexcept { return state_; }
    [[nodiscard]] const AudienceArt& art() const noexcept { return *art_; }
    // The scene on the screen: while the other human is asked about a system it can be the asker's (#1384).
    [[nodiscard]] const AudienceArt& art_shown() const noexcept { return other_scene() ? *state_.system->asks : *art_; }
    [[nodiscard]] const sim::AudienceView& view() const noexcept { return view_; }
    void set_handlers(AudienceHandlers handlers) { handlers_ = std::move(handlers); }
    // The settings' animations are off: the menu is there at once and nothing moves.
    void stand_still();
    // Escape leaves the audience (Remake, the default); the original ignores the key once the menu is there.
    void set_escape_leaves(bool on) noexcept { escape_leaves_ = on; }
    // Classic: a star of the small map takes the pointer on its 6 x 6 pixels only, as in the original; else the nearest
    // star that can be chosen does, a little further away too.
    void set_original_map(bool on) noexcept { original_map_ = on; }
    // True after the audience's end was announced (war, surrender or a lost relation): the next click or key leaves.
    [[nodiscard]] bool closing() const noexcept { return state_.closing; }

private:
    // The entrance: a click or key ends it; true while one could.
    void skip_entrance();
    [[nodiscard]] bool entrance_runs() const noexcept;
    // Menu actions: a chosen entry, a treaty proposal, the pick lists.
    void choose(std::size_t entry);
    void propose(std::uint8_t kind);
    void open_pick(bool demand, std::uint8_t kind);
    // Exchange of technology: the list, a line of it, the "is it a trade" question, with a human.
    void open_exchange();
    void exchange_picked(std::size_t line);
    void ask_exchange(std::uint16_t take, std::uint16_t give);
    void exchange_human(std::uint16_t take);
    // A human wants a better offer: what is added, the system question, the refusal.
    void begin_better(const sim::Command& proposal);
    void restart_scene();
    void note_mood(int number);
    void sides_changed();
    [[nodiscard]] bool other_scene() const noexcept { return state_.system && state_.system->asks; }
    [[nodiscard]] OwnScene& own_shown() noexcept { return other_scene() ? asks_own_ : own_; }
    void finish_better(std::int32_t value);
    void decline_better();
    void ask_system(const sim::Command& proposal);
    // Leaving, filling and answering the pick level.
    void leave_pick();
    void fill_pick_page(bool turned = false);  // `turned`: another page of the same list
    void pick_chosen(std::size_t entry);
    void map_clicked(render::Point at);
    void pick_star(std::int32_t star);
    // The words of a counter-offer's item, and a message with it filled in.
    [[nodiscard]] std::string offer_item(const sim::CommandResult& offer) const;
    [[nodiscard]] std::string with_offer(const std::string& text, const sim::CommandResult& offer) const;
    [[nodiscard]] std::string with_star(const std::string& text, int star) const;
    // Sends an order and shows the reply; `ends`: the audience is over afterwards.
    void send_and_show(const sim::Command& command, bool ends);
    bool ask_human(const sim::Command& command, std::function<void(const sim::Command&)> then);
    bool ask_human_entry(const sim::Command& command, const std::vector<std::uint16_t>& choices,
                         std::function<void(int)> then);
    void show_reply(const sim::CommandResult& result);
    void show_message(int number, std::uint32_t wording, const sim::CommandResult* offer = nullptr, int star = -1);
    // Keys and clicks of the scene.
    Transition react(const InputEvent& event);
    // The scene of an empire that asks something (audience_request.cpp).
    [[nodiscard]] bool question_open() const noexcept;  // the lines of a request wait for an answer
    [[nodiscard]] bool lines_act() const noexcept;      // a click on a line of the screen does something
    Transition request_event(const InputEvent& event);
    // Shows the request's answers; `answer_request` sends one (`take`: the technology it wants).
    void open_request();
    Transition answer_request(bool accept, std::uint16_t take);
    // Highlight and message bookkeeping.
    void reset_menu(bool same_list = false);  // the mark begins anew but in the same list
    void select_under_pointer();
    void track_message();
    // The shown menu: where entry i is, how many there are, which can be chosen.
    [[nodiscard]] render::Rect entry_field(std::size_t i) const;
    [[nodiscard]] render::Rect entry_words(std::size_t i) const;  // only the letters
    [[nodiscard]] std::int32_t entry_at(render::Point at) const;  // the entry under a point, usable or not, -1 none
    [[nodiscard]] std::size_t entry_count() const;
    [[nodiscard]] bool entry_enabled(std::size_t i) const;

    sim::AudienceView view_;
    std::shared_ptr<const AudienceArt> art_;
    AudienceState state_{};
    render::Point pointer_{-1, -1};  // where the mouse was last
    std::string tracked_message_{};  // the message `state_.message_frames` counts for
    std::int32_t ticks_ = 0;         // the clock fraction since the last picture, in thousandths of an 18.2 Hz tick
    AudienceHandlers handlers_{};
    OwnScene own_{"audience"};
    OwnScene asks_own_{"audience"};         // the same for the scene of `AudienceSystem::asks`
    std::unique_ptr<Screen> other_side_{};  // opens over the scene after this event: the other human answers
    bool escape_leaves_ = true;
    bool original_map_ = false;
    decltype(sim::Command::order) last_order_{};  // the order whose reply is shown (demands and gifts write directly)
    std::optional<sim::Command> pending_{};       // the proposal a counter-offer is about
    int shown_message_ = 0;       // the number of the message on screen (a repeat becomes the plain refusal)
    int shown_star_ = -1;         // the star that message names, -1 = none
    bool hostile_words_ = false;  // the last message of the empire was a hostile one
    bool last_words_ = false;     // one more message (the empire ends the talks) follows the reply on screen
    bool leave_ = false;          // the audience ends without another message (surrender)
    std::uint32_t wording_ = 0;   // the generator for the wording of that message
    // The list being picked from: its source menu, the kind of the demand / gift, the values and the shown page.
    bool pick_is_demand_ = true;
    bool pick_is_exchange_ = false;  // the list is the exchange's: the values are line numbers of view_.offers.exchange
    std::pair<std::uint16_t, std::uint16_t> exchange_pair_{};  // what the "is it a trade" question is about
    std::optional<sim::Command> better_{};                     // the proposal a human wants a better offer for
    std::shared_ptr<void> other_answers_{};                    // while the question about a system stands (#596)
    std::optional<sim::Command> system_offer_{};               // a system as the better offer, asked after the fade-out
    std::vector<std::uint8_t> better_kinds_{};                 // per entry of its menu: the kind of gift
    std::uint8_t pick_kind_ = 0;
    std::vector<std::int32_t> pick_values_{};
    std::vector<std::string> pick_labels_{};
    std::string pick_heading_{};
    std::size_t pick_page_ = 0;
    std::int64_t other_line_ = 0;  // turned pages that have put another entry under the click
    enum class Request : std::uint8_t { greeting, asked, answered } request_ = Request::greeting;
    std::vector<std::int32_t> page_values_{};  // per shown entry: the value, or -1 / -2 previous / next page, -3 cancel
};

}  // namespace openmoo2::ui
