// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/leader_offer_screen.hpp"

#include <format>
#include <utility>

#include "leaders_parts.hpp"
#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/paragraph.hpp"
#include "openmoo2/ui/leader_gifts.hpp"
#include "openmoo2/ui/picture_remap.hpp"

namespace openmoo2::ui {
namespace {

// Pictures, texts and places of the hire box.
constexpr std::string_view kPopups = "MAINPUPS.LBX";
constexpr std::string_view kOfficer = "OFFICER.LBX";
constexpr std::size_t kEntryBox = 0x30;
constexpr std::size_t kEntryNoticeBox = 0x33;      // the same without the button row
constexpr std::size_t kEntryTurnButtons = 0x31;    // REJECT, HIRE after a turn
constexpr std::size_t kEntryScreenButtons = 0x3A;  // the same on the leaders screen
constexpr std::size_t kEntryPortrait = 21;
constexpr std::size_t kEntrySkillIcons = 88;

// E strings of the turn offer and H strings of the leaders screen's question.
constexpr std::size_t kERejectTitle = 447, kERejectHelp = 507;  // the help of REJECT
constexpr std::size_t kEHireTitle = 321, kEHireHelp = 506;      // and of HIRE
constexpr std::size_t kEOffer = 2, kEHired = 4, kETooExpensive = 5, kERejected = 6;
constexpr std::size_t kHQuestionOne = 0x124, kHQuestion = 0x125;  // upkeep 1 / other

// Offsets from the box's top-left corner.
constexpr render::Point kPortraitAt{13, 55};
constexpr render::Rect kTitleBox{11, 12, 285, 33};
constexpr render::Rect kTextBox{14, 149, 281, 62};
constexpr render::Point kSkillsAt{95, 58};
constexpr std::int32_t kSkillsWidth = 195;
constexpr std::int32_t kSkillsWidthAfterTurn = 201;  // the skill values stand 6 pixels further right there
constexpr render::Point kRejectAt{44, 226};
constexpr render::Point kHireAt{175, 226};

// Each line centred by its own width. The sentences of the offer after a turn begin with a space, which the original's
// printer counts: it takes part in the line break and moves the first line half a space to the right.
void draw_centred(Surface& surface, const render::FontSet& fonts, std::string_view text, render::Rect box) {
    render::ParagraphStyle style;
    style.font = 3;
    style.colours[0] = kLeaderTextNormal;
    style.outline_style = 4;
    style.outline_colour = 0;
    style.hspace = 1;
    // A text that is too high gets narrower blanks first (seen with three technologies, 2026-12-24).
    const render::ParagraphLayout layout = render::squeeze_paragraph(fonts, style, text, box.w, box.h, true);
    const std::int32_t top = box.y + box.h / 2 - layout.height() / 2;
    render::TextStyle ts;
    ts.font = layout.style.font;
    ts.colours = style.colours[0];
    ts.outline_style = layout.style.outline_style;
    ts.outline_colour = style.outline_colour;
    ts.hspace = layout.style.hspace;
    ts.space_width = layout.style.space_width;
    for (std::size_t i = 0; i < layout.lines.size(); ++i) {
        for (const render::ParagraphRun& run : layout.lines[i].runs) {
            const std::int32_t w = render::text_width(fonts, ts, run.text);
            // One pixel left of the box plus half of the rest with it: a line as wide as the box starts there.
            render::draw_text(surface.pixels(), fonts, ts,
                              {box.x - 1 + (box.w + 2 - w) / 2, top + static_cast<std::int32_t>(i) * layout.pitch},
                              run.text, nullptr);
        }
    }
}

// Without the leading blanks.
std::string trimmed(std::string text) {
    const auto first = text.find_first_not_of(' ');
    return first == std::string::npos ? std::string{} : text.substr(first);
}

}  // namespace

// The pictures of the box for this mode, the leader's portrait and the texts.
Expected<std::shared_ptr<const LeaderOfferArt>, std::string> load_leader_offer_art(Assets& assets,
                                                                                   const sim::LeaderRow& row,
                                                                                   const sim::LeaderRules& rules,
                                                                                   LeaderOfferMode mode) {
    auto art = std::make_shared<LeaderOfferArt>();
    art->rules = rules;
    std::string error;
    const auto take = [&](auto&& loaded) {
        using T = std::decay_t<decltype(*loaded)>;
        if (!loaded) {
            if (error.empty()) {
                error = std::format("hire popup: {}", loaded.error());
            }
            return T{};
        }
        return *loaded;
    };
    const std::size_t box = mode == LeaderOfferMode::notice ? kEntryNoticeBox : kEntryBox;
    if (auto picture = assets.picture(kPopups, box)) {
        art->palette = (*picture)->palette;
    } else {
        error = std::format("hire popup: {}", picture.error());
    }
    art->box = take(assets.sprite(kPopups, box, 0));
    const std::size_t buttons = mode == LeaderOfferMode::after_turn ? kEntryTurnButtons : kEntryScreenButtons;
    for (std::size_t frame = 0; frame < 2 && mode != LeaderOfferMode::notice; ++frame) {
        art->reject[frame] = take(assets.sprite(kPopups, buttons, frame));
        art->hire[frame] = take(assets.sprite(kPopups, buttons + 1, frame));
    }
    art->portrait = take(assets.sprite(kOfficer, kEntryPortrait + row.record, 0));
    for (std::size_t i = 0; i < art->skill_icons.size(); ++i) {
        art->skill_icons[i] = take(assets.sprite(kOfficer, kEntrySkillIcons + i, 0));
    }
    art->fonts = take(assets.fonts());
    art->texts.e = take(assets.e_strings());
    art->texts.h = take(assets.h_strings());
    if (!error.empty()) {
        return Unexpected<std::string>{error};
    }
    return std::shared_ptr<const LeaderOfferArt>{std::move(art)};
}

// The sentence naming the technologies and the government a leader brings along (0xC760E): all of the record.
std::string leader_gift_text(Assets& assets, const sim::LeaderOfferView& offer) {
    sim::LeaderGifts all{.government = offer.government};
    for (const std::uint8_t tech : offer.gifts) {
        all.techs.push_back({.tech = tech});
    }
    return leader_gift_text(assets, all, Language::english);
}

// The same sentence with a word behind what the empire knows already.
std::string leader_gift_text(Assets& assets, const sim::LeaderGifts& offer, Language language) {
    constexpr std::size_t kEGiftHeader = 0xD0;   // before the first technology
    constexpr std::size_t kEGift = 7;            // one technology
    constexpr std::size_t kEGovernment = 0xCF;   // the government
    constexpr std::size_t kEGovernments = 636;   // + number: their names
    constexpr std::size_t kResearchFields = 83;  // the technology name list starts with the research fields
    auto e = assets.e_strings();
    auto names = assets.shown_tech_names();
    const std::vector<sim::LeaderGift>& gifts = offer.techs;
    if ((gifts.empty() && !offer.government) || !e || !names) {
        return {};
    }
    const auto text = [&](std::size_t number) {
        auto s = (*e)->at(number);
        return s ? std::string{*s} : std::string{};
    };
    std::string out = gifts.empty() ? std::string{} : text(kEGiftHeader);
    for (std::size_t i = 0; i < gifts.size(); ++i) {
        const std::size_t n = kResearchFields + gifts[i].tech;
        std::string name = n < (*names)->size() ? (**names)[n] : std::string{};
        if (gifts[i].known) {
            name += " " + leader_gift_known(language);
        }
        out += i == 0 ? "" : ", ";
        out += format_game_text(text(kEGift), std::array<FormatArg, 1>{std::string_view{name}});
    }
    if (offer.government) {
        const std::string name = text(kEGovernments + *offer.government);
        out += format_game_text(text(kEGovernment), std::array<FormatArg, 1>{std::string_view{name}});
    }
    return out;
}

// The hire box: portrait, skills, the question or the answer, name and buttons.
void draw_leader_offer(Surface& surface, const LeaderOfferArt& art, const sim::LeaderRow& row, std::size_t kind,
                       LeaderOfferMode mode, LeaderOfferState state, std::string_view gifts, const GiftWords& brings) {
    surface.clear_clip();
    if (!art.box || !art.fonts) {
        return;
    }
    const PictureRemap remap = make_picture_remap(art.palette, surface.palette());
    const render::Point at{320 - art.box->size.w / 2, 240 - art.box->size.h / 2};
    const auto put = [&](const std::shared_ptr<const render::Sprite>& sprite, render::Point offset) {
        if (sprite) {
            surface.draw(remapped_sprite(*sprite, remap), {at.x + offset.x, at.y + offset.y});
        }
    };
    const auto box = [&](render::Rect r) { return render::Rect{at.x + r.x, at.y + r.y, r.w, r.h}; };
    const bool after_turn = mode == LeaderOfferMode::after_turn;
    put(art.box, {0, 0});
    if (art.portrait) {
        surface.draw(*art.portrait, {at.x + kPortraitAt.x, at.y + kPortraitAt.y});
    }
    // The room between the skills and the question is that of a panel of the leaders screen.
    const std::int32_t width = after_turn ? kSkillsWidthAfterTurn : kSkillsWidth;
    const auto skills = static_cast<std::int32_t>(row.skills.size());
    const GiftPlaces places = place_gifts(*art.fonts, brings, width - 6, kTextBox.y - kSkillsAt.y - 3, skills);
    draw_leader_skill_lines(surface, *art.fonts, art.texts, art.rules, art.skill_icons, row.skills,
                            {at.x + kSkillsAt.x, at.y + kSkillsAt.y}, width, kLeaderTextNormal, places.skill_pitch);
    leaders_parts::draw_gifts(surface, *art.fonts, places,
                              {at.x + kSkillsAt.x + 3, at.y + kSkillsAt.y + skills * places.skill_pitch},
                              kLeaderTextNormal);

    std::string text;
    const std::string full = leader_full_name(art.texts, row, kind);
    const std::string name = leader_rank_name(art.texts, row, kind);
    if (mode == LeaderOfferMode::leaders_screen) {
        const std::array<FormatArg, 3> args{std::string_view{full}, row.cost, row.upkeep};
        text = format_game_text(art.texts.h_string(row.upkeep == 1 ? kHQuestionOne : kHQuestion), args);
    } else if (state == LeaderOfferState::question) {
        const std::array<FormatArg, 4> args{std::string_view{name}, row.cost, row.upkeep, gifts};
        text = format_game_text(art.texts.e_string(kEOffer), args);
    } else {
        const std::array<FormatArg, 2> args{std::string_view{name}, row.cost};
        text = format_game_text(art.texts.e_string(state == LeaderOfferState::rejected        ? kERejected
                                                   : state == LeaderOfferState::too_expensive ? kETooExpensive
                                                                                              : kEHired),
                                args);
    }
    draw_centred(surface, *art.fonts, after_turn ? std::move(text) : trimmed(std::move(text)), box(kTextBox));
    draw_centred(surface, *art.fonts, full, box(kTitleBox));
    put(art.reject[0], kRejectAt);
    // HIRE is dull while the message of a leader who stays away is shown: the box picture holds the dull button.
    if (state != LeaderOfferState::rejected && state != LeaderOfferState::too_expensive) {
        put(art.hire[0], kHireAt);
    }
}

// The same box as a card with a given title and text.
void draw_leader_card(Surface& surface, const LeaderOfferArt& art, const sim::LeaderRow& row, std::string_view title,
                      std::string_view text) {
    surface.clear_clip();
    if (!art.box || !art.fonts) {
        return;
    }
    const PictureRemap remap = make_picture_remap(art.palette, surface.palette());
    const render::Point at{320 - art.box->size.w / 2, 240 - art.box->size.h / 2};
    surface.draw(remapped_sprite(*art.box, remap), at);
    if (art.portrait) {
        surface.draw(*art.portrait, {at.x + kPortraitAt.x, at.y + kPortraitAt.y});
    }
    draw_leader_skill_lines(surface, *art.fonts, art.texts, art.rules, art.skill_icons, row.skills,
                            {at.x + kSkillsAt.x, at.y + kSkillsAt.y}, kSkillsWidthAfterTurn, kLeaderTextNormal);
    const auto box = [&](render::Rect r) { return render::Rect{at.x + r.x, at.y + r.y, r.w, r.h}; };
    draw_centred(surface, *art.fonts, text, box(kTextBox));
    draw_centred(surface, *art.fonts, title, box(kTitleBox));
}

std::vector<render::Rect> leader_card_skill_rects(const LeaderOfferArt& art, const sim::LeaderRow& row) {
    if (!art.box || !art.fonts) {
        return {};
    }
    return leader_skill_rects({320 - art.box->size.w / 2 + kSkillsAt.x, 240 - art.box->size.h / 2 + kSkillsAt.y},
                              kSkillsWidthAfterTurn, row.skills.size(), kLeaderSkillPitch);
}

// The offer of a leader; too little money shows at once.
LeaderOfferScreen::LeaderOfferScreen(std::shared_ptr<const LeaderOfferArt> art, sim::LeaderRow row, std::size_t kind,
                                     LeaderOfferMode mode, std::int32_t treasury, std::string gifts, Answer answer)
    : art_(std::move(art)),
      row_(std::move(row)),
      kind_(kind),
      mode_(mode),
      gifts_(std::move(gifts)),
      answer_(std::move(answer)) {
    OPENMOO2_LOG_DEBUG("ui", "hire box: opened for leader {}, mode {}, cost {}, treasury {}", row_.record,
                       static_cast<int>(mode_), row_.cost, treasury);
    if (treasury < row_.cost) {
        state_ = LeaderOfferState::too_expensive;
    }
}

// The help of a button. The original takes the rank of a ship officer for every leader: a colony leader is called
// "Commander" there, too.
Transition LeaderOfferScreen::explain(bool hire) const {
    if (!button_help_ || !art_) {
        return Transition::stay();
    }
    std::string text = art_->texts.e_string(hire ? kEHireHelp : kERejectHelp);
    const auto fill = [&text](std::string_view mark, const std::string& words) {
        if (const std::size_t at = text.find(mark); at != std::string::npos) {
            text.replace(at, mark.size(), words);
        }
    };
    fill("%s %s", leader_rank_name(art_->texts, row_, 0));
    fill("%d", std::to_string(row_.cost));
    auto box = button_help_(art_->texts.e_string(hire ? kEHireTitle : kERejectTitle), std::move(text));
    return box ? Transition::push(std::move(box)) : Transition::stay();
}

// Hands the answer on and closes.
Transition LeaderOfferScreen::close(bool hire) {
    if (answer_) {
        OPENMOO2_LOG_DEBUG("ui", "hire box: closed, hired {}", hire);
        answer_(hire);
    }
    return Transition::pop();
}

// After a turn the box stays to show the answer, where it does so.
Transition LeaderOfferScreen::decide(bool hire) {
    OPENMOO2_LOG_DEBUG("ui", "hire box: hire {} chosen", hire);
    if (mode_ == LeaderOfferMode::leaders_screen || !shows_answer_) {
        return close(hire);
    }
    state_ = hire ? LeaderOfferState::hired : LeaderOfferState::rejected;
    return Transition::stay();
}

std::vector<HeldButton> LeaderOfferScreen::held_buttons() const {
    if (state_ != LeaderOfferState::question || !art_ || !art_->box) {
        return {};
    }
    const render::Point at{320 - art_->box->size.w / 2, 240 - art_->box->size.h / 2};
    return {
        HeldButton{
            .field = kLeaderOfferHireField, .picture = pressed_[0].get(), .at = {at.x + kHireAt.x, at.y + kHireAt.y}},
        HeldButton{.field = kLeaderOfferRejectField,
                   .picture = pressed_[1].get(),
                   .at = {at.x + kRejectAt.x, at.y + kRejectAt.y}}};
}

std::vector<render::Rect> LeaderOfferScreen::skill_rects() const {
    if (!art_ || !art_->box || !art_->fonts) {
        return {};
    }
    const std::int32_t width = mode_ == LeaderOfferMode::after_turn ? kSkillsWidthAfterTurn : kSkillsWidth;
    const GiftPlaces places = place_gifts(*art_->fonts, brings_, width - 6, kTextBox.y - kSkillsAt.y - 3,
                                          static_cast<std::int32_t>(row_.skills.size()));
    return leader_skill_rects({320 - art_->box->size.w / 2 + kSkillsAt.x, 240 - art_->box->size.h / 2 + kSkillsAt.y},
                              width, row_.skills.size(), places.skill_pitch);
}

MarkFields LeaderOfferScreen::mark_fields() const {
    MarkFields out;
    if (state_ == LeaderOfferState::question) {
        // The field of REJECT reaches over the rail behind it; the light has the button's own width (#2432).
        constexpr std::int32_t kBefore = 1, kBehind = 6;
        render::Rect reject = kLeaderOfferRejectField;
        reject.x += kBefore;
        reject.w -= kBefore + kBehind;
        out.parts.push_back({.place = out.places.size(), .area = reject});
        out.add_button(kLeaderOfferRejectField);
        out.add_button(kLeaderOfferHireField);
        for (const render::Rect& line : skill_help_.open ? skill_rects() : std::vector<render::Rect>{}) {
            out.add_button(line);
        }
    }
    return out;
}

// Buttons and the keys h and r; then any click closes.
Transition LeaderOfferScreen::handle(const InputEvent& event) {
    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::right && skill_help_.open && art_) {
        return explain_skill(skill_help_, skill_rects(), event.pos, art_->rules, art_->texts, row_, kind_);
    }
    const bool click = event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left;
    const bool key = event.type == InputEvent::Type::key_down;
    // Verified in the original (2026-12-20 the offer after a turn, 2026-12-23 the leaders screen's question,
    // #227/#235): Escape answers nothing while the question stands. After a turn
    // neither do space and letters other than R and H, and once it is answered a click, Enter, N and Y close the box
    // (2026-12-27, #1560), Escape does not; in the Remake it does (#2834).
    const bool after_turn = mode_ == LeaderOfferMode::after_turn;
    if (state_ != LeaderOfferState::question) {
        const bool letter = event.key == Key::character && (event.character == 'n' || event.character == 'y');
        const bool escape = escape_closes_ && event.key == Key::escape;
        const bool leaves = click || (key && (!after_turn || event.key == Key::enter || letter || escape));
        return leaves ? close(state_ == LeaderOfferState::hired) : Transition::stay();
    }
    if (click && kLeaderOfferHireField.contains(event.pos)) {
        return decide(true);
    }
    if (click && kLeaderOfferRejectField.contains(event.pos)) {
        return decide(false);
    }
    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::right) {
        const bool hire = kLeaderOfferHireField.contains(event.pos);
        return hire || kLeaderOfferRejectField.contains(event.pos) ? explain(hire) : Transition::stay();
    }
    if (key && event.key == Key::character && (event.character == 'h' || event.character == 'H')) {
        return decide(true);
    }
    if (key && event.key == Key::character && (event.character == 'r' || event.character == 'R')) {
        return decide(false);
    }
    return Transition::stay();
}

ClickSound LeaderOfferScreen::click_sound(render::Point at) const {
    return kLeaderOfferHireField.contains(at) || kLeaderOfferRejectField.contains(at) ? ClickSound::button
                                                                                      : ClickSound::none;
}

void LeaderOfferScreen::draw(Surface& surface) {
    if (art_) {
        draw_leader_offer(surface, *art_, row_, kind_, mode_, state_, gifts_, brings_);
        const PictureRemap remap = make_picture_remap(art_->palette, surface.palette());
        const std::array pictures{art_->hire[1], art_->reject[1]};
        for (std::size_t k = 0; k < pictures.size(); ++k) {
            pressed_[k] =
                pictures[k] ? std::make_shared<const render::Sprite>(remapped_sprite(*pictures[k], remap)) : nullptr;
        }
    }
}

}  // namespace openmoo2::ui
