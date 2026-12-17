// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/council_screen.hpp"

#include <algorithm>
#include <format>

#include "openmoo2/render/paragraph.hpp"
#include "openmoo2/ui/colour_finder.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kCouncilArchive = "COUNCIL.LBX";
constexpr std::string_view kJimArchive = "JIMTEXT.LBX";
constexpr std::size_t kTextFont = 3;
constexpr std::int32_t kMenuX = 170, kMenuW = 300, kMenuRow = 24;
constexpr std::size_t kFirstText = 0x0F, kLastText = 0x1C;
constexpr std::size_t kEStringRaceName = 645;  // + race number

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

render::TextStyle style_of(const Surface& surface, bool bright) {
    render::TextStyle s;
    s.font = kTextFont;
    s.colours.fill(bright ? nearest(surface, 63, 63, 63) : nearest(surface, 44, 44, 44));
    s.outline_style = 1;
    s.outline_colour = 0;
    return s;
}

void centred(Surface& surface, const render::FontSet& fonts, std::int32_t cx, std::int32_t y, const std::string& text,
             bool bright = true) {
    const render::TextStyle s = style_of(surface, bright);
    render::draw_text(surface.pixels(), fonts, s, {cx - render::text_width(fonts, s, text) / 2, y}, text, nullptr);
}

struct Who {
    std::string leader;
    int race = 0;
};

Who who_is(const sim::CouncilView& view, int empire) {
    for (std::size_t i = 0; i < 2; ++i) {
        if (view.candidate[i] == empire) {
            return {view.candidate_leader[i], view.candidate_race[i]};
        }
    }
    if (empire == view.human) {
        return {view.human_leader, view.human_race};
    }
    for (const sim::CouncilVoterView& v : view.voters) {
        if (v.empire == empire) {
            return {v.leader, v.race};
        }
    }
    return {};
}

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
        case CouncilStage::finished:
            return {};
    }
    return fill_council_text(art, view, art.message(message), args);
}

struct MenuGeometry {
    render::Rect box{};
    std::int32_t first_row = 0;
    render::ParagraphLayout layout{};
};

MenuGeometry geometry(const CouncilArt& art, const std::string& text, std::size_t rows) {
    MenuGeometry g;
    render::ParagraphStyle ps;
    ps.font = kTextFont;
    ps.outline_style = 1;
    g.layout = render::layout_paragraph(*art.fonts, ps, text, kMenuW - 20);
    const std::int32_t height = g.layout.height() + static_cast<std::int32_t>(rows) * kMenuRow + 16;
    g.box = {kMenuX, 120, kMenuW, std::max(height, 40)};
    g.first_row = g.box.y + 8 + g.layout.height() + 6;
    return g;
}

}  // namespace

std::string fill_council_text(const CouncilArt& art, const sim::CouncilView& view, const std::string& text,
                              const CouncilTextArgs& args) {
    const auto race_name = [&](int empire) -> const std::string& {
        static const std::string empty;
        const std::size_t race = static_cast<std::size_t>(std::clamp(who_is(view, empire).race, 0, 12));
        return race < art.race_names.size() ? art.race_names[race] : empty;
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

const std::string& CouncilArt::message(std::size_t n) const {
    static const std::string empty;
    return n >= kFirstText && n - kFirstText < text.size() ? text[n - kFirstText] : empty;
}

Expected<std::shared_ptr<const CouncilArt>, std::string> load_council_art(Assets& assets,
                                                                          const sim::CouncilView& view) {
    auto art = std::make_shared<CouncilArt>();
    const auto fail = [](const std::string& what) { return Unexpected<std::string>{"council screen: " + what}; };
    auto picture = assets.picture(kCouncilArchive, kCouncilPalette);
    if (!picture) {
        return fail(picture.error());
    }
    art->palette = (*picture)->palette;
    auto chamber = assets.sprite(kCouncilArchive, kCouncilChamber);
    if (!chamber) {
        return fail(chamber.error());
    }
    art->chamber = *chamber;
    for (std::size_t k = 0; k < view.voters.size() && k < kCouncilSeats; ++k) {
        const std::size_t race = static_cast<std::size_t>(std::clamp(view.voters[k].race, 0, 12));
        auto idle = assets.sprite(kCouncilArchive, race * 6 + kCouncilIdle + k);
        if (!idle) {
            return fail(idle.error());
        }
        art->idle[k] = *idle;
    }
    for (std::size_t side = 0; side < 2; ++side) {
        const std::size_t race = static_cast<std::size_t>(std::clamp(view.candidate_race[side], 0, 12));
        auto banner = assets.sprite(kCouncilArchive, kCouncilBanner + 2 * race + side);
        if (!banner) {
            return fail(banner.error());
        }
        art->banner[side] = *banner;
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
    art->decimal_comma = assets.language() != 0;
    for (std::size_t n = kFirstText; n <= kLastText; ++n) {
        auto m = assets.language_message(kJimArchive, n);
        if (!m) {
            return fail(m.error());
        }
        art->text.push_back(*m);
    }
    return std::shared_ptr<const CouncilArt>{std::move(art)};
}

std::vector<std::string> council_menu_rows(const CouncilArt& art, const sim::CouncilView& view, CouncilStage stage) {
    if (stage == CouncilStage::vote_menu) {
        const auto who = [&](std::size_t side) {
            return view.candidate[side] == view.human ? art.message(kJimYou) : view.candidate_leader[side];
        };
        return {who(0), who(1), art.message(kJimAbstain)};
    }
    if (stage == CouncilStage::answer_menu) {
        return {art.message(kJimAccept), art.message(kJimRefuse)};
    }
    return {};
}

void draw_council(Surface& surface, const CouncilArt& art, const sim::CouncilView& view, const CouncilState& state) {
    surface.clear_clip();
    surface.fill(0);
    if (art.palette) {
        surface.apply(*art.palette);
    }
    if (art.chamber) {
        surface.draw(*art.chamber, {0, 0});
    }
    for (std::size_t k = 0; k < view.voters.size() && k < kCouncilSeats; ++k) {
        if (art.idle[k]) {
            surface.draw(*art.idle[k], {kCouncilSeatAt[k][0], kCouncilSeatAt[k][1]});
        }
    }
    for (std::size_t side = 0; side < 2; ++side) {
        if (art.banner[side]) {
            surface.draw(*art.banner[side],
                         {kCouncilBannerAt[0] + static_cast<std::int32_t>(side) * 205, kCouncilBannerAt[1]});
        }
    }
    if (!art.fonts) {
        return;
    }
    const render::FontSet& fonts = *art.fonts;
    // The candidates' names with the votes counted for them; the total in the middle.
    const bool counted = state.stage >= CouncilStage::vote_cast && state.stage != CouncilStage::finished;
    const std::array<int, 2>& tally = counted ? state.outcome.tally : view.tally;  // with the human's vote once cast
    for (std::size_t side = 0; side < 2; ++side) {
        const std::string name =
            view.candidate[side] == view.human ? art.message(kJimYou) : view.candidate_leader[side];
        centred(surface, fonts, 30 + 70 + static_cast<std::int32_t>(side) * 421, 30,
                std::format("{}  {}", name, tally[side]));
    }
    centred(surface, fonts, 320, 30, std::format("{}", view.total));
    const std::string text = stage_text(art, view, state);
    const auto rows = council_menu_rows(art, view, state.stage);
    const MenuGeometry g = geometry(art, text, rows.size());
    const render::Rect box = g.box;
    const render::ParagraphLayout& layout = g.layout;
    render::ParagraphStyle ps;
    ps.font = kTextFont;
    ps.colours[0].fill(nearest(surface, 63, 63, 63));
    ps.outline_style = 1;
    surface.pixels().fill_rect(box, 0);
    const std::uint8_t edge = nearest(surface, 40, 30, 20);
    for (std::int32_t x = box.x; x < box.x + box.w; ++x) {
        surface.pixels().put({x, box.y}, edge);
        surface.pixels().put({x, box.y + box.h - 1}, edge);
    }
    for (std::int32_t y = box.y; y < box.y + box.h; ++y) {
        surface.pixels().put({box.x, y}, edge);
        surface.pixels().put({box.x + box.w - 1, y}, edge);
    }
    for (std::size_t i = 0; i < layout.lines.size(); ++i) {
        render::ParagraphLayout one = layout;
        one.lines = {layout.lines[i]};
        one.style.colours = ps.colours;
        render::draw_paragraph(surface.pixels(), fonts, one,
                               {box.x + 10, box.y + 8 + static_cast<std::int32_t>(i) * layout.pitch}, nullptr);
    }
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const std::int32_t y = g.first_row + static_cast<std::int32_t>(i) * kMenuRow;
        centred(surface, fonts, 320, y, rows[i], static_cast<std::int32_t>(i) == state.hover);
    }
}

CouncilScreen::CouncilScreen(sim::CouncilView view, std::shared_ptr<const CouncilArt> art, Outcome outcome, Done done)
    : view_(std::move(view)), art_(std::move(art)), outcome_(std::move(outcome)), done_(std::move(done)) {}

Transition CouncilScreen::choose(std::size_t row) {
    if (state_.stage == CouncilStage::vote_menu) {
        state_.vote = static_cast<int>(std::min<std::size_t>(row, 2));
        state_.outcome = outcome_ ? outcome_(state_.vote) : sim::CouncilOutcome{};
        state_.stage = CouncilStage::vote_cast;
        return Transition::stay();
    }
    if (state_.stage == CouncilStage::answer_menu) {
        state_.answer = row == 0 ? 0 : 1;
        state_.stage = CouncilStage::finished;
        return done_ ? done_(state_.vote, state_.answer) : Transition::pop();
    }
    return Transition::stay();
}

Transition CouncilScreen::advance() {
    switch (state_.stage) {
        case CouncilStage::opening:
            state_.stage = CouncilStage::speech;
            break;
        case CouncilStage::speech:
            state_.stage = CouncilStage::vote_menu;
            break;
        case CouncilStage::vote_cast:
            state_.stage = state_.outcome.winner >= 0 ? CouncilStage::result : CouncilStage::no_result;
            break;
        case CouncilStage::result:
            state_.stage = CouncilStage::answer_menu;
            break;
        case CouncilStage::no_result:
            state_.stage = CouncilStage::finished;
            return done_ ? done_(state_.vote, 0) : Transition::pop();
        default:
            break;
    }
    return Transition::stay();
}

Transition CouncilScreen::handle(const InputEvent& event) {
    const auto rows = council_menu_rows(*art_, view_, state_.stage);
    const bool menu = !rows.empty();
    if (event.type == InputEvent::Type::mouse_move && menu) {
        const MenuGeometry g = geometry(*art_, stage_text(*art_, view_, state_), rows.size());
        state_.hover = event.pos.y >= g.first_row ? (event.pos.y - g.first_row) / kMenuRow : -1;
        if (state_.hover >= static_cast<std::int32_t>(rows.size())) {
            state_.hover = -1;
        }
        return Transition::stay();
    }
    if (menu) {
        // A digit or a click on a row chooses; Enter takes the highlighted row (the first one by default).
        if (event.type == InputEvent::Type::key_down) {
            if (event.key == Key::enter) {
                return choose(static_cast<std::size_t>(std::max(0, state_.hover)));
            }
            if (event.key == Key::character && event.character >= '1' &&
                event.character < static_cast<char>('1' + rows.size())) {
                return choose(static_cast<std::size_t>(event.character - '1'));
            }
        }
        if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left && state_.hover >= 0) {
            return choose(static_cast<std::size_t>(state_.hover));
        }
        return Transition::stay();
    }
    const bool go = event.type == InputEvent::Type::key_down ||
                    (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left);
    return go ? advance() : Transition::stay();
}

void CouncilScreen::draw(Surface& surface) {
    draw_council(surface, *art_, view_, state_);
}

}  // namespace openmoo2::ui
