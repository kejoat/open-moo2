// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The fleets screen's texts, the lines under the small map, the ship data panel and the scrap reports.
#include "openmoo2/ui/fleets_panel.hpp"

#include <algorithm>
#include <format>

#include "openmoo2/core/log.hpp"
#include "openmoo2/render/paragraph.hpp"
#include "openmoo2/ui/battle_access.hpp"
#include "openmoo2/ui/empire_look.hpp"
#include "openmoo2/ui/leader_titles.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/ship_design_screen.hpp"

namespace openmoo2::ui {
namespace {

// Text colour sets of the panel.
using Colours = std::array<std::uint8_t, formats::kFontColourSlots>;
// The dark shade, the body and the edge colour of fonts 2 and 3.
constexpr Colours kGreen{0x6F, 0x74, 0x72, 0x74, 0x74, 0x74, 0x74, 0x74};
constexpr Colours kBright{0x72, 0x77, 0x75, 0x77, 0x77, 0x77, 0x77, 0x77};  // the destination of a ship on its way
constexpr Colours kRed{0x4B, 0x81, 0x4E, 0x81, 0x81, 0x81, 0x81, 0x81};
constexpr Colours kGrey{0x04, 0x10, 0x0C, 0x10, 0x10, 0x10, 0x10, 0x10};
constexpr Colours kMonster{0x4C, 0x4F, 0x4E, 0x4E, 0x4E, 0x4E, 0x4E, 0x4E};

// The colour ramps of the empires' text (docs/re/star-system-popup.md); the line under the map uses its own dark
// shade for empire 3.
constexpr std::array<std::uint8_t, 8> kEmpireTextBase{73, 98, 110, 32, 62, 148, 45, 85};
constexpr std::array<std::uint8_t, 8> kEmpireLineBase{73, 98, 110, 15, 62, 148, 45, 85};

// H string numbers.
constexpr std::size_t kHBlackHole = 0x21, kHOrbiting = 0x67, kHTurnTo = 0x69, kHEta = 0x6B, kHImmobile = 0x6E,
                      kHParsecTo = 0x6F, kHNoRange = 0x71, kHFlux = 0x73, kHParsecs = 0xEB;
constexpr std::size_t kHStarLeaderEta1 = 0x92, kHStarLeaderEta = 0x93, kHUnknownStar = 0x94;
constexpr std::size_t kHCrew = 0x8A, kHExtraStar = 0x68, kHAttack = 0x99, kHDefence = 0x9A, kHDestination = 0x9B,
                      kHUnknownDestination = 0x9C, kHWeapons = 0x9D, kHSpecials = 0x9E, kHNone = 0x9F;
constexpr std::size_t kHOfficerEta = 0x12F, kHFleetOf = 0x131;
constexpr std::size_t kHOutpostShips = 0x102, kHTransports = 0x104, kHColonyShips = 0x106;  // + 1 for more than one
constexpr std::size_t kEShipRank = 776;
constexpr std::size_t kNameHull = 542, kNameHullPlural = 551;
constexpr std::int32_t kMaxRank = 5;

// The data panel.
constexpr std::int32_t kPanelX = 0x12;
constexpr std::int32_t kPanelY = 0x11F;
constexpr std::int32_t kSecondColumn = 0x9B;
constexpr std::int32_t kValueColumn = 0x73;
constexpr render::Point kPortraitAt{0xF2, 0x11C};

// The line under the map.
constexpr std::int32_t kLineCentre = 0xA6;
constexpr std::int32_t kLineTop = 0xF8;
constexpr std::int32_t kLineHeight = 0x17;
constexpr std::int32_t kLineWidth = 0xBD;

// A text style, a font's height and printing with the surface's clip.
render::TextStyle make_style(std::size_t font, const Colours& colours,
                             std::optional<std::int32_t> spacing = std::nullopt, unsigned outline = 0) {
    render::TextStyle s;
    s.font = font;
    s.colours = colours;
    s.outline_style = outline;
    s.outline_colour = 0;
    s.hspace = spacing;
    return s;
}

std::int32_t face_height(const FleetsTexts& t, std::size_t font) {
    return t.fonts->faces[font].height;
}

void print(Surface& surface, const FleetsTexts& t, const render::TextStyle& style, std::int32_t x, std::int32_t y,
           std::string_view text) {
    const auto& clip = surface.clip();
    render::draw_text(surface.pixels(), *t.fonts, style, {x, y}, text, clip ? &*clip : nullptr);
}

// Paragraph centred vertically in a box.
void draw_paragraph_in(Surface& surface, const FleetsTexts& t, std::size_t font, const Colours& colours,
                       std::optional<std::int32_t> spacing, std::string_view text, const render::Rect& box,
                       bool centred, unsigned outline = 0) {
    render::ParagraphStyle style;
    style.font = font;
    style.colours[0] = colours;
    style.outline_style = 0;
    style.hspace = spacing;
    const render::ParagraphLayout layout = render::layout_paragraph(*t.fonts, style, text, box.w);
    const std::int32_t top = box.y + (box.h - layout.height()) / 2;
    const render::TextStyle ts = make_style(font, colours, spacing, outline);
    for (std::size_t i = 0; i < layout.lines.size(); ++i) {
        for (const render::ParagraphRun& run : layout.lines[i].runs) {
            const std::int32_t w = render::text_width(*t.fonts, ts, run.text);
            print(surface, t, ts, box.x + (centred ? (box.w - w) / 2 : run.x),
                  top + static_cast<std::int32_t>(i) * layout.pitch, run.text);
        }
    }
}

// The arc's word, or 360.
std::string arc_name(const FleetsTexts& t, int arc) {
    constexpr std::array<std::size_t, 4> kArcText{0, 1, 3, 2};  // the texts of the two rear arcs are stored swapped
    for (std::size_t bit = 0; bit < kArcText.size(); ++bit) {
        if (((arc >> bit) & 1) != 0) {
            return t.arcs[kArcText[bit]];
        }
    }
    return (arc & 0x10) != 0 ? "360" : "";
}

std::string signed_text(std::int32_t v) {
    return v >= 0 ? std::format("+{}", v) : std::format("{}", v);
}

// The line of one scanned star: text and colours (0x761A5).
struct StarLine {
    std::string text{};
    Colours colours = kGrey;
};

StarLine name_of_star(const Surface& surface, const FleetsTexts& t, const sim::FleetsView& view, std::size_t star) {
    const sim::PlanetsMapStar& mark = view.stars[star];
    const sim::FleetsStar& facts = view.star_facts[star];
    if (!facts.known) {
        return {t.h_string(kHUnknownStar), kGrey};
    }
    StarLine out{mark.name, kGrey};
    if (mark.home_colour >= 0 && static_cast<std::size_t>(mark.home_colour) < kAllColours) {
        const EmpireInk ink(surface.palette(), kMapEmpires, static_cast<std::size_t>(mark.home_colour));
        const std::uint8_t base = kEmpireLineBase[ink.row()];
        out.colours.fill(ink(base + 6));
        out.colours[0] = ink(base);
        out.colours[2] = ink(base + 1);
    }
    if (!facts.leader.empty()) {
        const std::string_view name{mark.name};
        const std::string_view leader{facts.leader};
        out.text = facts.leader_eta <= 0 ? std::format("{} ({})", name, leader)
                                         : t.format(facts.leader_eta == 1 ? kHStarLeaderEta1 : kHStarLeaderEta,
                                                    {name, leader, facts.leader_eta});
    }
    return out;
}

StarLine trip_line(const FleetsTexts& t, const sim::FleetsView& view, std::size_t star, const sim::MovePlan& p,
                   bool original) {
    const std::string_view name{view.stars[star].name};
    const bool explored = view.star_facts[star].explored;
    // Between stars a fleet with a navigator passes a black hole: marked as blocked, and still possible (#2024).
    if (view.stars[star].black_hole || (p.blocked && !p.ok)) {
        return {t.h_string(kHBlackHole), kGrey};
    }
    if (p.ok) {
        if (p.eta == 0) {
            return {t.format(kHOrbiting, {name}), kGreen};
        }
        const std::int32_t eta = p.eta;
        return {explored ? t.format(kHTurnTo + (eta == 1 ? 0 : 1), {eta, name})
                         : t.format(kHEta + (eta == 1 ? 0 : 1), {eta}),
                kGreen};
    }
    if (p.no_drive) {
        return {t.h_string(kHImmobile), kGrey};
    }
    if (p.out_of_range) {
        const std::int32_t gap = p.range_gap;
        if (!original && !explored && gap == 0) {  // no range at all: the fleet panel has a sentence for it (#2067)
            return {t.h_string(kHNoRange), kGrey};
        }
        return {explored ? t.format(kHParsecTo + (gap == 1 ? 0 : 1), {gap, name}) : t.format(kHParsecs, {gap}), kGrey};
    }
    return {p.refused ? t.h_string(kHFlux) : std::string{}, kGrey};
}

// The officer's portrait with name, turns until arrival and frame.
void draw_portrait(Surface& surface, const FleetsTexts& t, const sim::ShipDetails& d, const render::Sprite& portrait) {
    const std::int32_t w = portrait.size.w;
    const std::int32_t h = portrait.size.h;
    draw_paragraph_in(surface, t, 0, kGreen, std::nullopt, fleets_officer_name(t, d),
                      {kPortraitAt.x - 0x42 - 3, kPortraitAt.y + 3, 0x43, h + 1}, true);
    surface.draw(portrait, kPortraitAt);
    const bool waiting = d.officer_eta > 0;
    auto& fb = surface.pixels();
    if (waiting) {
        // Still on the way: the turns in a band over the picture, as on the leaders screen.
        constexpr Colours kEta{0x4B, 0x81, 0x4D, 0x81, 0x81, 0x81, 0x81, 0x81};
        const render::TextStyle style = make_style(2, kEta, std::nullopt, 5);
        const std::string text = t.format(kHOfficerEta, {static_cast<std::int32_t>(d.officer_eta)});
        const std::int32_t th = face_height(t, 2);
        const std::int32_t tw = render::text_width(*t.fonts, style, text);
        const std::int32_t x = kPortraitAt.x + w / 2 - tw / 2;
        const std::int32_t y = kPortraitAt.y + h / 2 - th / 2;
        print(surface, t, style, x, y, text);
        for (const auto& [row, colour] :
             {std::pair{y - 4, 0x81}, std::pair{y - 3, 0x4B}, std::pair{y + th, 0x4B}, std::pair{y + th + 1, 0x81}}) {
            fb.fill_rect({x, row, tw + 1, 1}, static_cast<std::uint8_t>(colour));
        }
    }
    // The two-pixel frame, lit from the upper right.
    const std::uint8_t base = waiting ? 0x4C : 0x3F;
    const auto shade = [base](int k) { return static_cast<std::uint8_t>(base + k); };
    const std::int32_t l = kPortraitAt.x - 2;
    const std::int32_t u = kPortraitAt.y - 2;
    const std::int32_t right = l + w + 2;  // the frame covers the picture's last column and row
    const std::int32_t bottom = u + h + 2;
    fb.fill_rect({l, u + 1, 1, bottom - u}, shade(0));
    fb.fill_rect({l, bottom, w + 3, 1}, shade(0));
    fb.fill_rect({l + 1, u + 1, 1, bottom - u - 1}, shade(1));
    fb.fill_rect({l + 1, bottom - 1, w + 1, 1}, shade(1));
    fb.fill_rect({l + 2, u + 1, w, 1}, shade(2));
    fb.fill_rect({right - 1, u + 1, 1, bottom - u - 2}, shade(2));
    fb.fill_rect({l, u, w + 3, 1}, shade(3));
    fb.fill_rect({right, u, 1, bottom - u}, shade(3));
}

// The reports of a scrapping, one box after the other.
class ScrapReports final : public Screen {
public:
    ScrapReports(std::shared_ptr<const NoticeBoxArt> box, std::shared_ptr<const render::FontSet> fonts,
                 std::vector<ScrapReport> reports)
        : box_(std::move(box)), fonts_(std::move(fonts)), reports_(std::move(reports)) {}
    [[nodiscard]] std::string_view name() const noexcept override { return "scrap-report"; }
    [[nodiscard]] bool reads_on() const noexcept override { return true; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }

    Transition handle(const InputEvent& e) override {
        if (e.type != InputEvent::Type::key_down && e.type != InputEvent::Type::mouse_down) {
            return Transition::stay();
        }
        OPENMOO2_LOG_DEBUG("ui", "scrap report {} of {} closed", shown_ + 1, reports_.size());
        return ++shown_ < reports_.size() ? Transition::stay() : Transition::pop();
    }

    void draw(Surface& surface) override {
        if (shown_ >= reports_.size()) {
            return;
        }
        draw_scrap_report(surface, *box_, *fonts_, reports_[shown_]);
    }

private:
    // Kind 2 of the original's boxes: the title in font 5 (a smaller one when it is too long), then the text.
    static void draw_scrap_report(Surface& surface, const NoticeBoxArt& art, const render::FontSet& fonts,
                                  const ScrapReport& report) {
        constexpr std::int32_t kTextX = 20, kTextY = 42, kTextWidth = 339, kTitleY = 11, kTitleRoom = 380;
        const Colours ramp = notice_text_ramp(art, surface, box_text_base(kNoticeKindBase, 0));
        render::ParagraphStyle style;
        style.font = kNoticeFont;
        style.colours[0] = ramp;
        style.outline_style = 0;
        const auto layout = render::layout_paragraph(fonts, style, report.text, kTextWidth);
        const std::int32_t height = static_cast<std::int32_t>(layout.lines.size()) * layout.pitch - 1;
        const NoticeLayout box = draw_notice_frame(surface, art, height);
        const Colours title_ramp{ramp[0], ramp[0], ramp[2], ramp[2], ramp[2], ramp[1], ramp[1], ramp[1]};
        render::TextStyle title = make_style(5, title_ramp);
        std::int32_t w = render::text_width(fonts, title, report.title);
        for (std::uint8_t font = 4; w >= kTitleRoom && font >= 3; --font) {
            title = make_style(font, title_ramp);
            w = render::text_width(fonts, title, report.title);
        }
        render::draw_text(surface.pixels(), fonts, title, {320 - w / 2, box.at.y + kTitleY}, report.title, nullptr);
        render::draw_paragraph(surface.pixels(), fonts, layout, {box.at.x + kTextX, box.at.y + kTextY}, nullptr);
    }

    std::shared_ptr<const NoticeBoxArt> box_;
    std::shared_ptr<const render::FontSet> fonts_;
    std::vector<ScrapReport> reports_;
    std::size_t shown_ = 0;
};

}  // namespace

// Texts of the player's data, empty when missing.
std::string FleetsTexts::h_string(std::size_t number) const {
    const auto s = h ? h->at(number) : Expected<std::string_view, formats::TextError>{std::string_view{}};
    return s ? std::string{*s} : std::string{};
}

std::string FleetsTexts::e_string(std::size_t number) const {
    const auto s = e ? e->at(number) : Expected<std::string_view, formats::TextError>{std::string_view{}};
    return s ? std::string{*s} : std::string{};
}

std::string FleetsTexts::tech_name(std::size_t number) const {
    return tech && number < tech->size() ? (*tech)[number] : std::string{};
}

std::string FleetsTexts::format(std::size_t h_number, std::initializer_list<FormatArg> args) const {
    return format_game_text(h_string(h_number), std::span<const FormatArg>{args.begin(), args.size()});
}

// Loads fonts and string tables; the first failure is the error.
Expected<FleetsTexts, std::string> load_fleets_texts(Assets& assets) {
    FleetsTexts t;
    std::string error;
    const auto take = [&error](auto& to, auto&& from) {
        if (from) {
            to = *from;
        } else if (error.empty()) {
            error = from.error();
        }
    };
    t.language = assets.language();
    take(t.fonts, assets.fonts());
    take(t.h, assets.h_strings());
    take(t.e, assets.e_strings());
    take(t.tech, assets.shown_tech_names());
    for (std::size_t k = 0; k < t.arcs.size(); ++k) {
        take(t.arcs[k], assets.language_message("KENTEXT.LBX", 3 + k));
    }
    // The help text of the three support ships, by ship kind.
    for (const auto& [kind, record] : {std::pair<std::size_t, std::size_t>{1, 0x29}, {2, 0xBD}, {4, 0x6D}}) {
        take(t.support[kind], assets.help_text(record));
    }
    if (!error.empty()) {
        OPENMOO2_LOG_WARN("ui", "fleets texts: not loaded: {}", error);
        return Unexpected<std::string>{error};
    }
    return t;
}

// Rank, name and title of an officer.
std::string fleets_officer_name(const FleetsTexts& t, const sim::ShipDetails& d) {
    std::string out = t.e_string(kEShipRank + std::min<std::size_t>(d.officer_level, kMaxRank)) + " " + d.officer_name;
    if (!d.officer_title.empty()) {
        out += leader_title_joiner([&t](std::size_t number) { return t.h_string(number); }, d.officer, d.officer_title,
                                   t.language) +
               d.officer_title;
    }
    return out;
}

std::string fleets_trip_words(const FleetsTexts& texts, const sim::FleetsView& view, std::size_t star,
                              const sim::MovePlan& plan, bool original) {
    return trip_line(texts, view, star, plan, original).text;
}

// The line under the map for a star: its name, or what the trip there takes.
void draw_fleets_star_line(Surface& surface, const FleetsTexts& t, const sim::FleetsView& view, std::size_t star,
                           const std::optional<sim::MovePlan>& plan, bool original) {
    if (star >= view.stars.size() || star >= view.star_facts.size()) {
        return;
    }
    const StarLine line = plan ? trip_line(t, view, star, *plan, original) : name_of_star(surface, t, view, star);
    // Font 3, squeezed before the smaller font 2 is taken.
    render::TextStyle style = make_style(3, line.colours, 2);
    for (const auto& [font, spacing] : {std::pair<std::size_t, std::int32_t>{3, 2}, {3, 1}, {2, 2}, {2, 1}}) {
        style.font = font;
        style.hspace = spacing;
        if (render::text_width(*t.fonts, style, line.text) < kLineWidth) {
            break;
        }
    }
    const std::int32_t w = render::text_width(*t.fonts, style, line.text);
    print(surface, t, style, kLineCentre - w / 2 + 3, kLineTop + (kLineHeight - face_height(t, style.font)) / 2,
          line.text);
}

// The line for a fleet icon: owner and ship counts.
void draw_fleets_icon_line(Surface& surface, const FleetsTexts& t, const sim::FleetsView& view, std::size_t icon,
                           render::Rect box) {
    if (icon >= view.icons.size()) {
        return;
    }
    const sim::FleetSight& f = view.icons[icon];
    if (f.owner >= view.race_names.size()) {
        const std::string text = upper_utf8(f.head_name);
        const render::TextStyle style = make_style(4, kMonster, std::nullopt, 4);
        print(surface, t, style, box.x + 0x66 - render::text_width(*t.fonts, style, text) / 2, box.y + 5, text);
        return;
    }
    std::string text = upper_utf8(t.format(kHFleetOf, {std::string_view{view.race_names[f.owner]}}));
    const auto add = [&](std::size_t number, std::int32_t count) {
        if (count > 0) {
            text += t.format(number + (count == 1 ? 0 : 1), {count});
        }
    };
    add(kHOutpostShips, f.counts.outpost_ships);
    add(kHTransports, f.counts.transports);
    add(kHColonyShips, f.counts.colony_ships);
    for (std::size_t k = 0; k < f.counts.by_hull.size(); ++k) {
        if (const std::int32_t n = f.counts.by_hull[k]; n > 0) {
            text += std::format("{} {}, ", n, t.tech_name((n == 1 ? kNameHull : kNameHullPlural) + k));
        }
    }
    if (text.size() > 2) {
        text.resize(text.size() - 2);
    }
    // The empire's own colour; the pictures of the new colours are no rows of the table.
    const auto old = static_cast<std::uint8_t>(f.picture % kEmpireTextBase.size());
    const EmpireInk ink(surface.palette(), kMapEmpires, sim::picture_colour(f.picture).value_or(old));
    const std::uint8_t base = kEmpireTextBase[ink.row()];
    Colours colours;
    colours.fill(ink(base + 7));
    colours[0] = ink(base);
    std::size_t font = 1;
    render::ParagraphStyle style;
    style.font = font;
    style.hspace = 1;
    if (render::layout_paragraph(*t.fonts, style, text, box.w).height() > box.h) {
        font = 0;
    }
    draw_paragraph_in(surface, t, font, colours, 1, text, {box.x, box.y, box.w, kLineHeight}, true, 4);
}

// The data panel of one ship.
void draw_fleets_ship_panel(Surface& surface, const FleetsTexts& t, const sim::FleetsView& view,
                            const sim::FleetsShip& ship, const render::Sprite* portrait, std::int32_t taller) {
    surface.set_clip({0xF, 0x11A, 0x140, 0x1D1 + taller});
    if (ship.kind != 0) {
        const std::string& text = t.support[std::min<std::size_t>(ship.kind, t.support.size() - 1)];
        draw_paragraph_in(surface, t, 3, kGreen, std::nullopt, text, {kPanelX, 0x11A, 0x12B, 0xB7 + taller}, false);
        surface.clear_clip();
        return;
    }
    if (!ship.details) {
        surface.clear_clip();
        return;
    }
    const sim::ShipDetails& d = *ship.details;
    const render::TextStyle body = make_style(2, kGreen, 1);
    const std::int32_t step = face_height(t, 2) + 2;
    const auto width = [&](std::string_view s) { return render::text_width(*t.fonts, body, s); };
    print(surface, t, make_style(3, kGreen), kPanelX, kPanelY, ship.name);
    std::int32_t y = kPanelY + step;
    print(surface, t, body, kPanelX, y, std::format("{} ({} EP)", t.h_string(kHCrew + d.crew), d.experience));
    y += step;
    print(surface, t, body, kPanelX, y, t.tech_name(kDesignNameShield + d.shield));
    y += step;
    const bool officer = d.officer >= 0 && portrait != nullptr;
    print(surface, t, body, kPanelX, y, t.h_string(kHAttack));
    const std::string attack = signed_text(d.attack);
    print(surface, t, body, kPanelX + kValueColumn + 1 - width(attack), y, attack);
    // The defence stands beside the attack, with an officer's picture there under it.
    const std::string label = t.h_string(kHDefence);
    std::int32_t defence_x = kPanelX + kSecondColumn;
    std::int32_t value_x = defence_x + (width(label) + kSecondColumn >= 0x10E ? width(label) : kValueColumn);
    if (officer) {
        y += step;
        defence_x = kPanelX;
        value_x = kPanelX + std::max(width(label), kValueColumn);
    }
    print(surface, t, body, defence_x, y, label);
    print(surface, t, body, value_x, y, signed_text(d.defence));
    y += step;
    render::TextStyle heading = body;
    if (d.to_extra_star || d.destination >= 0) {
        std::string text = t.h_string(d.to_extra_star ? kHExtraStar : kHUnknownDestination);
        const auto star = static_cast<std::size_t>(std::max<std::int16_t>(d.destination, 0));
        if (!d.to_extra_star && star < view.star_facts.size() && view.star_facts[star].known) {
            text = t.format(kHDestination, {std::string_view{view.stars[star].name}});
        }
        print(surface, t, make_style(2, kBright), kPanelX, y, text);
        heading.hspace.reset();  // the original leaves the destination's wider letter spacing on for the two headings
    }
    y += step;
    print(surface, t, heading, kPanelX, y, t.h_string(kHWeapons));
    print(surface, t, heading, kPanelX + kSecondColumn, y, t.h_string(kHSpecials));
    y += step - 1;

    const render::TextStyle small = make_style(1, kGreen, 1);
    const std::int32_t small_step = face_height(t, 1) + 1;
    std::int32_t row = y;
    for (const auto& w : d.weapons) {
        const std::size_t name = (w.count == 1 ? kDesignNameWeapon : kDesignNameWeaponPlural) + w.id;
        print(surface, t, small, kPanelX + 5, row,
              std::format("{} {} ({})", w.count, t.tech_name(name), arc_name(t, w.arc)));
        row += small_step;
    }
    if (d.weapons.empty()) {
        print(surface, t, small, kPanelX + 5, row, t.h_string(kHNone));
    }
    row = y;
    for (const auto& s : d.specials) {
        render::TextStyle special = make_style(1, s.damaged ? kRed : kGreen, 1);
        if (s.damaged) {  // with the accessibility switches a cross before it, and orange
            access_battle_text(surface, special, false, false);
            draw_battle_mark(surface, {kPanelX + 0xAA - kBattleMarkSize - 2, row + 1}, BattleMark::out,
                             special.colours[1]);
        }
        print(surface, t, special, kPanelX + 0xAA, row, t.tech_name(kDesignNameSpecial + s.id));
        row += small_step;
    }
    if (d.specials.empty()) {
        print(surface, t, small, kPanelX + 0xAA, row, t.h_string(kHNone));
    }
    if (officer) {
        draw_portrait(surface, t, d, *portrait);
    }
    surface.clear_clip();
}

// The screen that shows the reports.
std::unique_ptr<Screen> make_scrap_reports(std::shared_ptr<const NoticeBoxArt> box,
                                           std::shared_ptr<const render::FontSet> fonts,
                                           std::vector<ScrapReport> reports) {
    return std::make_unique<ScrapReports>(std::move(box), std::move(fonts), std::move(reports));
}

}  // namespace openmoo2::ui
