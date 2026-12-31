// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The readouts of the colony screen: system panel, garrison, morale, officer, title and the product being built.
#include "openmoo2/ui/colony_panel.hpp"

#include <algorithm>
#include <cstdlib>
#include <format>
#include <utility>

#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/paragraph.hpp"
#include "openmoo2/sim/build_time.hpp"
#include "openmoo2/sim/building_rules.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/build_screen.hpp"
#include "openmoo2/ui/colony_screen.hpp"
#include "openmoo2/ui/empire_look.hpp"
#include "openmoo2/ui/planet_words.hpp"
#include "openmoo2/ui/pop_icons.hpp"
#include "openmoo2/ui/refit_popup.hpp"

namespace openmoo2::ui {
namespace {

using Colours = std::array<std::uint8_t, formats::kFontColourSlots>;

// Picture archives.
constexpr std::string_view kColonyArchive = "COLONY.LBX";
constexpr std::string_view kColony2 = "COLONY2.LBX";
constexpr std::string_view kPanels = "COLPUPS.LBX";
constexpr std::string_view kRaceIcons = "RACEICON.LBX";
constexpr std::string_view kSystem = "COLSYSDI.LBX";
constexpr std::string_view kOfficers = "OFFICER.LBX";

// The original's colour sets (slots 0, 1, 2 of the fonts) and the outline every text of the screen has.
constexpr Colours kRegular{0xF5, 0xFD, 0xFC, 0, 0, 0, 0, 0};
constexpr Colours kHighlight{0xE4, 0xE5, 0xE5, 0, 0, 0, 0, 0};
constexpr std::array<Colours, 2> kRed{Colours{0xEC, 0xEE, 0xED, 0, 0, 0, 0, 0},
                                      Colours{0xEC, 0xEF, 0xEE, 0, 0, 0, 0, 0}};
constexpr std::array<Colours, 8> kEmpire{
    Colours{0xEC, 0xEE, 0xED, 0, 0, 0, 0, 0}, Colours{0xB7, 0xBB, 0xB9, 0, 0, 0, 0, 0},
    Colours{0xE8, 0xEA, 0xE9, 0, 0, 0, 0, 0}, Colours{0x53, 0x66, 0x64, 0, 0, 0, 0, 0},
    Colours{0xF5, 0xFB, 0xF9, 0, 0, 0, 0, 0}, Colours{0x9A, 0x9C, 0x9B, 0, 0, 0, 0, 0},
    Colours{0xF0, 0xF2, 0xF1, 0, 0, 0, 0, 0}, Colours{0x9A, 0x9C, 0x9B, 0, 0, 0, 0, 0}};
constexpr std::uint8_t kOutline = 0x50;

// E string numbers.
constexpr std::size_t kTitleFormat = 0x61;     // kind of colony, planet
constexpr std::size_t kUnsettledTitle = 0xB5;  // planet
constexpr std::size_t kBlockadeText = 0xCA;
constexpr std::size_t kPlagueText = 0x19F;
constexpr std::size_t kBoomText = 0x1AA;
constexpr std::size_t kPopulationFormat = 0x1A8;  // thousands, rest, growth
constexpr std::size_t kFreePlanetFormat = 0x2C;   // size, climate, gravity, richness, nothing
constexpr std::size_t kColonyFormat = 0x29;       // race, gravity, richness, population
constexpr std::size_t kPopulationOfFormat = 8;
constexpr std::size_t kOtherBodyFormat = 0x46;
constexpr std::size_t kGasGiantWord = 0x132;
constexpr std::size_t kAsteroidsWord = 0xBA;
constexpr std::size_t kUnitCountFormat = 0x7C;
constexpr std::size_t kOfficerEtaFormat = 0x11D;
constexpr std::size_t kAutobuildText = 0xBD;
constexpr std::size_t kTurnsFormat = 0x20;
constexpr std::size_t kNoFarmingText = 0x183;
constexpr std::size_t kRefitWord = 0x1BD;
constexpr std::size_t kHousesName = 0x142;
constexpr std::size_t kRuinsName = 0x1C4;
constexpr std::size_t kGarrisonFormat = 0x0E;  // count, unit
constexpr std::size_t kColonistFormat = 0x4C;  // conquered, race, state, job
constexpr std::size_t kConqueredWord = 0x256;
constexpr std::array<std::size_t, sim::kJobCount> kJobWords{0x123, 0x22D, 0x1C7};
constexpr std::size_t kUnitNames = 457;   // tech name list: infantry, vehicles
constexpr std::size_t kPrimeWord = 0xA0;  // H string: shown instead of the numeral "I"
constexpr std::array<std::size_t, 3> kFocusWords{0x258, 0x259, 0x25A};
constexpr std::array<std::size_t, 5> kSizeWords{0x1F6, 0x25C, 0x25D, 0x25E, 0x25F};
constexpr std::array<std::size_t, 3> kGravityWords{0x169, 0, 0x25B};  // 0 = no word (normal)
constexpr std::array<std::size_t, 5> kRichnessWords{0x222, 0x1A7, 0, 0x1C2, 0x223};

// Pictures.
constexpr std::size_t kPlanetPictures = 11;  // COLSYSDI: + 5 x climate + size
constexpr std::size_t kGasGiantPicture = 0x3E;
constexpr std::size_t kAsteroidsPicture = 0x3F;
constexpr std::size_t kOwnMarkPicture = 0x40;
constexpr std::size_t kLineMarkPicture = 0x41;
constexpr std::size_t kOwnMarkFrames = 6;
constexpr std::size_t kBuyPicture = 2;
constexpr std::size_t kTransportPicture = 9;
constexpr std::size_t kOfficerFramePicture = 0x16;
constexpr std::size_t kOfficerPortraits = 0xD2;  // OFFICER.LBX: + the leader's portrait number
constexpr std::size_t kGoodMoralePicture = 16;
constexpr std::size_t kBadMoralePicture = 17;
constexpr std::size_t kCarriedMarkPicture = 0x34;
constexpr std::size_t kRaceStride = 13;
constexpr std::size_t kRaceInfantry = 7;
constexpr std::size_t kRaceVehicles = 9;
constexpr std::size_t kRaceSpy = 11;
constexpr std::size_t kRaceConquered = 12;
constexpr std::size_t kAndroidPicture = 0xA9;
constexpr std::size_t kNativePicture = 0xAA;
constexpr std::size_t kBarBackPicture = 18;  // COLONY.LBX, 50 frames each
constexpr std::size_t kBarFrontPicture = 17;
constexpr std::uint8_t kShipTransport = 47;
constexpr std::uint8_t kShipColony = 45;
constexpr std::uint8_t kShipFreighters = 48;
constexpr int kHousingPictureId = 14;
constexpr std::size_t kBuildingCellFrame = 30;  // the sprite of grid cell (5, 5)
constexpr std::size_t kSatellitePictures = 9;   // COLONY.LBX

constexpr std::int32_t kSystemTextX = 35;
constexpr std::int32_t kSystemTextWidth = 82;
constexpr std::int32_t kPlanetX = 22;
constexpr std::int32_t kMarkX = 9;
constexpr std::int32_t kMoraleX = 340;
constexpr std::int32_t kMoraleY = 35;
constexpr std::int32_t kMoralePitch = 30;
constexpr std::int32_t kMoraleWidth = 160;  // 510 - 340 - 30 / 3
constexpr std::int32_t kMaxMoraleFaces = 20;
constexpr std::int32_t kProductX = 578;
constexpr render::Point kProductBuildingBottom{579, 106};
constexpr render::ClipRect kProductWindow{517, 17, 639, 158};
constexpr render::Point kProgressAt{606, 43};

// Text and paragraph styles of the screen (all with the same outline).
render::TextStyle text_style(std::size_t font, const Colours& colours) {
    render::TextStyle ts;
    ts.font = font;
    ts.colours = colours;
    ts.outline_style = 1;
    ts.outline_colour = kOutline;
    return ts;
}

render::ParagraphStyle paragraph_style(std::size_t font, const Colours& colours) {
    render::ParagraphStyle s;
    s.font = font;
    s.colours = {colours, kHighlight, kRed[0]};
    s.outline_style = 1;
    s.outline_colour = kOutline;
    return s;
}

// One line centred on `centre`, or ending at `right`.
void draw_centred_text(Surface& surface, const render::FontSet& fonts, const render::TextStyle& ts, std::int32_t centre,
                       std::int32_t top, std::string_view text) {
    render::draw_text(surface.pixels(), fonts, ts, {centre - render::text_width(fonts, ts, text) / 2, top}, text,
                      nullptr);
}

void draw_right_text(Surface& surface, const render::FontSet& fonts, const render::TextStyle& ts, std::int32_t right,
                     std::int32_t top, std::string_view text) {
    render::draw_text(surface.pixels(), fonts, ts, {right + 1 - render::text_width(fonts, ts, text), top}, text,
                      nullptr);
}

// A paragraph squeezed into `width` x `height`, every line centred.
void draw_centred_paragraph(Surface& surface, const render::FontSet& fonts, const render::ParagraphStyle& style,
                            render::Point at, std::int32_t width, std::int32_t height, std::string_view text) {
    const render::ParagraphLayout layout = render::squeeze_paragraph(fonts, style, text, width, height);
    for (std::size_t l = 0; l < layout.lines.size(); ++l) {
        render::TextStyle ts;
        ts.font = layout.style.font;
        ts.outline_style = layout.style.outline_style;
        ts.outline_colour = layout.style.outline_colour;
        ts.hspace = layout.style.hspace;
        std::int32_t line_width = 0;
        for (const render::ParagraphRun& run : layout.lines[l].runs) {
            line_width = std::max(line_width, run.x + render::text_width(fonts, ts, run.text));
        }
        const std::int32_t x = at.x + (width + 1 - line_width) / 2;
        const std::int32_t y = at.y + static_cast<std::int32_t>(l) * layout.pitch;
        for (const render::ParagraphRun& run : layout.lines[l].runs) {
            ts.colours = layout.style.colours[std::min<std::size_t>(run.colour_set, 2)];
            render::draw_text(surface.pixels(), fonts, ts, {x + run.x, y}, run.text, nullptr);
        }
    }
}

// Draws the part if its sprite was loaded.
void draw_sprite(Surface& surface, const ColonyPanelSprite& s) {
    if (s.sprite) {
        surface.draw(*s.sprite, s.at);
    }
}

// The place of a colonist in the original's drawing order; the race table lists the natives' number first.
std::array<int, 3> order_key(const sim::PopSight& p) {
    return {static_cast<int>(p.kind), p.conquered ? 1 : 0, p.kind == sim::PopKind::native ? -1 : p.empire};
}

// True for a building that is shown in orbit.
bool is_satellite(std::int16_t id) {
    return colony_satellite_picture(static_cast<std::uint8_t>(id)).has_value();
}

// The panel's number: a stalled colony reads 10000 as in the original, whichever mark the view uses for it (#2205).
std::int32_t shown_panel_turns(std::int16_t turns) noexcept {
    return turns == sim::kStalledTurns ? sim::kNoTurns : turns;
}

}  // namespace

// The sprite with its pixels centred above `at` (the last row is the one before it). The translucent values (the
// building's shadow) are left out, also when the size is measured.
void draw_product_building(Surface& surface, const render::Sprite& sprite, render::Point at,
                           const render::ClipRect& window) {
    std::int32_t x1 = 0x7FFFFFFF;
    std::int32_t x2 = -1;
    std::int32_t y2 = -1;
    for (const render::SpriteRun& run : sprite.runs) {
        for (std::uint32_t i = 0; i < run.count; ++i) {
            if (const std::uint8_t v = sprite.bytes[run.offset + i]; v != 0 && v < 0xF0) {
                x1 = std::min(x1, run.column + static_cast<std::int32_t>(i));
                x2 = std::max(x2, run.column + static_cast<std::int32_t>(i));
                y2 = std::max(y2, run.row);
            }
        }
    }
    const std::int32_t ox = at.x - (x2 - x1 + 1) / 2 - x1;
    const std::int32_t oy = at.y - 1 - y2;
    for (const render::SpriteRun& run : sprite.runs) {
        for (std::uint32_t i = 0; i < run.count; ++i) {
            const std::uint8_t v = sprite.bytes[run.offset + i];
            const std::int32_t x = ox + run.column + static_cast<std::int32_t>(i);
            const std::int32_t y = oy + run.row;
            if (v != 0 && v < 0xF0 && x >= window.x1 && x <= window.x2 && y >= window.y1 && y <= window.y2) {
                surface.pixels().put({x, y}, v);
            }
        }
    }
}

// The icons stand on the last row.
render::Point GarrisonGroup::corner() const noexcept {
    return {kGarrisonPitch * first, kScreenBottom + rows - (sprite ? sprite->size.h : 0)};
}

// Mouse field of a garrison group.
render::Rect GarrisonGroup::field() const noexcept {
    const std::int32_t h = sprite ? sprite->size.h : 0;
    return {corner().x, corner().y, kGarrisonPitch * slots, h + 1};
}

// The garrison along the bottom: one icon per unit, or a numbered group of three slots when they do not fit.
std::vector<GarrisonGroup> garrison_row(std::int32_t marines, std::int32_t armour, std::int32_t width) {
    const std::int32_t step = std::max(1, width / std::max(1, marines + armour));
    const bool numbered = step < kGarrisonPitch;
    std::vector<GarrisonGroup> row;
    std::int32_t slot = 0;
    for (std::uint8_t kind = 0; kind < 2; ++kind) {
        const std::int32_t count = kind == 0 ? marines : armour;
        if (count <= 0) {
            continue;
        }
        const std::int32_t slots = numbered ? 3 : count;
        row.push_back({.kind = kind, .count = count, .first = slot, .slots = slots, .numbered = numbered});
        slot += slots;
    }
    return row;
}

// RACEICON.LBX picture of a colonist.
std::size_t colonist_picture(const sim::PopSight& pop) noexcept {
    if (pop.conquered) {
        return pop.race * kRaceStride + kRaceConquered;
    }
    if (pop.kind == sim::PopKind::native) {
        return kNativePicture;
    }
    if (pop.kind == sim::PopKind::android) {
        return kAndroidPicture;
    }
    return pop.race * kRaceStride + 2U * pop.job + 1U;
}

// Colonist indices in drawing order: by kind, conquered and empire.
std::vector<std::size_t> colonist_order(const std::vector<sim::PopSight>& pops) {
    std::vector<std::size_t> order(pops.size());
    for (std::size_t k = 0; k < order.size(); ++k) {
        order[k] = k;
    }
    std::ranges::stable_sort(order,
                             [&](std::size_t a, std::size_t b) { return order_key(pops[a]) < order_key(pops[b]); });
    return order;
}

// Darkens an area with the blend table; nothing without one.
void darken_area(Surface& surface, const render::Rect& area) {
    const render::BlendTable* table = surface.blend_table();
    if (table == nullptr) {
        return;
    }
    for (std::int32_t y = std::max(0, area.y); y < std::min(surface.height(), area.y + area.h); ++y) {
        for (std::int32_t x = std::max(0, area.x); x < std::min(surface.width(), area.x + area.w); ++x) {
            surface.pixels().put({x, y}, table->apply(0, surface.pixels().at({x, y})));
        }
    }
}

// A sprite's opaque pixels darkened in place.
void draw_darkened(Surface& surface, const render::Sprite& sprite, render::Point at) {
    const render::BlendTable* table = surface.blend_table();
    const render::ClipRect clip = surface.clip().value_or(whole_surface(surface));
    for (const render::SpriteRun& run : sprite.runs) {
        for (std::uint32_t i = 0; i < run.count; ++i) {
            const std::uint8_t v = sprite.bytes[run.offset + i];
            const std::int32_t x = at.x + run.column + static_cast<std::int32_t>(i);
            const std::int32_t y = at.y + run.row;
            if (v != 0 && v < 0xF0 && x >= clip.x1 && x <= clip.x2 && y >= clip.y1 && y <= clip.y2) {
                surface.pixels().put({x, y}, table != nullptr ? table->apply(2, v) : v);
            }
        }
    }
}

// The E string of this number, empty when missing.
std::string ColonyPanelTexts::e_string(std::size_t number) const {
    if (e) {
        if (auto s = e->at(number)) {
            return std::string{*s};
        }
    }
    return {};
}

// A building's name; the houses and ruins of the grid have their own words.
std::string ColonyPanelTexts::building_name(std::uint8_t id) const {
    const std::size_t index = sim::kBuildingNameBase + id;
    return tech && index < tech->size() ? (*tech)[index] : std::string{};
}

std::string ColonyPanelTexts::cell_name(std::uint8_t id) const {
    switch (id) {
        case 3:
        case 14:
        case 40:
        case 41:
            return e_string(kHousesName);
        case 8:
            return e_string(kRuinsName);
        default:
            return building_name(id);
    }
}

// Star name and numeral; the first planet may show a word instead.
std::string ColonyPanelTexts::planet_name(const sim::ColonyPanelView& view) const {
    std::string place = view.planet_numeral;
    if (place == "I" && h) {
        if (auto s = h->at(kPrimeWord)) {
            place = std::string{*s};
        }
    }
    return std::format("{} {}", view.star_name, place);
}

// The hover text of a garrison group or a colonist.
std::string ColonyPanelTexts::garrison(const sim::ColonyPanelView& view, std::uint8_t kind) const {
    const std::size_t name = kUnitNames + kind;
    const std::int32_t count = kind == 0 ? view.marines : view.armour;
    return format_game_text(
        e_string(kGarrisonFormat),
        std::array<FormatArg, 2>{count,
                                 tech && name < tech->size() ? std::string_view{(*tech)[name]} : std::string_view{}});
}

std::string ColonyPanelTexts::colonist(const sim::ColonyPanelView& view, const sim::PopSight& pop) const {
    const std::string conquered = pop.conquered ? e_string(kConqueredWord) : std::string{};
    const std::string race = pop.kind == sim::PopKind::android  ? e_string(kAndroidWord)
                             : pop.kind == sim::PopKind::native ? e_string(kNativeWord)
                             : pop.empire < view.races.size()   ? view.races[pop.empire]
                                                                : std::string{};
    const std::string job = e_string(kJobWords[std::min<std::size_t>(pop.job, 2)]);
    const std::string format = e_string(kColonistFormat);
    constexpr unsigned kItalian = 4;
    if (language == kItalian) {
        return format_game_text(format, std::array<FormatArg, 4>{std::string_view{job}, std::string_view{race},
                                                                 std::string_view{conquered}, std::string_view{}});
    }
    return format_game_text(format, std::array<FormatArg, 4>{std::string_view{conquered}, std::string_view{race},
                                                             std::string_view{}, std::string_view{job}});
}

// The screen's title: focus and planet, or the unsettled form.
std::string ColonyPanelTexts::title(const sim::ColonyPanelView& view) const {
    const std::string planet = planet_name(view);
    if (!view.settled) {
        return format_game_text(e_string(kUnsettledTitle), std::array<FormatArg, 1>{std::string_view{planet}});
    }
    // 0xFF = no word; a value the original does not know reads as the last kind.
    const std::string focus =
        view.focus == 0xFF ? std::string{} : e_string(kFocusWords[std::min<std::size_t>(view.focus, 2)]);
    return format_game_text(e_string(kTitleFormat),
                            std::array<FormatArg, 2>{std::string_view{focus}, std::string_view{planet}});
}

// Population in thousands with its growth.
std::string ColonyPanelTexts::population(const sim::ColonyPanelView& view) const {
    return format_game_text(
        e_string(kPopulationFormat),
        std::array<FormatArg, 3>{view.growth_store / 1000 + view.employed, view.growth_store % 1000, view.growth});
}

// The system panel's text for one planet.
std::string ColonyPanelTexts::planet_line(const sim::PanelPlanet& p) const {
    if (p.kind != 3) {
        const std::string word = e_string(p.kind == 2 ? kGasGiantWord : kAsteroidsWord);
        return format_game_text(e_string(kOtherBodyFormat), std::array<FormatArg, 1>{std::string_view{word}});
    }
    const auto word = [&](const auto& table, std::size_t value) {
        const std::size_t number = table[std::min(value, table.size() - 1)];
        return number == 0 ? std::string{} : e_string(number);
    };
    const std::string gravity = word(kGravityWords, p.gravity);
    const std::string richness = word(kRichnessWords, p.richness);
    if (p.colony == sim::kNoColony) {
        const std::string size = word(kSizeWords, p.size);
        const std::string climate = word(kPlanetClimateWords, p.planet_type);
        return format_game_text(
            e_string(kFreePlanetFormat),
            std::array<FormatArg, 5>{std::string_view{size}, std::string_view{climate}, std::string_view{gravity},
                                     std::string_view{richness}, std::string_view{}});
    }
    const std::string people =
        format_game_text(e_string(kPopulationOfFormat),
                         std::array<FormatArg, 2>{std::int32_t{p.population}, std::int32_t{p.max_population}});
    return format_game_text(e_string(kColonyFormat),
                            std::array<FormatArg, 4>{std::string_view{p.owner_race}, std::string_view{gravity},
                                                     std::string_view{richness}, std::string_view{people}});
}

// Name of the queue head: building, ship or design, or a special item.
std::string ColonyPanelTexts::item_name(const sim::QueueHead& head) const {
    if (head.item >= 1 && head.item <= 0x30) {
        return building_name(static_cast<std::uint8_t>(head.item));
    }
    if (head.item <= -50) {
        return head.refit ? std::format("{} {}", e_string(kRefitWord), head.label)
                          : queued.of_record(head.ship_kind, head.label);
    }
    if (const std::string_view own = queued.of_item(head.item); !own.empty()) {
        return std::string{own};
    }
    const std::size_t number = build_item_name_string(head.item);
    return number != 0 ? e_string(number) : std::string{};
}

// Loads the readouts' pictures and texts; the first failure is the error.
Expected<std::shared_ptr<const ColonyPanelArt>, std::string> load_colony_panel_art(Assets& assets,
                                                                                   const sim::ColonyView& colony,
                                                                                   const sim::ColonyPanelView& view) {
    auto art = std::make_shared<ColonyPanelArt>();
    art->view = view;
    art->pops = colony.pops;
    std::string error;
    const auto take = [&](auto& target, auto&& loaded) {
        if (loaded) {
            target = *loaded;
        } else if (error.empty()) {
            OPENMOO2_LOG_WARN("ui", "colony panel: not loaded: {}", loaded.error());
            error = std::format("colony screen: {}", loaded.error());
        }
    };
    const auto load = [&](std::string_view archive, std::size_t entry, std::size_t frame = 0) {
        std::shared_ptr<const render::Sprite> sprite;
        take(sprite, assets.sprite(archive, entry, frame));
        return sprite;
    };
    const auto centred = [](std::shared_ptr<const render::Sprite> sprite, render::Point centre) {
        const render::Size s = sprite ? sprite->size : render::Size{};
        return ColonyPanelSprite{std::move(sprite), {centre.x - s.w / 2, centre.y - s.h / 2}};
    };
    take(art->fonts, assets.fonts());
    take(art->texts.e, assets.e_strings());
    take(art->texts.h, assets.h_strings());
    take(art->texts.tech, assets.shown_tech_names());
    art->texts.language = assets.language();
    art->texts.queued = assets.queued_ship_names();

    // Planets of the system and their line marks.
    // System panel: the planets of the star, then the mark of every line, also of an empty one.
    for (std::size_t s = 0; s < sim::kOrbitSlots; ++s) {
        const sim::PanelPlanet& p = view.planets[s];
        const std::int32_t line = kSystemPanelAt.y + kSystemPanelPitch * static_cast<std::int32_t>(s);
        if (p.present) {
            // Climates 0, 1, 2 in the smallest size: the pictures that belong to them, by the colours of the larger
            // ones.
            constexpr std::array<std::size_t, 3> kTinyClimate{2, 0, 1};
            const bool swapped = view.tiny_planets_sorted && p.size == 0 && p.planet_type < kTinyClimate.size();
            const std::size_t climate = swapped ? kTinyClimate[p.planet_type] : p.planet_type;
            const std::size_t entry = p.kind == 3   ? kPlanetPictures + 5U * climate + p.size
                                      : p.kind == 2 ? kGasGiantPicture
                                                    : kAsteroidsPicture;
            art->system.push_back(centred(load(kSystem, entry), {kPlanetX, line + 14}));
            if (const auto& picture = art->system.back().sprite) {
                const std::int32_t w = picture->size.w / 2;
                const std::int32_t h = picture->size.h / 2;
                art->planet_field[s] = {kPlanetX - w, line + 14 - h, 2 * w + 1, 2 * h + 1};
            }
        }
        art->system.push_back(centred(load(kSystem, kLineMarkPicture), {kMarkX, line + 12}));
    }
    for (std::size_t f = 0; f < kOwnMarkFrames; ++f) {
        art->own_mark.push_back(load(kSystem, kOwnMarkPicture, f));
    }

    // Garrison pictures of the owner's race.
    art->garrison = garrison_row(view.marines, view.armour);
    for (GarrisonGroup& group : art->garrison) {
        const std::size_t picture = group.kind == 0 ? kRaceInfantry + (view.marines_improved ? 1U : 0U)
                                                    : kRaceVehicles + (view.armour_improved ? 1U : 0U);
        group.sprite = load(kRaceIcons, colony.owner_race * kRaceStride + picture);
    }

    // Morale: two steps are one face; the advanced forms of the last government pair have none.
    const std::int32_t faces = view.morale / 2;
    if (colony.government < 6 && faces != 0) {
        const auto face = load(kColony2, faces > 0 ? kGoodMoralePicture : kBadMoralePicture);
        art->morale.assign(static_cast<std::size_t>(std::min(std::abs(faces), kMaxMoraleFaces)),
                           {face, {kMoraleX, kMoraleY}});
    }

    // BUY button and leader portrait.
    if (view.buyable) {
        art->buy_button = {load(kPanels, kBuyPicture),
                           {kColonyBuyField.x, kColonyBuyField.y},
                           pressed_picture(assets, kPanels, kBuyPicture)};
    }
    if (view.officer >= 0) {
        art->officer_frame = {load(kPanels, kOfficerFramePicture), kOfficerFrameAt};
        art->officer_portrait = {load(kOfficers, kOfficerPortraits + view.officer_portrait),
                                 {kOfficerField.x, kOfficerField.y}};
    }

    // Picture of the queue head: housing, building, satellite, android, spy or ship.
    const std::int16_t item = view.head.item;
    const auto ship = [&](std::uint8_t picture_block, std::uint8_t picture, std::int32_t y) {
        if (auto raw = load("SHIPS.LBX", refit_ship_entry(picture_block, picture))) {
            art->product = centred(std::make_shared<const render::Sprite>(ship_icon_sprite(*raw)), {kProductX, y});
        }
    };
    const auto building = [&](int id) {
        art->product_building = load(std::format("BLDG{}.LBX", (id - 1) / 10),
                                     static_cast<std::size_t>((id - 1) % 10) * 36 + kBuildingCellFrame);
    };
    const std::uint8_t own_colour = sim::colour_picture(view.planets[view.own_slot].owner_colour);
    if (item == sim::kQueueHousing) {
        building(kHousingPictureId);
    } else if (item >= 1 && item <= 0x30) {
        if (is_satellite(item)) {
            art->product = centred(
                load(kColonyArchive, kSatellitePictures + *colony_satellite_picture(static_cast<std::uint8_t>(item))),
                {kProductX, 78});
        } else {
            building(item);
        }
    } else if (item <= -4 && item >= -6) {
        art->product = centred(load(kRaceIcons, kAndroidPicture), {kProductX, 77});
    } else if (item == sim::kQueueSpy) {
        art->product = centred(load(kRaceIcons, colony.owner_race * kRaceStride + kRaceSpy), {kProductX, 77});
    } else if (item == sim::kQueueTransport) {
        ship(own_colour, kShipTransport, 57);
    } else if (item == sim::kQueueColonyShip) {
        ship(own_colour, kShipColony, 57);
    } else if (item == -15) {
        ship(own_colour, kShipFreighters, 77);
    } else if (item <= -100) {
        ship(view.head.ship_colour, view.head.ship_picture, 77);
    }

    // The progress bar: the back part grows with the progress, the front part sinks. Both have 50 frames; the last one
    // repeats (frame 50 = 49).
    constexpr std::int32_t kLastBarFrame = 49;
    const std::int32_t cost = view.head.cost;
    const std::int32_t done = std::min(view.head.progress, cost);  // a bought item: see save::queue_head
    const std::int32_t scale = std::max(cost, 1000);
    const std::int32_t left = cost - done;
    art->progress[0] = {load(kColonyArchive, kBarBackPicture,
                             static_cast<std::size_t>(std::clamp(50 * done / scale, 0, kLastBarFrame))),
                        kProgressAt};
    art->progress[1] = {
        load(kColonyArchive, kBarFrontPicture,
             static_cast<std::size_t>(std::clamp(50 + -50 * left / scale, 0, kLastBarFrame))),
        {kProgressAt.x, kProgressAt.y + left * 64 / scale - cost * 64 / scale + 10 + -10 * (scale - done) / scale}};

    // Icons of the colonists in hand, and TRANSPORT while there are some.
    for (const sim::PopSight& pop : colony.pops) {  // in the order of the list, not of the rows
        if (!pop.employed) {
            art->carried.push_back(load(kRaceIcons, colonist_picture(pop)));
        }
    }
    if (!art->carried.empty()) {
        art->transport_button = {load(kPanels, kTransportPicture), kTransportButtonAt,
                                 pressed_picture(assets, kPanels, kTransportPicture)};
        art->carried_mark = load(kColony2, kCarriedMarkPicture);
    }
    if (!error.empty()) {
        return Unexpected<std::string>{error};
    }
    place_colony_panel(*art, {});
    OPENMOO2_LOG_TRACE("ui", "colony panel art: {} marines, {} armour, morale {}, queue head {}, officer {}",
                       view.marines, view.armour, view.morale, view.head.item, view.officer);
    return std::shared_ptr<const ColonyPanelArt>{std::move(art)};
}

// Moves the parts to the places of a larger canvas.
void place_colony_panel(ColonyPanelArt& art, const ColonyPlaces& places) {
    const std::int32_t right = places.right_x() - art.places.right_x();
    for (ColonyPanelSprite* s : {&art.officer_frame, &art.officer_portrait, &art.product, &art.progress[0],
                                 &art.progress[1], &art.buy_button}) {
        s->at.x += right;
    }
    for (ColonyPanelSprite* s : {&art.officer_frame, &art.officer_portrait}) {
        s->at.y += places.bottom_y() - art.places.bottom_y();
    }
    art.transport_button.at.x += places.transport_x() - art.places.transport_x();
    const std::int32_t pitch = std::min(
        kMoralePitch, std::max(1, (kMoraleWidth + places.colonists) / std::max(1, std::abs(art.view.morale / 2))));
    for (std::size_t k = 0; k < art.morale.size(); ++k) {
        art.morale[k].at.x = kMoraleX + places.colonists_x() + pitch * static_cast<std::int32_t>(k);
    }
    std::vector<GarrisonGroup> garrison = garrison_row(art.view.marines, art.view.armour, places.garrison_width());
    for (std::size_t k = 0; k < std::min(garrison.size(), art.garrison.size()); ++k) {
        garrison[k].sprite = art.garrison[k].sprite;
        garrison[k].rows = places.bottom_y();
    }
    art.garrison = std::move(garrison);
    art.places = places;
}

// The system panel.
void draw_colony_system_panel(Surface& surface, const ColonyPanelArt& art) {
    surface.clear_clip();
    for (const ColonyPanelSprite& s : art.system) {
        draw_sprite(surface, s);
    }
    for (std::size_t s = 0; s < sim::kOrbitSlots; ++s) {
        const sim::PanelPlanet& p = art.view.planets[s];
        if (!p.present) {
            continue;
        }
        const bool settled = p.kind == 3 && p.colony != sim::kNoColony;
        Colours colours = kRegular;
        if (settled) {
            const EmpireInk ink(surface.palette(), kColonyEmpires, p.owner_colour);
            colours = kEmpire[ink.row()];
            std::ranges::transform(colours, colours.begin(), [&ink](std::uint8_t c) { return ink(c); });
        }
        if (settled) {
            draw_empire_sign(surface,
                             {kSystemTextX - kSignBox / 2 - 1,
                              kSystemPanelAt.y + 13 + kSystemPanelPitch * static_cast<std::int32_t>(s)},
                             p.owner_colour);
        }
        render::draw_paragraph(surface.pixels(), *art.fonts,
                               render::layout_paragraph(*art.fonts, paragraph_style(1, colours),
                                                        art.texts.planet_line(p), kSystemTextWidth + art.places.system),
                               {kSystemTextX, kSystemPanelAt.y + 7 + kSystemPanelPitch * static_cast<std::int32_t>(s)},
                               nullptr);
    }
}

// The mark that runs at the own planet.
void draw_colony_own_mark(Surface& surface, const ColonyPanelArt& art, std::uint32_t clock) {
    if (art.own_mark.empty()) {
        return;
    }
    const auto& mark =
        art.own_mark[access_look().calm ? 0U : colony_cycle(clock, 50, kOwnMarkFrames) % art.own_mark.size()];
    if (mark) {
        surface.clear_clip();
        surface.draw(*mark, {kMarkX - mark->size.w / 2,
                             kSystemPanelAt.y + 12 + kSystemPanelPitch * art.view.own_slot - mark->size.h / 2});
    }
}

// The garrison with its counts.
void draw_colony_garrison(Surface& surface, const ColonyPanelArt& art) {
    surface.clear_clip();
    for (const GarrisonGroup& g : art.garrison) {
        if (!g.sprite) {
            continue;
        }
        const std::int32_t y = g.corner().y;
        for (std::int32_t k = 0; k < (g.numbered ? 1 : g.count); ++k) {
            surface.draw(*g.sprite, {kGarrisonPitch * (g.first + k), y});
        }
        if (g.numbered) {
            render::draw_text(
                surface.pixels(), *art.fonts, text_style(3, kRegular), {kGarrisonPitch * (g.first + 1), y},
                format_game_text(art.texts.e_string(kUnitCountFormat), std::array<FormatArg, 1>{g.count}), nullptr);
        }
    }
}

// The leader serving here, or the turns until they arrive.
void draw_colony_officer(Surface& surface, const ColonyPanelArt& art) {
    if (art.view.officer < 0) {
        return;
    }
    surface.clear_clip();
    draw_sprite(surface, art.officer_frame);
    draw_sprite(surface, art.officer_portrait);
    const std::int32_t centre = 586 + art.places.right_x();
    const std::int32_t name_top = 433 + art.places.bottom_y();
    const render::TextStyle ts = text_style(2, kRegular);
    if (art.view.officer_turns > 0) {
        draw_centred_text(surface, *art.fonts, ts, centre, name_top,
                          format_game_text(art.texts.e_string(kOfficerEtaFormat),
                                           std::array<FormatArg, 1>{std::int32_t{art.view.officer_turns}}));
        return;
    }
    darken_area(surface, {550 + art.places.right_x(), name_top, 73, 10});
    draw_centred_text(surface, *art.fonts, ts, centre, name_top, art.view.officer_name);
}

// The morale faces.
void draw_colony_morale(Surface& surface, const ColonyPanelArt& art) {
    surface.clear_clip();
    for (const ColonyPanelSprite& s : art.morale) {
        draw_sprite(surface, s);
    }
}

// The note that nothing grows here.
void draw_colony_no_farming(Surface& surface, const ColonyPanelArt& art) {
    if (!art.view.grows_food) {
        surface.clear_clip();
        draw_centred_paragraph(surface, *art.fonts, paragraph_style(3, kRegular),
                               {kPopRowX + art.places.colonists_x(), 67}, 200 + art.places.colonists, 28,
                               art.texts.e_string(kNoFarmingText));
    }
}

// Title, alerts and population.
void draw_colony_title(Surface& surface, const ColonyPanelArt& art, std::uint32_t clock) {
    surface.clear_clip();
    const render::FontSet& fonts = *art.fonts;
    const sim::ColonyPanelView& view = art.view;
    const Colours& flash = kRed[access_look().calm ? 1U : colony_cycle(clock, kColonyBlink, 2)];
    render::TextStyle ts = text_style(4, view.settled ? kRegular : flash);
    ts.hspace = 2;
    draw_centred_text(surface, fonts, ts, art.places.width / 2, 0, art.texts.title(view));
    const std::size_t alert = view.blockaded ? kBlockadeText : view.plague ? kPlagueText : view.boom ? kBoomText : 0;
    if (alert != 0) {
        ts.colours = view.blockaded || view.plague ? flash : kRegular;
        render::draw_text(surface.pixels(), fonts, ts, {0, 0}, art.texts.e_string(alert), nullptr);
    }
    draw_right_text(surface, fonts, text_style(2, kRegular), art.places.width - 2, 3, art.texts.population(view));
}

// What is being built: picture, progress, name and turns.
void draw_colony_product(Surface& surface, const ColonyPanelArt& art) {
    const render::FontSet& fonts = *art.fonts;
    const std::int32_t right = art.places.right_x();
    const render::ClipRect window{kProductWindow.x1 + right, kProductWindow.y1, kProductWindow.x2 + right,
                                  kProductWindow.y2};
    surface.set_clip(window);
    draw_sprite(surface, art.product);
    if (art.product_building) {
        draw_product_building(surface, *art.product_building,
                              {kProductBuildingBottom.x + right, kProductBuildingBottom.y}, window);
    }
    surface.set_clip(whole_surface(surface));
    for (const ColonyPanelSprite& part : art.progress) {
        draw_sprite(surface, part);
    }
    surface.clear_clip();
    draw_centred_paragraph(surface, fonts, paragraph_style(1, kRegular), {522 + right, 38}, 112, 141,
                           art.texts.item_name(art.view.head));
    if (art.view.autobuild) {
        draw_centred_text(surface, fonts, text_style(1, kHighlight), kProductX + right, 28,
                          art.texts.e_string(kAutobuildText));
    }
    draw_right_text(surface, fonts, text_style(0, kRegular), 624 + right, 103,
                    format_game_text(art.texts.e_string(kTurnsFormat),
                                     std::array<FormatArg, 1>{shown_panel_turns(art.view.head.turns)}));
}

// The name of the thing under the pointer.
void draw_colony_hover_text(Surface& surface, const ColonyPanelArt& art, const std::string& text) {
    const std::int32_t centre = 319 + art.places.landscape_x();
    const render::TextStyle ts = text_style(3, kRegular);
    const std::int32_t half = render::text_width(*art.fonts, ts, text) / 2;
    surface.clear_clip();
    darken_area(surface, {centre - half - 10, 463 + art.places.bottom_y(), 2 * half + 20, 16});
    draw_centred_text(surface, *art.fonts, ts, centre, 467 + art.places.bottom_y(), text);
}

// An alarm or plain paragraph for another screen.
void draw_colony_label(Surface& surface, const ColonyPanelArt& art, const std::string& text, bool alarm,
                       render::Point at, std::int32_t width, std::int32_t height) {
    surface.clear_clip();
    // With `signs` an exclamation mark before the name, as on the galaxy map; with `line_colours` orange, not red.
    Colours colours = alarm ? kRed[0] : kRegular;
    for (std::size_t i = 0; alarm && i < 3; ++i) {
        colours[i] = access_shade(surface, false, i == 0 ? 1 : 2, colours[i]);
    }
    const std::string shown = alarm && access_signs() ? "! " + text : text;
    render::draw_paragraph(surface.pixels(), *art.fonts,
                           render::squeeze_paragraph(*art.fonts, paragraph_style(4, colours), shown, width, height), at,
                           nullptr);
}

// The carried colonists at the pointer.
void draw_colony_carried(Surface& surface, const ColonyPanelArt& art, render::Point pointer) {
    surface.set_clip(whole_surface(surface));
    if (art.carried_mark) {
        surface.draw(*art.carried_mark, pointer);
    }
    for (std::size_t k = 0; k < art.carried.size(); ++k) {
        if (art.carried[k]) {
            surface.draw(*art.carried[k], {pointer.x + 5 + 20 * static_cast<std::int32_t>(k), pointer.y - 10});
        }
    }
    surface.clear_clip();
}

}  // namespace openmoo2::ui
