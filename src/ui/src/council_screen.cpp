// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The galactic council meeting: its pictures and texts, what is shown at each stage, and the votes.
#include "openmoo2/ui/council_screen.hpp"

#include <algorithm>
#include <chrono>
#include <format>

#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/text.hpp"
#include "openmoo2/render/paragraph.hpp"
#include "openmoo2/ui/colour_finder.hpp"
#include "openmoo2/ui/pointer.hpp"

namespace openmoo2::ui {
namespace {

// Archives.
constexpr std::string_view kCouncilArchive = "COUNCIL.LBX";
constexpr std::string_view kJimArchive = "JIMTEXT.LBX";
constexpr std::string_view kCeremonyArchive = "COUNCMSG.LBX";
// Layout read from captures of the original (headless, 2026-12-17): the head line in font 2, the messages and menus in
// font 4, both with the full outline, in the orange of the council palette (bright for the selected menu row).
constexpr std::size_t kHeadFont = 2, kBodyFont = 4;
constexpr unsigned kOutline = 4;
constexpr std::int32_t kHeadX = 30, kHeadStep = 421, kHeadY = 30, kTotalCx = 320;
constexpr std::int32_t kRoundY = 45;  // under the total, with more than one round
constexpr std::int32_t kBodyCx = 330, kBodyW = 550, kBodyPitch = 17, kBodyLastTop = 455;
constexpr std::int32_t kMenuX = 214, kMenuPitch = 21, kMenuLastTop = 451;
// Both menus are laid out for three rows (the answer menu has an empty third one), so the first row's top is fixed.
constexpr std::size_t kMenuLaidOutRows = 3;
// The click zones (verified 2026-12-18): row k answers to y in [kZoneTop + 21 k, kZoneTop + 21 (k + 1)), eight pixels
// below the text it belongs to, and to x from kZoneLeft to kZoneRight (x 216 and 402 are outside, 217 and 400 inside;
// the exact right edge between them is a guess); a pointer outside every zone leaves the
// highlighted row as it was.
constexpr std::int32_t kZoneTop = 417, kZoneLeft = 217, kZoneRight = 401;
constexpr std::int32_t kTextZoneMargin = 4;  // rows above a text its Remake zone starts
// The messages of JIMTEXT.LBX and the E string of the race names.
constexpr std::size_t kFirstText = 0x0B, kLastText = 0x1C;
constexpr std::size_t kJimNoVotes = 0x0B, kJimOneVote = 0x0C, kJimVotes = 0x0D, kJimTotal = 0x0E;
constexpr std::size_t kEStringRaceName = 645;  // + race number

// The palette colour closest to an RGB value.
std::uint8_t nearest(const Surface& surface, std::uint8_t r, std::uint8_t g, std::uint8_t b) {
    const formats::Vga6 want{r, g, b};
    std::uint8_t best = 0;
    std::int32_t best_distance = 1 << 30;
    for (std::size_t i = 0; i < surface.palette().size(); ++i) {
        const std::int32_t d = colour_distance(want, surface.palette()[i]);
        if (d < best_distance) {
            best_distance = d;
            best = static_cast<std::uint8_t>(i);
        }
    }
    return best;
}

// All text: the glyph's body in the normal orange (bright for the selected menu row), its highlight pixels bright and
// its shadow pixels dark brown (colour slots 1, 2 and 0 of the original's colour set).
render::TextStyle style_of(const Surface& surface, std::size_t font, bool lit, unsigned outline = kOutline) {
    render::TextStyle t;
    t.font = font;
    t.colours.fill(lit ? nearest(surface, 63, 44, 2) : nearest(surface, 59, 40, 3));
    t.colours[0] = nearest(surface, 17, 11, 1);
    t.colours[2] = nearest(surface, 63, 44, 2);
    t.outline_style = outline;
    t.outline_colour = 0;
    return t;
}

// One line of text, and one centred on `cx`.
void draw_line(Surface& surface, const render::FontSet& fonts, std::size_t font, std::int32_t x, std::int32_t y,
               const std::string& text, bool bright = false, unsigned outline = kOutline) {
    render::draw_text(surface.pixels(), fonts, style_of(surface, font, bright, outline), {x, y}, text, nullptr);
}

void centred(Surface& surface, const render::FontSet& fonts, std::size_t font, std::int32_t cx, std::int32_t y,
             const std::string& text) {
    const render::TextStyle t = style_of(surface, font, false);
    render::draw_text(surface.pixels(), fonts, t, {cx - render::text_width(fonts, t, text) / 2, y}, text, nullptr);
}

// The lines a message wraps to in the message box.
std::vector<std::string> wrapped(const CouncilArt& art, const std::string& text) {
    std::vector<std::string> lines;
    if (!art.fonts || text.empty()) {
        return lines;
    }
    render::ParagraphStyle ps;
    ps.font = kBodyFont;
    ps.outline_style = kOutline;
    const render::ParagraphLayout layout = render::layout_paragraph(*art.fonts, ps, text, kBodyW);
    for (const render::ParagraphLine& line : layout.lines) {
        std::string one;
        for (const render::ParagraphRun& run : line.runs) {
            one += run.text;
        }
        lines.push_back(std::move(one));
    }
    return lines;
}

// Top of the first menu row: the title is one pitch above, the third row sits at the bottom.
std::int32_t first_row_top() {
    return kMenuLastTop - kMenuPitch * (static_cast<std::int32_t>(kMenuLaidOutRows) - 1);
}

// The row whose click zone holds the point, -1 when it is in none (the answer menu's empty third row has no zone).
// `on_text` (Remake): the zones lie on the rows' text, as wide as it, and not eight pixels below it.
std::int32_t menu_zone_row(render::Point at, std::size_t rows, bool on_text) {
    const std::int32_t top = on_text ? first_row_top() - kTextZoneMargin : kZoneTop;
    const std::int32_t left = on_text ? kMenuX : kZoneLeft;
    if (at.x < left || at.x > kZoneRight || at.y < top) {
        return -1;
    }
    const std::int32_t row = (at.y - top) / kMenuPitch;
    return row < static_cast<std::int32_t>(rows) ? row : -1;
}

// A message at the bottom: lines centred, wrapped, the last line at a fixed place and the others above it.
void draw_bottom_message(Surface& surface, const CouncilArt& art, const std::string& text) {
    const std::vector<std::string> lines = wrapped(art, text);
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const std::int32_t y =
            kBodyLastTop - kBodyPitch * (static_cast<std::int32_t>(lines.size()) - 1 - static_cast<std::int32_t>(i));
        centred(surface, *art.fonts, kBodyFont, kBodyCx, y, lines[i]);
    }
}

// The frames of an animated picture.
using Frames = std::vector<std::shared_ptr<const render::Sprite>>;
const Frames kNoFrames{};

// The frame `index` of an animated picture, its single sprite when the frames are not loaded.
const std::shared_ptr<const render::Sprite>& picked(const std::shared_ptr<const render::Sprite>& single,
                                                    const Frames& frames, std::size_t index) {
    return index < frames.size() && frames[index] ? frames[index] : single;
}

// A leader as the texts name them.
struct Who {
    std::string leader;
    int race = 0;
    std::string race_name{};
};

// Leader and race of an empire, wherever the view holds it.
Who who_is(const sim::CouncilView& view, int empire) {
    for (std::size_t i = 0; i < 2; ++i) {
        if (view.candidate[i] == empire) {
            return {view.candidate_leader[i], view.candidate_race[i], view.candidate_race_name[i]};
        }
    }
    if (empire == view.human) {
        return {view.human_leader, view.human_race, view.human_race_name};
    }
    for (const sim::CouncilVoterView& v : view.voters) {
        if (v.empire == empire) {
            return {v.leader, v.race, v.race_name};
        }
    }
    return {};
}

// The votes spoken one after another: the other voters, then the candidates.
std::vector<CouncilVoteStep> vote_steps(const sim::CouncilView& view) {
    std::vector<CouncilVoteStep> steps;
    for (std::size_t k = 0; k < view.voters.size(); ++k) {
        const sim::CouncilVoterView& v = view.voters[k];
        if (v.empire != view.human) {
            steps.push_back({static_cast<int>(k), v.empire, std::max(v.vote, 0), v.votes});
        }
    }
    for (std::size_t side = 0; side < 2; ++side) {
        if (view.candidate[side] != view.human) {
            const int weight = view.candidate_votes[side];
            steps.push_back({-1, view.candidate[side], weight != 0 ? static_cast<int>(side) + 1 : 0, weight});
        }
    }
    return steps;
}

// The votes counted at this moment of the meeting (the original counts them as the voters speak).
std::array<int, 2> shown_tally(const sim::CouncilView& view, const CouncilState& state) {
    std::array<int, 2> t{};
    if (state.stage >= CouncilStage::vote_cast && state.stage != CouncilStage::finished) {
        return state.outcome.tally;
    }
    if (state.stage == CouncilStage::vote_menu) {
        return view.tally;
    }
    if (state.stage == CouncilStage::ai_vote) {
        for (std::size_t i = 0; i <= state.step && i < state.steps.size(); ++i) {
            const CouncilVoteStep& s = state.steps[i];
            if (s.choice != 0) {
                t[static_cast<std::size_t>(s.choice - 1)] += s.weight;
            }
        }
    }
    return t;
}

// Who votes at this moment: one of the others in his turn, the human from his menu until the count; -1 nobody.
int voting_empire(const sim::CouncilView& view, const CouncilState& state) {
    if (state.stage == CouncilStage::vote_menu || state.stage == CouncilStage::vote_cast) {
        return view.human;
    }
    const bool voting = state.stage == CouncilStage::ai_vote && state.step < state.steps.size();
    return voting ? state.steps[state.step].empire : -1;
}

// The place of that empire among the voters, -1 when it has none (a candidate).
int speaking_voter(const sim::CouncilView& view, const CouncilState& state) {
    const int empire = voting_empire(view, state);
    if (empire >= 0 && state.stage == CouncilStage::ai_vote) {
        return state.steps[state.step].voter;
    }
    for (std::size_t k = 0; empire >= 0 && k < view.voters.size() && k < kMostVoters; ++k) {
        if (view.voters[k].empire == empire) {
            return static_cast<int>(k);
        }
    }
    return -1;
}

// The voters who sit in the chamber in a round: from the first one up to the end.
struct Seated {
    std::size_t first = 0;
    std::size_t end = 0;
};
Seated seated(const sim::CouncilView& view, std::size_t round, std::size_t seats = kCouncilSeats) {
    const std::size_t first = round * seats;
    return {first, std::min({first + seats, view.voters.size(), kMostVoters})};
}
// Where the voter's head stands.
render::Point seat_of(std::size_t voter) {
    const auto& at = kCouncilSeatAt[voter % kCouncilSeats];
    return {at[0], at[1]};
}

// The message of the current stage with its names and numbers filled in.
std::string stage_text(const CouncilArt& art, const sim::CouncilView& view, const CouncilState& state) {
    CouncilTextArgs args;
    std::size_t message = 0;
    switch (state.stage) {
        case CouncilStage::opening:
            message = kJimOpening;
            break;
        case CouncilStage::speech:
            message = kJimSpeech;
            args.first = view.candidate[0];
            args.second = view.candidate[1];
            break;
        case CouncilStage::ai_vote:
            if (state.step < state.steps.size()) {
                const CouncilVoteStep& step = state.steps[state.step];
                args.number = step.weight;
                if (step.choice == 0) {
                    message = kJimAbstained;
                    args.first = step.empire;
                } else {
                    message = kJimVoted;
                    args.first = view.candidate[static_cast<std::size_t>(step.choice - 1)];
                }
            }
            break;
        case CouncilStage::vote_menu:
            message = kJimVoteTitle;
            args.number = view.human_votes;
            break;
        case CouncilStage::vote_cast:
            args.number = view.human_votes;
            if (state.vote == 2) {
                message = kJimAbstained;
                args.first = view.human;
            } else {
                message = kJimVoted;
                args.first = view.candidate[static_cast<std::size_t>(std::clamp(state.vote, 0, 1))];
            }
            break;
        case CouncilStage::result:
            message = kJimResult;
            args.first = state.outcome.winner;
            break;
        case CouncilStage::answer_menu:
            message = kJimAnswerTitle;
            break;
        case CouncilStage::no_result:
            message = kJimNoResult;
            break;
        case CouncilStage::refused: {
            // The reply to a refusal; when the human was elected, the other candidate is named as the new high master.
            std::string text = art.message(kJimRefused);
            if (state.outcome.winner == view.human) {
                args.first = view.candidate[0] == view.human ? view.candidate[1] : view.candidate[0];
                text += art.message(kJimRefusedHuman);
            }
            return fill_council_text(art, view, text, args);
        }
        case CouncilStage::ceremony:  // drawn by its own branch
        case CouncilStage::finished:
            return {};
    }
    return fill_council_text(art, view, art.message(message), args);
}

}  // namespace

std::size_t council_rounds(const sim::CouncilView& view, std::size_t seats) noexcept {
    const std::size_t voters = std::min(view.voters.size(), kMostVoters);
    return std::max<std::size_t>((voters + seats - 1) / seats, 1);
}

// The first ones until the last of them has voted; the candidates, the human and the result follow the last round.
std::size_t council_round(const sim::CouncilView& view, const CouncilState& state, std::size_t seats) noexcept {
    const std::size_t last = council_rounds(view, seats) - 1;
    if (state.stage < CouncilStage::ai_vote) {
        return 0;
    }
    if (state.stage == CouncilStage::ai_vote && state.step < state.steps.size()) {
        const int voter = state.steps[state.step].voter;
        return voter < 0 ? last : std::min(static_cast<std::size_t>(voter) / seats, last);
    }
    if (state.stage == CouncilStage::ceremony) {  // figure 0 is the other candidate's
        return std::min((std::max<std::size_t>(state.ceremony_step, 1) - 1) / seats, last);
    }
    return last;
}

// Replaces the message's codes: leaders, a number, race names and the stardate.
std::string fill_council_text(const CouncilArt& art, const sim::CouncilView& view, const std::string& text,
                              const CouncilTextArgs& args) {
    // The name in the empire's record, as the original prints it; the race's own name when the view has none.
    const auto race_name = [&](int empire) {
        const Who who = who_is(view, empire);
        const std::size_t race = static_cast<std::size_t>(std::clamp(who.race, 0, 12));
        return !who.race_name.empty()         ? who.race_name
               : race < art.race_names.size() ? art.race_names[race]
                                              : std::string{};
    };
    std::string out;
    for (const char c : text) {
        switch (static_cast<unsigned char>(c)) {
            case 0x80:
                out += who_is(view, args.first).leader;
                break;
            case 0x84:
                out += who_is(view, args.second).leader;
                break;
            case 0x82:
                out += std::to_string(args.number);
                break;
            case 0x86:
                out += race_name(args.first);
                break;
            case 0x87:
                out += race_name(args.second);
                break;
            case 0x88:
                out += std::format("{}{}{}", view.stardate_x10 / 10, art.decimal_comma ? ',' : '.',
                                   view.stardate_x10 % 10);
                break;
            default:
                if (static_cast<unsigned char>(c) < 0x80) {
                    out += c;
                }
                break;
        }
    }
    return out;
}

// One message by its number, empty outside the loaded range.
const std::string& CouncilArt::message(std::size_t n) const {
    static const std::string empty;
    return n >= kFirstText && n - kFirstText < text.size() ? text[n - kFirstText] : empty;
}

// Loads the chamber, seats, banners, texts and, for a human candidate, the ceremony.
Expected<std::shared_ptr<const CouncilArt>, std::string> load_council_art(Assets& assets, const sim::CouncilView& view,
                                                                          bool large_heads) {
    auto art = std::make_shared<CouncilArt>();
    const auto fail = [](const std::string& what) {
        OPENMOO2_LOG_WARN("ui", "council screen: not loaded: {}", what);
        return Unexpected<std::string>{"council screen: " + what};
    };
    auto picture = assets.picture(kCouncilArchive, kCouncilPalette);
    if (!picture) {
        return fail(picture.error());
    }
    art->palette = (*picture)->palette;
    art->pointer_images = pointer_of_picture(assets, kCouncilArchive, kCouncilPalette);
    auto chamber = assets.sprite(kCouncilArchive, kCouncilChamber);
    if (!chamber) {
        return fail(chamber.error());
    }
    art->chamber = *chamber;
    // All frames of an animated picture (empty when it cannot be read: then its first frame is drawn).
    const auto frames_of = [&](std::size_t entry) {
        std::vector<std::shared_ptr<const render::Sprite>> out;
        const auto pic = assets.picture(kCouncilArchive, entry);
        if (!pic) {
            return out;
        }
        for (std::size_t f = 0; f < (*pic)->frame_count; ++f) {
            const auto frame = assets.sprite(kCouncilArchive, entry, f);
            if (!frame) {
                out.clear();
                break;
            }
            out.push_back(*frame);
        }
        return out;
    };
    art->chamber_frames = frames_of(kCouncilChamber);
    for (std::size_t k = 0; k < view.voters.size() && k < kMostVoters; ++k) {
        const std::size_t seat = k % kCouncilSeats;
        const std::size_t race = static_cast<std::size_t>(std::clamp(view.voters[k].race, 0, 12));
        auto idle = assets.sprite(kCouncilArchive, race * 6 + kCouncilIdle + seat);
        if (!idle) {
            return fail(idle.error());
        }
        art->idle[k] = *idle;
        auto speaking = assets.sprite(kCouncilArchive, race * 6 + kCouncilSpeaking + seat);
        if (speaking) {
            art->speaking[k] = *speaking;
            art->speaking_frames[k] = frames_of(race * 6 + kCouncilSpeaking + seat);
        }
        for (std::size_t side = 0; large_heads && side < 2; ++side) {
            if (const auto large = assets.sprite(kCouncilArchive, race * 6 + kCouncilIdle + side)) {
                art->large[k][side] = {*large, frames_of(race * 6 + kCouncilSpeaking + side)};
            }
        }
    }
    for (std::size_t side = 0; side < 2; ++side) {
        const std::size_t race = static_cast<std::size_t>(std::clamp(view.candidate_race[side], 0, 12));
        auto banner = assets.sprite(kCouncilArchive, kCouncilBanner + 2 * race + side);
        if (!banner) {
            return fail(banner.error());
        }
        art->banner[side] = *banner;
        art->banner_frames[side] = frames_of(kCouncilBanner + 2 * race + side);
    }
    auto fonts = assets.fonts();
    if (!fonts) {
        return fail(fonts.error());
    }
    art->fonts = *fonts;
    auto estrings = assets.e_strings();
    if (!estrings) {
        return fail(estrings.error());
    }
    for (std::size_t r = 0; r < 13; ++r) {
        const auto name = (*estrings)->at(kEStringRaceName + r);
        art->race_names.push_back(name ? std::string{*name} : std::string{});
    }
    art->german = assets.language() == 1;
    art->decimal_comma = assets.language() != 0;
    OPENMOO2_LOG_DEBUG("ui", "council art: {} voters, human is candidate {}", view.voters.size(),
                       view.human_is_candidate);
    if (view.human_is_candidate) {
        // The ceremony is optional: without its pictures or texts an accepted ruling just ends the meeting.
        const int other = view.candidate[0] == view.human ? view.candidate_race[1] : view.candidate_race[0];
        std::vector<std::size_t> races{static_cast<std::size_t>(std::clamp(other, 0, 12))};
        for (std::size_t k = 0; k < view.voters.size() && k < kMostVoters; ++k) {
            races.push_back(static_cast<std::size_t>(std::clamp(view.voters[k].race, 0, 12)));
        }
        std::vector<std::shared_ptr<const render::Sprite>> figures;
        std::vector<std::vector<std::shared_ptr<const render::Sprite>>> figure_frames;
        for (const std::size_t race : races) {
            auto figure = assets.sprite(kCouncilArchive, kCouncilFigure + race);
            if (!figure) {
                break;
            }
            figures.push_back(*figure);
            figure_frames.push_back(frames_of(kCouncilFigure + race));
        }
        std::vector<std::string> texts;
        for (std::size_t n = 0; n < kCeremonyMessages && figures.size() == races.size(); ++n) {
            const auto bytes = assets.files().entry(kCeremonyArchive, kCeremonyMessages * assets.language() + n);
            if (!bytes) {
                break;
            }
            const auto text = formats::parse_message(*bytes, "COUNCMSG.LBX");
            if (!text) {
                break;
            }
            texts.push_back(*text);
        }
        if (figures.size() == races.size() && texts.size() == kCeremonyMessages) {
            art->figure = std::move(figures);
            art->figure_frames = std::move(figure_frames);
            art->ceremony_text = std::move(texts);
        }
    }
    for (std::size_t n = kFirstText; n <= kLastText; ++n) {
        auto m = assets.language_message(kJimArchive, n);
        if (!m) {
            return fail(m.error());
        }
        art->text.push_back(*m);
    }
    return std::shared_ptr<const CouncilArt>{std::move(art)};
}

// The rows of the vote menu or of the answer menu; other stages have none.
std::vector<std::string> council_menu_rows(const CouncilArt& art, const sim::CouncilView& view, CouncilStage stage) {
    if (stage == CouncilStage::vote_menu) {
        const auto who = [&](std::size_t side) {
            return view.candidate[side] == view.human ? art.message(kJimYou) : "  " + view.candidate_leader[side];
        };
        return {who(0), who(1), art.message(kJimAbstain)};
    }
    if (stage == CouncilStage::answer_menu) {
        return {art.message(kJimAccept), art.message(kJimRefuse)};
    }
    return {};
}

// The chamber with the current animation frame.
static void draw_chamber(render::Framebuffer8& out, const CouncilArt& art, const CouncilState& state) {
    out.fill(0);
    if (art.chamber) {
        render::draw_sprite(out, *art.chamber, {0, 0}, nullptr);
    }
    // Every frame holds its changes against frame 0, not against the frame before it.
    if (!state.still && state.chamber_frame > 0 && state.chamber_frame < art.chamber_frames.size()) {
        render::draw_sprite(out, *art.chamber_frames[state.chamber_frame], {0, 0}, nullptr);
    }
}

// The meeting at this moment: ceremony, or seats, banners, head line and message or menu.
void draw_council(Surface& surface, const CouncilArt& art, const sim::CouncilView& view, const CouncilState& state) {
    surface.clear_clip();
    surface.set_pointer_images(art.pointer_images);
    if (art.palette) {
        surface.apply(*art.palette);
    }
    draw_chamber(surface.pixels(), art, state);
    const std::size_t round = council_round(view, state);
    const Seated voters = seated(view, round);
    if (state.stage == CouncilStage::ceremony) {
        // No head line and no banners: the voters whose figure has not come yet sit in their windows (idle heads, a
        // window goes dark when its voter's figure speaks), the speaking figure stands in the middle.
        for (std::size_t k = std::max(state.ceremony_step, voters.first); k < voters.end; ++k) {
            if (art.idle[k]) {
                surface.draw(*art.idle[k], seat_of(k));
            }
        }
        if (!state.still && state.ceremony_step < art.figure.size() && art.figure[state.ceremony_step]) {
            const auto& frames =
                state.ceremony_step < art.figure_frames.size() ? art.figure_frames[state.ceremony_step] : kNoFrames;
            const std::size_t frame =
                state.ceremony_step < state.figure_frame.size() ? state.figure_frame[state.ceremony_step] : 0;
            surface.draw(*picked(art.figure[state.ceremony_step], frames, frame), {0, 0});
        }
        draw_council_texts(surface, art, view, state);
        return;
    }
    // The voter who speaks now shows the speaking head on its current frame.
    const int speaker = speaking_voter(view, state);
    for (std::size_t k = voters.first; k < voters.end; ++k) {
        const auto* head = &art.idle[k];
        if (static_cast<int>(k) == speaker && art.speaking[k]) {
            head = &picked(art.speaking[k], art.speaking_frames[k], state.head_frame[k]);
        }
        if (*head) {
            surface.draw(**head, seat_of(k));
        }
    }
    for (std::size_t side = 0; side < 2; ++side) {
        if (art.banner[side]) {
            surface.draw(*picked(art.banner[side], art.banner_frames[side], state.banner_frame[side]),
                         {kCouncilBannerAt[0] + static_cast<std::int32_t>(side) * 205, kCouncilBannerAt[1]});
        }
    }
    draw_council_texts(surface, art, view, state);
}

// The head line and the message or menu; in the ceremony the congratulation alone.
void draw_council_texts(Surface& surface, const CouncilArt& art, const sim::CouncilView& view,
                        const CouncilState& state, std::size_t seats, bool own_hall) {
    if (!art.fonts) {
        return;
    }
    if (state.stage == CouncilStage::ceremony) {
        if (state.ceremony_step < state.ceremony_messages.size()) {
            const auto message = static_cast<std::size_t>(state.ceremony_messages[state.ceremony_step]);
            if (message < art.ceremony_text.size()) {
                draw_bottom_message(surface, art, art.ceremony_text[message]);
            }
        }
        return;
    }
    const render::FontSet& fonts = *art.fonts;
    // The head line: the candidates with the votes counted for them so far, the total in the middle.
    const std::array<int, 2> tally = shown_tally(view, state);
    for (std::size_t side = 0; side < 2; ++side) {
        const int votes = tally[side];
        CouncilTextArgs args;
        args.first = view.candidate[side];
        args.number = votes;
        const std::string line = fill_council_text(
            art, view, art.message(votes < 1 ? kJimNoVotes : (votes == 1 ? kJimOneVote : kJimVotes)), args);
        draw_line(surface, fonts, kHeadFont, kHeadX + static_cast<std::int32_t>(side) * kHeadStep, kHeadY, line);
    }
    centred(surface, fonts, kHeadFont, kTotalCx, kHeadY, std::format("{} {}", view.total, art.message(kJimTotal)));
    if (const std::size_t rounds = council_rounds(view, seats); rounds > 1) {
        const std::size_t round = council_round(view, state, seats);
        centred(surface, fonts, kHeadFont, kTotalCx, kRoundY,
                art.german ? std::format("Runde {} von {}", round + 1, rounds)
                           : std::format("Round {} of {}", round + 1, rounds));
    }
    // The message at the bottom, or the menu: the last line sits at a fixed place and the others above it.
    const std::string text = stage_text(art, view, state);
    const auto rows = council_menu_rows(art, view, state.stage);
    if (!rows.empty()) {
        const std::int32_t top = first_row_top();
        const unsigned outline = own_hall ? kOutline : 0;
        render::draw_text(surface.pixels(), fonts, style_of(surface, kBodyFont, false, outline),
                          {kMenuX, top - kMenuPitch}, text, nullptr);
        const std::int32_t lit = state.hover >= 0 ? state.hover : 0;
        for (std::size_t i = 0; i < rows.size(); ++i) {
            render::draw_text(surface.pixels(), fonts,
                              style_of(surface, kBodyFont, static_cast<std::int32_t>(i) == lit, outline),
                              {kMenuX, top + static_cast<std::int32_t>(i) * kMenuPitch}, rows[i], nullptr);
        }
        return;
    }
    draw_bottom_message(surface, art, text);
}

// The same heads, banners and ceremony figure as draw_council, on the seats of another hall.
HallShow council_hall_show(const CouncilArt& art, const sim::CouncilView& view, const CouncilState& state,
                           std::size_t seats, const std::function<bool(std::size_t seat)>& left_side,
                           std::int32_t apart) {
    HallShow show;
    const bool all_seated = council_rounds(view, seats) == 1;
    const Seated voters = seated(view, council_round(view, state, seats), seats);
    const bool ceremony = state.stage == CouncilStage::ceremony;
    const int speaker = ceremony ? -1 : speaking_voter(view, state);
    for (std::size_t k = ceremony ? std::max(state.ceremony_step, voters.first) : voters.first; k < voters.end; ++k) {
        const std::size_t seat = all_seated ? static_cast<std::size_t>(std::max(view.voters[k].place, 0)) : k % seats;
        const CouncilArt::LargeHead& head = art.large[k][left_side(seat) ? 0 : 1];
        const bool speaks = static_cast<int>(k) == speaker && state.head_frame[k] < head.speaking.size();
        show.heads.push_back({speaks ? head.speaking[state.head_frame[k]].get() : head.idle.get(), seat});
    }
    if (ceremony) {
        const std::size_t step = state.ceremony_step;
        if (!state.still && step < art.figure.size() && art.figure[step]) {
            const auto& frames = step < art.figure_frames.size() ? art.figure_frames[step] : kNoFrames;
            const std::size_t frame = step < state.figure_frame.size() ? state.figure_frame[step] : 0;
            show.figures.push_back({picked(art.figure[step], frames, frame).get(), {0, 0}, 0});
        }
        return show;
    }
    for (std::size_t side = 0; side < 2; ++side) {
        if (art.banner[side]) {
            show.figures.push_back(
                {picked(art.banner[side], art.banner_frames[side], state.banner_frame[side]).get(),
                 {kCouncilBannerAt[0] + (static_cast<std::int32_t>(side) * 205), kCouncilBannerAt[1]},
                 side == 0 ? -apart : apart});
        }
    }
    return show;
}

// One animation step of the chamber, the speaker and the ceremony figure.
void animate_council(const CouncilArt& art, const sim::CouncilView& view, CouncilState& state) {
    const auto next = [](std::size_t frame, std::size_t count) { return count > 1 ? (frame + 1) % count : 0; };
    if (!state.still) {
        // Frame 0 is only the ground of the others: the frames 1 .. 9 go round.
        state.chamber_frame = std::max<std::size_t>(next(state.chamber_frame, art.chamber_frames.size()), 1);
    }
    // The empire that votes now: its head or, for a candidate, its banner moves.
    const int voting = voting_empire(view, state);
    if (const int voter = speaking_voter(view, state); voter >= 0) {
        const auto k = static_cast<std::size_t>(voter);
        state.head_frame[k] = next(state.head_frame[k], art.speaking_frames[k].size());
    }
    for (std::size_t side = 0; side < 2; ++side) {
        if (voting >= 0 && voting == view.candidate[side]) {
            state.banner_frame[side] = next(state.banner_frame[side], art.banner_frames[side].size());
        }
    }
    if (state.stage == CouncilStage::ceremony) {
        if (state.figure_frame.size() < art.figure_frames.size()) {
            state.figure_frame.resize(art.figure_frames.size(), 0);
        }
        if (state.ceremony_step < art.figure_frames.size()) {
            state.figure_frame[state.ceremony_step] =
                next(state.figure_frame[state.ceremony_step], art.figure_frames[state.ceremony_step].size());
        }
    }
}

// Animates at the original's rate.
Transition CouncilScreen::tick() {
    // One picture per two ticks of the original's 18.2 Hz clock (the screen clock runs at 60 Hz).
    constexpr std::int32_t kClockPerScreenTick = 18207;  // 18.2065 Hz x 1000: the clock ticks of one 1/60 s
    constexpr std::int32_t kClockPerFrame = 2 * 60000;   // two 18.2 Hz ticks in the same unit
    state_.clock += kClockPerScreenTick;
    if (state_.clock >= kClockPerFrame) {
        state_.clock -= kClockPerFrame;
        animate_council(*art_, view_, state_);
    }
    return Transition::stay();
}

// Prepares the order in which the votes are spoken.
CouncilScreen::CouncilScreen(sim::CouncilView view, std::shared_ptr<const CouncilArt> art, Outcome outcome, Done done)
    : view_(std::move(view)), art_(std::move(art)), outcome_(std::move(outcome)), done_(std::move(done)) {
    state_.steps = vote_steps(view_);
    OPENMOO2_LOG_DEBUG("ui", "council opens: {} voters, candidates {} and {}, {} votes, human {} ({} votes)",
                       view_.voters.size(), view_.candidate[0], view_.candidate[1], view_.total, view_.human,
                       view_.human_votes);
}

// A menu row chosen: the human's vote, or the answer to the ruling.
Transition CouncilScreen::choose(std::size_t row) {
    if (state_.stage == CouncilStage::vote_menu) {
        state_.vote = static_cast<int>(std::min<std::size_t>(row, 2));
        OPENMOO2_LOG_DEBUG("ui", "council: human votes row {}", row);
        state_.outcome = outcome_ ? outcome_(state_.vote) : sim::CouncilOutcome{};
        OPENMOO2_LOG_DEBUG("ui", "council: vote {}, winner {}", state_.vote, state_.outcome.winner);
        state_.stage = CouncilStage::vote_cast;
        state_.hover = -1;
        if (state_.outcome.winner < 0) {
            settle(0);  // there is no ruling to answer
        }
        return Transition::stay();
    }
    if (state_.stage == CouncilStage::answer_menu) {
        state_.answer = row == 0 ? 0 : 1;
        OPENMOO2_LOG_DEBUG("ui", "council: ruling answered with row {}", row);
        settle(state_.answer);
        if (state_.answer == 1) {
            state_.stage = CouncilStage::refused;
            return Transition::stay();
        }
        if (state_.outcome.winner == view_.human && art_->ceremony_text.size() == kCeremonyMessages) {
            state_.stage = CouncilStage::ceremony;
            state_.ceremony_step = 0;
            state_.ceremony_messages = state_.outcome.ceremony;
            return Transition::stay();
        }
        return finish(state_.answer);
    }
    return Transition::stay();
}

// Tells the vote and the answer once.
void CouncilScreen::settle(int answer) {
    if (const auto settled = std::exchange(settled_, {})) {
        settled(state_.vote, answer);
    }
}

// The meeting is over; its last picture stays until the screen is gone.
Transition CouncilScreen::finish(int answer) {
    settle(answer);
    last_ = state_;
    state_.stage = CouncilStage::finished;
    return done_ ? done_(state_.vote, answer) : Transition::pop();
}

// The vote or the answer to the ruling. In the Remake the row that binds to nothing is lit first.
void CouncilScreen::open_menu(CouncilStage menu) {
    state_.stage = menu;
    if (remake_) {
        forget_mark();  // the row of the vote stands for another answer here
        state_.hover = static_cast<std::int32_t>(council_menu_rows(*art_, view_, menu).size()) - 1;
    } else if (menu == CouncilStage::answer_menu) {
        state_.hover = -1;
    }
}

MarkFields CouncilScreen::mark_fields() const {
    MarkFields out;
    if (!remake_ || reads_on()) {
        return out;
    }
    for (const HeldButton& row : held_buttons()) {
        out.places.push_back(row.field);
    }
    out.first = static_cast<std::size_t>(std::max(state_.hover, 0));
    out.own_light = true;  // a lit row has other letters
    return out;
}

// The next stage after a message.
Transition CouncilScreen::advance() {
    OPENMOO2_LOG_DEBUG("ui", "council: advances from stage {}, step {}", static_cast<int>(state_.stage), state_.step);
    switch (state_.stage) {
        case CouncilStage::opening:
            state_.stage = CouncilStage::speech;
            break;
        case CouncilStage::speech:
            state_.step = 0;
            if (state_.steps.empty()) {
                open_menu(CouncilStage::vote_menu);
            } else {
                state_.stage = CouncilStage::ai_vote;
            }
            break;
        case CouncilStage::ai_vote:
            if (++state_.step >= state_.steps.size()) {
                open_menu(CouncilStage::vote_menu);
            }
            break;
        case CouncilStage::vote_cast:
            state_.stage = state_.outcome.winner >= 0 ? CouncilStage::result : CouncilStage::no_result;
            break;
        case CouncilStage::result:
            open_menu(CouncilStage::answer_menu);
            break;
        case CouncilStage::no_result:
            return finish(0);
        case CouncilStage::refused:
            return finish(1);
        case CouncilStage::ceremony:
            // The other candidate and then every seated voter, a click for each.
            if (state_.ceremony_step >= std::min(view_.voters.size(), kMostVoters)) {
                return finish(0);
            }
            ++state_.ceremony_step;
            break;
        default:
            break;
    }
    return Transition::stay();
}

// Menu rows react on release, a message anywhere.
std::vector<HeldButton> CouncilScreen::held_buttons() const {
    std::vector<HeldButton> out;
    const std::size_t rows = council_menu_rows(*art_, view_, state_.stage).size();
    const std::int32_t left = remake_ ? kMenuX : kZoneLeft;
    const std::int32_t top = remake_ ? first_row_top() - kTextZoneMargin : kZoneTop;
    for (std::size_t row = 0; row < rows; ++row) {
        const auto y = top + kMenuPitch * static_cast<std::int32_t>(row);
        out.push_back({.field = {left, y, kZoneRight - left + 1, kMenuPitch}});
    }
    if (rows == 0) {
        out.push_back(held_everywhere());  // a message: a click anywhere, when the button is let go
    }
    return out;
}

Screen::KeyUse CouncilScreen::original_key_use(const InputEvent& key) const {
    if (council_menu_rows(*art_, view_, state_.stage).empty()) {
        return key.key == Key::enter ? KeyUse::own : KeyUse::nothing;
    }
    return original_letters(key, "", false);
}

// Menu: pointer, digits, Enter and clicks; else a click or key goes on.
Transition CouncilScreen::handle(const InputEvent& event) {
    const auto rows = council_menu_rows(*art_, view_, state_.stage);
    const bool menu = !rows.empty();
    if (event.type == InputEvent::Type::mouse_move && menu) {
        // Only a pointer inside a row's zone changes the highlighted row.
        const std::int32_t row = menu_zone_row(event.pos, rows.size(), remake_);
        if (row >= 0) {
            state_.hover = row;
        }
        return Transition::stay();
    }
    if (menu) {
        // A digit or a click on a row chooses; Enter takes the highlighted row (at first the last one).
        // Classic: Enter arrives as a click; a function key abstains, or ends the meeting without an answer to the
        // ruling (neither accepted nor refused: what follows then in the original was not looked at).
        if (event.type == InputEvent::Type::key_down && !remake_ && event.key == Key::function) {
            constexpr std::size_t kAbstain = 2;
            constexpr int kNoAnswer = 2;
            return state_.stage == CouncilStage::vote_menu ? choose(kAbstain) : finish(kNoAnswer);
        }
        if (event.type == InputEvent::Type::key_down && remake_) {
            if (event.key == Key::enter) {
                return choose(static_cast<std::size_t>(std::max(0, state_.hover)));
            }
            if (event.key == Key::character && event.character >= '1' &&
                event.character < static_cast<char>('1' + rows.size())) {
                return choose(static_cast<std::size_t>(event.character - '1'));
            }
        }
        if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left) {
            // A click outside every zone does nothing (verified 2026-12-18).
            const std::int32_t row = menu_zone_row(event.pos, rows.size(), remake_);
            if (row >= 0) {
                state_.hover = row;
                return choose(static_cast<std::size_t>(row));
            }
        }
        return Transition::stay();
    }
    // Of the keys the original knows Enter alone; the Remake takes every one.
    const bool go = (event.type == InputEvent::Type::key_down && (remake_ || event.key == Key::enter)) ||
                    (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left);
    return go ? advance() : Transition::stay();
}

// Chooses the picture for the window and makes its painter; without one the original's hall is drawn.
void CouncilScreen::open_own_hall(const SceneFrame& frame) {
    hall_painter_.reset();
    if (!own_halls_ || frame.area.w <= 0 || frame.area.h <= 0) {
        return;
    }
    // A picture that cannot be read makes room for the next best one of the folder.
    std::vector<std::size_t> unusable;
    std::optional<std::size_t> chosen;
    HallPlace place;
    std::vector<render::PictureWindow> windows;
    for (;;) {
        chosen = choose_hall(*own_halls_, frame.area, unusable);
        if (!chosen) {
            return;
        }
        const OwnHalls::Hall& hall = own_halls_->halls[*chosen];
        place = place_hall(hall.size, frame.area);
        windows = seen_windows(hall.windows, place, frame.area);
        if (windows.size() < kFewestHallSeats) {
            OPENMOO2_LOG_INFO("ui", "council: picture {} shows {} of its {} windows in {}x{}, needs {}: the usual hall",
                              log::untrusted(hall.name), windows.size(), hall.windows.size(), frame.area.w,
                              frame.area.h, kFewestHallSeats);
            return;
        }
        if (hall_ != chosen) {
            hall_picture_ = own_halls_->open ? own_halls_->open(*chosen) : nullptr;
            hall_ = chosen;
        }
        if (hall_picture_ && static_cast<std::int32_t>(hall_picture_->width) == hall.size.w &&
            static_cast<std::int32_t>(hall_picture_->height) == hall.size.h) {
            break;
        }
        unusable.push_back(*chosen);  // whoever opens it has logged why
    }
    const OwnHalls::Hall& hall = own_halls_->halls[*chosen];
    // The original's hall and its colours: the figures are painted over it.
    Surface old;
    if (art_->palette) {
        old.apply(*art_->palette);
    }
    CouncilState empty;
    empty.still = true;
    draw_chamber(old.pixels(), *art_, empty);
    const auto start = std::chrono::steady_clock::now();
    const std::size_t seats = windows.size();
    apart_ = hall.apart;
    hall_painter_ =
        std::make_unique<HallPainter>(hall_picture_, std::move(windows), place, frame, old.pixels(), old.rgb_palette());
    OPENMOO2_LOG_INFO(
        "ui", "council: hall from {} ({}x{}) in {}x{}, {} seats for {} voters, painted in {} ms",
        log::untrusted(hall.name), hall.size.w, hall.size.h, frame.area.w, frame.area.h, seats, view_.voters.size(),
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count());
    // A dark and a light colour that no text uses: outline 0 and the three of style_of.
    const render::TextStyle texts = style_of(old, kBodyFont, false);
    const render::TextStyle bright = style_of(old, kBodyFont, true);
    const auto light = [&](std::size_t i) {
        const formats::Vga6& c = old.palette()[i];
        return c.r + c.g + c.b;
    };
    int lowest = 1 << 20;
    int highest = -1;
    for (std::size_t i = 1; i < old.palette().size(); ++i) {
        const auto index = static_cast<std::uint8_t>(i);
        if (std::ranges::count(texts.colours, index) + std::ranges::count(bright.colours, index) > 0) {
            continue;
        }
        if (light(i) < lowest) {
            lowest = light(i);
            holes_[0] = index;
        }
        if (light(i) > highest) {
            highest = light(i);
            holes_[1] = index;
        }
    }
    hole_ = holes_[0];
}

// The hall of the player's own for this window, null when there is none.
TrueScene CouncilScreen::true_scene(const SceneFrame& frame) {
    if (frame != scene_frame_) {
        scene_frame_ = frame;
        open_own_hall(frame);
    }
    if (!hall_painter_) {
        return {};
    }
    const HallShow show = council_hall_show(
        *art_, view_, last_ ? *last_ : state_, hall_painter_->seats(),
        [&](std::size_t seat) { return hall_painter_->left_side(seat); }, apart_);
    const render::Rgba32Image& picture = hall_painter_->paint(show);
    return {.picture = &picture, .number = hall_painter_->number(), .holes = holes_};
}

// Draws the meeting; before a hall of the player's own only its texts.
void CouncilScreen::draw(Surface& surface) {
    const CouncilState& state = last_ ? *last_ : state_;
    if (!hall_painter_) {
        draw_council(surface, *art_, view_, state);
        return;
    }
    surface.clear_clip();
    surface.set_pointer_images(art_->pointer_images);
    if (art_->palette) {
        surface.apply(*art_->palette);
    }
    surface.fill(hole_);
    draw_council_texts(surface, *art_, view_, state, hall_painter_->seats(), true);
}

}  // namespace openmoo2::ui
