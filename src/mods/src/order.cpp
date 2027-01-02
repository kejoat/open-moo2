// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The order of the mods and the numbers they leave (order.hpp).
#include "openmoo2/mods/order.hpp"

#include <algorithm>
#include <format>
#include <map>
#include <optional>
#include <ranges>
#include <tuple>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/own_name.hpp"
#include "openmoo2/sim/rule_options.hpp"

namespace openmoo2::mods {
namespace {

using package::Said;

// The mods that still count, and why the others do not.
class Resolver {
public:
    explicit Resolver(const std::vector<std::shared_ptr<const Mod>>& wish) : wish_(wish), in_(wish.size(), true) {}

    LoadOrder run() {
        one_of_each();
        circles();  // mods that need each other in a circle are out, whatever else is said of them
        conflicts();
        circles();
        for (const LeftOut& l : out_.left_out) {
            OPENMOO2_LOG_WARN("mods", "mod {} {} does not count: {}", wish_[l.mod]->head.id,
                              wish_[l.mod]->head.version.text(), log::untrusted(l.why.en));
        }
        return std::move(out_);
    }

private:
    void leave(std::size_t mod, std::string en, std::string de) {
        if (in_[mod]) {
            in_[mod] = false;
            out_.left_out.push_back({.mod = mod, .why = {std::move(en), std::move(de)}});
        }
    }
    // The mod with this id that counts.
    [[nodiscard]] std::optional<std::size_t> find(std::string_view id) const {
        for (std::size_t i = 0; i < wish_.size(); ++i) {
            if (in_[i] && wish_[i]->head.id == id) {
                return i;
            }
        }
        return std::nullopt;
    }
    [[nodiscard]] std::string title(std::size_t mod, std::string_view language) const {
        return wish_[mod]->title(language);
    }

    // Two files of one mod: the first one in the player's order counts.
    void one_of_each() {
        for (std::size_t i = 0; i < wish_.size(); ++i) {
            if (const auto first = find(wish_[i]->head.id); first && *first < i) {
                leave(i,
                      std::format("the version {} of this mod is switched on, too", wish_[*first]->head.version.text()),
                      std::format("die Version {} dieses Mods ist auch eingeschaltet",
                                  wish_[*first]->head.version.text()));
            }
        }
    }

    // Until nothing changes: who needs something that does not count, does not count either.
    void needs() {
        for (bool changed = true; changed;) {
            changed = false;
            for (std::size_t i = 0; i < wish_.size(); ++i) {
                for (const package::Need& n : wish_[i]->head.needs_mods) {
                    if (in_[i] && !need(i, n)) {
                        changed = true;
                    }
                }
            }
        }
    }
    bool need(std::size_t i, const package::Need& n) {
        const auto other = find(n.id);
        const std::string wanted = n.version.text();
        if (!other) {
            leave(i, std::format("it needs the mod {} {}, which is missing or switched off", n.id, wanted),
                  std::format("er braucht den Mod {} {}, der fehlt oder ausgeschaltet ist", n.id, wanted));
            return false;
        }
        const Mod& m = *wish_[*other];
        if (!m.head.version.serves(n.version)) {
            leave(i, std::format("it needs the mod {} {}, here is {}", n.id, wanted, m.head.version.text()),
                  std::format("er braucht den Mod {} {}, hier ist {}", n.id, wanted, m.head.version.text()));
            return false;
        }
        if (!n.sha256.empty() && n.sha256 != m.sha256) {
            constexpr std::size_t kDigits = 16;
            leave(i, std::format("it needs exactly the file {} of the mod {}", n.sha256.substr(0, kDigits), n.id),
                  std::format("er braucht genau die Datei {} des Mods {}", n.sha256.substr(0, kDigits), n.id));
            return false;
        }
        return true;
    }

    // Who needs something that does not count is left out, and so are needs in a circle.
    void circles() {
        needs();
        while (!sorted()) {
            needs();
        }
    }

    // Whether mod i gives way to mod k: it says so. When both say so, only the lower one in the player's order does.
    [[nodiscard]] bool gives_way(std::size_t i, std::size_t k) const {
        const auto names = [this](std::size_t a, std::size_t b) {
            return std::ranges::any_of(wish_[a]->not_with, [&](const NotWith& n) { return n.id == wish_[b]->head.id; });
        };
        return in_[i] && in_[k] && i != k && names(i, k) && (i > k || !names(k, i));
    }
    // A mod that counts and that mod i gives way to.
    [[nodiscard]] std::optional<std::size_t> gives_way_to(std::size_t i) const {
        for (std::size_t k = 0; k < wish_.size(); ++k) {
            if (gives_way(i, k)) {
                return k;
            }
        }
        return std::nullopt;
    }
    // The first mod that gives way to another one: mod k itself or one it needs, however far down.
    [[nodiscard]] std::optional<std::size_t> open_beneath(std::size_t k) const {
        std::vector<std::size_t> way{k};
        for (std::size_t at = 0; at < way.size(); ++at) {
            if (gives_way_to(way[at])) {
                return way[at];
            }
            for (const package::Need& n : wish_[way[at]]->head.needs_mods) {
                if (const auto other = find(n.id); other && std::ranges::find(way, *other) == way.end()) {
                    way.push_back(*other);
                }
            }
        }
        return std::nullopt;
    }

    // Of two mods that do not go together one is left out, but only beside a mod that counts: a mod is never left out
    // because of another one that does not count itself (#2157). So a mod gives way first to those of which nothing can
    // take them out any more. In a circle (A not with B, B not with C, C not with A) the upper one stays.
    void conflicts() {
        while (leave_one()) {
            needs();
        }
    }
    bool leave_one() {
        std::optional<std::size_t> first;
        for (std::size_t i = 0; i < wish_.size(); ++i) {
            for (std::size_t k = 0; k < wish_.size(); ++k) {
                if (!gives_way(i, k)) {
                    continue;
                }
                if (!open_beneath(k)) {
                    leave_beside(i, k);
                    return true;
                }
                first = first ? first : i;
            }
        }
        if (!first) {
            return false;
        }
        leave_one_of_circle(*first);
        return true;
    }
    // Each one waits for another: walk until one comes again. In that circle the uppermost one stays, and the one it is
    // against is left out; the others are then looked at as before.
    void leave_one_of_circle(std::size_t at) {
        std::vector<std::size_t> way;
        while (std::ranges::find(way, at) == way.end()) {
            way.push_back(at);
            at = open_beneath(*gives_way_to(at)).value_or(at);
        }
        way.erase(way.begin(), std::ranges::find(way, at));
        std::string names;
        for (const std::size_t i : way) {
            names += wish_[i]->head.id + " > ";
            if (const std::size_t k = *gives_way_to(i); !gives_way_to(k)) {
                names += wish_[k]->head.id + " > ";  // it is in the way through what it needs
            }
        }
        names += wish_[way.front()]->head.id;
        const std::size_t loser = *gives_way_to(*std::ranges::min_element(way));
        leave(loser, std::format("these mods do not go together in a circle: {}", names),
              std::format("diese Mods vertragen sich im Kreis nicht: {}", names));
    }
    // Leaves mod i out, which does not want to be beside mod k.
    void leave_beside(std::size_t i, std::size_t k) {
        const Mod& own = *wish_[i];
        const auto n = std::ranges::find(own.not_with, wish_[k]->head.id, &NotWith::id);
        const auto why = [&](std::string_view language) {
            if (n->why.empty()) {
                return std::string{};
            }
            std::string text = own.words.find(n->why, language, own.head.default_language);
            if (text.ends_with('.')) {
                text.pop_back();  // the sentence around it has its own (#2001)
            }
            return text.find_first_not_of(' ') == std::string::npos ? std::string{} : ": " + text;
        };
        leave(i, std::format("it does not go together with {}{}", title(k, "en"), why("en")),
              std::format("er verträgt sich nicht mit {}{}", title(k, "de"), why("de")));
    }

    // Puts them in order: what others need first, then the hints, then the player's order. False = a circle was found
    // and its mods were left out; then the needs have to be looked at again.
    bool sorted() {
        out_.order.clear();
        std::vector<bool> placed(wish_.size(), false);
        const auto waits_for = [&](std::size_t i, bool hints) -> std::optional<std::size_t> {
            for (const package::Need& n : wish_[i]->head.needs_mods) {
                if (const auto other = find(n.id); other && !placed[*other]) {
                    return other;
                }
            }
            for (const std::string& id : hints ? wish_[i]->after : std::vector<std::string>{}) {
                if (const auto other = find(id); other && !placed[*other]) {
                    return other;
                }
            }
            return std::nullopt;
        };
        const auto count = static_cast<std::size_t>(std::ranges::count(in_, true));
        // Hints in a circle do not count; needs in a circle leave their mods out.
        for (bool hints = true; out_.order.size() < count;) {
            std::optional<std::size_t> next;
            for (std::size_t i = 0; i < wish_.size() && !next; ++i) {
                if (in_[i] && !placed[i] && !waits_for(i, hints)) {
                    next = i;
                }
            }
            if (next) {
                placed[*next] = true;
                out_.order.push_back(*next);
                hints = true;
                continue;
            }
            if (std::exchange(hints, false)) {
                continue;
            }
            leave_circle(placed, waits_for);
            return false;
        }
        return true;
    }
    // Walks along the needs until a mod comes again; everything from there on is the circle.
    template <class Waits>
    void leave_circle(const std::vector<bool>& placed, const Waits& waits_for) {
        std::size_t at = 0;
        while (!in_[at] || placed[at]) {
            ++at;
        }
        std::vector<std::size_t> way;
        while (std::ranges::find(way, at) == way.end()) {
            way.push_back(at);
            at = waits_for(at, false).value_or(at);
        }
        way.erase(way.begin(), std::ranges::find(way, at));
        std::string names;
        for (const std::size_t i : way) {
            names += wish_[i]->head.id + " > ";
        }
        names += wish_[way.front()]->head.id;
        for (const std::size_t i : way) {
            leave(i, std::format("these mods need each other in a circle: {}", names),
                  std::format("diese Mods brauchen einander im Kreis: {}", names));
        }
    }

    const std::vector<std::shared_ptr<const Mod>>& wish_;
    std::vector<bool> in_;
    LoadOrder out_{};
};

// Whether a number is the one a message names: "combat.weapons.2.3", with N for every row or column.
bool is_named(std::string_view place, std::string_view named) {
    while (true) {
        const std::size_t end = place.find('.'), named_end = named.find('.');
        const std::string_view wanted = named.substr(0, named_end);
        if (wanted != "N" && wanted != place.substr(0, end)) {
            return false;
        }
        if (end == std::string_view::npos || named_end == std::string_view::npos) {
            return end == named_end;
        }
        place.remove_prefix(end + 1);
        named.remove_prefix(named_end + 1);
    }
}

// The sentence for a fault of the readers. One number outside its limits is told as such, in both languages (#1983),
// and so is a research branch that stands twice (#2157).
package::Said said(std::string_view why) {
    constexpr std::string_view kBranch = "': branch ", kTwice = " stands twice";
    const std::size_t branch = why.find(kBranch), twice = why.find(kTwice);
    if (why.starts_with('\'') && branch != std::string_view::npos && twice != std::string_view::npos &&
        branch < twice) {
        const std::string_view place = why.substr(1, branch - 1);
        const std::string_view value = why.substr(branch + kBranch.size(), twice - branch - kBranch.size());
        return {std::format("\"{}\": branch {} stands twice, each is allowed once", place, value),
                std::format("\"{}\": Zweig {} steht doppelt, jeder ist nur einmal erlaubt", place, value)};
    }
    constexpr std::string_view kIs = "': ", kOutside = " is outside ", kRange = "..";
    const std::size_t name = why.find(kIs), outside = why.find(kOutside), range = why.find(kRange);
    if (why.starts_with('\'') && name != std::string_view::npos && outside != std::string_view::npos &&
        range != std::string_view::npos && name < outside && outside < range) {
        const std::string_view place = why.substr(1, name - 1);
        const std::string_view value = why.substr(name + kIs.size(), outside - name - kIs.size());
        const std::string_view lowest = why.substr(outside + kOutside.size(), range - outside - kOutside.size());
        const std::string_view highest = why.substr(range + kRange.size());
        return {std::format("\"{}\" must be a whole number from {} to {}, not {}", place, lowest, highest, value),
                std::format("\"{}\" muss eine ganze Zahl von {} bis {} sein, nicht {}", place, lowest, highest, value)};
    }
    return {std::format("these numbers do not go together: {}", why),
            std::format("diese Zahlen passen nicht zusammen (auf Englisch: {})", why)};
}

// The names between the signs ' of a message.
std::vector<std::string_view> names_in(std::string_view text) {
    std::vector<std::string_view> out;
    for (std::size_t begin = text.find('\''); begin != std::string_view::npos;) {
        const std::size_t end = text.find('\'', begin + 1);
        if (end == std::string_view::npos) {
            break;
        }
        out.push_back(text.substr(begin + 1, end - begin - 1));
        begin = text.find('\'', end + 1);
    }
    return out;
}

}  // namespace

LoadOrder load_order(const std::vector<std::shared_ptr<const Mod>>& wish) {
    return Resolver{wish}.run();
}

ChangedRules apply_mods(const RuleFile& base, const std::vector<std::shared_ptr<const Mod>>& wish,
                        const std::vector<std::size_t>& order, const sim::RuleLimits& limits) {
    ChangedRules out{.numbers = base};
    // Who wants which value for a place, in the order they count in: the last one has it.
    std::map<std::tuple<std::string_view, std::uint32_t, std::uint32_t>,
             std::vector<std::pair<std::size_t, std::int32_t>>>
        wanted;
    for (const std::size_t m : order) {
        for (const Number& n : wish[m]->numbers) {
            const auto table = out.numbers.tables.find(n.table);
            if (table == out.numbers.tables.end() || n.row >= table->second.rows || n.col >= table->second.cols) {
                continue;  // read_mod() has refused such a number
            }
            std::int32_t& value = table->second.values[(std::size_t{n.row} * table->second.cols) + n.col];
            wanted[{n.table, n.row, n.col}].emplace_back(m, n.value);
            value = n.value;
        }
    }
    // Every mod whose value does not count lost against the last one, not against the next (#2157).
    for (const auto& [place, who] : wanted) {
        const auto& [table, row, col] = place;
        const auto limit = limits.find(table);
        const auto& [winner, counts] = who.back();
        for (const auto& [m, value] : who) {
            if (m != winner && value != counts) {
                out.contests.push_back(
                    {.place = limit == limits.end() ? std::string{table} : place_name(table, limit->second, row, col),
                     .loser = m,
                     .winner = winner});
            }
        }
    }
    return out;
}

SetSwitches switches_of(const std::vector<std::shared_ptr<const Mod>>& wish, const std::vector<std::size_t>& order,
                        std::string_view language) {
    // Who wants what on a line, in the order they count in; "" = the original's way.
    struct Wanted {
        std::string_view first{};  // an option of the line
        std::vector<std::pair<std::size_t, std::string_view>> by{};
    };
    std::vector<Wanted> lines;
    for (const std::size_t m : order) {
        for (const Switch& s : wish[m]->switches) {
            auto line = std::ranges::find_if(
                lines, [&s](const Wanted& w) { return w.first == s.id || sim::exclude_each_other(w.first, s.id); });
            if (line == lines.end()) {
                line = lines.insert(lines.end(), Wanted{.first = s.id});
            }
            // Of several steps in one mod the one that is on says it all.
            if (line->by.empty() || line->by.back().first != m) {
                line->by.emplace_back(m, std::string_view{});
            }
            if (s.on) {
                line->by.back().second = s.id;
            }
        }
    }
    SetSwitches out;
    for (const Wanted& w : lines) {
        const auto& [winner, chosen] = w.by.back();
        const Mod& mod = *wish[winner];
        out.lines.push_back({.id = std::string{chosen.empty() ? w.first : chosen},
                             .on = !chosen.empty(),
                             .mod = mod.head.id,
                             .name = mod.title(language)});
        for (const auto& [m, his] : w.by) {
            if (his != chosen) {
                out.contests.push_back({.place = out.lines.back().id, .loser = m, .winner = winner});
            }
        }
    }
    std::ranges::sort(out.lines, {}, &sim::ModLine::id);
    return out;
}

NameList own_names(const std::vector<std::shared_ptr<const Mod>>& wish, const std::vector<std::size_t>& order,
                   std::string_view language) {
    NameList out;
    for (const std::size_t m : order) {
        const Mod& mod = *wish[m];
        for (const std::string_view l : {std::string_view{mod.head.default_language}, language}) {
            if (const auto list = mod.names.find(l); list != mod.names.end()) {
                for (const auto& [thing, name] : list->second) {
                    out.insert_or_assign(thing, name);
                    // The word for several belongs to the name of one: without one here an older one is gone, too.
                    const auto one = formats::named_thing(thing);
                    const auto several = one ? formats::several_of(*one) : std::nullopt;
                    if (several && !list->second.contains(several->written())) {
                        out.erase(several->written());
                    }
                }
            }
        }
    }
    return out;
}

Clash clash_of(std::string_view fault, const std::vector<std::shared_ptr<const Mod>>& wish,
               const std::vector<std::size_t>& order, const sim::RuleLimits& limits) {
    // In front stands the program's own file, which is not the one to look into.
    const std::size_t own = fault.find(": '");
    const std::string_view why = own == std::string_view::npos ? fault : fault.substr(own + 2);
    Clash out{.problem = {.text = said(why)}};
    const std::vector<std::string_view> named = names_in(why);
    for (const std::size_t m : order | std::views::reverse) {
        for (const Number& n : wish[m]->numbers) {
            const auto limit = limits.find(n.table);
            const std::string place =
                limit == limits.end() ? n.table : place_name(n.table, limit->second, n.row, n.col);
            if (std::ranges::any_of(named, [&](std::string_view name) { return is_named(place, name); })) {
                out.mod = m;
                out.problem.file = n.file;
                out.problem.line = n.line;
                return out;
            }
        }
    }
    return out;
}

}  // namespace openmoo2::mods
