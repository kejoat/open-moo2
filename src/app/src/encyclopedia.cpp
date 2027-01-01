// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The Remake's encyclopedia (encyclopedia.hpp): builds its pages from the player's help records and the rule tables,
// and the branches of the technology tree.
#include "openmoo2/app/encyclopedia.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "book_links.hpp"
#include "book_texts.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/content/new_game_data.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/research_state.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/building_rules.hpp"
#include "openmoo2/sim/council.hpp"
#include "openmoo2/sim/design_editor.hpp"
#include "openmoo2/sim/research_view.hpp"
#include "openmoo2/sim/ship_design.hpp"
#include "openmoo2/sim/tech_tree.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/book_pictures.hpp"
#include "openmoo2/ui/encyclopedia_screen.hpp"
#include "openmoo2/ui/help_window.hpp"
#include "openmoo2/ui/map_values.hpp"
#include "openmoo2/ui/planet_words.hpp"
#include "openmoo2/ui/tech_tree_screen.hpp"
#include "openmoo2/ui/turning_picture.hpp"
#include "switch_asks.hpp"

namespace openmoo2::app {
namespace {

using ui::BookArea;
using ui::BookPage;

// Numbers of help records (docs/re/formats/lbx-text.md "Help records"): the technologies have the number of the
// application; these ranges are the other subjects of the encyclopedia.
constexpr std::uint16_t kHowToFirst = 212, kHowToLast = 227;
// Record 228 stands for "no modification": its text says that nobody should see it.
constexpr std::uint16_t kModFirst = 229, kModLast = 240;
// Record 338 heads the chain of the planets list's column helps: its button leads to the first of them.
constexpr std::uint16_t kPlanetColumns = 338;
constexpr std::uint16_t kPlanetFirst = 339, kPlanetLast = 342;
constexpr std::uint16_t kClimateRecord = 339, kMineralRecord = 341, kSizeRecord = 342;
constexpr std::uint16_t kStatFirst = 443, kAbilityFirst = 452, kGovernmentFirst = 474, kPickLast = 477;
constexpr std::uint16_t kRaceFirst = 630, kRaceLast = 642;
constexpr std::size_t kCategoryNames = 660;  // E string of the first category
constexpr std::size_t kHelpCategories = 14;  // the category lists of the help archive that hold technologies
constexpr std::size_t kListRecord = 84, kListTitle = 80, kTableHeader = 4;
constexpr std::size_t kAppNameBase = 83;
constexpr std::size_t kModificationNameBase = 466;  // + weapon modification 1..14, the long names
constexpr std::size_t kBranchNameMessage = 64;      // BILLTEXT.LBX: + the branch 1..8, as the research box's lists
// The modification each of the help records from kModFirst on is about; 0 = the list of names does not have it. Its
// texts call one or the other name.
constexpr std::array<std::size_t, 12> kModificationOfRecord{1, 0, 2, 7, 3, 6, 4, 5, 8, 11, 12, 0};
constexpr int kKnownFromStart = 0;
// Buildings that cost less in place of a smaller one, and the one that costs more each time it is built on a planet
// (Economy::product_cost).
constexpr std::array<std::size_t, 4> kReplacingBuildings{0x08, 0x17, 0x18, 0x29};
constexpr std::size_t kRepeatedBuilding = 0x2C;

// The data's text in the fonts' codes as UTF-8 for searching and sorting: the fonts of a language keep its letters on
// ASCII signs (docs/re/formats/lbx-text.md "Letters beyond ASCII"), our own words have the Latin-1 codes.
std::string key_of(std::string_view text, DataLanguage data) {
    std::string shown;
    std::ranges::copy_if(text, std::back_inserter(shown), [](char c) {
        const auto u = static_cast<unsigned char>(c);
        return u >= 0x20 && (u < 0x80 || render::font_text_to_utf8({&c, 1}, DataLanguage::english) != "?");
    });  // soft hyphens and colour codes have no letter
    return render::font_text_to_utf8(shown, data);
}

// A text of our own, in the fonts' codes.
std::string own(std::string_view utf8) {
    return render::utf8_to_font_text(utf8);
}

// What the viewer may see of his own research: nothing without a game, or while nobody has sat down.
std::optional<sim::ResearchState> own_research(const Session& session) {
    if (!human_at_computer(session)) {
        return std::nullopt;
    }
    auto state = save::to_research_state(*session.save);
    if (!state) {
        OPENMOO2_LOG_WARN("app", "technology tree: {}", state.error().message);
        return std::nullopt;
    }
    return std::move(*state);
}

// How the empire of whoever sits at the computer stands to a technology; without anybody every page is general.
ui::BookState state_of(const Session& session, const sim::ResearchRules& rules,
                       const std::optional<sim::ResearchState>& own, int app) {
    const auto reader = human_at_computer(session);
    if (!own || !reader || app <= 0) {
        return ui::BookState::general;
    }
    switch (sim::tech_reach(rules, *own, static_cast<int>(*reader), app)) {
        case sim::TechReach::have:
            return ui::BookState::have;
        case sim::TechReach::reachable:
            return ui::BookState::reachable;
        default:
            return ui::BookState::future;
    }
}

// Makes the book once per opening: one method per area.
class Builder {
public:
    explicit Builder(Session& session)
        : session_(session),
          assets_(*session.assets),
          held_(play_rules(session)),
          rules_(*held_),
          data_language_(static_cast<DataLanguage>(session.assets->language())) {
        if (!session.save) {
            return;
        }
        own_ = own_research(session);
        if (auto state = save::to_research_state(*session.save)) {
            game_ = state->options;
        } else {
            OPENMOO2_LOG_WARN("app", "encyclopedia: the choices of the game are not known: {}", state.error().message);
        }
    }

    Expected<std::shared_ptr<const ui::Book>, std::string> build() {
        auto names = assets_.shown_tech_names();
        if (!names) {
            return Unexpected<std::string>{names.error()};
        }
        names_ = std::move(*names);
        technologies();
        buildings();
        ship_parts();
        planets();
        races_and_abilities();
        how_to();
        own_rules();
        link();
        if (book_.pages.empty()) {
            return Unexpected<std::string>{"encyclopedia: no page could be made from the data"};
        }
        OPENMOO2_LOG_DEBUG("app", "encyclopedia: {} pages", book_.pages.size());
        return std::shared_ptr<const ui::Book>{std::make_shared<ui::Book>(std::move(book_))};
    }

private:
    [[nodiscard]] std::string tr(std::string_view english, std::string_view german) const {
        return own(session_.language == Language::german ? german : english);
    }
    [[nodiscard]] std::string name_at(std::size_t index) const {
        return index < names_->size() ? (*names_)[index] : std::string{};
    }
    [[nodiscard]] std::string app_name(int app) const { return name_at(kAppNameBase + static_cast<std::size_t>(app)); }

    // The page of help record `record`; false when the record is missing or says nothing.
    bool record_page(BookPage& page, std::uint16_t record) {
        auto read = assets_.help_record(record);
        if (!read) {
            OPENMOO2_LOG_DEBUG("app", "encyclopedia: help record {}: {}", record, read.error());
            return false;
        }
        page.record = record;
        page.text = std::move(read->text);
        if (page.name.empty()) {
            if (read->data_title != read->title) {
                page.also = key_of(read->data_title, data_language_);
            }
            page.name = std::move(read->title);
        } else if (!assets_.own_names().empty()) {
            page.also = key_of(read->data_title, data_language_);  // a mod may call it otherwise (#2503)
        }
        return !page.name.empty() && !page.text.empty();
    }

    // Below the text of the data: what the rules of this game do and that text does not say (#2470). A sentence that
    // names a technology the player has hidden (#2418) stays out: so the book is made for one choice of what is hidden.
    void add_own_text(BookPage& page, int tech) {
        const std::string more = own_text(
            tech, session_.language,
            {.option_on = [this](std::string_view id) { return rule_option_on(session_, id); },
             .changed_numbers = session_.rules.identity().own || !active_rule_changes(session_).empty(),
             .name =
                 [this](int app) {
                     const auto state = state_of(session_, rules_.research, own_, app);
                     return ui::book_hidden(state, session_.comforts.book_hide) ? std::string{} : title_of(app);
                 },
             .modification =
                 [this](int number) {
                     return trimmed(name_at(kModificationNameBase + static_cast<std::size_t>(number)));
                 }});
        if (!more.empty()) {
            page.text += "\n\n" + more;
        }
    }
    // What the page of a technology is called: the title of its help record, which the list of names often writes
    // otherwise (#2678).
    [[nodiscard]] std::string title_of(int app) {
        const auto [known, fresh] = titles_.try_emplace(app);
        if (fresh) {
            const auto record = assets_.help_record(static_cast<std::uint16_t>(app));
            known->second = trimmed(record ? record->title : std::string{});
            if (known->second.empty()) {
                known->second = trimmed(app_name(app));
            }
        }
        return known->second;
    }
    // Some names of the data begin or end with a blank (#1841).
    [[nodiscard]] static std::string trimmed(std::string name) {
        name.erase(0, std::min(name.find_first_not_of(' '), name.size()));
        name.erase(name.find_last_not_of(' ') + 1);
        return name;
    }

    // Puts a picture of the data on a page; a missing one leaves the page without.
    void picture(BookPage& page, std::string_view archive, std::size_t entry) {
        auto header = assets_.picture(archive, entry);
        auto sprite = assets_.sprite(archive, entry);
        if (header && sprite) {
            page.picture = std::move(*sprite);
            page.palette = (*header)->palette;
        }
    }

    // Adds a finished page and returns its index.
    std::size_t add(BookPage page) {
        // Some names of the data begin or end with a blank: they would sort before all others (#1841).
        page.name.erase(0, std::min(page.name.find_first_not_of(' '), page.name.size()));
        page.name.erase(page.name.find_last_not_of(' ') + 1);
        page.key = key_of(page.name, data_language_);
        book_.pages.push_back(std::move(page));
        return book_.pages.size() - 1;
    }

    // A new heading of the lists; what belongs to none stands below the last one.
    int add_group(std::string name) {
        book_.groups.push_back(std::move(name));
        return static_cast<int>(book_.groups.size()) - 1;
    }
    [[nodiscard]] int group_of(int app) const {
        const auto found = app_group_.find(app);
        return found == app_group_.end() ? other_ : found->second;
    }

    // The technologies the original's own reference lists (the category lists of the help archive), with its names for
    // the categories; one that stands in two of them belongs to the first (#2469).
    [[nodiscard]] std::set<int> listed_apps() {
        std::set<int> out;
        for (std::size_t k = 1; k <= kHelpCategories; ++k) {
            auto bytes = assets_.help_entry(k);
            if (!bytes) {
                continue;
            }
            std::string name = word(kCategoryNames + k - 1);
            const int group = add_group(name.empty() ? tr("Other", "Weitere") : std::move(name));
            for (std::size_t at = kTableHeader; at + kListRecord <= bytes->size(); at += kListRecord) {
                const std::span<const std::uint8_t> raw = bytes->subspan(at + kListTitle, 3);
                const auto index = static_cast<int>(raw[0] | (raw[1] << 8U) | (raw[2] << 16U));
                if (index > 0 && index < sim::kResearchApps) {
                    out.insert(index);
                    app_group_.try_emplace(index, group);
                }
            }
        }
        other_ = add_group(tr("Other", "Weitere"));
        return out;
    }

    // One page per technology, linked to the others of its field.
    void technologies() {
        const sim::ResearchRules& r = rules_.research;
        for (const int app : listed_apps()) {
            BookPage page{.area = BookArea::technologies};
            if (!record_page(page, static_cast<std::uint16_t>(app))) {
                continue;
            }
            add_own_text(page, app);
            picture(page, "APP_PICS.LBX", static_cast<std::size_t>(app));
            page.turns = app;
            research_facts(page, app);
            page.state = state_of(session_, r, own_, app);
            page.group = group_of(app);
            tech_page_[app] = add(std::move(page));
        }
        for (const auto& [app, at] : tech_page_) {
            const int field = r.app_field[static_cast<std::size_t>(app)];
            if (field <= kKnownFromStart || field >= sim::kFirstRepeatField) {
                continue;
            }
            std::vector<std::size_t> others;
            for (const int other : r.field_apps[static_cast<std::size_t>(field)]) {
                if (const auto found = tech_page_.find(other); other != app && found != tech_page_.end()) {
                    others.push_back(found->second);
                }
            }
            sentence(at, "The same field of research also holds ", "Zum selben Forschungsgebiet gehören auch ",
                     std::move(others));
        }
    }

    // Field and research cost of one application.
    void research_facts(BookPage& page, int app) {
        const sim::ResearchRules& r = rules_.research;
        const int field = r.app_field[static_cast<std::size_t>(app)];
        if (field < 0 || field >= sim::kResearchFields || field == sim::kUnreachableField || !on_a_branch(field)) {
            page.facts.push_back({tr("Research:", "Forschung:"), tr("cannot be researched", "nicht erforschbar")});
        } else if (field == kKnownFromStart) {
            page.facts.push_back({tr("Research:", "Forschung:"), tr("known from the start", "von Beginn an bekannt")});
        } else {
            page.facts.push_back({tr("Field:", "Gebiet:"), name_at(static_cast<std::size_t>(field))});
            if (game_ && sim::left_out_of_game(*game_, r, app)) {  // the same for all, so it tells nothing of anybody
                page.facts.push_back({tr("Research:", "Forschung:"),
                                      tr("cannot be researched in this game", "in diesem Spiel nicht erforschbar")});
                return;
            }
            const std::string_view points = ui::research_unit(assets_.language());
            // With the half price of further technologies: what this field costs the player next (#1692).
            std::int64_t price = r.cost_of(field);
            // In a hot seat the viewer may be another one than who sits there, and a half price tells what an empire
            // has.
            if (const auto reader = human_at_computer(session_); r.half_further && reader) {
                if (const auto state = save::to_research_state(*session_.save); state && *reader < state->num_players) {
                    price = sim::next_field_cost(state->players, *reader, field, r);
                }
            }
            std::string cost = std::format("{} {}", price, points);
            if (field >= sim::kFirstRepeatField) {
                cost += std::format(", +{} {}", r.hyper_step, points) + tr(" per level", " je Stufe");
            }
            page.facts.push_back({tr("Research:", "Forschung:"), cost});
        }
    }

    // Whether a branch of the running rules leads to the field: a mod can cut one off (#2297).
    [[nodiscard]] bool on_a_branch(int field) {
        if (field == kKnownFromStart) {
            return true;
        }
        if (branch_fields_.empty()) {
            for (const auto& branch : sim::tech_tree(rules_.research, nullptr, -1)) {
                for (const sim::TreeStep& step : branch) {
                    branch_fields_.insert(step.field);
                }
            }
        }
        return branch_fields_.contains(field);
    }

    // One page per building with cost, upkeep and its technology.
    void buildings() {
        const sim::EconomyRules& economy = rules_.economy;
        for (std::size_t id = 1; id < sim::kEconomyBuildingIds - 1; ++id) {
            const std::uint16_t record = sim::kBuildingHelpRecord[id];
            BookPage page{.area = BookArea::buildings, .name = name_at(sim::kBuildingNameBase + id)};
            page.group = other_;
            if (record == 0 || page.name.empty() || !record_page(page, record)) {
                continue;
            }
            std::string cost = industry(std::format("{}", economy.building_cost[id]));
            if (std::ranges::find(kReplacingBuildings, id) != kReplacingBuildings.end()) {
                cost += tr(", less in place of a smaller one", ", weniger als Ersatz für ein kleineres");
            } else if (id == kRepeatedBuilding) {
                cost += tr(", more each further time", ", jedes weitere Mal mehr");
            }
            page.facts.push_back({tr("Cost:", "Kosten:"), std::move(cost)});
            page.facts.push_back(
                {tr("Upkeep:", "Unterhalt:"), money(economy.building_upkeep[id]) + tr(" per turn", " je Spielzug")});
            const int tech = id < rules_.ai.building_tech.size() ? rules_.ai.building_tech[id] : 0;
            if (tech > 0 && tech < sim::kResearchApps) {
                page.state = state_of(session_, rules_.research, own_, tech);
                page.group = group_of(tech);
                add_own_text(page, tech);
                research_facts(page, tech);
                picture(page, "APP_PICS.LBX", static_cast<std::size_t>(tech));
                page.turns = tech;
            }
            const std::size_t at = add(std::move(page));
            enables(tech, at);
        }
    }

    // A link from a technology's page to what it gives, and back.
    void enables(int tech, std::size_t page) {
        const auto found = tech_page_.find(tech);
        if (found == tech_page_.end()) {
            return;
        }
        // What it gives stands on its page with the numbers of the running rules, so nobody has to follow the link
        // (#2470).
        std::vector<ui::BookFact>& facts = book_.pages[found->second].facts;
        const std::vector<ui::BookFact>& given = book_.pages[page].facts;
        if (book_.pages[page].area == BookArea::buildings) {  // its first two facts are cost and upkeep
            facts.push_back(
                {tr("Building:", "Gebäude:"), given.at(0).value + tr("; upkeep ", "; Unterhalt ") + given.at(1).value});
        } else {
            facts.push_back({tr("Ship part:", "Schiffsteil:"), given.at(0).value});
            facts.insert(facts.end(), given.begin() + 1, given.end());
        }
        if (book_.pages[page].area == BookArea::buildings) {
            sentence(found->second, "It makes a building possible: ", "Sie ermöglicht ein Gebäude: ", {page});
        } else {
            sentence(found->second, "It gives a ship part: ", "Sie bringt ein Schiffsteil: ", {page});
        }
        sentence(page, "The technology for it: ", "Die Technologie dafür: ", {found->second});
    }

    // Names other pages below the text of `page`, unless the text does it already (#2816). Without words of its own it
    // only links those that the text names.
    void sentence(std::size_t page, std::string_view english, std::string_view german, std::vector<std::size_t> to) {
        if (!to.empty()) {
            sentences_[page].push_back({.before = tr(english, german), .after = ".", .pages = std::move(to)});
        }
    }

    // One part of a ship: named after its technology, described by that technology's record.
    void part(int tech, std::string_view english, std::string_view german, std::vector<ui::BookFact> facts, int group,
              const std::string& note = {}) {
        if (tech <= 0 || tech >= sim::kResearchApps) {
            return;
        }
        BookPage page{.area = BookArea::ship_parts, .name = app_name(tech)};
        if (page.name.empty() || !record_page(page, static_cast<std::uint16_t>(tech))) {
            return;
        }
        add_own_text(page, tech);
        page.record = 0;  // the help record belongs to the technology's page
        page.group = group;
        page.state = state_of(session_, rules_.research, own_, tech);
        picture(page, "APP_PICS.LBX", static_cast<std::size_t>(tech));
        page.turns = tech;
        page.facts.push_back({tr("Kind:", "Art:"), tr(english, german)});
        std::ranges::move(facts, std::back_inserter(page.facts));
        if (note.find_first_not_of(' ') != std::string::npos) {
            page.facts.push_back({tr("In short:", "Kurz:"), note});
        }
        const std::size_t at = add(std::move(page));
        enables(tech, at);
    }

    // What a building or a part of a ship costs is industry; only buying it takes money, and more of it.
    [[nodiscard]] std::string industry(std::string_view amount) const {
        return std::format("{} {}", amount, tr("industry", "Industrie"));
    }
    // Money as the player's game writes it.
    [[nodiscard]] std::string_view unit() const { return ui::money_unit(assets_.language()); }
    [[nodiscard]] std::string money(std::int32_t amount) const { return std::format("{} {}", amount, unit()); }
    // The values of the six hull classes (or of the smallest and the largest load) as one: "5 to 200".
    [[nodiscard]] std::string by_hull(std::span<const std::int32_t> values) const {
        const auto [low, high] = std::ranges::minmax(values);
        return low == high ? std::format("{}", low) : std::format("{}{}{}", low, tr(" to ", " bis "), high);
    }
    [[nodiscard]] std::vector<ui::BookFact> hull_sizes(std::span<const std::int32_t> row) const {
        return {{tr("Space by hull:", "Platz je Rumpf:"), by_hull(row.subspan(1, 6))},
                {tr("Cost by hull:", "Kosten:"), industry(by_hull(row.subspan(7, 6)))}};
    }

    // The line the design screen shows for a weapon or a system: the data's own words (#2470); empty when there is
    // none.
    [[nodiscard]] static std::string note_at(
        const Expected<std::shared_ptr<const std::vector<std::string>>, std::string>& notes, std::size_t id) {
        return notes && id < (*notes)->size() ? (**notes)[id] : std::string{};
    }

    // Weapons, specials, shields, computers, drives, armour, fuel cells and weapon modifications.
    void ship_parts() {
        const auto weapon_notes = assets_.weapon_notes();
        const auto system_notes = assets_.special_descriptions();
        const sim::DesignRules& d = rules_.design;
        constexpr std::int32_t kMissile = 1;
        constexpr std::array<std::pair<std::string_view, std::string_view>, 6> kKinds{
            {{"beam weapon", "Strahlenwaffe"},
             {"missile", "Rakete"},
             {"torpedo", "Torpedo"},
             {"bomb", "Bombe"},
             {"fighters", "Jäger"},
             {"special weapon", "Sonderwaffe"}}};
        // The headings of their list, in this order.
        std::array<int, 6> weapons{};
        constexpr std::array<std::pair<std::string_view, std::string_view>, 6> kWeapons{
            {{"Beam weapons", "Strahlenwaffen"},
             {"Missiles", "Raketen"},
             {"Torpedoes", "Torpedos"},
             {"Bombs", "Bomben"},
             {"Fighters", "Jäger"},
             {"Special weapons", "Sonderwaffen"}}};
        std::ranges::transform(kWeapons, weapons.begin(),
                               [this](const auto& name) { return add_group(tr(name.first, name.second)); });
        const int modifications = add_group(tr("Weapon modifications", "Waffenumbauten"));
        const int armours = add_group(tr("Armour", "Panzerung"));
        const int shields = add_group(tr("Shields", "Schilde"));
        const int computers = add_group(tr("Battle computers", "Kampfcomputer"));
        const int drives = add_group(tr("Drives", "Antriebe"));
        const int fuels = add_group(tr("Fuel cells", "Treibstoffzellen"));
        const int systems = add_group(tr("Special systems", "Sondersysteme"));
        for (std::size_t row = 1; row < sim::kDesignWeapons; ++row) {
            const auto& w = d.weapon[row];
            const auto kind = static_cast<std::size_t>(std::clamp<std::int32_t>(w[1], 0, 5));
            std::vector<ui::BookFact> facts{{tr("Space:", "Platz:"), std::format("{}", w[2])},
                                            {tr("Cost:", "Kosten:"), industry(std::format("{}", w[3]))}};
            if (w[1] == kMissile) {  // the mount itself is free, the shots are what is paid and carried
                const std::array<std::int32_t, 2> shots{sim::ShipDesign::ammo_add(sim::kDesignRacks.front()),
                                                        sim::ShipDesign::ammo_add(sim::kDesignRacks.back())};
                facts = {
                    {tr("Space by shots:", "Platz je Vorrat:"), by_hull(std::array{w[2] + shots[0], w[2] + shots[1]})},
                    {tr("Cost by shots:", "Kosten:"), industry(by_hull(std::array{w[3] + shots[0], w[3] + shots[1]}))}};
            }
            if (w[5] > 0) {
                facts.push_back({tr("Highest damage:", "Höchster Schaden:"), std::format("{}", w[5])});
            }
            part(w[0], kKinds[kind].first, kKinds[kind].second, std::move(facts), weapons.at(kind),
                 note_at(weapon_notes, row));
        }
        std::set<int> specials;  // two rows of the table share a technology and so a name: one page
        for (std::size_t row = 0; row < sim::kDesignSpecials; ++row) {
            const std::span<const std::int32_t> values{d.special[row].data(), d.special[row].size()};
            if (specials.insert(values[0]).second) {
                part(values[0], "special system", "Sondersystem", hull_sizes(values), systems,
                     note_at(system_notes, row));
            }
        }
        for (std::size_t row = 0; row < sim::kDesignShields; ++row) {
            const std::span<const std::int32_t> values{d.shield[row].data(), d.shield[row].size()};
            part(values[0], "shield", "Schild", hull_sizes(values), shields);
        }
        for (std::size_t row = 0; row < sim::kDesignComputers; ++row) {
            const std::span<const std::int32_t> s{d.computer[row].data(), d.computer[row].size()};
            part(s[0], "computer", "Computer",
                 {{tr("Attack:", "Angriff:"), std::format("+{} %", s[7])},
                  {tr("Cost:", "Kosten:"), industry(by_hull(s.subspan(1, 6)))}},
                 computers);
        }
        for (std::size_t row = 0; row < sim::kDesignDrives; ++row) {
            const std::span<const std::int32_t> s{d.drive[row].data(), d.drive[row].size()};
            part(s[0], "drive", "Antrieb",
                 {{tr("Speed:", "Tempo:"), std::format("{} ", s[25]) + tr("parsecs per turn", "Parsec je Spielzug")}},
                 drives);
        }
        for (std::size_t row = 0; row < sim::kDesignArmours; ++row) {
            const auto& a = d.armour[row];
            part(a[0], "armour", "Panzerung", {{tr("Hit points:", "Trefferpunkte:"), std::format("+{} %", a[1])}},
                 armours);
        }
        constexpr std::int32_t kNoLimit = 255;  // the table's mark for a range without end
        for (std::size_t row = 0; row < sim::kDesignFuels; ++row) {
            const auto& f = d.fuel[row];
            part(f[0], "fuel cells", "Treibstoffzellen",
                 {{tr("Range:", "Reichweite:"), f[1] >= kNoLimit ? tr("unlimited", "unbegrenzt")
                                                                 : std::format("{} ", f[1]) + tr("parsecs", "Parsec")}},
                 fuels);
        }
        std::vector<std::size_t> changes;
        for (std::uint16_t record = kModFirst; record <= kModLast; ++record) {
            BookPage page{.area = BookArea::ship_parts};
            if (record_page(page, record)) {
                page.facts.push_back({tr("Kind:", "Art:"), tr("weapon modification", "Waffenumbau")});
                page.group = modifications;
                if (const std::size_t number = kModificationOfRecord.at(std::size_t{record} - kModFirst); number > 0) {
                    page.named.push_back(trimmed(name_at(kModificationNameBase + number)));
                }
                changes.push_back(add(std::move(page)));
            }
        }
        // The data's text of a weapon names its modifications, in English in small letters.
        for (std::size_t page = 0; page < book_.pages.size(); ++page) {
            if (std::ranges::find(weapons, book_.pages[page].group) == weapons.end()) {
                continue;
            }
            const bool flies = book_.pages[page].group == weapons[1] || book_.pages[page].group == weapons[2];
            std::vector<std::size_t> about{page};
            if (const auto tech = tech_page_.find(book_.pages[page].turns); tech != tech_page_.end()) {
                about.push_back(tech->second);
            }
            for (const std::size_t one : about) {
                sentence(one, {}, {}, changes);
                if (flies) {
                    words_[one].push_back({.rule = "missile-modifications", .words = missile_words()});
                }
            }
        }
    }

    // What the texts of missiles and torpedoes call those of their modifications that have no page of their own: the
    // names of the list. Armour has one, but the texts often say its last word alone, and English texts name the
    // guidance as its technology without the last word.
    [[nodiscard]] std::vector<std::string> missile_words() {
        constexpr std::array<std::size_t, 4> kWithoutPage{9, 10, 13, 14};
        constexpr std::size_t kArmour = 11;
        constexpr int kGuidance = 59;
        std::vector<std::string> out;
        for (const std::size_t number : kWithoutPage) {
            out.push_back(trimmed(name_at(kModificationNameBase + number)));
        }
        const std::string armour = trimmed(name_at(kModificationNameBase + kArmour));
        if (const std::size_t at = armour.rfind(' '); at != std::string::npos) {
            out.push_back(armour.substr(at + 1));
        }
        if (const std::string guidance = title_of(kGuidance); guidance.rfind(' ') != std::string::npos) {
            out.push_back(guidance.substr(0, guidance.rfind(' ')));
        }
        return out;
    }

    // One word of the player's text table; empty when missing.
    [[nodiscard]] std::string word(std::size_t e_string) {
        auto strings = assets_.e_strings();
        if (!strings) {
            return {};
        }
        const auto found = (*strings)->at(e_string);
        return found ? std::string{*found} : std::string{};
    }

    // Climate, minerals and size pages with the numbers of the rule tables.
    void planets() {
        const sim::EconomyRules& e = rules_.economy;
        for (std::uint16_t record = kPlanetFirst; record <= kPlanetLast; ++record) {
            BookPage page{.area = BookArea::planets};
            if (!record_page(page, record)) {
                continue;
            }
            page.text.clear();  // it explains a column of the planets list; the page has the numbers themselves
            if (record == kClimateRecord) {
                for (std::size_t c = 0; c < e.climate_food.size(); ++c) {
                    page.facts.push_back({word(ui::kPlanetClimateWords[c]) + ":",
                                          tr("food ", "Nahrung ") + std::format("{}", e.climate_food[c]) +
                                              tr(", population ", ", Bevölkerung ") +
                                              std::format("{} %", e.climate_pop_percent[c])});
                    page.kinds.push_back(trimmed(word(ui::kPlanetClimateWords[c])));
                }
                page.shows = ui::BookShows::climates;
            } else if (record == kMineralRecord) {
                for (std::size_t m = 0; m < e.mineral_industry.size(); ++m) {
                    page.facts.push_back({word(ui::kPlanetMineralWords[m]) + ":",
                                          std::format("{} ", e.mineral_industry[m]) +
                                              tr("industry per worker", "Industrie je Arbeiter")});
                }
            } else if (record == kSizeRecord) {
                for (std::size_t s = 0; s < e.size_pop_base.size(); ++s) {
                    page.facts.push_back(
                        {word(ui::kPlanetSizeWords[s]) + ":",
                         tr("population base ", "Grundbevölkerung ") + std::format("{}", e.size_pop_base[s])});
                    page.kinds.push_back(trimmed(word(ui::kPlanetSizeWords[s])));
                }
                page.shows = ui::BookShows::sizes;
            }
            add(std::move(page));
        }
    }

    [[nodiscard]] std::string cost_in_picks(std::int32_t cost) const {
        return std::format("{} ", cost) + tr("picks", "Punkte");
    }

    // Pick pages with their costs, then race pages linked to the picks each race starts with.
    void races_and_abilities() {
        const sim::RaceRules& r = race_rules(session_);
        std::map<std::uint16_t, std::size_t> picks;                  // help record -> page
        std::map<std::size_t, std::vector<std::size_t>> races_with;  // page of a trait -> pages of races
        for (std::uint16_t record = kStatFirst; record <= kPickLast; ++record) {
            BookPage page{.area = BookArea::abilities};
            if (!record_page(page, record)) {
                continue;
            }
            if (record < kAbilityFirst) {
                const auto g = static_cast<std::size_t>(record - kStatFirst);
                const bool tenths = r.stat_amount[g][0] != 0;
                for (std::size_t v = 0; v < 3; ++v) {
                    const std::int32_t a = r.stat_amount[g][v + 1];
                    std::string amount = std::format("{:+}", a);
                    if (tenths) {  // with the data's own separator, as a date has it
                        amount = std::format("{:+.1f}", a / 10.0);
                        std::ranges::replace(amount, '.', ui::stardate_separator(assets_.language()));
                    }
                    page.facts.push_back({amount + ":", cost_in_picks(r.stat_cost[g][v])});
                }
            } else if (record < kGovernmentFirst) {
                page.facts.push_back({tr("Cost:", "Kosten:"), cost_in_picks(r.ability_cost[record - kAbilityFirst])});
            } else {
                page.facts.push_back(
                    {tr("Cost:", "Kosten:"), cost_in_picks(r.government_cost[record - kGovernmentFirst])});
            }
            picks[record] = add(std::move(page));
        }
        auto data = content::load_new_game_data(*session_.files);
        if (!data) {
            OPENMOO2_LOG_WARN("app", "encyclopedia: {}", data.error());
        }
        for (std::uint16_t record = kRaceFirst; record <= kRaceLast; ++record) {
            const auto race = static_cast<std::size_t>(record - kRaceFirst);
            BookPage page{.area = BookArea::races};
            if (!record_page(page, record)) {
                continue;
            }
            page.shows = ui::BookShows::race;
            page.race = race;
            const std::size_t at = add(std::move(page));
            if (!data || race >= data->picks.size()) {
                continue;
            }
            // What the race starts with (the race selection screen shows the same).
            const sim::PickBlock& block = data->picks[race];
            std::vector<std::size_t> traits;
            const auto has = [&](std::uint16_t wanted) {
                if (const auto found = picks.find(wanted); found != picks.end()) {
                    traits.push_back(found->second);
                    races_with[found->second].push_back(at);
                }
            };
            for (std::size_t k = 1; k < block.size() && k <= 9; ++k) {
                if (block[k] != 0) {
                    has(static_cast<std::uint16_t>(kStatFirst + k - 1));
                }
            }
            for (std::size_t k = 10; k < block.size() && k < 31; ++k) {
                if (block[k] == 0) {
                    continue;
                }
                // The one byte of the home world stands for two abilities of the list: rich and poor.
                const std::size_t skip = k > 15 || (k == 15 && static_cast<std::int8_t>(block[k]) < 0) ? 1 : 0;
                has(static_cast<std::uint16_t>(kAbilityFirst + k - 10 + skip));
            }
            has(static_cast<std::uint16_t>(kGovernmentFirst + static_cast<std::uint8_t>(block[0]) / 2));
            sentence(at, "Traits of this race: ", "Eigenschaften dieses Volks: ", std::move(traits));
        }
        for (auto& [trait, races] : races_with) {
            sentence(trait, "Races with this trait: ", "Völker mit dieser Eigenschaft: ", std::move(races));
        }
    }

    // The original's "how to" records.
    void how_to() {
        for (std::uint16_t record = kHowToFirst; record <= kHowToLast; ++record) {
            BookPage page{.area = BookArea::how_to};
            if (record_page(page, record)) {
                add(std::move(page));
            }
        }
    }

    // Our own short explanations: only facts marked as verified in docs/re, numbers from the rule tables.
    void rule(std::string_view english, std::string_view german, std::string text_english, std::string text_german,
              std::vector<ui::BookFact> facts = {}) {
        BookPage page{.area = BookArea::rules};
        page.name = tr(english, german);
        page.text = tr(text_english, text_german);
        for (std::size_t at = 0; (at = page.text.find(" BC", at)) != std::string::npos; ++at) {
            page.text.replace(at + 1, 2, unit());
        }
        page.facts = std::move(facts);
        add(std::move(page));
    }

    // When the council meets, with the numbers of the running game (docs/re/council.md section 2, #1430).
    void council_rule() {
        const sim::CouncilRules& c = rules_.council;
        const int stars = session_.save ? session_.save->star_count : 0;
        const int size = session_.save ? session_.save->header.raw[save::kGalaxySizeOffset] : 0;
        std::vector<ui::BookFact> facts;
        std::string where = "half of all stars";
        std::string wo = "der Hälfte aller Sterne";
        std::string why;
        std::string warum;
        if (stars > 0) {
            const int needed = sim::council_stars_needed(stars, size, c.as_early_as_usual);
            facts.push_back(
                {tr("Stars it needs:", "Nötige Sterne:"), std::format("{} {} {}", needed, tr("of", "von"), stars)});
            if (needed < stars / 2) {
                where = std::format("{} stars", needed);
                wo = std::format("{} Sternen", needed);
                why =
                    " That is half of the stars in the original's galaxy of this size, as the rules of this game say.";
                warum =
                    " Das ist die Hälfte der Sterne in der gleich großen Galaxie des Originals, so wollen es die "
                    "Regeln dieses Spiels.";
            }
        }
        rule("When the council meets", "Wann der Rat tagt",
             std::format("The council elects a ruler of the galaxy. It meets in turn {} at the earliest, at most every "
                         "{} turns, and only while at least {} empires live. There must be colonies you know of at {}."
                         "{} Outposts and fleets do not count. With several people at one computer it never meets.",
                         c.first_turn, c.interval, c.min_empires, where, why),
             std::format("Der Rat wählt einen Herrscher der Galaxie. Er tagt frühestens in Spielzug {}, höchstens alle "
                         "{} Spielzüge und nur, solange mindestens {} Reiche leben. An {} müssen Kolonien liegen, von "
                         "denen du weißt.{} Außenposten und Flotten zählen nicht. Mit mehreren Leuten an einem "
                         "Computer tagt er nie.",
                         c.first_turn, c.interval, c.min_empires, wo, warum),
             std::move(facts));
    }

    // Our rule pages.
    void own_rules() {
        const sim::EconomyRules& e = rules_.economy;
        // What a breakthrough takes depends on the rules of the game (#706).
        const bool kept = surplus_kept(session_);
        rule("Research breakthrough", "Durchbruch in der Forschung",
             std::format(
                 "When the collected points reach the cost of a field, it is not finished yet. From then on every turn "
                 "has a chance of success, and it grows with the points above the cost: a tenth more than the cost "
                 "gives 10%, twice the cost 100%. {} A new target keeps the points collected so far.",
                 kept ? "When it succeeds, only the cost is used up: the points above it count for the next "
                        "field, as the rules of this game say."
                      : "When it succeeds, the points are used up, also those above the cost."),
             std::format("Erreichen die gesammelten Punkte die Kosten eines Gebiets, ist es noch nicht fertig. Von da "
                         "an gibt es in jedem Spielzug eine Chance, und sie wächst mit den Punkten über den Kosten: "
                         "ein Zehntel mehr als die Kosten gibt 10 %, das Doppelte der Kosten 100 %. {} Bei einem neuen "
                         "Ziel bleiben die bisher gesammelten Punkte erhalten.",
                         kept ? "Gelingt es, sind nur die Kosten verbraucht: Die Punkte darüber zählen für das nächste "
                                "Gebiet, so wollen es die Regeln dieses Spiels."
                              : "Gelingt es, sind die Punkte verbraucht, auch die überzähligen."));
        // Whether the other technologies are lost depends on the rules of the game, too (#1692).
        const bool half = rule_option_on(session_, "opt.research.repeat_each_tech_half");
        const bool all = half || rule_option_on(session_, "opt.research.repeat_each_tech");
        rule(all ? "Every technology of a field" : "One technology of a field",
             all ? "Alle Technologien" : "Eine Technologie je Gebiet",
             std::format(
                 "{}{} The last field of each branch can be researched again and again, each time at a higher "
                 "cost.",
                 !all   ? ""
                 : half ? "In this game a field stays open until you have all its technologies, as its rules "
                          "say. The first one costs the whole price of the field, every further one half of it. "
                        : "In this game a field stays open until you have all its technologies, as its rules "
                          "say. Each one costs as much as the whole field. ",
                 all ? "After every breakthrough you choose anew: the same field or another one. A race that "
                       "cannot choose gets the next one at random. A race whose ability says so gets all of them "
                       "at once."
                     : "A finished field normally gives only the technology that was chosen. The others can "
                       "then no longer be researched: they come only from trade, spies, conquest, leaders or "
                       "events. A race whose ability says so gets all of them."),
             std::format("{}{} Das letzte Gebiet jedes Zweigs lässt sich immer wieder erforschen, jedes Mal teurer.",
                         !all   ? ""
                         : half ? "In diesem Spiel bleibt ein Gebiet offen, bis du alle seine Technologien hast, so "
                                  "wollen es die Regeln. Die erste kostet den ganzen Preis des Gebiets, jede weitere "
                                  "die Hälfte. "
                                : "In diesem Spiel bleibt ein Gebiet offen, bis du alle seine Technologien hast, so "
                                  "wollen es die Regeln. Jede kostet so viel wie das ganze Gebiet. ",
                         all ? "Nach jedem Durchbruch wählst du neu: dasselbe Gebiet oder ein anderes. Ein Volk, das "
                               "nicht wählen kann, bekommt die nächste durch das Los. Ein Volk mit der passenden "
                               "Eigenschaft erhält alle auf einmal."
                             : "Ein fertiges Gebiet gibt gewöhnlich nur die gewählte Technologie. Die anderen lassen "
                               "sich dann nicht mehr erforschen: Sie kommen nur durch Handel, Spione, Eroberung, "
                               "Anführer oder Ereignisse. Ein Volk mit der passenden Eigenschaft erhält alle."));
        council_rule();
        std::vector<ui::BookFact> upkeep;
        for (std::size_t c = 0; c < e.maintenance_percent.size(); ++c) {
            if (e.maintenance_percent[c] != 0) {
                upkeep.push_back(
                    {word(ui::kPlanetClimateWords[c]) + ":", std::format("+{} %", e.maintenance_percent[c])});
            }
        }
        rule("Upkeep in harsh climates", "Unterhalt in rauen Klimazonen",
             "Buildings cost more upkeep every turn in these climates.",
             "Gebäude kosten in diesen Klimazonen in jedem Spielzug mehr Unterhalt.", std::move(upkeep));
        rule("Largest population", "Größte Bevölkerung",
             "The largest population of a planet is the base of its size times the percentage of its climate. Some "
             "abilities, buildings and technologies add to it.",
             "Die größte Bevölkerung eines Planeten ist die Grundzahl seiner Größe mal dem Prozentsatz seines Klimas. "
             "Manche Eigenschaften, Gebäude und Technologien erhöhen sie.");
        rule("Trade goods", "Handelswaren",
             "A colony that builds trade goods, or nothing, turns the industry it does not need into money: two points "
             "give 1 BC. A race with the trading ability for it gets 1 BC for every point.",
             "Eine Kolonie, die Handelswaren oder nichts baut, macht aus der nicht benötigten Industrie Geld: Zwei "
             "Punkte geben 1 BC. Ein Volk mit der passenden Handelseigenschaft erhält 1 BC für jeden Punkt.");
        rule("Pay of leaders", "Sold der Anführer",
             "Every turn a leader in service costs a hundredth of what hiring the same leader would cost now, rounded "
             "up and at least 1 BC. So the pay rises with the rank. Some leaders take no pay.",
             "Ein Anführer im Dienst kostet in jedem Spielzug ein Hundertstel dessen, was seine Anheuerung jetzt "
             "kosten würde, aufgerundet und mindestens 1 BC. Der Sold steigt also mit dem Rang. Manche Anführer "
             "verlangen keinen Sold.");
    }

    // Every name of another page in a text leads there; the pages of the planets name each other.
    void link() {
        const std::vector<std::size_t> planets = book_.in_area(BookArea::planets);
        for (const std::size_t from : planets) {
            std::vector<std::size_t> others;
            std::ranges::copy_if(planets, std::back_inserter(others), [from](std::size_t to) { return to != from; });
            sentence(from, "More about planets: ", "Mehr über Planeten: ", std::move(others));
        }
        const auto hidden = [this](std::size_t page) {
            return ui::book_hidden(book_.pages[page].state, session_.comforts.book_hide);
        };
        BookLinker linker(book_, data_language_, hidden, tr(" and ", " und "));
        for (std::size_t page = 0; page < book_.pages.size(); ++page) {
            linker.page(page, sentences_[page], words_[page]);
        }
    }

    Session& session_;
    ui::Assets& assets_;
    std::shared_ptr<const PlayRules> held_;
    const PlayRules& rules_;
    DataLanguage data_language_ = DataLanguage::english;
    std::optional<sim::ResearchOptions> game_{};  // the choices of the running game; without one every page is general
    std::shared_ptr<const std::vector<std::string>> names_{};
    std::optional<sim::ResearchState> own_{};  // of whoever sits at the computer
    std::map<int, std::size_t> tech_page_{};
    std::map<std::size_t, std::vector<LinkSentence>> sentences_{};  // page -> what names others below its text
    std::map<std::size_t, std::vector<LinkWords>> words_{};         // page -> words of it that lead to a rule page
    std::map<int, std::string> titles_{};                           // title_of()
    std::map<int, int> app_group_{};                                // technology -> its category
    int other_ = -1;
    std::set<int> branch_fields_{};  // fields a research branch leads to, filled at the first question
    ui::Book book_{};
};

}  // namespace

// The technology tree's branches with what the viewer knows, researches and passed over.
std::vector<ui::TreeBranch> tree_branches(Session& session, const ui::Book& book) {
    std::vector<ui::TreeBranch> out;
    auto names = session.assets->shown_tech_names();
    if (!names) {
        OPENMOO2_LOG_WARN("app", "technology tree: {}", names.error());
        return out;
    }
    const auto name_at = [&](int index) {
        const auto i = static_cast<std::size_t>(index);
        return i < (*names)->size() ? (**names)[i] : std::string{};
    };
    const auto held = play_rules(session);
    const sim::ResearchRules& rules = held->research;
    const auto state = own_research(session);
    const std::uint16_t reader = human_at_computer(session).value_or(session.viewer);
    const auto tree = sim::tech_tree(rules, state ? &*state : nullptr, static_cast<int>(reader));
    OPENMOO2_LOG_TRACE("app", "tree_branches: viewer {}, own research shown={}", reader, state.has_value());
    const bool german = session.language == Language::german;
    for (std::size_t place = 0; place < tree.size(); ++place) {
        ui::TreeBranch branch;
        const auto column = static_cast<std::size_t>(rules.column_order[place]);
        if (auto heading = session.assets->language_message("BILLTEXT.LBX", kBranchNameMessage + column)) {
            branch.heading = std::move(*heading);
        }
        bool marked = false;
        bool more = false;  // something of the branch is hidden
        for (const sim::TreeStep& step : tree[place]) {
            // What is hidden gives away neither its name nor a price; a field stays while one of its technologies does.
            const auto hidden = [&](const sim::TreeApp& app) {
                return ui::book_hidden(state_of(session, rules, state, app.app), session.comforts.book_hide);
            };
            if (std::ranges::any_of(step.apps, hidden)) {
                more = true;
                if (std::ranges::all_of(step.apps, hidden)) {
                    continue;
                }
            }
            ui::TreeLine field{.kind = ui::TreeLineKind::field, .text = name_at(step.field)};
            field.unfinished = !marked && !step.finished;
            marked = marked || !step.finished;
            branch.lines.push_back(std::move(field));
            std::string cost = std::format("{} {}", step.cost, ui::research_unit(session.assets->language()));
            if (step.repeatable && step.completions > 0) {
                cost += render::utf8_to_font_text(german ? std::format(", Stufe {}", step.completions + 1)
                                                         : std::format(", level {}", step.completions + 1));
            }
            branch.lines.push_back({.kind = ui::TreeLineKind::cost, .text = std::move(cost)});
            for (const sim::TreeApp& app : step.apps) {
                if (hidden(app)) {
                    continue;
                }
                ui::TreeLine line{.kind = app.state == sim::TreeAppState::known         ? ui::TreeLineKind::known
                                          : app.state == sim::TreeAppState::researching ? ui::TreeLineKind::researching
                                          : app.state == sim::TreeAppState::passed_over ? ui::TreeLineKind::passed_over
                                          : app.state == sim::TreeAppState::never       ? ui::TreeLineKind::never
                                          : app.state == sim::TreeAppState::locked      ? ui::TreeLineKind::locked
                                                                                        : ui::TreeLineKind::open,
                                  .text = name_at(static_cast<int>(kAppNameBase) + app.app),
                                  .page = book.page_of_record(static_cast<std::uint16_t>(app.app))};
                branch.lines.push_back(std::move(line));
            }
            branch.lines.push_back({});
        }
        if (more) {  // the branch goes on; the sign says when a campaign's locks hold it here
            branch.lines.push_back(
                {.kind = sim::held_by_locks(tree[place]) ? ui::TreeLineKind::locked : ui::TreeLineKind::cost,
                 .text = "..."});
        }
        out.push_back(std::move(branch));
    }
    OPENMOO2_LOG_TRACE("app", "tree_branches: {} branches", out.size());
    return out;
}

// Whether a help record has a page in the book.
bool has_book_page(std::uint16_t record) noexcept {
    const auto in = [record](std::uint16_t first, std::uint16_t last) { return record >= first && record <= last; };
    return (record > 0 && record < sim::kResearchApps) || in(kHowToFirst, kHowToLast) || in(kModFirst, kModLast) ||
           in(kPlanetColumns, kPlanetLast) || in(kStatFirst, kPickLast) || in(kRaceFirst, kRaceLast);
}

// The "Encyclopedia" button of a help box whose record has a page.
void add_book_button(Session& session, ui::Screen* box, std::size_t record) {
    auto* help = dynamic_cast<ui::HelpWindow*>(box);
    if (help == nullptr || !session.comforts.encyclopedia || !session.assets || record > UINT16_MAX ||
        !has_book_page(static_cast<std::uint16_t>(record))) {
        return;
    }
    // No way to a page that is hidden from whoever reads (#2418).
    if (session.comforts.book_hide != BookHide::nothing && record < sim::kResearchApps && session.save) {
        const auto held = play_rules(session);
        const auto state = state_of(session, held->research, own_research(session), static_cast<int>(record));
        if (ui::book_hidden(state, session.comforts.book_hide)) {
            return;
        }
    }
    auto art = ui::load_metal_art(*session.assets);
    if (!art) {
        OPENMOO2_LOG_WARN("app", "encyclopedia button: {}", art.error());
        return;
    }
    const std::string label = session.language == Language::german ? "Enzyklopädie" : "Encyclopedia";
    help->set_more(record, std::move(*art), label, [&session, record]() -> ui::Transition {
        auto screen = open_encyclopedia(session, static_cast<std::uint16_t>(record));
        if (!screen) {
            OPENMOO2_LOG_WARN("app", "{}", screen.error());
            return ui::Transition::pop();
        }
        return ui::Transition::replace(std::move(*screen));
    });
}

bool surplus_kept(const Session& session) {
    return rule_option_on(session, "opt.research.keep_surplus");
}

Expected<std::shared_ptr<const ui::Book>, std::string> make_book(Session& session) {
    if (!session.assets || !session.files || !session.rules) {
        return Unexpected<std::string>{"encyclopedia: no data or rule tables are loaded"};
    }
    return Builder{session}.build();
}

// The encyclopedia screen at the page of `record` (0 or unknown = its start).
Expected<std::unique_ptr<ui::Screen>, std::string> open_encyclopedia(Session& session, std::uint16_t record) {
    OPENMOO2_LOG_SCOPE("app::open_encyclopedia", "record={}", record);
    auto book = make_book(session);
    if (!book) {
        return Unexpected<std::string>{book.error()};
    }
    auto art = ui::load_metal_art(*session.assets);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    const std::optional<std::size_t> start = (*book)->page_of_record(record == kPlanetColumns ? kPlanetFirst : record);
    // The book in the language of now, made anew when the player has chosen another one meanwhile (#1296).
    struct Kept {
        Language language;
        BookHide hide;  // its sentences name nothing that is hidden (#2470)
        std::shared_ptr<const ui::Book> book;
    };
    const ui::EncyclopediaScreen::BookSource now =
        [&session, kept = std::make_shared<Kept>(Kept{session.language, session.comforts.book_hide, *book})] {
            if (kept->language != session.language || kept->hide != session.comforts.book_hide) {
                kept->language = session.language;
                kept->hide = session.comforts.book_hide;
                if (auto again = make_book(session)) {
                    kept->book = std::move(*again);
                } else {
                    OPENMOO2_LOG_WARN("app", "encyclopedia for another choice of the player: {}", again.error());
                }
            }
            return kept->book;
        };
    // What every window of the encyclopedia asks the game for while it is open.
    const auto dress = [&session, now](ui::EncyclopediaScreen& window) {
        window.set_book_source(now);
        window.set_hides([&session] { return session.comforts.book_hide; });
        window.set_turning(
            [&session](int app) -> std::shared_ptr<const ui::TurningPicture> {
                auto picture = ui::load_turning_picture(*session.assets, app);
                if (!picture) {
                    OPENMOO2_LOG_DEBUG("app", "encyclopedia: the picture stays still: {}", picture.error());
                    return nullptr;
                }
                return (*picture)->turns ? std::move(*picture) : nullptr;
            },
            [&session] { return session.options.animations && !session.comforts.book_still; });
        // Portraits and globes, read when their page is opened.
        window.set_pictures([&session](const ui::BookPage& page) -> std::shared_ptr<const ui::BookPicture> {
            auto picture = page.shows == ui::BookShows::race
                               ? ui::load_race_picture(*session.assets, page.race)
                               : ui::load_planet_pictures(*session.assets, page.shows, page.kinds);
            if (!picture) {
                OPENMOO2_LOG_WARN("app", "encyclopedia: a page stays without its picture: {}", picture.error());
                return nullptr;
            }
            return std::move(*picture);
        });
        window.set_trial([&session] { return session.comforts.book_stop_still; });
        // A click on the picture is the setting itself, so the choice stays for all pages and for the next start.
        window.set_motion_switch(
            {.there = [&session] { return session.options.animations && session.remember_comforts != nullptr; },
             .press =
                 [&session] {
                     ComfortFeatures comforts = session.comforts;
                     comforts.book_still = !comforts.book_still;
                     session.remember_comforts(comforts);
                 }});
    };
    auto tree = [&session, now, dress, art = *art](std::shared_ptr<bool> close_all) -> ui::Transition {
        // A page opened from the tree has no way to another tree: Back leads to the one it came from.
        auto page = [&session, now, dress, art, close_all](std::size_t n) -> ui::Transition {
            auto window = std::make_unique<ui::EncyclopediaScreen>(art, now(), session.language, n);
            window->set_over_tree(close_all);
            dress(*window);
            return ui::Transition::push(std::move(window));
        };
        auto screen = std::make_unique<ui::TechTreeScreen>(art, tree_branches(session, *now()), session.language,
                                                           std::move(page), std::move(close_all),
                                                           [&session] { return session.comforts.tree_round; });
        screen->set_branch_source([&session, now] { return tree_branches(session, *now()); });
        screen->set_hides([&session] { return session.comforts.book_hide; });
        return ui::Transition::push(std::move(screen));
    };
    auto screen = std::make_unique<ui::EncyclopediaScreen>(std::move(*art), std::move(*book), session.language, start,
                                                           std::move(tree));
    dress(*screen);
    return std::unique_ptr<ui::Screen>{std::move(screen)};
}

}  // namespace openmoo2::app
