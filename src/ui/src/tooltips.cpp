// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/tooltips.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <optional>
#include <string_view>

#include "openmoo2/ui/colonies_list_screen.hpp"
#include "openmoo2/ui/colony_screen.hpp"
#include "openmoo2/ui/map_layout.hpp"
#include "openmoo2/ui/map_values.hpp"
#include "openmoo2/ui/units.hpp"

namespace openmoo2::ui {
namespace {

// The job rows of the colony screen: its mouse fields (docs/re/colony-jobs.md).
constexpr render::Rect kColonyJobs{310, 62, 200, 90};
constexpr std::int32_t kColonyRowHeight = 30;
// The icon rows of the selected colony on the colonies list.
constexpr render::Rect kListIcons{0x6A, 349, 0x16E - 0x6A, 18 * 4};
constexpr std::int32_t kListIconPitch = 18;

// Count of the colonists in one job.
std::string job_line(const sim::ColonyView& view, std::size_t job, Language language) {
    static constexpr std::array<std::array<std::string_view, sim::kJobCount>, 2> kJobs{
        {{"Farmers", "Workers", "Scientists"}, {"Farmer", "Arbeiter", "Wissenschaftler"}}};
    const auto count = std::ranges::count_if(
        view.pops, [&](const sim::PopSight& p) { return p.job == static_cast<std::uint8_t>(job) && p.employed; });
    return std::format("{}: {}", kJobs[language == Language::german ? 1 : 0][job], count);
}

// The morale in percent; `steps` of 5 %.
std::string morale_line(int steps, std::uint8_t government, bool de) {
    constexpr std::uint8_t kFirstWithoutMorale = 6;
    return government >= kFirstWithoutMorale ? std::string{de ? "Moral: -" : "Morale: -"}
           : de                              ? std::format("Moral: {:+} %", steps * 5)
                                             : std::format("Morale: {:+}%", steps * 5);
}

// The tooltip of one column of the colonies list; `government` is the viewer's.
std::string column_line(const sim::ColoniesListRow& row, ColonyColumn what, std::uint8_t government, Language language,
                        unsigned data_language) {
    const bool de = language == Language::german;
    switch (what) {
        case ColonyColumn::population:
            return de ? std::format("Bevölkerung: {} von höchstens {}\nWachstum: {:+}k pro Spielzug", row.population,
                                    row.max_population, row.growth)
                      : std::format("Population: {} of at most {}\nGrowth: {:+}k a turn", row.population,
                                    row.max_population, row.growth);
        case ColonyColumn::morale:
            return morale_line(row.morale, government, de);
        case ColonyColumn::food:
            return production_line(row.view, 0, language, data_language);
        case ColonyColumn::industry:
        case ColonyColumn::pollution:
            return production_line(row.view, 1, language, data_language);
        case ColonyColumn::science:
            return production_line(row.view, 2, language, data_language);
        case ColonyColumn::bc:
            return production_line(row.view, 3, language, data_language);
    }
    return {};
}

// Industry from what the colony makes down to what is left to build with. The colony's own number (`total`) comes after
// pollution, food made from industry and tax (docs/re/economy.md, steps 8 to 11), so they are added up again first.
std::string industry_lines(const sim::ColonyView& view, bool de) {
    const sim::ProductionRow& row = view.production[1];
    const int total = static_cast<std::int16_t>(row.total);
    const int food = view.replicated;
    const int for_food = food * view.replicator_industry;
    const int taxed = std::max<int>(view.industry_taxed, 0);
    // At a blackout the economy leaves the pollution of the turn before in the record. Else nothing left means that it
    // took everything, which a mod can do (economy.pollution_loss_percent).
    const int polluted = view.at_rest && total == 0 && food == 0 && taxed == 0 ? 0 : std::max<int>(view.pollution, 0);
    std::string text = std::format("{}: {} {}", de ? "Industrie" : "Industry", total + taxed + for_food + polluted,
                                   de ? "erzeugt" : "made");
    if (polluted > 0) {
        text += de ? std::format("\n{} durch Verschmutzung verloren", polluted)
                   : std::format("\n{} lost to pollution", polluted);
    }
    if (food > 0) {
        text += de ? std::format("\n{} in {} Nahrung umgewandelt", for_food, food)
                   : std::format("\n{} turned into {} food", for_food, food);
    }
    if (taxed > 0) {
        text += de ? std::format("\n{} als Steuer gezahlt", taxed) : std::format("\n{} paid as tax", taxed);
    }
    if (row.spent > 0) {
        text += de ? std::format("\n{} Unterhalt", row.spent) : std::format("\n{} upkeep", row.spent);
    }
    if (polluted > 0 || food > 0 || taxed > 0 || row.spent > 0) {
        const int left = total - row.spent;
        if (left < 0) {
            text += std::format("\n{} {}", -left, !de ? "missing" : left == -1 ? "fehlt" : "fehlen");
        } else {
            text += std::format("\n{} {}", left,
                                !de         ? "left to build with"
                                : left == 1 ? "bleibt zum Bauen"
                                            : "bleiben zum Bauen");
        }
    }
    return text;
}

}  // namespace

// Made and used of one kind of production.
std::string production_line(const sim::ColonyView& view, std::size_t kind, Language language, unsigned data_language) {
    const bool de = language == Language::german;
    const sim::ProductionRow& row = view.production[std::min(kind, sim::kProductionKinds - 1)];
    const int made = static_cast<std::int16_t>(row.total);
    const int used = row.spent;
    std::string text;
    switch (kind) {
        case 0:
            // What is neither made nor shipped in is not eaten: say that it is missing (#1764).
            // At a blackout the record keeps what was given away the turn before: only food that came in counts.
            if (const int missing = used - made - std::max<int>(row.net, 0); missing > 0) {
                text = de ? std::format("Nahrung: {} erzeugt, {} benötigt, {} {}", made, used, missing,
                                        missing == 1 ? "fehlt" : "fehlen")
                          : std::format("Food: {} made, {} needed, {} missing", made, used, missing);
            } else {
                text = de ? std::format("Nahrung: {} erzeugt, {} verbraucht", made, used)
                          : std::format("Food: {} made, {} eaten", made, used);
            }
            if (row.net > 0) {
                text += de ? std::format(", {} geliefert", row.net) : std::format(", {} shipped in", row.net);
            }
            return text;
        case 1:
            return industry_lines(view, de);
        case 2:
            return de ? std::format("Forschung: {} {}", made, made == 1 ? "Punkt" : "Punkte")
                      : std::format("Research: {} {}", made, made == 1 ? "point" : "points");
        default:
            return de ? std::format("Geld: {0} {2} eingenommen, {1} {2} Unterhalt", made, used,
                                    money_unit(data_language))
                      : std::format("Money: {0} {2} earned, {1} {2} upkeep", made, used, money_unit(data_language));
    }
}

// The tooltip of a value box of the map's right panel.
std::string map_panel_tooltip(render::Point at, render::Size canvas, const sim::MapValues& v, Language language,
                              unsigned data_language) {
    const MapLayout layout = MapLayout::for_canvas(canvas);
    const auto box = std::ranges::find_if(kValueBoxes, [&](render::Rect r) { return layout.place(r).contains(at); });
    if (box == kValueBoxes.end()) {
        return {};
    }
    const bool de = language == Language::german;
    // The numbers as the boxes beside them write them: with the thousands set apart (#1843).
    const auto number = [data_language](std::int32_t n) { return grouped_number(n, data_language == 1 ? ' ' : ','); };
    const auto with_sign = [&number](std::int32_t n) { return (n < 0 ? "" : "+") + number(n); };
    switch (static_cast<ValueBox>(box - kValueBoxes.begin())) {
        case ValueBox::money: {
            std::string text = de ? std::format("Staatskasse: {0} {2}\n{1} {2} pro Spielzug", number(v.treasury),
                                                with_sign(v.income), money_unit(data_language))
                                  : std::format("Treasury: {0} {2}\n{1} {2} a turn", number(v.treasury),
                                                with_sign(v.income), money_unit(data_language));
            if (v.show_tax_rate) {
                text += de ? std::format("\nSteuersatz: {} %", v.tax_rate) : std::format("\nTax rate: {}%", v.tax_rate);
            }
            return text + (de ? "\nKlick: Steuersatz ändern" : "\nClick: change the tax rate");
        }
        case ValueBox::command:
            return de ? std::format("Kommandopunkte: {} von {} belegt\nKlick: Übersicht", v.command_used,
                                    v.command_points)
                      : std::format("Command points: {} of {} used\nClick: overview", v.command_used, v.command_points);
        case ValueBox::food:
            return de ? std::format("Nahrung: {} pro Spielzug", with_sign(v.food))
                      : std::format("Food: {} a turn", with_sign(v.food));
        case ValueBox::freighters: {
            if (const int missing = -v.freighters_free; missing > 0) {  // below nothing: food that found no freighter
                return de ? std::format("Frachter: {} {}", missing, missing == 1 ? "fehlt" : "fehlen")
                          : std::format("Freighters: {} missing", missing);
            }
            std::string text = de ? std::format("Frachter: {} von {} frei", v.freighters_free, v.freighters)
                                  : std::format("Freighters: {} of {} free", v.freighters_free, v.freighters);
            if (v.freighters_to_scrap > 0) {  // else the click only refuses
                text += de ? "\nKlick: einige verschrotten" : "\nClick: scrap some";
            }
            return text;
        }
        case ValueBox::research:
            return de ? std::format("Forschung: {} {} pro Spielzug\nKlick: Projekt wählen", number(v.research),
                                    v.research == 1 ? "Punkt" : "Punkte")
                      : std::format("Research: {} {} a turn\nClick: choose a project", number(v.research),
                                    v.research == 1 ? "point" : "points");
    }
    return {};
}

std::string bar_button_tooltip(BarButton button, const std::string& key, Language language) {
    const bool de = language == Language::german;
    const bool design = button == BarButton::design;
    std::string text = design ? (de ? "Schiffsentwurf" : "Ship design") : (de ? "Enzyklopädie" : "Encyclopedia");
    if (!key.empty()) {
        text += std::format(" ({})", key);
    }
    return text + (de ? "\nRechtsklick: Erklärung" : "\nRight click: what it is for");
}

std::string book_motion_tooltip(bool moving, Language language) {
    const bool de = language == Language::german;
    if (moving) {
        return de ? "Klick: Bilder anhalten, auf allen Seiten" : "Click: hold the pictures, on all pages";
    }
    return de ? "Klick: Bilder drehen lassen, auf allen Seiten" : "Click: let the pictures turn, on all pages";
}

std::string book_known_tooltip(bool on, Language language) {
    const bool de = language == Language::german;
    if (on) {
        return de ? "Zeigt nur, was dein Reich hat. Klick: alles zeigen"
                  : "Shows only what your empire has. Click: show everything";
    }
    return de ? "Klick: nur zeigen, was dein Reich hat" : "Click: show only what your empire has";
}

// What CODEX does, without its key.
static BarButtonHelp about_codex(bool de) {
    return {.title = de ? "Enzyklopädie" : "Encyclopedia",
            .text = de ? "CODEX öffnet die Enzyklopädie. Dort schlägst du Technologien, Gebäude, Schiffsteile und "
                         "Völker nach und siehst den Forschungsbaum."
                       : "CODEX opens the encyclopedia. There you look up technologies, buildings, ship parts and "
                         "races, and see the technology tree."};
}
static std::string about_key(const std::string& key, bool de) {
    if (key.empty()) {
        return {};
    }
    return de ? std::format(" Die Taste {} macht dasselbe.", key) : std::format(" The key {} does the same.", key);
}

BarButtonHelp info_codex_help(const std::string& key, Language language) {
    const bool de = language == Language::german;
    BarButtonHelp out = about_codex(de);
    out.text += about_key(key, de);
    out.text += de ? "\n\nDer Knopf CODEX ist neu in OpenMOO2." : "\n\nThe button CODEX is new in OpenMOO2.";
    return out;
}

BarButtonHelp bar_button_help(BarButton button, const std::string& key, Language language, bool own_ships) {
    const bool de = language == Language::german;
    BarButtonHelp out;
    if (button == BarButton::design) {
        out.title = de ? "Schiffsentwurf" : "Ship design";
        out.text =
            de ? "DESIGN öffnet den Schiffsentwurf. Dort stellst du eigene Schiffe zusammen: Rumpf, Panzerung, "
                 "Waffen und Systeme."
               : "DESIGN opens the ship design. There you put your own ships together: hull, armour, weapons and "
                 "systems.";
        if (!own_ships) {
            out.text = de ? "DESIGN öffnet den Schiffsentwurf. In diesem Spiel ist TACTICAL COMBAT aus: Das Spiel "
                            "entwirft die Schiffe selbst, du kannst sie hier nur ansehen."
                          : "DESIGN opens the ship design. Tactical Combat is off in this game: the game designs the "
                            "ships itself, and you can only look at them here.";
        }
    } else {
        out = about_codex(de);
    }
    out.text += about_key(key, de);
    out.text +=
        de ? "\n\nDie Knöpfe DESIGN und CODEX sind neu in OpenMOO2. In den Einstellungen (F10), Seite Anzeige, kannst "
             "du sie ausschalten."
           : "\n\nThe buttons DESIGN and CODEX are new in OpenMOO2. You can turn them off in the settings (F10), page "
             "Interface.";
    return out;
}

// The tooltip of a fleet icon.
std::string fleet_tooltip(const sim::FleetSight& fleet, sim::PlayerId viewer, Language language) {
    const bool de = language == Language::german;
    const bool own = fleet.owner == viewer;
    std::string text = de ? (own ? "Eigene Flotte: " : "Fremde Flotte: ") : (own ? "Your fleet: " : "Foreign fleet: ");
    if (fleet.ships == 1) {
        text += de ? "1 Schiff" : "1 ship";
    } else {
        text += std::format("{} {}", fleet.ships, de ? "Schiffe" : "ships");
    }
    if (fleet.eta >= 0) {
        text += de ? std::format("\nAnkunft in {} {}", fleet.eta, fleet.eta == 1 ? "Spielzug" : "Spielzügen")
                   : std::format("\nArrives in {} turn{}", fleet.eta, fleet.eta == 1 ? "" : "s");
    }
    return text;
}

// The tooltip at a point of the colony screen. A click on the morale or on a row of production opens a box.
std::string colony_tooltip(render::Point at, const sim::ColonyView& view, Language language, unsigned data_language,
                           const ColonyPlaces& places, std::optional<int> morale) {
    const bool de = language == Language::german;
    const std::string_view click = de ? "\nKlick: wie es zustande kommt" : "\nClick: how it adds up";
    render::Rect faces = kColonyNumberFields[static_cast<std::size_t>(ColonyNumber::morale)];
    faces.x += places.colonists_x();
    faces.w += places.colonists;
    if (morale && faces.contains(at)) {
        return morale_line(*morale, view.government, de).append(click);
    }
    if (render::Rect{kColonyJobs.x + places.colonists_x(), kColonyJobs.y, kColonyJobs.w + places.colonists,
                     kColonyJobs.h}
            .contains(at)) {
        return job_line(view, static_cast<std::size_t>((at.y - kColonyJobs.y) / kColonyRowHeight), language);
    }
    const std::int32_t left = kProductionRowX + places.production_x();
    if (at.x < left || at.x >= left + kProductionRowWidth + places.production) {
        return {};
    }
    for (std::size_t row = 0; row < sim::kProductionKinds; ++row) {
        if (at.y >= kProductionRowY[row] && at.y < kProductionRowY[row] + kColonyRowHeight - 2) {
            return production_line(view, kProductionRowKind[row], language, data_language).append(click);
        }
    }
    return {};
}

// The tooltip at a point of the colonies list.
std::string colonies_list_tooltip(render::Point at, const ColoniesListState& state, const sim::ColoniesListView& view,
                                  Language language, unsigned data_language, const ColoniesListLayout& layout) {
    if (state.summary) {
        return {};  // the planet's box lies over the rows (#2206)
    }
    render::Rect icons = kListIcons;
    icons.w += layout.extra();
    icons.y += layout.boxes_down();
    if (icons.contains(at)) {
        const auto row = std::ranges::find_if(view.rows, [&](const sim::ColoniesListRow& r) {
            return static_cast<std::int32_t>(r.colony) == state.selected;
        });
        return row == view.rows.end()
                   ? std::string{}
                   : production_line(row->view, static_cast<std::size_t>((at.y - icons.y) / kListIconPitch), language,
                                     data_language);
    }
    const auto under = list_row_at(at, layout);
    if (!under || *under >= layout.rows()) {
        return {};
    }
    const std::size_t index = state.first + *under;
    if (index >= state.order.size() || state.order[index] >= view.rows.size()) {
        return {};
    }
    for (std::size_t job = 0; job < sim::kJobCount; ++job) {
        if (at.x >= layout.pop_x[job] && at.x < layout.pop_limit[job]) {
            const sim::ColonyView& colony = view.rows[state.order[index]].view;
            return job_line(colony, job, language) + "\n" + production_line(colony, job, language, data_language);
        }
    }
    for (const ColoniesListLayout::Column& column : layout.columns) {
        if (at.x >= column.x && at.x < column.x + column.w) {
            return column_line(view.rows[state.order[index]], column.what, view.government, language, data_language);
        }
    }
    return {};
}

}  // namespace openmoo2::ui
