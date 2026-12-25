// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The rule for the tiles of a battle's panel (ui/battle_tiles.hpp). A side gets narrower step by step: its innermost
// tile becomes a tab of the one before it; when one is left the weapons lose their numbers; then the tabs that were
// tiles go. Both sides take turns, and the first state that fits is taken.
#include "openmoo2/ui/battle_tiles.hpp"

#include <algorithm>
#include <numeric>
#include <optional>
#include <span>
#include <utility>

#include "openmoo2/core/log.hpp"

namespace openmoo2::ui {
namespace {

using enum BattleContent;

bool holds(std::span<const BattleContent> tabs, BattleContent what) {
    return std::ranges::find(tabs, what) != tabs.end();
}

// A tile while the rule works: what must be seen, and the tabs the player chose, which take what room is left.
struct Tile {
    std::vector<BattleContent> main{};
    std::vector<BattleContent> chosen{};
    bool numbers = false;
    std::int32_t width = 0;
    [[nodiscard]] bool ship() const { return main.front() == BattleContent::ship; }
    [[nodiscard]] bool has(BattleContent what) const { return holds(main, what) || holds(chosen, what); }
};
using Side = std::vector<Tile>;  // from the panel's edge inwards

struct Width {
    std::int32_t least = 0;
    std::int32_t most = 0;
};
// The columns a content needs and may use.
constexpr Width width_of(BattleContent what, bool own, bool numbers) {
    switch (what) {
        case ship:
            return {kTileShipWide, kTileShipWide};
        case weapons:
            return numbers ? Width{296, 340} : Width{158, 200};
        case crew:
            return {126, own ? 170 : 150};
        case systems:
            return own ? Width{126, 170} : Width{146, 180};
        case specials:
            return {150, 190};
        case initiative:
            return {118, 140};
    }
    return {};
}

// Columns the strip needs so that every tab can be the open one, with the closed ones short.
std::int32_t strip_width(std::span<const BattleContent> tabs, bool numbers) {
    std::int32_t widest = 0;
    for (const BattleContent open : tabs) {
        std::int32_t sum = static_cast<std::int32_t>(tabs.size() - 1) * kTabBetween + kTileTabsBeside;
        for (const BattleContent t : tabs) {
            const TabWordWidth w = tab_word_width(t);
            sum += t == open ? w.full + 2 * kTabOpenPad : w.brief + 2 * kTabClosedPad;
        }
        widest = std::max(widest, sum + (open == weapons && numbers ? kTileHeadsWide : 0));
    }
    return widest;
}

std::vector<BattleContent> all_tabs(const Tile& t) {
    std::vector<BattleContent> out = t.main;
    out.insert(out.end(), t.chosen.begin(), t.chosen.end());
    return out;
}

// The least width of a tile with these tabs.
std::int32_t least(std::span<const BattleContent> tabs, bool own, bool numbers) {
    std::int32_t out = tabs.size() == 1 && tabs.front() == ship ? 0 : strip_width(tabs, numbers);
    for (const BattleContent t : tabs) {
        out = std::max(out, width_of(t, own, numbers).least);
    }
    return out;
}
std::int32_t most(const Tile& t, bool own) {
    constexpr std::size_t kMany = 3;
    constexpr std::int32_t kWeaponsWithMany = 230;
    const std::vector<BattleContent> tabs = all_tabs(t);
    std::int32_t out = 0;
    for (const BattleContent c : tabs) {
        out = std::max(out, width_of(c, own, t.numbers).most);
    }
    if (tabs.size() >= kMany && t.has(weapons)) {
        out = std::max(out, kWeaponsWithMany);
    }
    return std::max(out, t.width);
}

// The player's list as tiles, from the panel's edge inwards. INITIATIVE as a tile of its own is left out when there is
// something else: it only gets what the others leave (`last`).
Side widest(std::span<const BattleTile> list, bool own, bool numbers, std::optional<std::size_t>& last) {
    std::vector<BattleTile> wanted;
    std::ranges::copy_if(list, std::back_inserter(wanted),
                         [](const BattleTile& t) { return t.as != TileState::hidden; });
    if (!own) {
        std::ranges::reverse(wanted);
    }
    const auto is_last = [](const BattleTile& t) { return t.what == initiative && t.as == TileState::tile; };
    const bool others = std::ranges::any_of(wanted, [&](const BattleTile& t) { return t.what != ship && !is_last(t); });
    Side out;
    std::vector<BattleContent> waiting;  // tabs before the first tile
    for (const BattleTile& t : wanted) {
        if (others && is_last(t)) {
            last = out.size();
            continue;
        }
        if (t.what == ship || t.as == TileState::tile) {
            out.push_back({{t.what}, {}, numbers && own && t.what == weapons});
            if (t.what != ship) {
                out.back().chosen = std::exchange(waiting, {});
            }
            continue;
        }
        const auto before = std::ranges::find_if(out.rbegin(), out.rend(), [](const Tile& k) { return !k.ship(); });
        if (before == out.rend()) {
            waiting.push_back(t.what);
        } else {
            before->chosen.push_back(t.what);
        }
    }
    if (!waiting.empty()) {  // nothing but tabs: the first one is the tile
        Tile t{{waiting.front()}, {waiting.begin() + 1, waiting.end()}};
        out.push_back(std::move(t));
    }
    for (Tile& t : out) {
        t.numbers = numbers && own && t.has(weapons);
    }
    return out;
}

// One step narrower; false when there is none.
bool narrow(Side& side, bool own) {
    const auto inner = std::ranges::find_if(side.rbegin(), side.rend(), [](const Tile& t) { return !t.ship(); });
    if (inner == side.rend()) {
        return false;
    }
    const auto before = std::find_if(std::next(inner), side.rend(), [](const Tile& t) { return !t.ship(); });
    if (before != side.rend()) {
        before->main.insert(before->main.end(), inner->main.begin(), inner->main.end());
        before->chosen.insert(before->chosen.end(), inner->chosen.begin(), inner->chosen.end());
        before->numbers = before->numbers || inner->numbers;
        side.erase(std::next(inner).base());
        return true;
    }
    if (inner->numbers) {
        inner->numbers = false;
        return true;
    }
    if (inner->main.size() > 1) {
        inner->main.pop_back();
        return true;
    }
    if (own) {
        return false;
    }
    side.erase(std::next(inner).base());
    return true;
}

// Columns of a side with the metal between its tiles; its tiles get their least width.
std::int32_t settle(Side& side, bool own) {
    std::int32_t sum = side.empty() ? 0 : static_cast<std::int32_t>(side.size() - 1) * kTileGap;
    for (Tile& t : side) {
        t.width = least(t.main, own, t.numbers);
        sum += t.width;
    }
    return sum;
}

constexpr std::int32_t kAlways = 2 * kTileCap + kTileButtonsWide + kTileMapWide + 3 * kTileGap;

struct State {
    Side own{};
    Side target{};
    std::int32_t need = 0;
};

// Every state from the widest to the narrowest: one step of the own side, then one of the target.
std::vector<State> states(const Side& own, const Side& target) {
    std::vector<State> out;
    State now{own, target};
    const auto keep = [&] {
        now.need = kAlways + settle(now.own, true) + settle(now.target, false);
        out.push_back(now);
    };
    keep();
    for (bool more = true; more;) {
        more = false;
        if (narrow(now.own, true)) {
            keep();
            more = true;
        }
        if (narrow(now.target, false)) {
            keep();
            more = true;
        }
    }
    return out;
}

// The tabs the player chose take what room is left, in their order.
void add_chosen(Side& side, bool own, std::int32_t& left) {
    for (Tile& t : side) {
        const std::vector<BattleContent> wanted = std::exchange(t.chosen, {});
        for (const BattleContent c : wanted) {
            t.chosen.push_back(c);
            const std::int32_t more = std::max(least(all_tabs(t), own, t.numbers) - t.width, 0);
            if (more > left) {
                t.chosen.pop_back();
                continue;
            }
            t.width += more;
            left -= more;
        }
    }
}

// The tile in which INITIATIVE is a tab: that of the weapons, else the innermost one; and what it would cost there.
std::optional<std::pair<std::size_t, std::int32_t>> initiative_tab(const Side& own) {
    auto at = std::ranges::find_if(own, [](const Tile& t) { return t.has(weapons); });
    if (at == own.end()) {
        const auto inner = std::ranges::find_if(own.rbegin(), own.rend(), [](const Tile& t) { return !t.ship(); });
        if (inner == own.rend()) {
            return std::nullopt;
        }
        at = std::next(inner).base();
    }
    std::vector<BattleContent> tabs = all_tabs(*at);
    tabs.push_back(initiative);
    return std::pair{static_cast<std::size_t>(at - own.begin()),
                     std::max(least(tabs, true, at->numbers) - at->width, 0)};
}

// Whether every wider state has room for the tab INITIATIVE from its first column on: else it would come and go.
bool stays(std::span<const State> all, std::size_t now) {
    for (std::size_t k = now; k-- > 0;) {
        if (std::ranges::any_of(all.first(k), [&](const State& s) { return s.need <= all[k].need; }) ||
            all[k].need <= all[now].need) {
            continue;  // never the first that fits
        }
        Side own = all[k].own;
        std::int32_t none = 0;
        add_chosen(own, true, none);
        const auto tab = initiative_tab(own);
        if (!tab || tab->second > 0) {
            return false;
        }
    }
    return true;
}

}  // namespace

bool BattleTilePlace::has(BattleContent what) const noexcept {
    return holds(tabs, what);
}

const BattleTilePlace* BattleTilePlan::find(bool own, BattleContent what) const noexcept {
    const auto at = std::ranges::find_if(tiles, [&](const BattleTilePlace& p) { return p.own == own && p.has(what); });
    return at == tiles.end() ? nullptr : &*at;
}

bool tab_for_want_of_room(const BattleTilePlan& plan, bool own, const BattleTile& wanted) noexcept {
    const BattleTilePlace* place = plan.find(own, wanted.what);
    return wanted.as == TileState::tile && place != nullptr && place->tabs.front() != wanted.what;
}

TabWordWidth tab_word_width(BattleContent what) noexcept {
    switch (what) {
        case ship:
            break;
        case weapons:
            return {49, 28};
        case crew:
            return {28, 28};
        case systems:
            return {49, 20};
        case specials:
            return {51, 27};
        case initiative:
            return {53, 19};
    }
    return {};
}

BattleTilePlan plan_battle_tiles(std::int32_t width, const BattlePanelTiles& wanted, bool numbers) {
    std::optional<std::size_t> last, unused;
    const Side widest_own = widest(wanted.own, true, numbers, last);
    const std::vector<State> all = states(widest_own, widest(wanted.target, false, false, unused));
    const auto at = std::ranges::find_if(all, [width](const State& s) { return s.need <= width; });
    if (at == all.end()) {
        return {};
    }
    const auto now = static_cast<std::size_t>(at - all.begin());
    Side own = at->own, target = at->target;
    std::int32_t left = width - at->need;
    const auto chosen = [](const Side& side) {
        return std::accumulate(side.begin(), side.end(), std::size_t{0},
                               [](std::size_t n, const Tile& t) { return n + t.chosen.size(); });
    };
    add_chosen(own, true, left);
    add_chosen(target, false, left);
    if (last) {
        const std::int32_t alone = width_of(initiative, true, false).least;
        const bool whole = now == 0 && chosen(own) + chosen(target) == chosen(at->own) + chosen(at->target);
        if (whole && left >= alone + kTileGap) {
            own.insert(own.begin() + static_cast<std::ptrdiff_t>(*last), Tile{{initiative}, {}, false, alone});
            left -= alone + kTileGap;
        } else if (const auto tab = initiative_tab(own); tab && tab->second <= left && stays(all, now)) {
            own[tab->first].chosen.push_back(initiative);
            own[tab->first].width += tab->second;
            left -= tab->second;
        }
    }
    // Wider tiles, a column each in turn from left to right, until none may grow any more.
    std::ranges::reverse(target);
    for (bool grew = true; grew && left > 0;) {
        grew = false;
        const auto grow = [&](Tile& t, bool mine) {
            if (left > 0 && t.width < most(t, mine)) {
                ++t.width;
                --left;
                grew = true;
            }
        };
        std::ranges::for_each(own, [&](Tile& t) { grow(t, true); });
        std::ranges::for_each(target, [&](Tile& t) { grow(t, false); });
    }
    BattleTilePlan out;
    std::int32_t x = kTileCap;
    const auto place = [&](const Tile& t, bool mine) {
        out.tiles.push_back({all_tabs(t), mine, t.numbers, x, x + t.width});
        x += t.width + kTileGap;
    };
    std::ranges::for_each(own, [&](const Tile& t) { place(t, true); });
    if (own.empty()) {
        x += kTileGap;
    }
    out.buttons = x + left / 2;
    out.map = out.buttons + kTileButtonsWide + kTileGap;
    x = out.map + kTileMapWide + (left - left / 2) + kTileGap;
    std::ranges::for_each(target, [&](const Tile& t) { place(t, false); });
    return out;
}

// ---- the open tabs -----------------------------------------------------------------------------------------------

BattleContent BattleOpenTabs::open(const BattleTilePlace& tile) const {
    const auto& clicked = clicked_[tile.own ? 0 : 1];
    const auto at = std::ranges::find_if(clicked, [&](BattleContent c) { return tile.has(c); });
    return at == clicked.end() ? tile.tabs.front() : *at;
}

void BattleOpenTabs::click(bool own, BattleContent what) {
    auto& clicked = clicked_[own ? 0 : 1];
    std::erase(clicked, what);
    clicked.insert(clicked.begin(), what);
    OPENMOO2_LOG_DEBUG("ui", "battle panel: tab {} opened, own side: {}", static_cast<int>(what), own);
}

bool BattleOpenTabs::next(const BattleTilePlan& plan, bool own) {
    // From the tab opened last on through all of the side.
    std::vector<std::pair<BattleContent, bool>> all;  // the content, and whether it is seen
    for (const BattleTilePlace& tile : plan.tiles) {
        for (const BattleContent c : tile.tabs) {
            if (tile.own == own) {
                all.emplace_back(c, open(tile) == c);
            }
        }
    }
    const auto& clicked = clicked_[own ? 0 : 1];
    const auto last =
        std::ranges::find_if(all, [&](const auto& t) { return !clicked.empty() && t.first == clicked.front(); });
    const std::size_t start = last == all.end() ? 0 : static_cast<std::size_t>(last - all.begin());
    for (std::size_t k = 1; k <= all.size(); ++k) {
        const auto& [what, seen] = all[(start + k) % all.size()];
        if (!seen) {
            click(own, what);
            return true;
        }
    }
    return false;
}

// ---- long lists ----------------------------------------------------------------------------------------------------

std::optional<std::size_t> battle_list_entry(std::size_t entries, std::size_t first, std::size_t row) noexcept {
    const bool above = first > 0 && row == 0;
    const bool below = first + kBattleWindowRows < entries && row + 1 == kBattleWindowRows;
    if (above || below || row >= kBattleWindowRows || first + row >= entries) {
        return std::nullopt;
    }
    return first + row;
}

std::size_t battle_list_scrolled(std::size_t entries, std::size_t first, std::int32_t rows) noexcept {
    const std::size_t last = entries > kBattleWindowRows ? entries - kBattleWindowRows : 0;
    const auto to = static_cast<std::int64_t>(std::min(first, last)) + rows;
    return static_cast<std::size_t>(std::clamp<std::int64_t>(to, 0, static_cast<std::int64_t>(last)));
}

}  // namespace openmoo2::ui
