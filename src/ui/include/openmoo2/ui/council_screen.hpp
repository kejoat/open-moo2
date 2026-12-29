// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The galactic council (docs/re/council.md, docs/re/council-screens.md, issue #207): the chamber with the voters at
// their seats and the two candidates, the opening statements, the human's vote (a menu of the two candidates and
// abstaining), the count and, when a candidate wins, the answer (accept or refuse the ruling). Texts are the player's
// own (JIMTEXT messages as formats, the leaders' names); pictures from COUNCIL.LBX.
// Layout, colours and click zones equal captures of the original (docs/re/council-screens.md section 0). The animation
// runs at the original's pace (one frame per two ticks of the 18.2 Hz clock, verified for the speaking head); which
// frame each picture starts on and how the chamber's delta frames look are hypotheses (section 5 there).
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/council_view.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/own_hall.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// COUNCIL.LBX entries (docs/re/council-screens.md): 0 palette, 1 the chamber (640 x 480, 10 frames), then per race r
// and seat k: speaking head r * 6 + 2 + k (77 x 94, 10 frames), idle head r * 6 + 0x50 + k, and per candidate side the
// banner 0x9E + 2 r + side (206 x 255, 10 frames); entries 184 + r are the delegates' figures of the winner's ceremony
// (640 x 480, 10 frames, drawn alone over the chamber).
inline constexpr std::size_t kCouncilPalette = 0, kCouncilChamber = 1, kCouncilSpeaking = 2, kCouncilIdle = 0x50,
                             kCouncilBanner = 0x9E, kCouncilFigure = 184;
// COUNCMSG.LBX holds the 14 congratulations of the ceremony (messages 0..13; language l has the entries 14 l + n).
inline constexpr std::size_t kCeremonyMessages = 14;
inline constexpr std::size_t kCouncilSeats = sim::kCouncilSeats;
inline constexpr std::size_t kMostVoters =
    static_cast<std::size_t>(sim::kMostEmpires) - 2;  // all but the candidates; they sit in rounds
// Seat positions (x, y) of the six voters, in list order.
inline constexpr std::array<std::array<std::int32_t, 2>, kCouncilSeats> kCouncilSeatAt{
    {{44, 96}, {520, 100}, {143, 148}, {444, 149}, {215, 169}, {377, 168}}};
inline constexpr std::array<std::int32_t, 2> kCouncilBannerAt{115, 225};  // + 205 for the second candidate
// JIMTEXT message numbers.
inline constexpr std::size_t kJimOpening = 0x0F, kJimSpeech = 0x10, kJimVoted = 0x11, kJimAbstained = 0x12,
                             kJimResult = 0x13, kJimNoResult = 0x14, kJimRefused = 0x15, kJimRefusedHuman = 0x16,
                             kJimVoteTitle = 0x17, kJimYou = 0x18, kJimAbstain = 0x19, kJimAccept = 0x1A,
                             kJimRefuse = 0x1B, kJimAnswerTitle = 0x1C;

// Everything the council draws, loaded once.
struct CouncilArt {
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};  // the mouse pointer in this screen's colours
    std::optional<formats::PalettePart> palette{};
    std::shared_ptr<const render::Sprite> chamber{};
    // Per voter, as seen on his seat (council_seat).
    std::array<std::shared_ptr<const render::Sprite>, kMostVoters> idle{};
    std::array<std::shared_ptr<const render::Sprite>, kMostVoters> speaking{};
    std::array<std::shared_ptr<const render::Sprite>, 2> banner{};
    // The winner's ceremony (only loaded when the human is a candidate): figure 0 is the other candidate's, figure 1 +
    // k the one of the voter in seat k; `ceremony_text` the 14 congratulations. Empty = no ceremony.
    std::vector<std::shared_ptr<const render::Sprite>> figure{};
    std::vector<std::string> ceremony_text{};
    // All frames of the animated pictures, frame 0 first (empty = only the single frame above). The chamber's
    // frames 1 .. 9 hold their changes against frame 0.
    std::vector<std::shared_ptr<const render::Sprite>> chamber_frames{};
    std::array<std::vector<std::shared_ptr<const render::Sprite>>, kMostVoters> speaking_frames{};
    std::array<std::vector<std::shared_ptr<const render::Sprite>>, 2> banner_frames{};
    std::vector<std::vector<std::shared_ptr<const render::Sprite>>> figure_frames{};
    // For a hall painted from the player's own picture (own_hall.hpp): every voter's head as on the largest seats,
    // which look to the right [0] and to the left [1]. Empty unless asked for.
    struct LargeHead {
        std::shared_ptr<const render::Sprite> idle{};
        std::vector<std::shared_ptr<const render::Sprite>> speaking{};  // all frames
    };
    std::array<std::array<LargeHead, 2>, kMostVoters> large{};
    std::shared_ptr<const render::FontSet> fonts{};
    // JIMTEXT messages by number (formats with %s and %d).
    std::vector<std::string> text{};
    std::vector<std::string> race_names{};  // by race number (E strings), for the race placeholders
    bool german = false;                    // the language of our own words
    bool decimal_comma = false;             // the year's separator (hypothesis: the languages other than English)
    [[nodiscard]] const std::string& message(std::size_t n) const;
};

// The placeholders of a message (the original's text decoder): 0x80 and 0x86 = leader and race of empire `first`,
// 0x84 and 0x87 = those of empire `second`, 0x82 = `number`, 0x88 = the year of `stardate_x10` ("3501.2"). Codes
// above 0x7F that are not listed print nothing.
struct CouncilTextArgs {
    int first = -1;
    int second = -1;
    int number = 0;
};
[[nodiscard]] std::string fill_council_text(const CouncilArt& art, const sim::CouncilView& view,
                                            const std::string& text, const CouncilTextArgs& args);

// `large_heads`: also CouncilArt::large.
[[nodiscard]] Expected<std::shared_ptr<const CouncilArt>, std::string> load_council_art(Assets& assets,
                                                                                        const sim::CouncilView& view,
                                                                                        bool large_heads = false);

// The steps of the meeting in order.
enum class CouncilStage : std::uint8_t {
    opening,      // the chairman opens the meeting; a click goes on
    speech,       // the candidates' statements
    ai_vote,      // the other empires vote one after the other (the head line counts as they speak)
    vote_menu,    // the human chooses: first candidate, second candidate or abstain
    vote_cast,    // what he voted; a click shows the count
    result,       // a candidate has two thirds; the answer menu follows
    answer_menu,  // accept or refuse the ruling
    no_result,    // nobody has two thirds
    refused,      // the ruling was refused: the council's reply, a click ends the meeting
    ceremony,     // the ruling was accepted by the elected human: the delegates congratulate him one by one
    finished
};

// One vote of the meeting that is not the human's: who, what (0 abstained, 1 first candidate, 2 second) and the weight.
struct CouncilVoteStep {
    int voter = -1;  // place of the voter in `CouncilView::voters`, -1 for a candidate voting for himself
    int empire = 0;
    int choice = 0;
    int weight = 0;
};

// What changes during the meeting: stage, votes and animation frames.
struct CouncilState {
    CouncilStage stage = CouncilStage::opening;
    std::vector<CouncilVoteStep> steps{};  // the AI votes in the original's order
    std::size_t step = 0;                  // the one shown now (stage ai_vote)
    int vote = 2;                          // 0 first candidate, 1 second, 2 abstain
    int answer = 0;                        // 0 accept, 1 refuse
    sim::CouncilOutcome outcome{};
    std::int32_t hover = -1;  // the menu row under the pointer
    // The ceremony: the figure now speaking (0 = the other candidate, k + 1 = the voter in seat k) and the
    // congratulation (a number below kCeremonyMessages) of every figure.
    std::size_t ceremony_step = 0;
    std::vector<int> ceremony_messages{};
    // The animation: the clock in thousandths of an 18.2 Hz tick since the last step, the frame of the chamber, of
    // each voter's speaking head, of each banner and of each ceremony figure.
    std::int32_t clock = 0;
    bool still = false;  // the settings' animations are off: the chamber stays, no figures (game-menu.md "Animations")
    std::size_t chamber_frame = 1;  // 1 .. 9 go round
    std::array<std::size_t, kMostVoters> head_frame{};
    std::array<std::size_t, 2> banner_frame{};
    std::vector<std::size_t> figure_frame{};
};

// More voters than the hall has seats (S60) take them in rounds, in list order: the round shown now (from 0), and how
// many there are. With up to 8 empires there is one.
[[nodiscard]] std::size_t council_rounds(const sim::CouncilView& view, std::size_t seats = kCouncilSeats) noexcept;
[[nodiscard]] std::size_t council_round(const sim::CouncilView& view, const CouncilState& state,
                                        std::size_t seats = kCouncilSeats) noexcept;

// One animation step (every two ticks of the 18.2 Hz clock): the chamber always moves on; the speaking voter's head,
// the banner of the candidate who votes now (the human's own from his menu until the count) and the ceremony's figure
// move on too, everything else stays on its frame (verified 2026-12-20 with the original's own counters).
void animate_council(const CouncilArt& art, const sim::CouncilView& view, CouncilState& state);

void draw_council(Surface& surface, const CouncilArt& art, const sim::CouncilView& view, const CouncilState& state);
// Its texts and menus alone, for a hall with this many seats. In a hall of the player's own the menus have an outline
// as the other texts, because they can lie on something light there.
void draw_council_texts(Surface& surface, const CouncilArt& art, const sim::CouncilView& view,
                        const CouncilState& state, std::size_t seats = kCouncilSeats, bool own_hall = false);
// The heads and figures of this moment for a hall of the player's own; `left_side` says on which side a seat is. When
// every voter has a seat, they sit in the original's order; else in rounds, in list order. The candidates stand `apart`
// columns further to their side than in the original's hall.
[[nodiscard]] HallShow council_hall_show(const CouncilArt& art, const sim::CouncilView& view, const CouncilState& state,
                                         std::size_t seats, const std::function<bool(std::size_t seat)>& left_side,
                                         std::int32_t apart = 0);

// Rows of the menu in the stage (texts of the player's data and the candidates' names).
[[nodiscard]] std::vector<std::string> council_menu_rows(const CouncilArt& art, const sim::CouncilView& view,
                                                         CouncilStage stage);

// The council meeting; the app computes the outcome and takes the result.
class CouncilScreen final : public Screen {
public:
    using Outcome = std::function<sim::CouncilOutcome(int vote)>;
    // `done` is called once with the human's vote and answer when the meeting is over.
    using Done = std::function<Transition(int vote, int answer)>;
    CouncilScreen(sim::CouncilView view, std::shared_ptr<const CouncilArt> art, Outcome outcome, Done done);

    [[nodiscard]] std::string_view name() const noexcept override { return "council"; }
    // Its messages, not the votes.
    [[nodiscard]] bool reads_on() const noexcept override {
        return state_.stage != CouncilStage::vote_menu && state_.stage != CouncilStage::answer_menu;
    }
    // The meeting goes on by itself as well.
    [[nodiscard]] std::int64_t shown_page() const override { return static_cast<std::int64_t>(state_.stage); }
    Transition handle(const InputEvent& event) override;
    // A message goes on with Enter wherever the pointer is; in a menu Enter clicks the line under it, and a function
    // key is its way out: it abstains, or leaves the ruling without an answer (seen in the original 2026-12-27, #1560).
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override;
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    // The vote and the answer to the ruling; a message only reads on.
    [[nodiscard]] std::optional<std::int64_t> binding_question() const override {
        return reads_on() ? std::nullopt : std::optional<std::int64_t>{shown_page()};
    }
    // Remake: the rows of a menu; it begins on the last one, which gives no vote or refuses.
    [[nodiscard]] MarkFields mark_fields() const override;
    Transition tick() override;
    void draw(Surface& surface) override;
    [[nodiscard]] bool framed() const noexcept override { return true; }
    [[nodiscard]] bool fills_height() const noexcept override { return true; }
    [[nodiscard]] const CouncilState& state() const noexcept { return state_; }
    void set_animations(bool on) noexcept { state_.still = !on; }
    // Called once, as soon as nothing he does can change his vote and answer any more: with his answer to the ruling,
    // or with a vote that elects nobody. What follows is for show; `done` comes at its end as always (#2388).
    void set_settled(std::function<void(int vote, int answer)> settled) { settled_ = std::move(settled); }
    // Remake: the menu rows answer where their text stands (the original's zones lie eight pixels lower) and to digits
    // and Enter, and any key goes on from a message (the original: Enter alone).
    void set_remake(bool on) noexcept { remake_ = on; }
    // The player's own pictures of the hall (Remake; needs CouncilArt::large). Only the picture changes: votes, count,
    // order and clicks stay as they are.
    void set_own_halls(std::shared_ptr<const OwnHalls> halls) { own_halls_ = std::move(halls); }
    [[nodiscard]] TrueScene true_scene(const SceneFrame& frame) override;
    void set_scene_hole(std::uint8_t colour) override { hole_ = colour; }

private:
    void open_own_hall(const SceneFrame& frame);
    Transition advance();
    Transition choose(std::size_t row);
    void open_menu(CouncilStage menu);
    Transition finish(int answer);
    void settle(int answer);
    sim::CouncilView view_;
    std::shared_ptr<const CouncilArt> art_;
    Outcome outcome_;
    Done done_;
    std::function<void(int vote, int answer)> settled_{};  // empty when it has been called
    CouncilState state_{};
    std::optional<CouncilState> last_{};  // the last picture, for the fade-out after the end
    bool remake_ = false;
    std::shared_ptr<const OwnHalls> own_halls_{};
    SceneFrame scene_frame_{};                     // the frame the painter was made for
    std::unique_ptr<HallPainter> hall_painter_{};  // null = the original's hall
    std::shared_ptr<const formats::RgbImage> hall_picture_{};
    std::optional<std::size_t> hall_{};  // whose picture that is
    std::int32_t apart_ = 0;             // of its candidates
    std::array<std::uint8_t, 2> holes_{};
    std::uint8_t hole_ = 0;
};

}  // namespace openmoo2::ui
