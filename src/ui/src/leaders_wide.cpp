// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What the Remake adds to the leaders screen on a wide canvas (#469, docs/design/widescreen.md "The leaders screen"):
// names on the star map, the list of posts beside the system display, the card about one leader. The boxes themselves
// are part of the widened background (wide_leaders.cpp).
#include <algorithm>
#include <format>
#include <tuple>

#include "leaders_parts.hpp"
#include "openmoo2/render/pattern_line.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/empire_look.hpp"
#include "openmoo2/ui/leader_words.hpp"
#include "openmoo2/ui/map_names.hpp"
#include "openmoo2/ui/native_look.hpp"

namespace openmoo2::ui {

using namespace leaders_parts;

namespace {

constexpr std::uint8_t kOffered = 4, kAtWork = 1;
constexpr std::size_t kNameFont = 1;

// A text of ours in the codes of the fonts.
std::string own(const Bilingual& text, Language language) {
    return render::utf8_to_font_text(text.in(language));
}

// Prints a text that gets a smaller font when it is wider than `width`.
void print_fitted(Surface& surface, const render::FontSet& fonts, const Colours& colours, std::size_t font,
                  render::Point at, std::int32_t width, std::string_view text) {
    print(surface, fonts, fitted_style(fonts, colours, text, font, 1, width, 0, 4), at.x, at.y, text);
}

std::int32_t width_of(const render::FontSet& fonts, std::size_t font, std::string_view text) {
    return render::text_width(fonts, make_style(font, kNormal, 1), text);
}

// The state of a post: the leader is there, or the turns until it arrives.
std::string arrival_text(std::int32_t turns, Language language) {
    if (turns <= 0) {
        return own({"is there", "ist dort"}, language);
    }
    return render::utf8_to_font_text(language == Language::german ? std::format("kommt in {}", turns)
                                                                  : std::format("arrives in {}", turns));
}

}  // namespace

// ---- the posts --------------------------------------------------------------------------------------------------

std::vector<std::int16_t> leader_posts(const sim::LeadersView& view) {
    std::vector<std::int16_t> posts;
    for (std::size_t i = 0; i < std::min(view.stars.size(), view.has_colony.size()); ++i) {
        if (view.has_colony[i]) {
            posts.push_back(static_cast<std::int16_t>(i));
        }
    }
    const auto key = [&view](std::int16_t star) {
        const sim::LeadersStar& s = view.stars[static_cast<std::size_t>(star)];
        const int group = s.leader.empty() ? 2 : s.leader_eta > 0 ? 1 : 0;
        return std::tuple<int, const std::string&, std::int16_t>(group, s.map.name, star);
    };
    std::ranges::sort(posts, [&key](std::int16_t a, std::int16_t b) { return key(a) < key(b); });
    return posts;
}

render::Rect PostsPlaces::row(std::int32_t shown) const noexcept {
    return {rows.x, rows.y + shown * pitch, rows.w, pitch};
}

PostsPlaces posts_places(const LeadersLayout& layout, std::size_t posts) noexcept {
    constexpr std::int32_t kHeading = 27, kRoomy = 24, kTight = 17, kTwoLines = 25, kBar = 19;
    constexpr std::int32_t kThreeColumns = 230;
    const render::Rect box = layout.posts_box();
    PostsPlaces p;
    if (box.w <= 0) {
        return p;
    }
    const std::int32_t room = box.h - 35;  // below the heading
    p.two_lines = box.w < kThreeColumns;
    const auto count = static_cast<std::int32_t>(posts);
    p.pitch = p.two_lines ? kTwoLines : count * kRoomy <= room ? kRoomy : kTight;
    p.visible = room / p.pitch;
    p.bar = count > p.visible;
    p.rows = {box.x + 5, box.y + kHeading, box.w - 9 - (p.bar ? kBar : 0), p.visible * p.pitch};
    return p;
}

namespace leaders_parts {

void draw_posts(Surface& surface, const LeadersArt& art, const sim::LeadersView& view, const LeadersState& state,
                const LeadersLayout& layout, Language language) {
    const render::Rect box = layout.posts_box();
    const std::vector<std::int16_t> posts = leader_posts(view);
    const PostsPlaces places = posts_places(layout, posts.size());
    if (box.w <= 0) {
        return;
    }
    if (places.bar) {  // the scroll bar of the ship page with its arrows stands at the same place
        constexpr std::int32_t kBarLeft = 609, kBarRight = 627;
        const std::int32_t dx = layout.right();
        constexpr std::int32_t kCut = 120;  // a plain row of the track: below it the picture stands lower
        for (const bool lower : {false, true}) {
            const std::int32_t down = lower ? layout.upper() : 0;
            surface.set_clip(
                {kBarLeft + dx, lower ? kCut : box.y, kBarRight + dx, lower ? box.y + box.h - 1 : kCut - 1});
            draw_sprite(surface, art.fleet_box, {kLeaderBoxAt.x + dx, kLeaderBoxAt.y + down});
        }
        surface.clear_clip();
        ScrollBar bar = state.post_bar;
        bar.visible = places.visible;
        bar.follow(static_cast<std::int32_t>(posts.size()), state.first_post);
        draw_thumb(surface, art, bar, dx, state.bar_visible);
    }
    if (!art.fonts) {
        return;
    }
    const render::FontSet& fonts = *art.fonts;
    constexpr std::int32_t kMargin = 7, kGap = 8;
    const std::int32_t left = places.rows.x + kMargin;
    const std::int32_t right = places.rows.x + places.rows.w - kMargin;
    const std::int32_t width = right - left;
    const std::string heading = places.two_lines ? own({"Posts", "Posten"}, language)
                                                 : own({"Posts of your leaders", "Posten der Anführer"}, language);
    print_centered(surface, fonts, make_style(3, kHover, 1, 4), left + width / 2, box.y + 10, heading);
    if (posts.empty()) {
        print_centered(surface, fonts, make_style(2, kDim, 1), left + width / 2, places.rows.y + 8,
                       own({"no colony", "keine Kolonie"}, language));
        return;
    }
    // Three columns: the state as wide as its longest text, the rest for the star and the leader.
    std::int32_t state_width = 0;
    for (const std::int16_t post : posts) {
        const sim::LeadersStar& star = view.stars[static_cast<std::size_t>(post)];
        if (!star.leader.empty()) {
            state_width = std::max(state_width, width_of(fonts, 2, arrival_text(star.leader_eta, language)));
        }
    }
    const std::int32_t column = (width - state_width - 2 * kGap) / 2;
    for (std::int32_t k = 0; k < places.visible; ++k) {
        const std::size_t at = static_cast<std::size_t>(state.first_post + k);
        if (at >= posts.size()) {
            break;
        }
        const std::int16_t post = posts[at];
        const sim::LeadersStar& star = view.stars[static_cast<std::size_t>(post)];
        const std::int32_t y = places.row(k).y + (places.pitch >= 24 && !places.two_lines ? 6 : 2);
        const bool lit = post == state.star || post == state.scanned;
        const Colours& colours = lit ? kHover : kNormal;
        const bool nobody = star.leader.empty();
        const std::string leader = nobody ? own({"no leader", "kein Anführer"}, language) : star.leader;
        if (places.two_lines) {
            print_fitted(surface, fonts, colours, 2, {left, y}, width, star.map.name);
            const std::string second =
                star.leader_eta > 0 && !nobody ? std::format("{} ({})", leader, star.leader_eta) : leader;
            print_fitted(surface, fonts, nobody ? kDim : colours, 2, {left + kGap, y + 11}, width - kGap, second);
            continue;
        }
        print_fitted(surface, fonts, colours, 2, {left, y}, column, star.map.name);
        print_fitted(surface, fonts, nobody ? kDim : colours, 2, {left + column + kGap, y}, column, leader);
        if (!nobody) {
            print_right(surface, fonts, make_style(2, colours, 1, 4), right, y,
                        arrival_text(star.leader_eta, language));
        }
    }
}

}  // namespace leaders_parts

// ---- the names on the star map ----------------------------------------------------------------------------------

std::vector<LeadersMapLabel> leaders_map_labels(const sim::LeadersView& view, const LeadersArt& art,
                                                const LeadersLayout& layout) {
    std::vector<LeadersMapLabel> labels;
    if (!art.fonts || layout.panel() <= 0) {
        return labels;
    }
    // Nothing covers a star (an own one with the room of the box around it) or a fleet icon.
    std::vector<render::Rect> taken;
    for (std::size_t i = 0; i < view.stars.size(); ++i) {
        const render::Point star = leaders_star_at(view, i, layout);
        const bool own_star = i < view.has_colony.size() && view.has_colony[i];
        taken.push_back(own_star ? render::Rect{star.x - 5, star.y - 5, 11, 12}
                                 : render::Rect{star.x - 3, star.y - 3, 7, 7});
    }
    for (std::size_t i = 0; art.fleets && i < view.fleets.icons.size(); ++i) {
        const auto& pictures =
            art.fleets->small_icons[std::min<std::size_t>(view.fleets.icons[i].picture, kFleetsSmallPictures - 1)];
        if (pictures[0]) {
            const render::Point at = fleets_icon_at(view.fleets, *art.fleets, i, layout.map());
            taken.push_back({at.x, at.y, pictures[0]->size.w, pictures[0]->size.h});
        }
    }
    // The stars in the order of the list of posts: those with a leader find room first.
    const std::vector<std::int16_t> posts = leader_posts(view);
    const std::int32_t height = art.fonts->faces[kNameFont].height;
    std::vector<MapNameWish> wishes;
    std::vector<std::vector<std::string>> texts;
    for (const std::int16_t post : posts) {
        const sim::LeadersStar& star = view.stars[static_cast<std::size_t>(post)];
        std::vector<std::string> choice;
        if (!star.leader.empty()) {
            choice.push_back(star.leader_eta > 0
                                 ? std::format("{} ({}, {})", star.map.name, star.leader, star.leader_eta)
                                 : std::format("{} ({})", star.map.name, star.leader));
        }
        choice.push_back(star.map.name);
        // A star with a leader, there or on the way, must have its name (#524).
        MapNameWish wish{.star = leaders_star_at(view, static_cast<std::size_t>(post), layout),
                         .must = !star.leader.empty()};
        for (const std::string& text : choice) {
            wish.texts.push_back({width_of(*art.fonts, kNameFont, text) + 2, height + 2});  // with its outline
        }
        wishes.push_back(std::move(wish));
        texts.push_back(std::move(choice));
    }
    const render::Rect box = layout.map().box;
    const auto places = place_map_names(wishes, taken, {box.x + 1, box.y + 1, box.w - 2, box.h - 2});
    for (std::size_t k = 0; k < places.size(); ++k) {
        if (places[k].text >= 0) {
            labels.push_back({.star = posts[k],
                              .text = texts[k][static_cast<std::size_t>(places[k].text)],
                              .box = places[k].box,
                              .linked = places[k].linked,
                              .from = places[k].from,
                              .to = places[k].to});
        }
    }
    return labels;
}

namespace leaders_parts {

void draw_map_labels(Surface& surface, const LeadersArt& art, const sim::LeadersView& view,
                     std::span<const LeadersMapLabel> labels) {
    if (!art.fonts) {
        return;
    }
    // All in the colour of the viewer's empire (the marker of an own star that has one), a little brighter than the
    // line below the map: the letters are small.
    Colours colours = kNormal;
    for (std::size_t i = 0; i < std::min(view.fleets.stars.size(), view.has_colony.size()); ++i) {
        if (const auto colour = sim::picture_colour(view.fleets.stars[i].marker); view.has_colony[i] && colour) {
            const EmpireInk ink(surface.palette(), kMapEmpires, *colour);
            colours.fill(ink(kEmpireTextBase[ink.row()] + 8));
            colours[0] = ink(kEmpireTextBase[ink.row()] + 3);
            break;
        }
    }
    for (const LeadersMapLabel& label : labels) {
        if (label.linked) {  // the name stands farther from its star
            render::LinePattern line;
            line.fill(colours[0]);
            render::draw_pattern_line(surface.pixels(), label.from, label.to, line, 0, nullptr);
        }
        print(surface, *art.fonts, make_style(kNameFont, colours, 1, 4), label.box.x + 1, label.box.y + 1, label.text);
    }
}

}  // namespace leaders_parts

// ---- the card ---------------------------------------------------------------------------------------------------

const sim::LeaderRow* leaders_card_row(const sim::LeadersView& view, const LeadersState& state) noexcept {
    const auto& rows = view.rows[std::min<std::size_t>(state.page, 1)];
    if (state.hover >= 0 && static_cast<std::size_t>(state.hover) < rows.size()) {
        return &rows[static_cast<std::size_t>(state.hover)];
    }
    const auto record = [&rows](std::int32_t wanted) -> const sim::LeaderRow* {
        const auto found =
            std::ranges::find(rows, wanted, [](const sim::LeaderRow& r) -> std::int32_t { return r.record; });
        return found == rows.end() ? nullptr : &*found;
    };
    for (const std::int32_t wanted : {state.selected, state.last_leader}) {
        if (const sim::LeaderRow* row = wanted >= 0 ? record(wanted) : nullptr) {
            return row;
        }
    }
    for (const sim::LeaderRow& row : rows) {
        if (state.page == 1 && row.status == kAtWork && row.place_index == state.star) {
            return &row;
        }
    }
    return rows.empty() ? nullptr : &rows.front();
}

namespace leaders_parts {
namespace {

// The lines beside the portrait: the offer, or the post and the arrival, and what the leader costs.
std::vector<std::pair<std::string, Colours>> card_facts(const LeadersArt& art, const sim::LeaderRow& row,
                                                        Language language) {
    const bool de = language == Language::german;
    const std::string& unit = art.texts.money_unit;
    const auto text = [](const std::string& utf8) { return render::utf8_to_font_text(utf8); };
    std::vector<std::pair<std::string, Colours>> lines;
    if (row.status == kOffered) {
        const int left = art.rules.offer_lifetime + 1 - row.timer;
        lines.emplace_back(own({"For hire", "Anzuheuern"}, language), kRed);
        lines.emplace_back(text(de ? std::format("noch {} {}", left, left == 1 ? "Spielzug" : "Spielzüge")
                                   : std::format("{} turn{} left", left, left == 1 ? "" : "s")),
                           kRed);
        lines.emplace_back(
            text(de ? std::format("Preis {} {}", row.cost, unit) : std::format("price {} {}", row.cost, unit)),
            kNormal);
    } else if (row.status == kAtWork) {
        lines.emplace_back(row.place, kNormal);
        lines.emplace_back(arrival_text(row.timer, language), kNormal);
    } else {
        lines.emplace_back(own({"without a post", "ohne Posten"}, language), kNormal);
    }
    lines.emplace_back(row.upkeep == 0 ? own({"costs nothing", "kostet nichts"}, language)
                                       : text(de ? std::format("kostet {} {} je Spielzug", row.upkeep, unit)
                                                 : std::format("costs {} {} a turn", row.upkeep, unit)),
                       kNormal);
    return lines;
}

// The portrait in the frame of the first panel.
void draw_portrait(Surface& surface, const LeadersArt& art, const sim::LeaderRow& row, render::Point at) {
    constexpr std::int32_t kFrameX = 8, kFrameY = 34, kFrameW = 83, kFrameH = 97;  // on the background
    const auto& pictures = row.timer > 0 || row.status == kOffered ? art.dark_portraits : art.portraits;
    if (const auto found = pictures.find(row.record); found != pictures.end() && found->second) {
        const render::Size size = found->second->size;
        draw_sprite(surface, found->second, {at.x + 4 + (75 - size.w) / 2, at.y + 3 + (90 - size.h) / 2});
    }
    surface.set_clip({at.x, at.y, at.x + kFrameW - 1, at.y + kFrameH - 1});
    draw_sprite(surface, art.background, {at.x - kFrameX, at.y - kFrameY});
    surface.clear_clip();
}

}  // namespace

void draw_card(Surface& surface, const LeadersArt& art, const sim::LeadersView& view, const LeadersState& state,
               const LeadersLayout& layout, Language language, bool gifts) {
    const render::Rect box = layout.card_box();
    if (box.w <= 0 || !art.fonts) {
        return;
    }
    const render::FontSet& fonts = *art.fonts;
    const std::int32_t centre = box.x + box.w / 2;
    constexpr std::int32_t kMargin = 12, kNames = 34, kSkillsTop = 172, kLine = 12, kSkill = 24;
    const sim::LeaderRow* row = leaders_card_row(view, state);
    if (row == nullptr) {
        print_centered(surface, fonts, make_style(2, kDim, 1), centre, box.y + 200,
                       own({"no leader yet", "noch kein Anführer"}, language));
        return;
    }
    const std::size_t kind = std::min<std::size_t>(state.page, 1);
    const std::string name = leader_rank_name(art.texts, *row, kind);
    print_centered(surface, fonts, fitted_style(fonts, kHover, name, 3, 1, box.w - 2 * kMargin, 0, 4), centre,
                   box.y + 12, name);
    if (!row->title.empty()) {
        print_centered(surface, fonts, fitted_style(fonts, kNormal, row->title, 2, 1, box.w - 2 * kMargin, 0, 4),
                       centre, box.y + 28, row->title);
    }
    draw_portrait(surface, art, *row, {box.x + kMargin, box.y + 48});
    constexpr std::int32_t kFacts = 104;
    std::int32_t y = box.y + 54;
    for (const auto& [text, colours] : card_facts(art, *row, language)) {
        print_fitted(surface, fonts, colours, 2, {box.x + kFacts, y}, box.w - kFacts - kMargin, text);
        y += 16;
    }

    // Every skill with its icon and value and, below, what it gives.
    const SkillHolder holder{.kind = kind,
                             .level = row->level,
                             .at_post = row->status == kAtWork && row->timer <= 0,
                             .star = row->place,
                             .unit = art.texts.money_unit};
    const render::TextStyle words_style = make_style(2, kDim, 1);
    const std::int32_t width = box.w - kNames - kMargin;
    y = kSkillsTop;
    // What the leader brings along stands first: it is had on the day of the hire.
    if (gifts && !row->gifts.empty()) {
        const GiftWords brings = gift_words(art.texts, row->gifts, language);
        constexpr std::int32_t kGiftsTop = 164, kGiftsRoom = 40;
        const GiftPlaces places = place_gifts(fonts, brings, box.w - 2 * kMargin, kGiftsRoom, 0);
        draw_gifts(surface, fonts, places, {box.x + kMargin, kGiftsTop}, kNormal);
        y = std::max(y, kGiftsTop + places.lines() * places.line_pitch + 8);
    }
    for (const sim::LeaderSkillLine& skill : row->skills) {
        const auto& entry = art.rules.skills[skill.skill];
        const std::vector<std::string> lines =
            card_lines(fonts, words_style, skill_words(art.rules, skill.skill, holder, language), width);
        const std::int32_t next =
            y + kSkill + kLine * std::max<std::int32_t>(static_cast<std::int32_t>(lines.size()), 1);
        if (next - kLine / 2 > box.y + box.h) {
            break;  // more skills than any leader has
        }
        draw_sprite(surface, art.skill_icons[std::min<std::size_t>(skill.skill / 2, 26)], {box.x + kMargin, y - 4});
        const std::string value = leader_skill_value(art.rules, skill.skill, skill.value);
        print_right(surface, fonts, make_style(3, kNormal, 1, 4), box.x + box.w - kMargin - 2, y, value);
        print_fitted(surface, fonts, kNormal, 3, {box.x + kNames, y}, width - width_of(fonts, 3, value) - 4,
                     art.texts.e_string(static_cast<std::size_t>(entry[4])));
        std::int32_t line_y = y + 16;
        for (const std::string& line : lines) {
            print(surface, fonts, words_style, box.x + kNames, line_y, line);
            line_y += kLine;
        }
        y = next;
    }
}

}  // namespace leaders_parts
}  // namespace openmoo2::ui
