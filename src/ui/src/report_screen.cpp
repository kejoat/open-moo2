// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/report_screen.hpp"

#include <algorithm>
#include <format>
#include <iterator>

#include "openmoo2/core/log.hpp"
#include "openmoo2/render/paragraph.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/empire_look.hpp"
#include "openmoo2/ui/wrapped_text.hpp"

namespace openmoo2::ui {
namespace {

// The screen's archives, text numbers, places and frame colours.
constexpr std::string_view kReportArchive = "RACERPRT.LBX";
constexpr std::int32_t kPlateWidth = 164;  // of the texts on the plates of the left side
constexpr std::string_view kRacesArchive = "RACES.LBX";
constexpr std::size_t kEStringPersonality = 616;  // + personality 0..6
constexpr std::size_t kEStringObjective = 623;    // + objective 0..5
constexpr std::size_t kMsgHeader = 6;             // BILLTEXT messages
constexpr std::size_t kMsgNoSpies = 28, kMsgSpies = 0x4A, kMsgOneSpy = 0x4B;
constexpr unsigned char kNumberCode = 0x82;  // stands for the number in kMsgSpies
constexpr std::size_t kMsgNoAllies = 29;
constexpr std::size_t kMsgNoWars = 30;
constexpr std::size_t kMsgAlliances = 31;
constexpr std::size_t kMsgWars = 32;

constexpr std::size_t kLitArrow = 4;                       // up, then down: RACERPRT.LBX, there is more that way
constexpr std::size_t kSpyIcon = 46;                       // + race 0..12, of RACES.LBX
constexpr render::Point kSpyIconsAt{24, 216};              // the first icon; the row is as wide as the plate
constexpr std::int32_t kSpiesCentre = 106, kSpiesY = 222;  // of the words, which stand over the icons

constexpr std::int32_t kPortraitX = 70;
constexpr std::int32_t kPortraitY = 28;
constexpr std::array<std::int32_t, kReportTabs> kTabX{216, 318, 373, 438};
constexpr std::int32_t kTabY = 427;
constexpr render::Rect kReturnField{534, 433, 106, 47};

constexpr std::array<std::uint8_t, 8> kFrameOuter{67, 139, 147, 38, 61, 95, 106, 47};
constexpr std::array<std::uint8_t, 8> kFrameInner{70, 138, 149, 35, 59, 96, 110, 49};

// The list (docs/re/diplomacy-report.md "The list", verified on captures): its first group at y 64, a heading line of
// 16 pixels, 13 per entry, a gap of 6, headings at x 223 and entries at x 233; the page ends at y 409.
constexpr std::int32_t kListX = 223;
constexpr std::int32_t kListTop = 64;
constexpr std::int32_t kListBottom = 409;
constexpr std::int32_t kHeadingHeight = 16;
constexpr std::int32_t kEntryPitch = 13;
constexpr std::int32_t kGroupGap = 6;
constexpr std::int32_t kEntryIndent = 10;
constexpr std::int32_t kFieldAbove = 2;
constexpr std::int32_t kHeadingGap = 19;   // 187 pixels for a heading in the original's column (0x10A3AD)
constexpr std::int32_t kEntryRight = 400;  // the right edge of an entry's click field
constexpr std::size_t kHeadingFont = 3;
constexpr std::size_t kEntryFont = 2;
constexpr std::size_t kNameFont = 4;
constexpr std::size_t kDescriptionFont = 2;
constexpr std::uint8_t kSelectedColour = 191;  // the chosen heading, entry and the tree mark (its palette entry pulses)
constexpr render::Rect kArrowUp{410, 65, 13, 15};
constexpr render::Rect kArrowDown{410, 395, 13, 15};
constexpr render::Point kPictureAt{433, 115};
constexpr std::size_t kFirstAppName = 83;  // TECHNAME: application a is string 83 + a

// The list of allies and enemies in the lower left box; its arrows are those of the technology lists.
constexpr render::Rect kRelationsBox{25, 291, 164, 170};
constexpr std::int32_t kRelationsCentre = 107, kRelationWidth = 132, kRelationPitch = 14;
constexpr std::size_t kRelationFont = 3;
constexpr render::Point kRelationArrow{178, 5};  // column, rows from the edge of the box

using Colours = std::array<std::uint8_t, formats::kFontColourSlots>;

// The three colour tables of the list texts (palette indices per glyph slot).
constexpr Colours kNormalColours{178, 185, 183, 182, 184, 185, 185, 186};
constexpr Colours kChosenColours{178, 191, 183, 185, 187, 188, 191, 191};
constexpr Colours kUnknownColours{178, 190, 183, 185, 187, 188, 189, 189};

// Slot 0 of the glyphs is the grey of the plates (index 20), the others two greens.
Colours green() {
    Colours c;
    c.fill(185);
    c[0] = 20;
    c[2] = 184;
    return c;
}

// A text style in the greens of the plates.
render::TextStyle style_of(std::size_t font) {
    render::TextStyle s;
    s.font = font;
    s.colours = green();
    return s;
}

// A text block of centred lines, the block centred vertically on `centre_y`; it wraps at `width` and is squeezed to
// `height`.
void print_block(Surface& surface, const render::FontSet& fonts, std::size_t font, std::int32_t centre_x,
                 std::int32_t centre_y, std::int32_t width, std::int32_t height, const std::string& text) {
    render::ParagraphStyle ps;
    ps.font = font;
    ps.colours[0] = green();
    ps.outline_style = 0;
    const auto layout = render::squeeze_paragraph(fonts, ps, text, width, height);
    render::TextStyle shown_style = style_of(layout.style.font);
    shown_style.hspace = layout.style.hspace;
    const std::int32_t top = centre_y - (layout.height() + 1) / 2;
    for (std::size_t i = 0; i < layout.lines.size(); ++i) {
        render::ParagraphLayout one = layout;
        one.lines = {layout.lines[i]};
        std::int32_t w = 0;
        for (const auto& run : layout.lines[i].runs) {
            std::string_view shown = run.text;
            while (!shown.empty() && shown.back() == ' ') {
                shown.remove_suffix(1);  // the blank at the break does not count for the centring
            }
            w += render::text_width(fonts, shown_style, shown);
        }
        render::draw_paragraph(surface.pixels(), fonts, one,
                               {centre_x - w / 2, top + static_cast<std::int32_t>(i) * layout.pitch}, nullptr);
    }
}

// A text style of the list with one of its colour tables.
render::TextStyle list_style(std::size_t font, const Colours& colours) {
    render::TextStyle s;
    s.font = font;
    s.colours = colours;
    return s;
}

// The line from the group heading down to the chosen entry, with an arrow head.
void draw_tree_mark(Surface& surface, std::int32_t left, std::int32_t group_y, std::int32_t entry_y) {
    auto& fb = surface.pixels();
    const std::int32_t tip_y = entry_y + 6;
    for (std::int32_t y = group_y + 13; y <= tip_y; ++y) {
        fb.put({left + 2, y}, kSelectedColour);
    }
    for (std::int32_t x = left + 2; x <= left + 8; ++x) {
        fb.put({x, tip_y}, kSelectedColour);
    }
    for (std::int32_t d = 1; d <= 3; ++d) {  // the arrow head
        fb.put({left + 8 - d, tip_y - d}, kSelectedColour);
        fb.put({left + 8 - d, tip_y + d}, kSelectedColour);
    }
}

// The fill behind the holes of the screen's picture (verified on the captures of three saves): the right half is a
// scanline texture of the greens 178 and 179 (a bright row, then two dark ones), and the list box, the name band and
// the description box are bands of 177 with a dark edge 176 on the right, two rows on, one row off, with rounded
// corners.
void draw_panel_fill(Surface& surface, const TechnologyPlaces& places) {
    auto& fb = surface.pixels();
    for (std::int32_t y = 23; y < 463 + places.down; ++y) {
        const std::uint8_t row = (y - 23) % 3 == 0 ? 178 : 179;
        for (std::int32_t x = 212; x < surface.width(); ++x) {
            fb.put({x, y}, row);
        }
    }
    const auto box = [&](std::int32_t left, std::int32_t right, std::int32_t top, std::int32_t bottom) {
        for (std::int32_t y = top - 1; y <= bottom; ++y) {
            const bool band = y >= top && (y - 61) % 3 != 2;  // every third row shows the texture
            const std::int32_t inset = (y <= top + 1 || y >= bottom - 2) ? 2 : 0;
            if (band) {
                for (std::int32_t x = left + inset; x <= right - inset; ++x) {
                    fb.put({x, y}, 177);
                }
            }
            fb.put({right + 1 - inset, y}, band ? 176 : 178);  // the dark edge on the right, the left one is 178 / 180
            fb.put({left - 1 + inset, y}, band ? 178 : 180);
        }
    };
    const std::int32_t left = 434 + places.list;
    const std::int32_t right = 611 + places.extra;
    box(219, 424 + places.list, 61, 413 + places.down);  // the list
    box(left, right, 61, 104);                           // the name of the technology
    box(left, right, 115, 254);                          // its picture (black over it while one is shown)
    box(left, right, 265, 413 + places.down);            // its description
}

// The line about the empire's spies at the viewer: an icon for each, side by side until the row is full and closer
// together then, and the words over them. With icons the words are smaller.
void draw_spies(Surface& surface, const ReportArt& art, std::int32_t spies) {
    if (art.spy_icon) {
        const std::int32_t width = art.spy_icon->size.w;
        const std::int32_t step = spies > 1 ? std::clamp((kPlateWidth - width) / (spies - 1), 0, width) : 0;
        for (std::int32_t i = 0; i < spies; ++i) {
            surface.draw(*art.spy_icon, {kSpyIconsAt.x + i * step, kSpyIconsAt.y});
        }
    }
    if (!art.fonts) {
        return;
    }
    // The words stay one line: they are squeezed (0x10ABDE).
    const render::FontSet& fonts = *art.fonts;
    const render::TextStyle style = style_of(spies > 0 ? 2 : 3);
    const render::TextStyle squeezed = render::squeezed_style(fonts, style, art.spies, kPlateWidth);
    render::draw_squeezed_text(surface.pixels(), fonts, style,
                               {kSpiesCentre - render::text_width(fonts, squeezed, art.spies) / 2, kSpiesY}, art.spies,
                               kPlateWidth);
}

// The two-line frame in the race's colour round the portrait.
void draw_frame(Surface& surface, std::int32_t x, std::int32_t y, std::size_t colour) {
    auto& fb = surface.pixels();
    const auto ring = [&](std::int32_t inset, std::uint8_t value) {
        for (std::int32_t i = inset; i < 76 - inset; ++i) {
            fb.put({x + i, y + inset}, value);
            fb.put({x + i, y + 87 - inset}, value);
        }
        for (std::int32_t j = inset; j < 88 - inset; ++j) {
            fb.put({x + inset, y + j}, value);
            fb.put({x + 75 - inset, y + j}, value);
        }
    };
    const EmpireInk ink(surface.palette(), kReportEmpires, colour);
    ring(0, ink(kFrameOuter[ink.row()]));
    ring(1, ink(kFrameInner[ink.row()]));
}

}  // namespace

ReportPaging page_report_groups(const std::vector<std::size_t>& entry_counts, std::int32_t down) {
    ReportPaging out;
    std::int32_t y = kListTop;
    for (const std::size_t n : entry_counts) {
        const std::int32_t height = kHeadingHeight + kEntryPitch * static_cast<std::int32_t>(n) + kGroupGap;
        if (y + height > kListBottom + down && !out.groups.empty()) {
            ++out.pages;
            y = kListTop;
        }
        out.groups.push_back({out.pages, y});
        y += height;
    }
    return out;
}

namespace {
// Entries per group, for paging.
std::vector<std::size_t> counts_of(const std::vector<ReportListGroup>& groups) {
    std::vector<std::size_t> counts;
    for (const ReportListGroup& g : groups) {
        counts.push_back(g.entries.size());
    }
    return counts;
}
}  // namespace

std::optional<std::pair<std::size_t, std::size_t>> chosen_entry(const ReportArt& art, const ReportState& state,
                                                                std::size_t tab) {
    const auto& groups = art.lists[tab];
    std::size_t total = 0;
    for (const ReportListGroup& g : groups) {
        total += g.entries.size();
    }
    if (total == 0) {
        return std::nullopt;
    }
    std::size_t want = state.chosen[tab] < 0 ? 0 : std::min(static_cast<std::size_t>(state.chosen[tab]), total - 1);
    for (std::size_t g = 0; g < groups.size(); ++g) {
        if (want < groups[g].entries.size()) {
            return std::pair{g, want};
        }
        want -= groups[g].entries.size();
    }
    return std::nullopt;
}

std::vector<ReportEntryPlace> entry_places(const ReportArt& art, const ReportState& state) {
    const auto& groups = art.lists[state.tab];
    const ReportPaging paging = page_report_groups(counts_of(groups), state.places.down);
    std::vector<ReportEntryPlace> out;
    for (std::size_t g = 0; g < groups.size(); ++g) {
        const ReportGroupPlace& place = paging.groups[g];
        const std::int32_t x = kListX + kEntryIndent + state.places.column_x(state.places.column_of(place.page));
        for (std::size_t i = 0; i < groups[g].entries.size(); ++i) {
            out.push_back({state.places.shown_page(place.page),
                           {x, place.y + kHeadingHeight + static_cast<std::int32_t>(i) * kEntryPitch,
                            kEntryRight - kListX - kEntryIndent, kEntryPitch},
                           i == 0});
        }
    }
    return out;
}

int entry_at(const ReportArt& art, const ReportState& state, render::Point pos) {
    const std::vector<ReportEntryPlace> all = entry_places(art, state);
    // The original's table of fields: from two rows above the entry's text; the first one of a group with its heading.
    const auto field = [](const ReportEntryPlace& e) {
        const std::int32_t up = e.first ? kHeadingHeight : kFieldAbove;
        return render::Rect{e.field.x - kEntryIndent, e.field.y - up, kEntryRight - kListX + 1,
                            kEntryPitch - kFieldAbove + up};
    };
    const auto found = std::ranges::find_if(
        all, [&](const ReportEntryPlace& e) { return e.page == state.page[state.tab] && field(e).contains(pos); });
    return found == all.end() ? -1 : static_cast<int>(found - all.begin());
}

std::string load_technology_lists(Assets& assets, const std::array<std::vector<sim::ReportGroup>, kReportTabs>& tabs,
                                  const std::array<bool, 256>& viewer_knows, ReportArt& art) {
    std::string error;
    const auto keep = [&](const std::string& e) {
        if (error.empty()) {
            error = e;
        }
    };
    // The grid behind the pictures and the names of all applications.
    if (auto grid = assets.sprite("APP_PICS.LBX", 0)) {
        art.grid = *grid;
    } else {
        keep(grid.error());
    }
    auto names = assets.shown_tech_names();
    if (!names) {
        return names.error();
    }
    // Per tab the groups: heading, and per application name, help text, palette and picture.
    for (std::size_t t = 0; t < kReportTabs; ++t) {
        for (const sim::ReportGroup& group : tabs[t]) {
            ReportListGroup out;
            if (auto heading = assets.language_message("BILLTEX2.LBX", group.heading)) {
                out.heading = *heading;
            } else {
                keep(heading.error());
            }
            for (const std::uint8_t app : group.techs) {
                ReportEntry entry;
                entry.app = app;
                entry.viewer_knows = viewer_knows[app];
                if (kFirstAppName + app < (*names)->size()) {
                    entry.name = (**names)[kFirstAppName + app];
                } else {
                    keep(std::format("TECHNAME.LBX has {} names, name {} is missing", (*names)->size(),
                                     kFirstAppName + app));
                }
                if (auto help = assets.help_text(app)) {
                    entry.help = *help;
                    entry.own_help = assets.own_help(app).has_value();
                } else {
                    OPENMOO2_LOG_WARN("ui", "report screen: no help text of application {}: {}", app, help.error());
                }
                if (auto picture = assets.picture("APP_PICS.LBX", app)) {
                    entry.palette = (*picture)->palette;
                } else {
                    OPENMOO2_LOG_WARN("ui", "report screen: no palette of application {}: {}", app, picture.error());
                }
                if (auto sprite = assets.sprite("APP_PICS.LBX", app)) {
                    entry.picture = *sprite;
                } else {
                    OPENMOO2_LOG_WARN("ui", "report screen: no picture of application {}: {}", app, sprite.error());
                }
                out.entries.push_back(std::move(entry));
            }
            art.lists[t].push_back(std::move(out));
        }
    }
    return error;
}

Expected<std::shared_ptr<const ReportArt>, std::string> load_report_art(Assets& assets, const sim::ReportView& view) {
    auto art = std::make_shared<ReportArt>();
    const auto fail = [](const std::string& what) {
        return Unexpected<std::string>{std::format("report screen: {}", what)};
    };
    // The screen's palette.
    if (auto picture = assets.picture(kReportArchive, 0)) {
        art->palette = (*picture)->palette;
    } else {
        return fail(picture.error());
    }
    const auto load = [&](std::string_view archive, std::size_t entry,
                          std::size_t frame = 0) -> Expected<std::shared_ptr<const render::Sprite>, std::string> {
        return assets.sprite(archive, entry, frame);
    };
    // Loaders of single pictures; the first error is kept.
    const auto set = [&](std::shared_ptr<const render::Sprite>& target, std::string_view archive, std::size_t entry,
                         std::size_t frame = 0) -> std::string {
        auto s = load(archive, entry, frame);
        if (!s) {
            return s.error();
        }
        target = *s;
        return {};
    };
    std::string error;
    const auto keep = [&](const std::string& e) {
        if (error.empty()) {
            error = e;
        }
    };
    // Background, race portrait, arrows and the two pictures of every tab.
    keep(set(art->background, kReportArchive, 0));
    keep(set(art->portrait, kRacesArchive, 32 + std::min<std::size_t>(view.race, 13)));
    if (view.active_spies > 0) {
        keep(set(art->spy_icon, kRacesArchive, kSpyIcon + std::min<std::size_t>(view.race, 12)));
    }
    keep(set(art->arrow_up, kReportArchive, 2));
    keep(set(art->arrow_down, kReportArchive, 3));
    for (std::size_t a = 0; a < art->arrow_buttons.size(); ++a) {
        keep(set(art->arrow_buttons.at(a), kReportArchive, kLitArrow + a));
    }
    art->return_pressed = pressed_picture(assets, kReportArchive, 1);
    for (std::size_t t = 0; t < kReportTabs; ++t) {
        for (std::size_t f = 0; f < 2; ++f) {
            keep(set(art->tabs[t][f], kReportArchive, 6 + t, f));
        }
    }
    if (!error.empty()) {
        return fail(error);
    }
    if (auto fonts = assets.fonts()) {
        art->fonts = *fonts;
    } else {
        return fail(fonts.error());
    }
    // Fonts and messages.
    const auto message = [&](std::size_t number) -> std::string {
        auto m = assets.language_message("BILLTEXT.LBX", number);
        if (!m) {
            keep(m.error());
            return {};
        }
        return *m;
    };
    art->header = message(kMsgHeader);
    const std::size_t some_spies = view.active_spies == 1 ? kMsgOneSpy : kMsgSpies;
    for (const char c : message(view.active_spies == 0 ? kMsgNoSpies : some_spies)) {
        art->spies +=
            static_cast<unsigned char>(c) == kNumberCode ? std::to_string(view.active_spies) : std::string(1, c);
    }
    auto estrings = assets.e_strings();
    if (!estrings) {
        return fail(estrings.error());
    }
    const auto estring = [&](std::size_t n) -> std::string {
        auto s = (*estrings)->at(n);
        return s ? std::string{*s} : std::string{};
    };
    // The title: the first word (kEStringPersonality) and the second (kEStringObjective); the human player has only the
    // first.
    art->title = estring(kEStringPersonality + std::min<std::size_t>(view.personality, 6));
    if (view.objective != 100) {
        art->title += "\r" + estring(kEStringObjective + std::min<std::size_t>(view.objective, 5));
    }
    // The alliances and wars block: a label, the races (their names in the empires' records, one per line) or the
    // "none" word, an empty line between.
    const auto races = [&](const std::vector<std::string>& list, const std::string& none) {
        if (list.empty()) {
            return none;
        }
        std::string out;
        for (const std::string& name : list) {
            out += (out.empty() ? "" : "\r") + name;
        }
        return out;
    };
    art->allies = message(kMsgAlliances) + "\r" + races(view.allies, message(kMsgNoAllies)) + "\r\r" +
                  message(kMsgWars) + "\r" + races(view.wars, message(kMsgNoWars));
    if (view.allies.size() + view.wars.size() > kReportNames) {
        for (std::size_t a = 0; a < art->relation_arrows.size(); ++a) {
            keep(set(art->relation_arrows.at(a), kReportArchive, kLitArrow + a));
        }
        const auto add = [&](std::size_t label, const std::vector<std::string>& names, std::size_t none) {
            art->relations.push_back(message(label));
            art->relations.insert(art->relations.end(), names.begin(), names.end());
            if (names.empty()) {
                art->relations.push_back(message(none));
            }
        };
        add(kMsgAlliances, view.allies, kMsgNoAllies);
        art->relations.emplace_back();
        add(kMsgWars, view.wars, kMsgNoWars);
    }
    set_released_tabs(*art, *art->background);
    keep(load_technology_lists(assets, view.tabs, view.viewer_knows, *art));
    if (!error.empty()) {
        return fail(error);
    }
    return std::shared_ptr<const ReportArt>{std::move(art)};
}

namespace {
// The description under the picture. The Remake's own words are longer than the data's: they are set smaller until the
// box holds them (#2576). The data's stand as the original sets them.
void draw_description(Surface& surface, const render::FontSet& fonts, const ReportEntry& entry,
                      const TechnologyPlaces& places) {
    constexpr std::int32_t kTop = 268, kBottom = 413;
    render::ParagraphStyle style;
    style.font = kDescriptionFont;
    style.colours.fill(kNormalColours);
    style.outline_style = 0;
    const std::int32_t width = 173 + places.details();
    const render::ParagraphLayout layout =
        entry.own_help ? render::squeeze_paragraph(fonts, style, entry.help, width, kBottom - kTop + places.down)
                       : render::layout_paragraph(fonts, style, entry.help, width);
    render::draw_paragraph(surface.pixels(), fonts, layout, {436 + places.list, kTop}, nullptr);
}

// The groups of the shown page, then the chosen entry's picture, name and description.
void draw_report_list(Surface& surface, const ReportArt& art, const ReportState& state) {
    const render::FontSet& fonts = *art.fonts;
    const auto& groups = art.lists[state.tab];
    const auto chosen = chosen_entry(art, state, state.tab);
    const ReportPaging paging = page_report_groups(counts_of(groups), state.places.down);
    auto& fb = surface.pixels();
    const std::int32_t heading_width = state.places.column_x(1) - kHeadingGap;
    for (std::size_t g = 0; g < groups.size(); ++g) {
        const ReportGroupPlace& place = paging.groups[g];
        if (state.places.shown_page(place.page) != state.page[state.tab]) {
            continue;
        }
        const std::int32_t left = kListX + state.places.column_x(state.places.column_of(place.page));
        const bool group_chosen = chosen && chosen->first == g;
        render::draw_squeezed_text(fb, fonts, list_style(kHeadingFont, group_chosen ? kChosenColours : kNormalColours),
                                   {left, place.y}, groups[g].heading, heading_width);
        for (std::size_t i = 0; i < groups[g].entries.size(); ++i) {
            const ReportEntry& e = groups[g].entries[i];
            const bool is_chosen = group_chosen && chosen->second == i;
            const Colours& colours = is_chosen ? kChosenColours : (e.viewer_knows ? kNormalColours : kUnknownColours);
            const std::int32_t y = place.y + kHeadingHeight + static_cast<std::int32_t>(i) * kEntryPitch;
            const render::TextStyle entry_style = list_style(kEntryFont, colours);
            render::draw_text(fb, fonts, entry_style, {left + kEntryIndent, y}, e.name, nullptr);
            if (access_signs() && !e.viewer_knows) {  // the brighter ones, with the sign of the technology tree
                render::draw_text(fb, fonts, entry_style,
                                  {left + kEntryIndent + render::text_width(fonts, entry_style, e.name) + 5, y}, "(-)",
                                  nullptr);
            }
            if (is_chosen) {
                draw_tree_mark(surface, left, place.y, y);
            }
        }
    }
    if (!chosen) {
        return;
    }
    const ReportEntry& e = groups[chosen->first].entries[chosen->second];
    if (e.palette) {
        surface.apply(*e.palette);
    }
    // The picture keeps its size and stands in the middle of its box.
    const render::Point picture_at{kPictureAt.x + state.places.list + state.places.details() / 2, kPictureAt.y};
    for (std::int32_t y = 0; y < 139; ++y) {  // black behind the grid's lines
        for (std::int32_t x = 0; x < 180; ++x) {
            fb.put({picture_at.x + x, picture_at.y + y}, 0);
        }
    }
    if (art.grid) {
        surface.draw(*art.grid, picture_at);
    }
    if (e.picture) {
        surface.draw(*e.picture, picture_at);
    }
    const render::TextStyle name_style = list_style(kNameFont, kNormalColours);
    const std::int32_t name_width = 178 + state.places.details();
    render::ParagraphStyle name_lines;
    name_lines.font = kNameFont;
    name_lines.outline_style = 0;
    const render::ParagraphLayout layout = render::layout_paragraph(fonts, name_lines, e.name, name_width);
    std::int32_t y = 72;
    for (const render::ParagraphLine& line : layout.lines) {  // a long name takes two lines
        std::string words = line.runs.empty() ? std::string{} : line.runs.front().text;
        words.erase(words.find_last_not_of(' ') + 1);
        const std::int32_t width = render::text_width(fonts, name_style, words);
        render::draw_text(fb, fonts, name_style, {434 + state.places.list + (name_width - width + 1) / 2, y}, words,
                          nullptr);
        y += layout.pitch;
    }
    draw_description(surface, fonts, e, state.places);
}

}  // namespace

void draw_technology_lists(Surface& surface, const ReportArt& art, const ReportState& state) {
    const auto draw = [&](const std::shared_ptr<const render::Sprite>& s, render::Point at) {
        if (s) {
            surface.draw(*s, at);
        }
    };
    const render::Point up{kArrowUp.x + state.places.list, kArrowUp.y};
    const render::Point down{kArrowDown.x + state.places.list, kArrowDown.y + state.places.down};
    draw(art.arrow_up, up);
    draw(art.arrow_down, down);
    if (state.page[state.tab] > 1) {
        draw(art.arrow_buttons[0], up);
    }
    if (state.page[state.tab] <
        state.places.shown_page(page_report_groups(counts_of(art.lists[state.tab]), state.places.down).pages)) {
        draw(art.arrow_buttons[1], down);
    }
    for (std::size_t t = 0; t < kReportTabs; ++t) {
        draw(art.tabs[t][t == state.tab ? 1 : 0], {kTabX[t], kTabY + state.places.down});
    }
    draw_report_list(surface, art, state);
}

void place_technology_lists(const ReportArt& art, ReportState& state, render::Size canvas) {
    const std::int32_t down = std::max(canvas.h, kScreenSize.h) - kScreenSize.h;
    int pages = 1;
    for (const auto& groups : art.lists) {
        pages = std::max(pages, page_report_groups(counts_of(groups), down).pages);
    }
    const TechnologyPlaces before = state.places;
    state.places = TechnologyPlaces::for_canvas(canvas, pages);
    const bool other_pages = before.columns != state.places.columns || before.down != down;
    for (std::size_t t = 0; t < kReportTabs && other_pages; ++t) {
        const auto chosen = chosen_entry(art, state, t);
        state.page[t] =
            chosen
                ? state.places.shown_page(page_report_groups(counts_of(art.lists[t]), down).groups[chosen->first].page)
                : 1;
    }
}

void turn_technology_page(const ReportArt& art, ReportState& state, int step) {
    int& page = state.page[state.tab];
    const std::vector<std::size_t> counts = counts_of(art.lists[state.tab]);
    const ReportPaging paging = page_report_groups(counts, state.places.down);
    if (page + step < 1 || page + step > state.places.shown_page(paging.pages)) {
        OPENMOO2_LOG_DEBUG("ui", "technology list: tab {} has no further page", state.tab);
        return;
    }
    page += step;
    int first = 0;
    for (std::size_t g = 0; g < counts.size() && state.places.shown_page(paging.groups[g].page) < page; ++g) {
        first += static_cast<int>(counts[g]);
    }
    state.chosen[state.tab] = first;
    OPENMOO2_LOG_DEBUG("ui", "technology list: tab {} turned to page {}, entry {}", state.tab, page, first);
}

void set_released_tabs(ReportArt& art, const render::Sprite& background, std::int32_t down) {
    Surface page;
    page.set_size({kScreenSize.w, kScreenSize.h + down});
    draw_panel_fill(page,
                    {.down = down});  // seen through the holes of the background (the information screen's is equal)
    page.draw(background, {0, down});
    // The tab on the background. One run a row: every pixel covers, also colour 0 (a raw picture would let the tab
    // below show through there).
    const auto covering = [&page](const render::Sprite& tab, render::Point at) {
        Surface with{page};
        with.draw(tab, at);
        render::Sprite out{.size = tab.size, .coding = render::Sprite::Coding::rle};
        for (std::int32_t y = 0; y < tab.size.h; ++y) {
            out.runs.push_back({.row = y,
                                .offset = static_cast<std::uint32_t>(out.bytes.size()),
                                .count = static_cast<std::uint32_t>(tab.size.w)});
            for (std::int32_t x = 0; x < tab.size.w; ++x) {
                out.bytes.push_back(with.pixels().at({at.x + x, at.y + y}));
            }
        }
        return std::make_shared<const render::Sprite>(std::move(out));
    };
    for (std::size_t t = 0; t < kReportTabs; ++t) {
        if (art.tabs[t][0]) {
            art.tabs_released[t] = covering(*art.tabs[t][0], {kTabX[t], kTabY + down});
        }
        if (art.tabs[t][1]) {
            art.tabs_held[t] = covering(*art.tabs[t][1], {kTabX[t], kTabY + down});
        }
    }
}

void add_technology_buttons(const ReportArt& art, const ReportState& state, std::vector<HeldButton>& out) {
    const std::int32_t y = kTabY + state.places.down;
    for (std::size_t t = 0; t < kReportTabs; ++t) {
        out.push_back(
            held_choice(art.tabs_held[t], {kTabX[t], y}, art.tabs_released[state.tab], {kTabX[state.tab], y}));
    }
}

bool technology_button_at(const ReportArt& art, const ReportState& state, render::Point at) {
    for (std::size_t t = 0; t < kReportTabs; ++t) {
        if (held_button(art.tabs[t][0], {kTabX[t], kTabY + state.places.down}).field.contains(at)) {
            return true;
        }
    }
    const render::Point arrows{at.x - state.places.list, at.y};
    const int page = state.page[state.tab];
    if (kArrowUp.contains(arrows)) {
        return page > 1;
    }
    return kArrowDown.contains({arrows.x, arrows.y - state.places.down}) &&
           page < state.places.shown_page(page_report_groups(counts_of(art.lists[state.tab]), state.places.down).pages);
}

bool click_technology_lists(const ReportArt& art, ReportState& state, render::Point at) {
    const render::Point arrows{at.x - state.places.list, at.y};
    const bool down = kArrowDown.contains({arrows.x, arrows.y - state.places.down});
    if (down || kArrowUp.contains(arrows)) {
        turn_technology_page(art, state, down ? 1 : -1);
    }
    if (const int hit = entry_at(art, state, at); hit >= 0) {
        state.chosen[state.tab] = hit;
        OPENMOO2_LOG_DEBUG("ui", "technology list: entry {} clicked", hit);
    }
    for (std::size_t t = 0; t < kReportTabs; ++t) {
        const auto size = art.tabs[t][0] ? art.tabs[t][0]->size : render::Size{0, 0};
        if (render::Rect{kTabX[t], kTabY + state.places.down, size.w, size.h}.contains(at)) {
            state.tab = t;
            OPENMOO2_LOG_DEBUG("ui", "technology list: tab {} chosen", t);
            return true;
        }
    }
    return false;
}

namespace {
// Names of the entries for the mark: the tab times this and the number of the entry.
constexpr std::int64_t kEntriesPerTab = 10'000;
}  // namespace

void add_technology_entries(const ReportArt& art, const ReportState& state, MarkFields& out) {
    const std::vector<ReportEntryPlace> all = entry_places(art, state);
    const int page = state.page[state.tab];
    const std::size_t begin = out.places.size();
    for (std::size_t k = 0; k < all.size(); ++k) {
        if (all[k].page != page) {
            continue;
        }
        if (out.places.size() == begin) {
            out.begin_area();
        }
        if (static_cast<int>(k) == state.chosen[state.tab]) {
            out.areas.back().first = out.places.size();
        }
        // The names stand at the head of their fields; the arrow of the chosen one stands before them.
        constexpr std::int32_t kLettersUp = 2;
        out.add_line(all[k].field, static_cast<std::int64_t>(state.tab) * kEntriesPerTab + static_cast<std::int64_t>(k),
                     kLettersUp, kEntryIndent);
    }
    if (page > 1) {
        out.page_up = render::Rect{kArrowUp.x + state.places.list, kArrowUp.y, kArrowUp.w, kArrowUp.h};
    }
    if (!all.empty() && page < all.back().page) {
        out.page_down = render::Rect{kArrowDown.x + state.places.list, kArrowDown.y + state.places.down, kArrowDown.w,
                                     kArrowDown.h};
    }
}

void add_technology_tabs(const ReportArt& art, const ReportState& state, MarkFields& out) {
    for (std::size_t t = 0; t < kReportTabs; ++t) {
        out.add_button(held_button(art.tabs[t][0], {kTabX[t], kTabY + state.places.down}).field);
    }
}

std::optional<std::int64_t> next_technology_entry(const ReportArt& art, ReportState& state, std::int64_t name,
                                                  MarkStep step) {
    const std::vector<ReportEntryPlace> all = entry_places(art, state);
    const std::int64_t base = static_cast<std::int64_t>(state.tab) * kEntriesPerTab;
    const bool down = step == MarkStep::down;
    if (name < base || name >= base + std::ssize(all) || (!down && step != MarkStep::up)) {
        return std::nullopt;
    }
    const auto next = static_cast<std::size_t>(name - base + (down ? 1 : std::ssize(all) - 1)) % all.size();
    state.page[state.tab] = all[next].page;
    return base + static_cast<std::int64_t>(next);
}

int list_pulse_red(int step) noexcept {
    constexpr int kRed[kListPulseSteps] = {39, 31, 23, 15, 9, 17, 25, 33};
    return kRed[((step % kListPulseSteps) + kListPulseSteps) % kListPulseSteps];
}

void apply_list_pulse(Surface& surface, int step) {
    // The chosen entry's colour (palette entry 191); green and blue follow its red part as six captured colours show
    // (blue rounded, not cut off).
    const int r = list_pulse_red(access_look().calm ? 0 : step);
    formats::Vga6Palette pal = surface.palette();
    pal[kSelectedColour] = {static_cast<std::uint8_t>(r), static_cast<std::uint8_t>(r + 23),
                            static_cast<std::uint8_t>(((r - 9) * 7 + 15) / 30)};
    surface.set_palette(pal);
}

std::int32_t shown_relations(std::int32_t down) noexcept {
    return (kRelationsBox.h + down) / kRelationPitch;
}

std::array<render::Rect, 2> relation_arrows(std::int32_t down) noexcept {
    const std::int32_t bottom = kRelationsBox.y + kRelationsBox.h + down;
    return {{{kRelationArrow.x, kRelationsBox.y + kRelationArrow.y, kArrowUp.w, kArrowUp.h},
             {kRelationArrow.x, bottom - kRelationArrow.y - kArrowDown.h, kArrowDown.w, kArrowDown.h}}};
}

bool scroll_relations(const ReportArt& art, ReportState& state, std::int32_t lines) {
    const std::int32_t last =
        std::max(0, static_cast<std::int32_t>(art.relations.size()) - shown_relations(state.places.down));
    const std::int32_t to = std::clamp(state.relation + lines, 0, last);
    if (to == state.relation) {
        return false;
    }
    state.relation = to;
    OPENMOO2_LOG_DEBUG("ui", "report screen: allies and enemies from line {} of {}", to, art.relations.size());
    return true;
}

namespace {
// The allies and enemies as a list, with arrows when not all lines are in sight.
void draw_relations(Surface& surface, const ReportArt& art, const ReportState& state) {
    const render::FontSet& fonts = *art.fonts;
    const auto count = static_cast<std::int32_t>(art.relations.size());
    const std::int32_t room = shown_relations(state.places.down);
    const std::int32_t shown = std::min(room, count);
    const std::int32_t first = std::clamp(state.relation, 0, count - shown);
    std::int32_t y = kRelationsBox.y + (kRelationsBox.h + state.places.down - shown * kRelationPitch) / 2;
    for (std::int32_t k = first; k < first + shown; ++k, y += kRelationPitch) {
        const std::string& line = art.relations[static_cast<std::size_t>(k)];
        const render::TextStyle style = render::squeezed_style(fonts, style_of(kRelationFont), line, kRelationWidth);
        render::draw_squeezed_text(surface.pixels(), fonts, style_of(kRelationFont),
                                   {kRelationsCentre - render::text_width(fonts, style, line) / 2, y}, line,
                                   kRelationWidth);
    }
    if (shown == count) {
        return;
    }
    const std::array<render::Rect, 2> arrows = relation_arrows(state.places.down);
    const std::array<bool, 2> further{first > 0, first + shown < count};
    for (std::size_t a = 0; a < arrows.size(); ++a) {  // an arrow stands only where more lines are
        if (further.at(a) && art.relation_arrows.at(a)) {
            surface.draw(*art.relation_arrows.at(a), {arrows.at(a).x, arrows.at(a).y});
        }
    }
}
}  // namespace

void draw_report(Surface& surface, const ReportArt& art, const sim::ReportView& view, const ReportState& state) {
    surface.clear_clip();
    surface.fill(0);
    if (art.palette) {
        surface.apply(*art.palette);
    }
    if (is_new_colour(view.colour)) {
        add_empire_colours(surface, kReportEmpires);
    }
    const auto draw = [&](const std::shared_ptr<const render::Sprite>& s, render::Point at) {
        if (s) {
            surface.draw(*s, at);
        }
    };
    draw_panel_fill(surface, state.places);
    draw(state.wide_background ? state.wide_background : art.background, {0, 0});
    draw(art.portrait, {kPortraitX, kPortraitY});
    draw_frame(surface, kPortraitX, kPortraitY, view.colour);
    draw_spies(surface, art, view.active_spies);
    if (!art.fonts) {
        return;
    }
    const render::FontSet& fonts = *art.fonts;
    const auto centred = [&](std::size_t font, std::int32_t cx, std::int32_t y, const std::string& text) {
        const render::TextStyle s = style_of(font);
        render::draw_text(surface.pixels(), fonts, s, {cx - render::text_width(fonts, s, text) / 2, y}, text, nullptr);
    };
    centred(4, 416 + state.places.extra / 2, 31, art.header);
    centred(3, 106, 142, view.leader);
    print_block(surface, fonts, 4, 106, 188, kPlateWidth, 42, art.title);
    if (art.relations.empty()) {
        print_block(surface, fonts, 4, 107, 376 + state.places.down / 2, kPlateWidth, 170 + state.places.down,
                    art.allies);
    } else {
        draw_relations(surface, art, state);
    }
    draw_technology_lists(surface, art, state);
}

// Opens on the tab used last.
ReportScreen::ReportScreen(sim::ReportView view, std::shared_ptr<const ReportArt> art,
                           std::shared_ptr<std::size_t> remembered)
    : view_(std::move(view)), art_(std::move(art)), remembered_(std::move(remembered)) {
    if (remembered_ && *remembered_ < kReportTabs) {
        state_.tab = *remembered_;
    }
    OPENMOO2_LOG_DEBUG("ui", "report screen: opened, race picture {}, tab {}", static_cast<int>(view_.race),
                       state_.tab);
}

// A larger canvas moves the list's columns, makes its pages longer and continues the background.
void ReportScreen::canvas_changed() {
    const bool moved = canvas_height() - kScreenSize.h != state_.places.down;
    place_technology_lists(*art_, state_, frame_size());
    (void)scroll_relations(*art_, state_, 0);  // a higher box may show the end already
    if (moved && art_->background) {
        auto placed = std::make_shared<ReportArt>(*art_);
        set_released_tabs(*placed, *art_->background, state_.places.down);
        art_ = std::move(placed);
    }
    state_.wide_background = frame_size() != kScreenSize && art_->background
                                 ? std::make_shared<const render::Sprite>(
                                       make_wide_info_background(*art_->background, frame_size(), InfoFrame::report))
                                 : nullptr;
}

// The screen's one help area.
ScreenHelp ReportScreen::help() const {
    ScreenHelp out = help::whole_screen(help::kRaceReport);
    for (HelpArea& a : out.areas) {
        a.x2 = static_cast<std::int16_t>(a.x2 + state_.places.extra);
        a.y2 = static_cast<std::int16_t>(a.y2 + state_.places.down);
    }
    return out;
}

std::vector<HeldButton> ReportScreen::held_buttons() const {
    std::vector<HeldButton> out;
    const render::Point at{kReturnField.x + state_.places.extra, kReturnField.y + state_.places.down};
    out.push_back(
        {.field = {at.x, at.y, kReturnField.w, kReturnField.h}, .picture = art_->return_pressed.get(), .at = at});
    add_technology_buttons(*art_, state_, out);
    return out;
}

// The sounds of the original's fields (docs/re/game-audio.md "The fields of the main screens and their sounds", #1422):
// RETURN, the tabs and the arrows are buttons; the lines of the list are silent.
ClickSound ReportScreen::click_sound(render::Point at) const {
    const bool on_relations =
        !art_->relations.empty() &&  // the Remake's own arrows beside the allies and enemies
        std::ranges::any_of(relation_arrows(state_.places.down), [at](render::Rect r) { return r.contains(at); });
    const bool back = kReturnField.contains({at.x - state_.places.extra, at.y - state_.places.down});
    return back || on_relations || technology_button_at(*art_, state_, at) ? ClickSound::button : ClickSound::none;
}

// Escape and the return field close; the pointer chooses entries, clicks turn pages and tabs.
Transition ReportScreen::handle(const InputEvent& event) {
    if (event.type == InputEvent::Type::key_down && event.key == Key::escape) {
        OPENMOO2_LOG_DEBUG("ui", "report screen: closed by Escape");
        return Transition::pop();
    }
    // The list of allies and enemies: arrow keys, the wheel over the left side and its arrows.
    if (event.type == InputEvent::Type::key_down && (event.key == Key::up || event.key == Key::down)) {
        (void)scroll_relations(*art_, state_, event.key == Key::up ? -1 : 1);
    }
    if (event.type == InputEvent::Type::mouse_wheel && event.pos.x < kRelationsBox.x + kRelationsBox.w) {
        (void)scroll_relations(*art_, state_, -event.wheel);
    }
    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left && !art_->relations.empty()) {
        const std::array<render::Rect, 2> arrows = relation_arrows(state_.places.down);
        for (std::size_t a = 0; a < arrows.size(); ++a) {
            if (arrows.at(a).contains(event.pos)) {
                const std::int32_t page = shown_relations(state_.places.down) - 1;
                (void)scroll_relations(*art_, state_, a == 0 ? -page : page);
            }
        }
    }
    if (event.type == InputEvent::Type::mouse_move) {
        if (const int hit = entry_at(*art_, state_, event.pos); hit >= 0) {
            state_.chosen[state_.tab] = hit;  // the original chooses the entry under the pointer
        }
    }
    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left) {
        if (kReturnField.contains({event.pos.x - state_.places.extra, event.pos.y - state_.places.down})) {
            OPENMOO2_LOG_DEBUG("ui", "report screen: closed by the return field");
            return Transition::pop();
        }
        if (click_technology_lists(*art_, state_, event.pos) && remembered_) {
            *remembered_ = state_.tab;
        }
    }
    return Transition::stay();
}

MarkFields ReportScreen::mark_fields() const {
    MarkFields out;
    out.light = MarkLight::green;
    add_technology_entries(*art_, state_, out);
    if (!art_->relations.empty()) {
        out.begin_area();
        const std::array<render::Rect, 2> arrows = relation_arrows(state_.places.down);
        for (const render::Rect& arrow : arrows) {
            out.add_step(arrow);
        }
        out.areas.back().up = arrows.front();  // up and down scroll at once, the mark stays
        out.areas.back().down = arrows.back();
    }
    out.begin_area();
    add_technology_tabs(*art_, state_, out);
    out.areas.back().first = out.places.size();
    // A click counts in the corner of the window, the light covers the plate with the ring round it (#2432).
    constexpr render::Rect kReturnPlate{537, 435, 83, 30};
    out.parts.push_back({.place = out.places.size(),
                         .area = {kReturnPlate.x + state_.places.extra, kReturnPlate.y + state_.places.down,
                                  kReturnPlate.w, kReturnPlate.h}});
    out.add_button(
        {kReturnField.x + state_.places.extra, kReturnField.y + state_.places.down, kReturnField.w, kReturnField.h});
    out.first = out.areas.front().first;
    return out;
}

bool ReportScreen::walk_mark(MarkStep step) {
    const auto next = next_technology_entry(*art_, state_, marked_name().value_or(-1), step);
    if (next) {
        set_marked(0, next);
    }
    return next.has_value();
}

// The chosen entry's colour pulses.
Transition ReportScreen::tick() {
    if (pulse_clock_.tick()) {
        pulse_ = (pulse_ + 1) % kListPulseSteps;
    }
    return Transition::stay();
}

void ReportScreen::draw(Surface& surface) {
    draw_report(surface, *art_, view_, state_);
    apply_list_pulse(surface, pulse_);
}

}  // namespace openmoo2::ui
