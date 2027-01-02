// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The information boxes of the colony screen (colony_boxes.hpp): how a number comes about, a building, the garrison.
#include "colony_boxes.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <memory>
#include <ranges>
#include <string_view>
#include <utility>
#include <vector>

#include "battle_questions.hpp"
#include "game_inputs.hpp"
#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/sim/building_rules.hpp"
#include "openmoo2/sim/colony_attack.hpp"
#include "openmoo2/sim/colony_breakdown.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/garrison_box.hpp"
#include "openmoo2/ui/ground_screen.hpp"
#include "openmoo2/ui/map_boxes.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "switch_asks.hpp"

namespace openmoo2::app {

bool colony_numbers_fixed(const Session& session) {
    return session.sidecar &&
           std::ranges::find(session.sidecar->options, std::string_view{"fix.popup.colony_numbers"}) !=
               session.sidecar->options.end();
}

bool troop_numbers_whole(const Session& session) {
    return rule_option_on(session, "fix.ui.troop_numbers");
}

namespace {

// R strings of the boxes.
constexpr std::size_t kRStopped = 0;
constexpr std::size_t kRNoBarracks = 1, kRNoMorale = 2, kRGovernmentMorale = 3, kRNoCapital = 4, kRMixedRaces = 5;
constexpr std::size_t kRRaceWord = 6, kRLeader = 7, kRMoraleTotal = 8, kRMoraleTitle = 9;
constexpr std::size_t kRFarmers = 10, kRWaterDwellers = 11, kRNatives = 12, kRAndroids = 13;
constexpr std::size_t kRGravity = 15, kRConquered = 16, kRBlockade = 17, kRMoraleGood = 18, kRMoraleBad = 19;
constexpr std::size_t kRGovernmentGood = 20, kRGovernmentBad = 21, kRFoodTotal = 22, kRFoodTitle = 23;
constexpr std::size_t kRWorkers = 24, kRDeepMiningWord = 25, kRPollution = 26, kRReplicated = 27;
constexpr std::size_t kRIndustryTotal = 29, kRIndustryTitle = 30;
constexpr std::size_t kRScientists = 31, kRSpecial = 32, kREmpireTech = 33, kRResearchTotal = 34, kRResearchTitle = 35;
constexpr std::size_t kRTaxes = 36, kRMoneySpecial = 37, kRTradeGoods = 38, kRIndustryTax = 39, kRMoneyTotal = 40;
constexpr std::size_t kRMoneyTitle = 41;

constexpr std::size_t kApplicationName = 83;  // technology names: the applications follow the fields

// Technology, building and record numbers the boxes name or read.
constexpr int kTechLowGovernment = 0x93, kTechMorale = 0xC3;
constexpr std::uint8_t kMoneyTechBuilding = 18;  // the money technology goes by the name of this building entry
constexpr std::uint8_t kReplicator = 16, kDeepMine = 34;

constexpr int kPlayerColour = 0x26;
constexpr int kPlayerRacePicture = 0x25;
constexpr int kPlayerAltArmour = 0x12F;  // 3 = the better sort of tanks, of infantry
constexpr int kPlayerAltInfantry = 0x1A7;
constexpr int kLeaderKind = 0x23;

// A fraction with its sign. The original leaves out the zeros after the point (0.05 becomes .5) and stops after five
// digits; `fixed` keeps the zeros.
std::string quotient(int value, int divisor, bool fixed) {
    const int size = value < 0 ? -value : value;
    std::string out = std::format("{}{}", value < 0 ? '-' : '+', size / divisor);
    const int rest = size % divisor;
    if (rest == 0) {
        return out;
    }
    int scale = 10;
    int digits = 1;
    for (; scale * rest % divisor != 0 && digits < 5; ++digits) {
        scale *= 10;
    }
    return out + (fixed ? std::format(".{:0{}d}", scale * rest / divisor, digits)
                        : std::format(".{}", scale * rest / divisor));
}

// Builds the lines "value, name" of a box; `fixed` = the rule option of the colony numbers.
class Lines {
public:
    explicit Lines(const ColonyOnScreen& at) : at_(at) {
        fixed_ = colony_numbers_fixed(at.session);
        if (auto loaded = at.session.assets->r_strings()) {
            words_ = *loaded;
        } else {
            OPENMOO2_LOG_WARN("app", "colony numbers: {}", loaded.error());
        }
    }
    [[nodiscard]] bool fixed() const noexcept { return fixed_; }
    [[nodiscard]] std::string word(std::size_t number) const {
        if (!words_) {
            return {};
        }
        const auto text = words_->at(number);
        return text ? std::string{*text} : std::string{};
    }
    [[nodiscard]] std::string tech(int id) const {
        const auto& names = at_.panel.texts.tech;
        const std::size_t index = kApplicationName + static_cast<std::size_t>(id);
        return names && index < names->size() ? (*names)[index] : std::string{};
    }
    [[nodiscard]] std::string building(int id) const {
        return at_.panel.texts.building_name(static_cast<std::uint8_t>(id));
    }
    void line(std::string_view value, std::string_view name) { text_ += std::format("\t{}\t{}\n", value, name); }
    void number(int value, std::string_view name) {
        if (value != 0) {
            line(std::format("{:+d}", value), name);
        }
    }
    void percent(int steps, std::string_view name) {
        if (steps != 0) {
            line(std::format("{:+d}%", 5 * steps), name);
        }
    }
    void parts(int value, int divisor, std::size_t good, std::size_t bad) {
        if (value != 0) {
            line(quotient(value, divisor, fixed_), word(value > 0 ? good : bad));
        }
    }
    void total(std::string_view value, std::size_t name) {
        text_ += '\n';
        line(value, word(name));
    }
    [[nodiscard]] std::string take() { return std::move(text_); }

private:
    const ColonyOnScreen& at_;
    std::shared_ptr<const formats::StringTable> words_{};
    bool fixed_ = false;
    std::string text_{};
};

// The morale box; `buildings` = what each of them but the barracks gives, the highest number first.
std::string morale_text(Lines out, const sim::MoraleBreakdown& m, const std::vector<std::pair<int, int>>& buildings) {
    constexpr int kFirst = 20;  // the original names this building, then the technology, then the others
    if (m.none) {
        return out.word(kRNoMorale);
    }
    out.line(std::format("{:+d}%", 5 * m.government),
             out.word(kRGovernmentMorale) + (m.no_barracks ? out.word(kRNoBarracks) : std::string{}));
    out.percent(m.no_capital, out.word(kRNoCapital));
    if (m.mixed_races != 0) {
        out.line(std::format("{}%", 5 * m.mixed_races), out.word(kRMixedRaces));
    }
    out.percent(m.building2, out.building(2));
    out.percent(m.building22, out.building(22));
    out.percent(m.low_government_tech, out.tech(kTechLowGovernment));
    for (const bool first : {true, false}) {
        for (const auto& [building, steps] : std::views::reverse(buildings)) {
            if ((building == kFirst) == first) {
                out.percent(steps, out.building(building));
            }
        }
        if (first) {
            out.percent(m.tech, out.tech(kTechMorale));
        }
    }
    out.percent(m.leader, out.word(kRLeader));
    out.total(std::format("{:+d}%", 5 * m.counted()), kRMoraleTotal);
    return out.take();
}

// The money box; `buildings` = the percentage each of them gives, the highest number first.
std::string money_text(Lines out, const sim::MoneyBreakdown& m, const std::vector<std::pair<int, int>>& buildings) {
    out.number(m.tax, out.word(kRTaxes));
    out.number(m.morale, out.word(m.morale > 0 ? kRMoraleGood : kRMoraleBad));
    out.number(m.special, out.word(kRMoneySpecial));
    out.number(m.leader, out.word(kRLeader));
    out.number(m.tech, out.building(kMoneyTechBuilding));
    for (const auto& [building, percent] : std::views::reverse(buildings)) {
        out.number(sim::money_percent(m.tax + m.special, percent), out.building(building));
    }
    out.number(m.government, out.word(kRGovernmentGood));
    out.number(m.trade, out.word(kRTradeGoods));
    out.number(m.industry_tax, out.word(kRIndustryTax));
    out.total(std::format("{:+d}", m.counted()), kRMoneyTotal);
    return out.take();
}

// The box of food, industry or research; food is counted in half units.
std::string job_text(Lines out, const ColonyOnScreen& at, const sim::JobBreakdown& b, ui::ColonyNumber job) {
    const bool food = job == ui::ColonyNumber::food;
    const bool industry = job == ui::ColonyNumber::industry;
    const int half = food ? 2 : 1;
    const auto base = [&](int value, const std::string& name) {
        if (value != 0) {
            out.line(std::format("{:+d}", value / half), name);
        }
    };
    base(b.base, out.word(food ? kRFarmers : (industry ? kRWorkers : kRScientists)));
    base(b.water_dwellers, out.word(kRWaterDwellers));
    base(b.special, out.word(kRSpecial));
    base(b.empire_tech, out.word(kREmpireTech));
    for (std::size_t race = b.races.size(); race-- > 0;) {
        const int value = b.races[race];
        if (value == 0) {
            continue;
        }
        const std::string name =
            std::format("{} {}", race < at.panel.view.races.size() ? at.panel.view.races[race] : std::string{},
                        out.word(kRRaceWord));
        // A race that grows less food is the only one that shows half units.
        out.line(food && value < 0 ? quotient(value, half, out.fixed()) : std::format("{:+d}", value / half), name);
    }
    base(b.natives, " " + out.word(kRNatives));
    base(b.androids, out.word(kRAndroids));
    for (const auto& [tech, value] : b.techs) {
        base(value, out.tech(tech));
    }
    for (const auto& [building, value] : b.buildings) {
        base(value, out.building(building));
    }
    out.parts(b.gravity, b.parts, kRGravity, kRGravity);
    out.parts(b.conquered, b.parts, kRConquered, kRConquered);
    out.parts(b.blockade, b.parts, kRBlockade, kRBlockade);
    out.parts(b.morale, b.parts, kRMoraleGood, kRMoraleBad);
    out.parts(b.government, b.parts, kRGovernmentGood, kRGovernmentBad);
    out.parts(b.leader, b.parts, kRLeader, kRLeader);
    for (const auto& [building, value] : b.whole) {
        out.number(value, out.building(building));
    }
    if (food) {
        out.number(b.replicated, out.building(kReplicator));
    } else if (industry) {
        out.number(b.deep_mining, std::format("{} {}", out.building(kDeepMine), out.word(kRDeepMiningWord)));
        out.number(-b.pollution, out.word(kRPollution));
        if (b.replicated != 0) {
            out.line(std::format("{}", -b.replicated_industry),
                     format_game_text(out.word(kRReplicated), std::array<FormatArg, 1>{b.replicated}));
        }
        out.number(-b.taxed, out.word(kRIndustryTax));
    }
    out.total(std::format("{:+d}", b.total), food ? kRFoodTotal : (industry ? kRIndustryTotal : kRResearchTotal));
    return out.take();
}

// A box that cannot be shown: the log and the player are told why.
ui::Transition failed(Session& session, std::string_view box, std::string_view why) {
    OPENMOO2_LOG_DEBUG("app", "not shown: {}", box);
    return cannot_open(session, why);
}

ui::Transition text_box(Session& session, std::string title, std::string text) {
    auto art = ui::load_notice_box_art(*session.assets);
    auto fonts = session.assets->fonts();
    if (!art || !fonts) {
        return failed(session, "colony box", !art ? art.error() : fonts.error());
    }
    return ui::Transition::push(
        std::make_unique<ui::SummaryBoxScreen>(*art, *fonts, std::move(title), std::move(text), ui::kNoticeTextBase));
}

}  // namespace

std::string colony_number_text(const ColonyOnScreen& at, ui::ColonyNumber number) {
    // The text of one number box.
    auto state = save::to_economy_state(at.game, at.session.save_name);
    if (!state) {
        OPENMOO2_LOG_WARN("app", "colony numbers: {}", state.error().message);
        return {};
    }
    const auto rules = play_rules(at.session);
    const sim::Economy economy(*state, rules->economy);
    const int c = at.colony;
    Lines out(at);
    if (number == ui::ColonyNumber::morale) {
        return morale_text(std::move(out), economy.morale_breakdown(c),
                           economy.building_parts(c, rules->economy.building_morale));
    }
    if (economy.production_blackout(c)) {
        return out.word(kRStopped);
    }
    switch (number) {
        case ui::ColonyNumber::food:
            return job_text(std::move(out), at, economy.job_breakdown(c, 0), number);
        case ui::ColonyNumber::industry:
            return job_text(std::move(out), at, economy.job_breakdown(c, 1), number);
        case ui::ColonyNumber::research: {
            const bool twice = !out.fixed();  // the original's total counts the planet's special once more
            return job_text(std::move(out), at, economy.job_breakdown(c, 2, twice), number);
        }
        default:
            return money_text(std::move(out), economy.money_breakdown(c),
                              economy.building_parts(c, rules->economy.building_money_percent));
    }
}

// The box of a clicked number with its title.
ui::Transition colony_number_box(const ColonyOnScreen& at, ui::ColonyNumber number) {
    OPENMOO2_LOG_DEBUG("app", "colony {}: number box {}", at.colony, static_cast<int>(number));
    std::size_t title = kRMoraleTitle;
    switch (number) {
        case ui::ColonyNumber::morale:
            break;
        case ui::ColonyNumber::money:
            title = kRMoneyTitle;
            break;
        case ui::ColonyNumber::food:
            title = kRFoodTitle;
            break;
        case ui::ColonyNumber::industry:
            title = kRIndustryTitle;
            break;
        case ui::ColonyNumber::research:
            title = kRResearchTitle;
            break;
    }
    return text_box(at.session, Lines(at).word(title), colony_number_text(at, number));
}

// The help text of a clicked building.
ui::Transition building_box(const ColonyOnScreen& at, std::uint8_t building) {
    if (building >= sim::kBuildingHelpRecord.size()) {
        return ui::Transition::stay();
    }
    OPENMOO2_LOG_DEBUG("app", "colony {}: building box {}", at.colony, building);
    auto text = at.session.assets->help_text(sim::kBuildingHelpRecord[building]);
    if (!text) {
        return failed(at.session, "building", text.error());
    }
    return text_box(at.session, at.panel.texts.building_name(building), std::move(*text));
}

// The defenders of the colony.
ui::Transition garrison_box(const ColonyOnScreen& at) {
    Session& session = at.session;
    OPENMOO2_LOG_DEBUG("app", "colony {}: garrison box", at.colony);
    auto state = save::to_economy_state(at.game, session.save_name);
    auto e = session.assets->e_strings();
    auto names = session.assets->shown_tech_names();
    if (!state || !e || !names) {
        return failed(session, "garrison", !state ? state.error().message : (!e ? e.error() : names.error()));
    }
    const auto rules = play_rules(session);
    const sim::Economy economy(*state, rules->economy);
    const sim::ground::Block block = sim::garrison_block(*state, economy, rules->combat, at.colony);
    const int owner = economy.owner(at.colony);
    const ui::GroundSideArt side{.colour = sim::empire_colour(state->players.u8(owner, kPlayerColour)),
                                 .race = static_cast<std::uint8_t>(state->players.u8(owner, kPlayerRacePicture)),
                                 .alt_armour = state->players.u8(owner, kPlayerAltArmour) == 3,
                                 .alt_infantry = state->players.u8(owner, kPlayerAltInfantry) == 3};
    auto art = ui::load_garrison_box(*session.assets, side);
    if (!art) {
        return failed(session, "garrison", art.error());
    }
    const bool whole = troop_numbers_whole(session);
    ui::GroundFacts facts;
    facts.whole_strength = whole;
    facts.name_first = session.assets->language() == static_cast<unsigned>(DataLanguage::italian);
    facts.alt_armour_name[1] = side.alt_armour;
    facts.alt_infantry_name[1] = side.alt_infantry;
    std::string officer;
    const int record = ui::ground_officer(block, whole);
    if (record >= 0 && record < state->leaders.count()) {
        officer = ui::ground_officer_name(**e, state->leaders.u8(record, kLeaderKind) == 0,
                                          economy.officer_level(record), leader_name(state->leaders, record));
    }
    return ui::Transition::push(
        std::make_unique<ui::GarrisonBox>(std::move(*art), ui::ground_texts(**e, facts),
                                          ui::ground_item_lines(block, **names, **e, officer, whole), block));
}

}  // namespace openmoo2::app
