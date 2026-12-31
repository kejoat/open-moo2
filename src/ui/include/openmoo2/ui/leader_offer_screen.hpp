// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The hire popup (docs/re/leaders-screen.md "Hire popup", issue #247): a leader's portrait, name and skills with the
// price and the buttons REJECT and HIRE. The leaders screen opens it for a leader that waits for an answer; after a
// turn the galaxy map opens it for a leader that offers to join, then the answer is followed by a closing line.
#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/sim/leader_rules.hpp"
#include "openmoo2/sim/leaders_screen_view.hpp"
#include "openmoo2/ui/leader_gifts.hpp"
#include "openmoo2/ui/leader_skill_help.hpp"
#include "openmoo2/ui/leaders_screen.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// What the box offers or tells.
enum class LeaderOfferMode : std::uint8_t {
    leaders_screen,  // a question; the answer closes the popup
    after_turn,      // the answer shows a closing line first (`set_shows_answer`); without the money only that line
    notice,          // no buttons: the notice of a new level, a leader who joins or goes (`LeaderNoticeScreen`)
};

inline constexpr render::Rect kLeaderOfferRejectField{211, 333, 92, 27};
inline constexpr render::Rect kLeaderOfferHireField{342, 333, 85, 27};

// Pictures and texts of the hire box.
struct LeaderOfferArt {
    std::optional<formats::PalettePart> palette{};
    std::shared_ptr<const render::Sprite> box{};  // MAINPUPS.LBX 0x30 (0x33 for a notice)
    std::array<std::shared_ptr<const render::Sprite>, 2> reject{};
    std::array<std::shared_ptr<const render::Sprite>, 2> hire{};
    std::shared_ptr<const render::Sprite> portrait{};
    std::array<std::shared_ptr<const render::Sprite>, 27> skill_icons{};
    std::shared_ptr<const render::FontSet> fonts{};
    LeadersTexts texts{};
    sim::LeaderRules rules{};
};
[[nodiscard]] Expected<std::shared_ptr<const LeaderOfferArt>, std::string> load_leader_offer_art(
    Assets& assets, const sim::LeaderRow& row, const sim::LeaderRules& rules, LeaderOfferMode mode);

// Where the offer stands: asked, answered or too dear.
enum class LeaderOfferState : std::uint8_t { question, rejected, too_expensive, hired };

// The sentence about the technologies and the government the leader brings along, as the original builds it into the
// offer ("" = none).
[[nodiscard]] std::string leader_gift_text(Assets& assets, const sim::LeaderOfferView& offer);
// Remake (#704): the same sentence for what a hire really gives now; what the empire has already is marked as known.
[[nodiscard]] std::string leader_gift_text(Assets& assets, const sim::LeaderGifts& gifts, Language language);

// `kind` 0 ship officer, 1 colony leader; `gifts` the sentence about the technologies the leader brings ("" = none),
// which stands in the question after a turn. `brings`: the Remake's line below the skills, as in a panel (#704).
void draw_leader_offer(Surface& surface, const LeaderOfferArt& art, const sim::LeaderRow& row, std::size_t kind,
                       LeaderOfferMode mode, LeaderOfferState state, std::string_view gifts,
                       const GiftWords& brings = {});

// The popup of a notice about a leader (box without buttons; texts as the hire popup after a turn prints them): the
// portrait, the skills, `title` in the top row and `text` in the lower one. The art comes from `load_leader_offer_art`
// with a box of its own.
void draw_leader_card(Surface& surface, const LeaderOfferArt& art, const sim::LeaderRow& row, std::string_view title,
                      std::string_view text);

// Whether the box after a turn stays with the answer: always in the Remake, in Classic only on Tutor and Easy
// (docs/re/leaders-screen.md "Hire popup", #2349).
[[nodiscard]] constexpr bool leader_answer_stays(bool classic, int difficulty) noexcept {
    constexpr int kAverage = 2;
    return !classic || difficulty < kAverage;
}

// The skill lines of such a card where they are drawn.
[[nodiscard]] std::vector<render::Rect> leader_card_skill_rects(const LeaderOfferArt& art, const sim::LeaderRow& row);

// The box that offers a leader for hire.
class LeaderOfferScreen final : public Screen {
public:
    // Called once when the popup closes: whether the player takes the leader.
    using Answer = std::function<void(bool hire)>;
    LeaderOfferScreen(std::shared_ptr<const LeaderOfferArt> art, sim::LeaderRow row, std::size_t kind,
                      LeaderOfferMode mode, std::int32_t treasury, std::string gifts, Answer answer);
    [[nodiscard]] std::string_view name() const noexcept override { return "leader-offer"; }
    // The question, then what came of it.
    [[nodiscard]] std::int64_t shown_page() const override { return static_cast<std::int64_t>(state_); }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        const bool asks = state_ == LeaderOfferState::question;
        return original_letters(key, asks ? "rh" : "ny", false);
    }
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override;
    // REJECT, HIRE and the skill lines that explain themselves; the mark begins on the one that costs nothing.
    [[nodiscard]] MarkFields mark_fields() const override;
    [[nodiscard]] std::optional<std::int64_t> binding_question() const override {
        return state_ == LeaderOfferState::question ? std::optional<std::int64_t>{0} : std::nullopt;
    }
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    void draw(Surface& surface) override;
    [[nodiscard]] LeaderOfferState state() const noexcept { return state_; }
    void set_brings(GiftWords brings) { brings_ = std::move(brings); }
    // After a turn: whether the box stays with the answer until a click, or closes with it.
    void set_shows_answer(bool shows) noexcept { shows_answer_ = shows; }
    // Remake: Escape closes the answer, too (#2834).
    void set_escape_closes(bool closes) noexcept { escape_closes_ = closes; }
    // Classic: a right click on a button of the question opens its help, a text with the leader's name and price.
    // `open` makes the box.
    using ButtonHelp = std::function<std::unique_ptr<Screen>(std::string title, std::string text)>;
    void set_button_help(ButtonHelp open) { button_help_ = std::move(open); }
    // Remake: a right click on a skill line explains it (#1872).
    void set_skill_help(SkillHelp help) { skill_help_ = std::move(help); }
    // The skill lines where they are drawn.
    [[nodiscard]] std::vector<render::Rect> skill_rects() const;

private:
    Transition decide(bool hire);
    Transition close(bool hire);
    Transition explain(bool hire) const;
    std::shared_ptr<const LeaderOfferArt> art_;
    sim::LeaderRow row_;
    std::size_t kind_;
    LeaderOfferMode mode_;
    std::string gifts_;
    GiftWords brings_{};
    Answer answer_;
    LeaderOfferState state_ = LeaderOfferState::question;
    bool shows_answer_ = true;
    bool escape_closes_ = false;
    ButtonHelp button_help_{};
    SkillHelp skill_help_{};
    // HIRE and REJECT held down, in the colours of the screen below (made by draw()).
    std::array<std::shared_ptr<const render::Sprite>, 2> pressed_{};
};

}  // namespace openmoo2::ui
