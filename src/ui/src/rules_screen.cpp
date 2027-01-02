// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/rules_screen.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <iterator>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/sim/rule_lines.hpp"
#include "openmoo2/ui/campaign_note.hpp"
#include "openmoo2/ui/empire_room.hpp"
#include "openmoo2/ui/galaxy_settings_screen.hpp"
#include "openmoo2/ui/page_buttons.hpp"
#include "openmoo2/ui/units.hpp"

namespace openmoo2::ui {
namespace {

// The columns and rows follow the custom race screen: headings at the left of their boxes, labels 20 pixels right of
// the boxes, values right-aligned behind a dotted leader.
constexpr std::int32_t kLeftBoxX = 60;
constexpr std::int32_t kLeftRight = 207;  // right edge of the values in the left column
constexpr std::int32_t kListBoxX = 224;
constexpr std::int32_t kListRight = 568;
constexpr std::int32_t kLabelOffset = 20;
constexpr std::int32_t kHeadingOffset = -2;
constexpr std::int32_t kTop = 49;
constexpr std::int32_t kChoicePitch = 17;
constexpr std::int32_t kPageTop = 160;
constexpr std::int32_t kPlacesGap = 6;        // between "Custom" and the player's own places
constexpr std::int32_t kPageTopRemake = 183;  // below them
constexpr std::size_t kPresetsRemake = 3;     // the lines above the places
constexpr std::int32_t kScrollX = 577;
constexpr std::int32_t kHelpTop = 343;
constexpr std::int32_t kHelpPitch = 13;
constexpr std::int32_t kHelpWidth = 528;
constexpr std::int32_t kLineBelowY = 418;  // the Remake's one line, right above the lower pipes
constexpr std::int32_t kNotesTop = 243;    // its notes below the pages
constexpr std::int32_t kNotesGap = 7;
constexpr std::size_t kHelpLines = 6;
// On a wider canvas the window stands as far from the left edge of the frame as its scroll bar from the right one.
constexpr std::int32_t kCloser = 10;
constexpr std::int32_t kColumnGap = 16;     // between two columns of entries
constexpr std::int32_t kLeastColumn = 320;  // the width a column of entries needs: nearly every name fits
constexpr std::int32_t kLeaderStep = 4;
constexpr std::int32_t kLeaderGap = 2;
constexpr render::Point kNameBarAt{131, 0};
constexpr render::Point kTitleAt{321, 15};
constexpr std::int32_t kButtonWidth = 92;
constexpr std::int32_t kButtonHeight = 21;
constexpr std::int32_t kButtonY = 448;

// The words of the player's own sets and of the buttons in the middle (Remake).
constexpr Bilingual kOriginal{"Original", "Original"};
constexpr Bilingual kOriginalHelp{"The same as \"None\": the rules of the original, its mistakes included.",
                                  "Wie \"Keine\": die Regeln des Originals mit allen Fehlern."};
constexpr Bilingual kGalaxyHelp{"The settings of the galaxy: stars, planets, monsters and its shape.",
                                "Die Einstellungen der Galaxie: Sterne, Planeten, Monster und ihre Form."};
constexpr Bilingual kGalaxyNotHere{"The galaxy cannot be changed here.", "Die Galaxie lässt sich hier nicht ändern."};
constexpr Bilingual kCustomKept{"Your own choice as you last had it. Switching a rule makes a new one.",
                                "Deine eigene Auswahl, wie sie zuletzt war. Schaltest du etwas um, wird sie neu."};
constexpr Bilingual kNoCustom{"You have no choice of your own yet: switch a rule or a bug fix in the list.",
                              "Du hast noch keine eigene Auswahl: Schalte in der Liste etwas um."};
constexpr std::array<Bilingual, kOwnRulePlaces> kPlaceNames{
    {{"Preset 1", "Vorlage 1"}, {"Preset 2", "Vorlage 2"}, {"Preset 3", "Vorlage 3"}}};
constexpr Bilingual kEmpty{"empty", "leer"};
constexpr Bilingual kPlaceEmpty{"Empty. A click stores the rules and bug fixes that are set now.",
                                "Leer. Ein Klick merkt sich die Regeln und Korrekturen, wie sie jetzt sind."};
constexpr Bilingual kPlaceFilled{
    "A click sets these rules and bug fixes, a right click empties the preset.",
    "Ein Klick stellt diese Regeln und Korrekturen ein, ein Rechtsklick leert die Vorlage."};
constexpr Bilingual kPlaceEmptyKeys{"Empty. Space stores the rules and bug fixes that are set now.",
                                    "Leer. Die Leertaste merkt sich die Regeln und Korrekturen, wie sie jetzt sind."};
constexpr Bilingual kPlaceFilledKeys{"Space sets these rules and bug fixes, Delete empties the preset.",
                                     "Die Leertaste stellt diese Regeln und Korrekturen ein, Entf leert die Vorlage."};

// What the keys go through at the left: the presets of the Remake, the places, the two pages.
constexpr std::array<sim::RulePreset, kPresetsRemake> kChoicePresets{
    sim::RulePreset::none, sim::RulePreset::recommended, sim::RulePreset::custom};
constexpr std::size_t kChoices = kPresetsRemake + kOwnRulePlaces + 2;

// The screen's fixed words in one language.
struct Texts {
    std::string_view title_classic, title_remake, preset, rules, fixes, changes, planned, changes_gameplay, point_at,
        not_selectable, back, accept, fixes_help, changes_help, galaxy, reading, is_new, locked, point_at_remake;
};
constexpr Texts kEnglish{"Rules: Classic",
                         "Rules: Remake",
                         "Preset",
                         "Rules",
                         "Bug fixes",
                         "Rule changes",
                         "planned",
                         "changes the game",
                         "Point at an option to read what it changes. A game keeps the rules it was started with.",
                         "Not yet implemented: cannot be switched on yet.",
                         "Back",
                         "Accept",
                         "Fixes for bugs in the original's rules. The numbers: switched on / available.",
                         "Changes and additions the original never had. The numbers: switched on / available.",
                         "Galaxy",
                         "A running game keeps its rules.",
                         "new",
                         "locked",
                         "Point at a rule and read here what it does. A right click or E explains all of it."};
constexpr Texts kGerman{"Regeln: Classic",
                        "Regeln: Remake",
                        "Auswahl",
                        "Regeln",
                        "Korrekturen",
                        "Änderungen",
                        "geplant",
                        "ändert das Spiel",
                        "Zeige auf eine Option, um zu lesen, was sie ändert. Ein Spiel behält die Regeln, mit denen "
                        "es begonnen wurde.",
                        "Noch nicht umgesetzt: lässt sich noch nicht einschalten.",
                        "Zurück",
                        "Weiter",
                        "Korrekturen von Fehlern in den Regeln des Originals. Die Zahlen: eingeschaltet / verfügbar.",
                        "Änderungen und Zusätze, die es im Original nie gab. Die Zahlen: eingeschaltet / verfügbar.",
                        "Galaxie",
                        "Ein laufendes Spiel behält seine Regeln.",
                        "neu",
                        "fest",
                        "Zeige auf eine Regel, dann steht hier, was sie tut. Rechtsklick oder E erklärt alles."};
const Texts& texts_of(Language l) {
    return l == Language::german ? kGerman : kEnglish;
}

// A preset line: label and what it means in Classic and in Remake.
struct PresetTexts {
    sim::RulePreset preset;
    Bilingual label;
    Bilingual classic_help;
    Bilingual remake_help;
};
constexpr std::array<PresetTexts, 4> kPresets{{
    {sim::RulePreset::none,
     {"None", "Keine"},
     {"The rules of the original, its mistakes included.", "Die Regeln des Originals mit allen Fehlern."},
     {"The rules of the original, its mistakes included.", "Die Regeln des Originals mit allen Fehlern."}},
    {sim::RulePreset::all,
     {"All", "Alle"},
     {"Every bug fix there is, including those that make every game play differently.",
      "Alle Korrekturen, die es gibt, auch solche, die jedes Spiel anders verlaufen lassen."},
     {}},
    {sim::RulePreset::recommended,
     {"Recommended", "Empfohlen"},
     {"Bug fixes that change a game only where the original goes wrong.",
      "Korrekturen, die ein Spiel nur dort ändern, wo das Original Fehler macht."},
     {"Every bug fix we recommend, and some rule changes.",
      "Alle Korrekturen, die wir empfehlen, und einige Änderungen."}},
    {sim::RulePreset::custom,
     {"Custom", "Eigene"},
     {"Your own choice: switch single options in the list.",
      "Deine eigene Auswahl: Schalte einzelne Optionen in der Liste."},
     {"Your own choice: switch single options in the list.",
      "Deine eigene Auswahl: Schalte einzelne Optionen in der Liste."}},
}};

// A heading of the option list and the id areas that belong under it.
struct Group {
    Bilingual title;
    std::array<std::string_view, 4> areas;  // the middle part of the option ids
};
constexpr std::array<Group, 10> kGroups{{
    {{"Galaxy", "Galaxie"}, {"galaxy", "newgame", "specials"}},
    {{"Computer players", "Computergegner"}, {"ai"}},
    {{"Colonies", "Kolonien"}, {"colony", "economy"}},
    {{"Research", "Forschung"}, {"research", "tech"}},
    {{"Fleets", "Flotten"}, {"fleets", "movement"}},
    {{"Ships and combat", "Schiffe und Kampf"}, {"combat", "design", "invaders"}},
    {{"Events", "Ereignisse"}, {"council", "diplomacy", "events", "turn"}},
    {{"Leaders and spies", "Anführer und Spione"}, {"leaders"}},
    {{"Screens", "Bildschirme"}, {"ui", "popup", "view"}},
    {{"Other", "Weiteres"}, {}},
}};

// The greens of the custom race screen, by palette index.
enum class Look : std::uint8_t { free, taken, unavailable };
// Colours of an option line by state.
TextLook option_look(const formats::Vga6Palette& p, Look look, bool pointed) {
    constexpr std::array<std::array<std::size_t, 2>, 3> kColours{{{145, 149}, {122, 157}, {137, 145}}};
    const auto& c = kColours[static_cast<std::size_t>(look)];
    // The option that is explained below is written as bright as a taken one; its box still tells the state.
    const auto& used = pointed && look != Look::unavailable ? kColours[1] : c;
    return {.font = 2,
            .shade = p[used[0]],
            .body = p[used[1]],
            .outline = 1,
            .outline_colour = p[119],
            .shade_outline = formats::Vga6{}};
}
// Colours of the headings.
TextLook heading_look(const formats::Vga6Palette& p) {
    return {.font = 4,
            .shade = p[122],
            .body = p[150],
            .outline = 1,
            .outline_colour = p[119],
            .shade_outline = formats::Vga6{}};
}

// The setting of the galaxy a line stands for, null for every other line. One with only on and off is an ordinary
// switch.
const sim::GalaxySetting* setting_of(const sim::RuleOptionDef& d) noexcept {
    const sim::GalaxySetting* const setting = sim::galaxy_setting_of(d.id);
    return setting != nullptr && !setting->is_switch() ? setting : nullptr;
}

// The place of an option in its group: the settings of the galaxy as in their own window, then the rest.
std::ptrdiff_t place_in_group(const sim::RuleOptionDef& d) noexcept {
    const auto all = sim::galaxy_settings();
    const sim::GalaxySetting* const setting = sim::galaxy_setting_of(d.id);
    return setting != nullptr ? setting - all.data() : static_cast<std::ptrdiff_t>(all.size());
}

// Whether the id is among the chosen ones.
bool has(const std::vector<std::string>& v, std::string_view id) {
    return std::find(v.begin(), v.end(), id) != v.end();
}

// Label, dotted leader and right-aligned value, as the costs on the custom race screen.
void draw_option(NativePainter& painter, const ConsoleArt& art, render::Point box, std::int32_t right, Look look,
                 bool pointed, std::string_view label, std::string_view value, bool grey = false,
                 bool clickable = false) {
    painter.image(art.boxes[static_cast<std::size_t>(look)], box);
    // `grey`: the box tells whether it is on, the words that it cannot change. `clickable`: dark, but a click counts,
    // so the words light up as those of every other choice.
    const TextLook text =
        option_look(art.palette, grey ? Look::unavailable : (clickable && pointed ? Look::free : look), pointed);
    const std::int32_t x = box.x + kLabelOffset;
    const std::int32_t end = x + painter.text(text, {x, box.y}, label);
    const std::int32_t value_x = right - painter.width(text, value);
    if (value.empty() || value_x < end + kLeaderGap) {
        return;  // a name that needs the whole line: the explanation tells the rest
    }
    for (std::int32_t dot = end - 1; dot + kLeaderGap + 2 <= value_x; dot += kLeaderStep) {
        painter.text(text, {dot, box.y}, ".");
    }
    painter.text(text, {value_x, box.y}, value);
}

// The remark of a line that is as a mod wants it, the same word in both languages.
constexpr std::string_view kMod = "Mod";

// The text, or as many of its words as fit with dots behind them.
std::string whole_words(const NativePainter& painter, const TextLook& look, std::string text, std::int32_t width) {
    if (painter.width(look, text) <= width) {
        return text;
    }
    while (text.rfind(' ') != std::string::npos) {
        text.resize(text.find_last_not_of(' ', text.rfind(' ')) + 1);
        if (painter.width(look, text + " ...") <= width) {
            break;
        }
    }
    return text + " ...";
}

// How far everything at the left moves to the edge of the frame.
constexpr std::int32_t closer(std::int32_t columns) noexcept {
    return std::clamp((columns - kScreenSize.w) / 2, 0, kCloser);
}
// Where the list begins and ends, and how wide one of its columns is.
constexpr std::int32_t list_left(std::int32_t columns) noexcept {
    return kListBoxX - closer(columns);
}
constexpr std::int32_t list_right(std::int32_t columns) noexcept {
    return kListRight + columns - kScreenSize.w;
}
constexpr std::int32_t list_width(std::int32_t columns) noexcept {
    return list_right(columns) - list_left(columns);
}
static_assert(list_width(kRulesTwoColumns) >= 2 * kLeastColumn + kColumnGap &&
              list_width(kRulesTwoColumns - 2) < 2 * kLeastColumn + kColumnGap);
std::int32_t column_width(std::int32_t columns) noexcept {
    return rules_list_columns(columns) == 1 ? list_width(columns) : (list_width(columns) - kColumnGap) / 2;
}

// Field of the n-th line of a choice column.
render::Rect choice_rect(std::int32_t top, std::size_t index, std::int32_t columns) noexcept {
    return {kLeftBoxX - 2 - closer(columns), top + 19 + static_cast<std::int32_t>(index) * kChoicePitch,
            kLeftRight - kLeftBoxX + 4, kChoicePitch};
}

// A help text without the sentence that a click brings the next value, for a row no click can change (#2605).
std::string without_click_hint(std::string text) {
    for (const std::string_view hint :
         {" Click for the next ", " Ein Klick wählt die nächste ", " Ein Klick nimmt die nächste "}) {
        if (const std::size_t at = text.find(hint); at != std::string::npos) {
            const std::size_t end = text.find('.', at);
            text.erase(at, end == std::string::npos ? end : end + 1 - at);
        }
    }
    return text;
}

}  // namespace

std::size_t rules_group(std::string_view id) noexcept {
    const std::size_t first = id.find('.');
    const std::size_t second = first == std::string_view::npos ? first : id.find('.', first + 1);
    if (second != std::string_view::npos) {
        const std::string_view area = id.substr(first + 1, second - first - 1);
        for (std::size_t g = 0; g < kGroups.size(); ++g) {
            if (std::find(kGroups[g].areas.begin(), kGroups[g].areas.end(), area) != kGroups[g].areas.end()) {
                return g;
            }
        }
    }
    return kGroups.size() - 1;
}

Bilingual running_mark_text(sim::RunningMark mark) noexcept {
    switch (mark) {
        case sim::RunningMark::open:
            break;
        case sim::RunningMark::game_made:
            return {"Cannot change any more: it applies only while a game is made.",
                    "Nicht mehr änderbar: Es gilt nur, wenn ein Spiel angelegt wird."};
        case sim::RunningMark::does_not_fit:
            return {"Cannot change any more: it would not fit what this game has already.",
                    "Nicht mehr änderbar: Es passt nicht zu dem, was dieses Spiel schon hat."};
        case sim::RunningMark::no_effect:
            return {"Changes nothing in the Remake.", "Ändert im Remake nichts."};
        case sim::RunningMark::not_judged:
            return {"Cannot change now: nobody has tested it in a running game yet.",
                    "Jetzt nicht änderbar: In einem laufenden Spiel noch nicht geprüft."};
    }
    return {};
}

// The title of a mod, short enough for the notes at the left.
static std::string short_name(const sim::ModLine& line) {
    constexpr std::size_t kMostLetters = 40;
    return openmoo2::shortened(line.name, kMostLetters);
}

std::string set_by_mod(const sim::ModLine& line, Language language) {
    const std::string name = short_name(line);
    return language == Language::german ? std::format("Vom Mod \"{}\" eingestellt.", name)
                                        : std::format("Set by the mod \"{}\".", name);
}

Bilingual rules_preset_title(sim::RulePreset preset) noexcept {
    const auto at = std::ranges::find(kPresets, preset, &PresetTexts::preset);
    return at == kPresets.end() ? Bilingual{} : at->label;
}

Bilingual rules_group_title(std::size_t group) noexcept {
    return group < kGroups.size() ? kGroups[group].title : Bilingual{};
}

// ---- layout -----------------------------------------------------------------------------------------------------

// Fields of the preset lines, page lines, list lines, buttons and scroll bar.
render::Rect rules_preset_rect(std::size_t index, sim::RuleMode mode, std::int32_t columns) noexcept {
    // Remake has no "All": it gets no field and the lines below move up.
    if (mode != sim::RuleMode::classic && index > 0) {
        return index == 1 ? render::Rect{} : choice_rect(kTop, index - 1, columns);
    }
    return choice_rect(kTop, index, columns);
}
render::Rect rules_place_rect(std::size_t place, std::int32_t columns) noexcept {
    return choice_rect(kTop + kPlacesGap, kPresetsRemake + place, columns);
}
render::Rect rules_page_rect(std::size_t index, sim::RuleMode mode, std::int32_t columns) noexcept {
    return choice_rect(mode == sim::RuleMode::remake ? kPageTopRemake : kPageTop, index, columns);
}
std::int32_t rules_notes_top() noexcept {
    return kNotesTop;
}
Bilingual rules_leave_word(RulesUse use) noexcept {
    // Opened from a page of the settings it has the page's word.
    return use == RulesUse::settings || use == RulesUse::running ? page_button_word(PageButton::cancel)
                                                                 : Bilingual{kEnglish.back, kGerman.back};
}
std::size_t rules_list_columns(std::int32_t columns) noexcept {
    return columns >= kRulesTwoColumns ? 2 : 1;
}
std::size_t rules_lines_visible(std::int32_t rows, sim::RuleMode mode) noexcept {
    if (mode == sim::RuleMode::remake) {
        constexpr std::int32_t kClear = 6;  // between the list and the line below it
        return static_cast<std::size_t>((rules_bottom_line_y(rows) - kClear - kTop) / kRulesLinePitch);
    }
    return kRulesLinesVisible + static_cast<std::size_t>(std::max(rows - kScreenSize.h, 0) / kRulesLinePitch);
}
std::int32_t rules_bottom_line_y(std::int32_t rows) noexcept {
    return kLineBelowY + std::max(rows - kScreenSize.h, 0);
}
render::Rect rules_line_rect(std::size_t visible_line, render::Size canvas) noexcept {
    const std::int32_t width = column_width(canvas.w);
    std::int32_t x = list_left(canvas.w);
    if (rules_list_columns(canvas.w) == 2) {
        const std::size_t lines = rules_lines_visible(canvas.h, sim::RuleMode::remake);
        x += visible_line < lines ? 0 : width + kColumnGap;
        visible_line %= lines;
    }
    return {x - 2, kTop + static_cast<std::int32_t>(visible_line) * kRulesLinePitch, width + 6, kRulesLinePitch};
}
// On the lower rail, in the middle 640 columns of the canvas.
render::Rect rules_button_rect(std::size_t index, render::Size canvas) noexcept {
    render::Rect r = index == kRulesOriginal || index == kRulesGalaxy
                         ? console_middle_button(index == kRulesOriginal ? 0 : 1)
                         : render::Rect{index == kRulesLeave ? 64 : 484, kButtonY, kButtonWidth, kButtonHeight};
    r.x += (canvas.w - kScreenSize.w) / 2;
    r.y += canvas.h - kScreenSize.h;
    return r;
}
TextLook rules_option_look(const formats::Vga6Palette& palette, bool taken, bool pointed) {
    return option_look(palette, taken ? Look::taken : Look::free, pointed);
}
TextLook rules_dark_look(const formats::Vga6Palette& palette) {
    return option_look(palette, Look::unavailable, false);
}
TextLook rules_heading_look(const formats::Vga6Palette& palette) {
    return heading_look(palette);
}
render::Rect rules_scroll_rect(render::Size canvas, sim::RuleMode mode) noexcept {
    return {kScrollX + canvas.w - kScreenSize.w, kTop + 2, kScrollBarWidth,
            static_cast<std::int32_t>(rules_lines_visible(canvas.h, mode)) * kRulesLinePitch - 4};
}

// ---- the screen -------------------------------------------------------------------------------------------------

// Opens on the bug fixes with the caller's options. An own choice among them is what "Custom" brings back.
RulesScreen::RulesScreen(std::shared_ptr<const ConsoleArt> art, std::span<const sim::RuleOptionDef> registry,
                         sim::RuleMode mode, std::vector<std::string> initial, Accept accept, Language language)
    : RulesScreen(RulesWindowParts{.art_ = std::move(art),
                                   .registry_ = registry,
                                   .accept_ = std::move(accept),
                                   .language_ = language,
                                   .state_ = {.mode = mode, .enabled = std::move(initial)}}) {
    own_choice_changed();
    custom_made_ = false;  // not by the player in this window
    OPENMOO2_LOG_DEBUG("ui", "rules screen: opened, mode {}, {} options on", static_cast<int>(state_.mode),
                       state_.enabled.size());
}

RulesScreen::RulesScreen(RulesWindowParts parts)
    : RulesWindowParts(std::move(parts)),
      scroller_(rules_scroll_rect(kScreenSize, state_.mode), rules_lines_visible(kScreenSize.h, state_.mode)),
      buttons_({rules_button_rect(kRulesLeave), rules_button_rect(kRulesAccept)}),
      // On a wide canvas the backdrop becomes a wider frame.
      sides_(
          [this](Surface& s) {
              if (art_) {
                  s.set_palette(art_->palette);
                  NativePainter(s, art_->palette, art_->fonts.get()).image(art_->backdrop, {0, 0});
              }
          },
          [](const render::Framebuffer8& bare, render::Size size) { return make_large_pipe_frame(bare, size); }) {
    if (whole_height()) {  // the same four buttons wherever the window is opened; what does nothing there is dark
        buttons_ = ButtonRow({rules_button_rect(kRulesLeave), rules_button_rect(kRulesAccept),
                              rules_button_rect(kRulesGalaxy), rules_button_rect(kRulesOriginal)});
    }
    std::sort(state_.enabled.begin(), state_.enabled.end());
    enable_buttons();
    list_page();
    scroller_.scroll_to(first_line_);
}

// Dark is what does nothing: Galaxy where it is not offered, and everything but the way back in a window to read.
void RulesScreen::enable_buttons() {
    if (whole_height()) {
        buttons_.enable(kRulesAccept, use_ != RulesUse::reading);
        buttons_.enable(kRulesOriginal, use_ != RulesUse::reading);
        buttons_.enable(kRulesGalaxy, galaxy_offered_);
    }
}

// More rows: a longer list and bar, the buttons on the lower rail. More columns: a wider list, or two beside each
// other.
void RulesScreen::canvas_changed() {
    lay_out();
    if (whole_height()) {
        show_cursor();  // else Space would switch a rule nobody sees
    }
    for (std::size_t i = 0; i < buttons_.count(); ++i) {
        buttons_.move(i, rules_button_rect(i, place()));
    }
    OPENMOO2_LOG_DEBUG("ui", "rules screen: {} x {}, {} lines of the list", place().w, place().h, scroller_.visible());
}

// The bar, how many lines are seen at once and how many there are. Two columns need a line more when the list ends with
// a heading that moves to the second one: the place it leaves stays empty.
void RulesScreen::lay_out() {
    const std::size_t columns = rules_list_columns(place().w);
    const std::size_t lines = rules_lines_visible(place().h, state_.mode);
    const std::size_t seen = columns * lines;
    const bool moved =
        columns == 2 && lines_.size() >= seen && lines_[lines_.size() - seen + lines - 1].heading.has_value();
    scroller_.set_place(rules_scroll_rect(place(), state_.mode), seen);
    scroller_.set_total(lines_.size() + (moved ? 1U : 0U));
}

// Lists the options of the page's kind by group, with a heading before each group.
void RulesScreen::show_page(RulesPage page) {
    if (page == RulesPage::changes && state_.mode != sim::RuleMode::remake) {
        OPENMOO2_LOG_DEBUG("ui", "rules screen: Classic has no rule changes page");
        return;  // Classic has corrections only
    }
    state_.page = page;
    state_.cursor.reset();
    state_.note.clear();
    list_page();
    scroller_.scroll_to(0);
    OPENMOO2_LOG_DEBUG("ui", "rules screen: page {} with {} options", static_cast<int>(page), rows_.size());
}

void RulesScreen::list_page() {
    rows_.clear();
    const sim::RuleOptionKind want =
        state_.page == RulesPage::fixes ? sim::RuleOptionKind::fix : sim::RuleOptionKind::opt;
    for (const sim::RuleOptionDef& d : registry_) {
        if (d.kind == want && sim::available_in(d, state_.mode) && listed(d)) {
            rows_.push_back(&d);
        }
    }
    std::stable_sort(rows_.begin(), rows_.end(), [](const sim::RuleOptionDef* a, const sim::RuleOptionDef* b) {
        return std::pair{rules_group(a->id), place_in_group(*a)} < std::pair{rules_group(b->id), place_in_group(*b)};
    });
    lines_.clear();
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        const std::size_t group = rules_group(rows_[i]->id);
        if (i == 0 || group != rules_group(rows_[i - 1]->id)) {
            lines_.push_back({group, i});
        }
        lines_.push_back({std::nullopt, i});
    }
    lay_out();
}

// The list line at a visible place.
const RulesLine* RulesScreen::line_at(std::size_t visible_line) const noexcept {
    const auto number = line_number(visible_line);
    return number ? &lines_[*number] : nullptr;
}

// Whether the last line of the first column is a heading: it goes on top of the second one, to its entries.
bool RulesScreen::heading_moves() const noexcept {
    if (rules_list_columns(place().w) == 1) {
        return false;
    }
    const std::size_t end = scroller_.first() + scroller_.visible() / 2 - 1;
    return end < lines_.size() && lines_[end].heading.has_value();
}

std::optional<std::size_t> RulesScreen::line_number(std::size_t visible_line) const noexcept {
    std::size_t number = scroller_.first() + visible_line;
    if (const std::size_t half = scroller_.visible() / 2; heading_moves() && visible_line + 1 >= half) {
        if (visible_line + 1 == half) {
            return std::nullopt;
        }
        --number;
    }
    return visible_line < scroller_.visible() && number < lines_.size() ? std::optional{number} : std::nullopt;
}

std::size_t RulesScreen::last_seen() const noexcept {
    const std::size_t end = scroller_.first() + scroller_.visible() - (heading_moves() ? 1U : 0U);
    return std::max<std::size_t>(std::min(end, lines_.size()), 1) - 1;
}

void RulesScreen::show_line(std::size_t number) {
    scroller_.show(number);
    for (int n = 0; n < 3 && number < lines_.size() && last_seen() < number; ++n) {
        scroller_.scroll_by(1);  // a heading that moved had taken the place
    }
}

// The option, preset or page under a point.
std::optional<std::size_t> RulesScreen::row_at(render::Point p) const noexcept {
    for (std::size_t v = 0; v < scroller_.visible(); ++v) {
        const RulesLine* line = line_at(v);
        if (line != nullptr && !line->heading && rules_line_rect(v, place()).contains(p)) {
            return line->row;
        }
    }
    return std::nullopt;
}

std::optional<sim::RulePreset> RulesScreen::preset_at(render::Point p) const noexcept {
    for (std::size_t i = 0; i < kPresets.size(); ++i) {
        if (rules_preset_rect(i, state_.mode, place().w).contains(p)) {
            return kPresets[i].preset;
        }
    }
    return std::nullopt;
}

std::optional<std::size_t> RulesScreen::place_at(render::Point p) const noexcept {
    for (std::size_t i = 0; whole_height() && i < kOwnRulePlaces; ++i) {
        if (rules_place_rect(i, place().w).contains(p)) {
            return i;
        }
    }
    return std::nullopt;
}

// A button of the middle, also a dark one: the line at the bottom says why it is.
std::optional<std::size_t> RulesScreen::middle_button_at(render::Point p) const noexcept {
    const auto at = buttons_.at(p);
    return at && *at >= kRulesGalaxy ? at : std::nullopt;
}

std::optional<RulesPage> RulesScreen::page_at(render::Point p) const noexcept {
    const std::size_t pages = state_.mode == sim::RuleMode::remake ? 2 : 1;
    for (std::size_t i = 0; i < pages; ++i) {
        if (rules_page_rect(i, state_.mode, place().w).contains(p)) {
            return i == 0 ? RulesPage::fixes : RulesPage::changes;
        }
    }
    return std::nullopt;
}

void RulesScreen::set_use(RulesUse use) {
    use_ = use;
    galaxy_offered_ = galaxy_offered_ && use != RulesUse::reading && use != RulesUse::running;
    if (use == RulesUse::reading && !whole_height()) {
        buttons_ = ButtonRow({rules_button_rect(kRulesLeave, place())});
    }
    enable_buttons();
}

void RulesScreen::set_running(std::function<bool()> done, sim::MarkOf mark) {
    set_use(RulesUse::running);
    done_ = std::move(done);
    mark_ = mark;
}

// The own choice the window opened with does not know them either.
void RulesScreen::set_newer(std::vector<std::string> ids) {
    newer_ = std::move(ids);
    if (custom_ && custom_->rules.enabled == own_rules()) {
        custom_->rules.newer = newer_;
        std::erase_if(custom_->words, [this](const std::string& word) {
            return word.starts_with('-') && has(newer_, std::string_view{word}.substr(1));
        });
    }
}

void RulesScreen::set_mod_switches(std::shared_ptr<sim::ModSwitches> by_mods, const std::vector<std::string>& against) {
    if (!whole_height() || !by_mods) {
        return;
    }
    mod_layer_ = std::move(by_mods);
    mod_layer_->remember(against);
    if (mod_layer_->lines().empty()) {
        return;
    }
    by_mods_ = mod_layer_;
    state_.enabled = by_mods_->with_against(by_mods_->begin(state_.enabled), against);
    fit_empires();
    OPENMOO2_LOG_DEBUG("ui", "rules screen: mods decide {} lines, {} options on", by_mods_->lines().size(),
                       state_.enabled.size());
}

bool RulesWindowParts::look_at_mods() {
    auto now = mods_now_ && mod_layer_ ? mods_now_() : std::nullopt;
    if (!now) {
        return false;
    }
    // What he had decided against the mods of before counts again when they come back.
    std::vector<std::string> mine = own_rules();
    const std::vector<std::string> against = mod_layer_->against(state_.enabled, mod_layer_->remembered());
    *mod_layer_ = sim::ModSwitches{std::move(now->lines)};
    mod_layer_->remember(against);
    by_mods_ = mod_layer_->lines().empty() ? nullptr : mod_layer_;
    state_.enabled = mod_layer_->with_against(mod_layer_->begin(std::move(mine)), against);
    state_.note.clear();
    mods_ = std::move(now->names);
    dimensions_ = std::move(now->dimensions);
    OPENMOO2_LOG_DEBUG("ui", "rules screen: other mods now, they decide {} lines", mod_layer_->lines().size());
    return true;
}

Transition RulesScreen::tick() {
    if (look_at_mods()) {
        fit_empires();
    }
    if (!done_ || !done_()) {
        return Transition::stay();
    }
    keep_own_sets();  // the question was answered with yes
    return Transition::pop();
}

// Grey in a running game: it cannot change there.
bool RulesScreen::locked(const sim::RuleOptionDef& def) const noexcept {
    return use_ == RulesUse::running && mark_(def.id) != sim::RunningMark::open;
}

std::vector<render::Rect> RulesScreen::button_places() const {
    std::vector<render::Rect> out;
    for (std::size_t i = 0; i < buttons_.count(); ++i) {
        out.push_back(buttons_.rect(i));
    }
    return out;
}

std::string RulesScreen::reading_note() const {
    const std::string_view why = why_reading_.in(language_);
    return std::string{why.empty() ? texts_of(language_).reading : why};
}

// ---- the player's own sets (#1686, #1687) ----

bool RulesWindowParts::is_own_choice(const std::vector<std::string>& enabled) const {
    return sim::detect_preset(registry_, state_.mode, enabled) == sim::RulePreset::custom;
}

void RulesWindowParts::own_choice_changed(const std::vector<std::string>& before) {
    std::ranges::sort(state_.enabled);
    if (!by_mods_ || own_rules() != before) {
        own_choice_changed();
    }
}

void RulesWindowParts::own_choice_changed() {
    std::ranges::sort(state_.enabled);
    const std::vector<std::string> mine = own_rules();
    if (state_.mode != sim::RuleMode::remake || !is_own_choice(mine)) {
        return;  // a preset again: the choice from before stays
    }
    custom_ = OwnSet{.rules = {.enabled = mine, .newer = newer_},
                     .words = sim::remembered_form(registry_, state_.mode, mine)};
    custom_made_ = true;
}

void RulesWindowParts::galaxy_chosen(const std::vector<std::string>& enabled) {
    if (enabled != state_.enabled) {
        const std::vector<std::string> before = own_rules();
        state_.enabled = enabled;
        own_choice_changed(before);
    }
    OPENMOO2_LOG_DEBUG("ui", "rules screen: galaxy settings taken over, {} options on", state_.enabled.size());
}

void RulesWindowParts::galaxy_reset(const std::vector<std::string>& enabled) {
    const std::vector<std::string> before = own_rules();
    if (by_mods_) {
        by_mods_->reset_galaxy();
    }
    state_.enabled = enabled;
    if (own_rules() != before) {  // else it is no choice of his: what he had as "Custom" stays
        own_choice_changed();
    }
}

Transition RulesWindowParts::accepted() {
    OPENMOO2_LOG_DEBUG("ui", "rules screen: accepted with {} options", state_.enabled.size());
    Transition next = accept_ ? accept_(state_.enabled) : Transition::stay();
    if (next.kind != Transition::Kind::stay && next.kind != Transition::Kind::push) {
        keep_own_sets();
    }
    return next;
}

std::optional<RulesWindowParts::OwnSet> RulesWindowParts::read_own(
    const std::optional<std::vector<std::string>>& words) const {
    std::optional<OwnSet> out;
    if (words) {
        out = OwnSet{.rules = sim::read_remembered(registry_, state_.mode, *words), .words = *words};
    }
    return out;
}

// The settings may have changed under the window: what the player has not touched here is as they say.
void RulesWindowParts::look_at_own_sets() {
    const OwnRuleSets* const now = own_now_ ? own_now_() : nullptr;
    if (now == nullptr || *now == own_known_) {
        return;
    }
    own_known_ = *now;
    for (std::size_t i = 0; i < places_.size(); ++i) {
        if (!place_changed_[i]) {
            places_[i] = read_own(own_known_.places[i]);
        }
    }
    if (!custom_made_) {
        custom_ = own_known_.custom ? read_own(own_known_.custom) : custom_opened_;
        if (custom_ && !is_own_choice(custom_->rules.enabled)) {
            custom_.reset();  // the word of a preset: there is none
        }
    }
}

// Only what this window has changed goes into the settings.
void RulesWindowParts::keep_own_sets() {
    if (!keep_own_) {
        return;
    }
    look_at_own_sets();
    OwnRuleSets now = own_known_;
    if (keeps_custom_ && (custom_made_ || !now.custom)) {
        if (custom_) {
            now.custom = custom_->words;
        } else if (is_own_choice(own_rules())) {
            // From a place, and no choice was ever made: said once, else the next window would take it for one.
            now.custom = std::vector<std::string>{std::string{sim::to_string(sim::RulePreset::none)}};
        }
    }
    for (std::size_t i = 0; i < places_.size(); ++i) {
        if (place_changed_[i]) {
            now.places[i] = places_[i] ? std::optional{places_[i]->words} : std::nullopt;
        }
    }
    custom_made_ = custom_made_ && !keeps_custom_;
    place_changed_.fill(false);
    if (now != own_known_) {
        own_known_ = now;
        keep_own_(now);
    }
}

void RulesScreen::offer_own_sets(std::function<const OwnRuleSets*()> now, bool keeps_custom,
                                 std::function<void(const OwnRuleSets&)> keep) {
    if (!whole_height()) {
        return;
    }
    own_now_ = std::move(now);
    keeps_custom_ = keeps_custom;
    keep_own_ = std::move(keep);
    // What a running game or a campaign has is "Custom" there. For the next new game the settings say what it is; only
    // a file of an older version does not, and then it is the choice the window opens with, unless a place holds that.
    custom_made_ = !keeps_custom && custom_.has_value();
    const OwnRuleSets* const settings = own_now_ ? own_now_() : nullptr;
    const bool from_place = settings != nullptr && std::ranges::any_of(settings->places, [this](const auto& words) {
                                const auto own = read_own(words);
                                return own && own->rules.enabled == own_rules();
                            });
    if (from_place && !custom_made_) {
        custom_.reset();
    }
    custom_opened_ = custom_;
    look_at_own_sets();
}

// What a click on a set really switches: a campaign has set some rules, a running game keeps the locked ones, and the
// mods of a new game lay theirs over it.
std::vector<std::string> RulesScreen::with_fixed_ones(std::vector<std::string> wanted) const {
    if (open_) {
        std::erase_if(wanted, [this](const std::string& id) { return !is_open(id); });
        std::ranges::copy_if(state_.enabled, std::back_inserter(wanted),
                             [this](const std::string& id) { return !is_open(id); });
        std::ranges::sort(wanted);
    }
    if (by_mods_) {
        return by_mods_->over(std::move(wanted));
    }
    return use_ == RulesUse::running ? sim::with_open_ones(registry_, state_.enabled, wanted, mark_) : wanted;
}

bool RulesScreen::place_lit(std::size_t place) const {
    const auto& own = places_.at(place);
    return own && is_set(own->rules.enabled);
}

// Whether the rules are these. With mods it is the choice below them that counts: a line changed against a mod leaves
// its preset lit.
bool RulesScreen::is_set(const std::vector<std::string>& wanted) const {
    return by_mods_ ? wanted == own_rules() : with_fixed_ones(wanted) == state_.enabled;
}

// A preset is lit when its rules are set. "Custom" of the Remake is the last own choice, so it is not lit for others.
bool RulesScreen::preset_lit(sim::RulePreset preset) const {
    if (preset == sim::RulePreset::custom && whole_height()) {
        return custom_ && is_own_choice(own_rules()) && is_set(custom_->rules.enabled);
    }
    return sim::detect_preset(registry_, state_.mode, own_rules()) == preset;
}

// Takes a preset or a set of the player's own; the window says how many locked ones are not as in it.
void RulesScreen::take(std::vector<std::string> wanted) {
    state_.note.clear();
    state_.enabled = by_mods_ ? by_mods_->begin(wanted) : with_fixed_ones(wanted);
    if (use_ == RulesUse::running) {
        if (const std::size_t stay = sim::rule_changes(state_.enabled, wanted).size(); stay > 0) {
            state_.note =
                language_ == Language::german
                    ? std::format(
                          "{} {}", stay,
                          stay == 1 ? "fester Eintrag bleibt, wie er ist." : "feste Einträge bleiben, wie sie sind.")
                    : std::format("{} {}", stay,
                                  stay == 1 ? "locked entry stays as it is." : "locked entries stay as they are.");
        }
    }
    fit_empires();
}

void RulesScreen::take_own(const OwnSet& own) {
    take(own.rules.enabled);
    if (use_ != RulesUse::running) {  // there it is what came after the game was begun
        newer_ = own.rules.newer;
    }
}

void RulesScreen::use_place(std::size_t place) {
    auto& own = places_.at(place);
    if (use_ == RulesUse::reading) {
        state_.note = reading_note();
        return;
    }
    if (own) {
        take_own(*own);
        OPENMOO2_LOG_DEBUG("ui", "rules screen: place {} taken, {} options on", place + 1, state_.enabled.size());
        return;
    }
    const std::vector<std::string> mine = own_rules();
    own = OwnSet{.rules = {.enabled = mine}, .words = sim::remembered_form(registry_, state_.mode, mine)};
    place_changed_.at(place) = true;
    const std::string_view name = kPlaceNames.at(place).in(language_);
    state_.note = language_ == Language::german
                      ? std::format("Als {} gemerkt. Das bleibt, wenn du mit Übernehmen gehst.", name)
                      : std::format("Stored as {}. It stays when you leave with Accept.", name);
    OPENMOO2_LOG_DEBUG("ui", "rules screen: {} options stored at place {}", state_.enabled.size(), place + 1);
}

void RulesScreen::empty_place(std::size_t place) {
    if (use_ == RulesUse::reading) {
        state_.note = reading_note();
        return;
    }
    if (!places_.at(place)) {
        return;
    }
    places_[place].reset();
    place_changed_.at(place) = true;
    const std::string_view name = kPlaceNames.at(place).in(language_);
    state_.note = language_ == Language::german
                      ? std::format("{} ist wieder leer. Das bleibt, wenn du mit Übernehmen gehst.", name)
                      : std::format("{} is empty again. It stays so when you leave with Accept.", name);
    OPENMOO2_LOG_DEBUG("ui", "rules screen: place {} emptied", place + 1);
}

// Applies a preset. In the Remake "Custom" is the last own choice; in Classic it is only a state.
void RulesScreen::set_preset(sim::RulePreset preset) {
    if (use_ == RulesUse::reading) {
        state_.note = reading_note();
        return;
    }
    if (preset == sim::RulePreset::custom) {
        OPENMOO2_LOG_DEBUG("ui", "rules screen: the preset Custom clicked, there is {}", custom_ ? "one" : "none");
        if (custom_) {
            take_own(*custom_);
        } else if (whole_height()) {
            state_.note = std::string{kNoCustom.in(language_)};
        }
        return;
    }
    if (preset == sim::RulePreset::all && state_.mode != sim::RuleMode::classic) {
        OPENMOO2_LOG_DEBUG("ui", "rules screen: the preset All exists in Classic only");
        return;
    }
    take(sim::preset_options(registry_, state_.mode, preset));
    OPENMOO2_LOG_DEBUG("ui", "rules screen: preset {} applied, {} options on", static_cast<int>(preset),
                       state_.enabled.size());
}

void RulesScreen::set_open(std::function<bool(std::string_view id)> open) {
    open_ = std::move(open);
    const auto offered = [this](const sim::RuleOptionDef& d) {
        return sim::selectable_in(d, state_.mode) && listed(d);
    };
    const auto all = std::ranges::count_if(registry_, offered);
    const auto free = std::ranges::count_if(registry_, [&](const auto& d) { return offered(d) && row_is_open(d); });
    few_open_ = free * 2 < all;
    if (!few_open_ || free == 0) {
        return;
    }
    for (const RulesPage page : {RulesPage::changes, RulesPage::fixes}) {
        show_page(page);
        const auto first = std::ranges::find_if(
            lines_, [&](const RulesLine& line) { return !line.heading && row_is_open(*rows_[line.row]); });
        if (first != lines_.end()) {
            const auto at = static_cast<std::size_t>(first - lines_.begin());
            scroller_.show(std::min(at + scroller_.visible() / 2, lines_.size() - 1));
            scroller_.show(at);
            state_.cursor = first->row;
            return;
        }
    }
}

// Switches one option. A rule with several ways and a setting of the galaxy go to the next one.
void RulesScreen::toggle(const sim::RuleOptionDef& def) {
    if (use_ == RulesUse::reading) {
        state_.note = reading_note();
        return;
    }
    if (locked(def)) {  // the explanation below begins with the reason
        OPENMOO2_LOG_DEBUG("ui", "rules screen: option {} is locked in a running game", def.id);
        return;
    }
    if (!sim::selectable_in(def, state_.mode)) {
        state_.note = std::string{texts_of(language_).not_selectable};
        OPENMOO2_LOG_DEBUG("ui", "rules screen: option {} cannot be selected", def.id);
        return;
    }
    if (!row_is_open(def)) {
        state_.note = std::string{kSetByCampaign.in(language_)};
        return;
    }
    state_.note.clear();
    if (idle(def)) {  // the line at the bottom says why
        OPENMOO2_LOG_DEBUG("ui", "rules screen: option {} is idle", def.id);
        return;
    }
    const std::vector<std::string> before = own_rules();
    if (const sim::RuleChoice* choice = sim::rule_choice_of(def.id)) {
        const std::size_t next = (sim::rule_choice_way(*choice, state_.enabled) + 1) % choice->ways.size();
        sim::set_rule_choice(state_.enabled, *choice, next);
        own_choice_changed(before);
        OPENMOO2_LOG_DEBUG("ui", "rules screen: way {} of {} chosen", next, def.id);
        return;
    }
    auto it = std::find(state_.enabled.begin(), state_.enabled.end(), def.id);
    if (const sim::GalaxySetting* setting = setting_of(def)) {
        sim::set_galaxy_setting(state_.enabled, *setting,
                                sim::next_galaxy_step(*setting, state_.enabled, 1, true, open_));
    } else if (it != state_.enabled.end()) {
        state_.enabled.erase(it);
    } else {
        state_.enabled.emplace_back(def.id);
        std::sort(state_.enabled.begin(), state_.enabled.end());
    }
    own_choice_changed(before);
    fit_empires();
    OPENMOO2_LOG_DEBUG("ui", "rules screen: option {} clicked, {} options on", def.id, state_.enabled.size());
}

Transition RulesScreen::accept() {
    return use_ == RulesUse::reading ? Transition::pop() : accepted();
}

void RulesScreen::offer_galaxy_settings() {
    galaxy_offered_ = whole_height();
    enable_buttons();
}

void RulesScreen::offer_galaxy_settings(std::shared_ptr<sim::EmpireRoom> room, std::uint8_t size) {
    offer_galaxy_settings();
    if (galaxy_offered_) {
        room_ = std::move(room);
        size_ = size;
        fit_empires();
    }
}

// The galaxy's settings may have changed: how many empires it holds now.
void RulesScreen::fit_empires() {
    if (room_) {
        room_->fit(size_, sim::galaxy_options_from(state_.enabled));
    }
}

std::unique_ptr<Screen> RulesScreen::as_galaxy() const {
    if (!galaxy_offered_) {
        return nullptr;
    }
    const auto parts = std::make_shared<RulesWindowParts>(static_cast<const RulesWindowParts&>(*this));
    parts->first_line_ = scroller_.first();
    parts->state_.leave_choices();  // nothing is pointed at when the player comes back
    parts->state_.note.clear();
    auto window = std::make_unique<GalaxySettingsScreen>(
        art_, state_.enabled,
        [parts](const std::vector<std::string>& chosen) {
            parts->galaxy_chosen(chosen);
            return parts->accepted();
        },
        language_);
    if (room_) {
        window->offer_empires(*room_, size_, [parts](const sim::EmpireRoom& chosen) { *parts->room_ = chosen; });
    }
    window->offer_rules(
        [parts](const std::vector<std::string>& chosen) {
            parts->galaxy_chosen(chosen);
            return Transition::replace(std::unique_ptr<RulesScreen>(new RulesScreen(*parts)));
        },
        rules_leave_word(use_), [parts](const std::vector<std::string>& chosen) { parts->galaxy_chosen(chosen); });
    window->follow_language(language_now_);
    window->follow_dimensions(dimensions_);
    if (!council_) {
        window->no_council();
    }
    window->set_open(open_);
    window->set_mod_switches(by_mods_,
                             [parts](const std::vector<std::string>& chosen) { parts->galaxy_reset(chosen); });
    window->follow_mods([parts](GalaxySettingsScreen& galaxy) {
        if (parts->look_at_mods()) {
            galaxy.take_mods(parts->state_.enabled, parts->by_mods_, parts->dimensions_);
        }
    });
    return window;
}

// The Galaxy window takes the place of this one.
Transition RulesScreen::open_galaxy_settings() {
    auto window = as_galaxy();
    if (!window) {
        OPENMOO2_LOG_DEBUG("ui", "rules screen: no galaxy settings offered");
        if (whole_height()) {
            state_.leave_choices();
            state_.note = std::string{galaxy_note().in(language_)};
        }
        return Transition::stay();
    }
    OPENMOO2_LOG_DEBUG("ui", "rules screen: goes over to the galaxy settings");
    return Transition::replace(std::move(window));
}

// Why Galaxy is dark here.
Bilingual RulesScreen::galaxy_note() const noexcept {
    if (use_ == RulesUse::running || use_ == RulesUse::reading) {
        return kGalaxyMade;
    }
    return open_ ? kSetByCampaignHelp : kGalaxyNotHere;
}

// Original (key O) and Galaxy (key G).
Transition RulesScreen::middle_button(std::size_t button) {
    if (button == kRulesGalaxy) {
        return open_galaxy_settings();
    }
    if (whole_height()) {
        set_preset(sim::RulePreset::none);
    }
    return Transition::stay();
}

// A click on a preset, page or option.
Transition RulesScreen::click(render::Point p) {
    if (const auto preset = preset_at(p)) {
        set_preset(*preset);
    } else if (const auto own = place_at(p)) {
        use_place(*own);
    } else if (const auto page = page_at(p)) {
        show_page(*page);
    } else if (const auto row = row_at(p)) {
        state_.cursor = row;
        toggle(*rows_[*row]);
    }
    return Transition::stay();
}

// On a filled place: empties it (#1687). On everything else that has an explanation: its help box. Beside all: back, as
// in the original's screens.
Transition RulesScreen::right_click(render::Point p) {
    if (left_by_right_click(p)) {
        OPENMOO2_LOG_DEBUG("ui", "rules screen: left by right click");
        return Transition::pop();
    }
    point_at(p);
    if (const auto own = place_at(p); own && places_[*own]) {
        empty_place(*own);
        return Transition::stay();
    }
    return open_help();
}

// The pointer decides what is explained below.
void RulesScreen::point_at(render::Point p) {
    state_.leave_choices();
    state_.at_preset = preset_at(p);
    state_.at_place = place_at(p);
    state_.at_page = page_at(p);
    state_.at_button = middle_button_at(p);
    const auto row = row_at(p);
    if (row && row != state_.cursor) {
        state_.cursor = row;
        state_.note.clear();
    }
    // The Remake's one line: the answer to a click makes room as soon as something else is pointed at. Beside
    // everything it stays, there is nothing else to say.
    const Pointed now{state_.at_preset, state_.at_place, state_.at_page, state_.at_button, row};
    if (whole_height() && now != Pointed{} && now != pointed_) {
        state_.note.clear();
    }
    pointed_ = now;
}

// Moves through the options, keeping the group heading in view.
void RulesScreen::move_cursor(std::int32_t step) {
    if (rows_.empty()) {
        return;
    }
    std::int32_t seen = 0;  // without a mark Down begins at the first rule in sight
    for (std::size_t v = scroller_.visible(); v-- > 0;) {
        const RulesLine* line = line_at(v);
        seen = line != nullptr && !line->heading ? static_cast<std::int32_t>(line->row) : seen;
    }
    const auto last = static_cast<std::int32_t>(rows_.size()) - 1;
    const std::int32_t next = state_.cursor ? std::clamp(static_cast<std::int32_t>(*state_.cursor) + step, 0, last)
                                            : (step > 0 ? seen : last);
    state_.cursor = static_cast<std::size_t>(next);
    state_.leave_choices();
    state_.note.clear();
    show_cursor();
}

// Scrolls to the marked rule, with the heading right above it.
void RulesScreen::show_cursor() {
    for (std::size_t i = 0; state_.cursor && i < lines_.size(); ++i) {
        if (!lines_[i].heading && lines_[i].row == *state_.cursor) {
            if (i > 0 && lines_[i - 1].heading) {
                show_line(i - 1);
            }
            show_line(i);
        }
    }
}

// Left and Right: to the entry beside the marked one, in the other of two columns. In the Remake Left goes on from the
// first column to the presets.
void RulesScreen::to_other_column(bool right) {
    const std::size_t half = scroller_.visible() / 2;
    const auto option = [this](std::size_t v) {
        const RulesLine* const line = line_at(v);
        return line != nullptr && !line->heading ? std::optional{line->row} : std::nullopt;
    };
    const bool two = rules_list_columns(place().w) == 2;
    bool in_second = false;
    for (std::size_t v = half; two && state_.cursor && v < scroller_.visible(); ++v) {
        in_second = in_second || option(v) == state_.cursor;
    }
    if (!right && !in_second && whole_height()) {
        enter_choices();
        return;
    }
    if (!two || !state_.cursor) {
        return;
    }
    for (std::size_t v = 0; v < scroller_.visible(); ++v) {
        if (option(v) != state_.cursor || (v < half) != right) {
            continue;
        }
        // Beside it, else the next one above, and for a heading on top the one below it.
        const std::size_t top = right ? half : 0;
        std::size_t beside = right ? v + half : v - half;
        while (beside > top && !option(beside)) {
            --beside;
        }
        beside = option(beside) ? beside : beside + 1;
        if (const auto row = option(beside)) {
            state_.cursor = row;
            state_.leave_choices();
            state_.note.clear();
        }
        return;
    }
}

// ---- the keys at the left (Remake) ----

// Begins at what is lit.
void RulesScreen::enter_choices() {
    std::size_t begin = 0;
    for (std::size_t i = kPresetsRemake + kOwnRulePlaces; i-- > 0;) {
        const bool lit = i < kPresetsRemake ? preset_lit(kChoicePresets[i]) : place_lit(i - kPresetsRemake);
        begin = lit ? i : begin;
    }
    mark_choice(begin);
}

void RulesScreen::mark_choice(std::size_t choice) {
    state_.leave_choices();
    state_.in_choices = true;
    state_.note.clear();
    if (choice < kPresetsRemake) {
        state_.at_preset = kChoicePresets[choice];
    } else if (choice < kPresetsRemake + kOwnRulePlaces) {
        state_.at_place = choice - kPresetsRemake;
    } else {
        state_.at_page = choice + 2 == kChoices ? RulesPage::fixes : RulesPage::changes;
    }
}

std::size_t RulesScreen::marked_choice() const noexcept {
    if (state_.at_preset) {
        return static_cast<std::size_t>(std::ranges::find(kChoicePresets, *state_.at_preset) - kChoicePresets.begin());
    }
    if (state_.at_place) {
        return kPresetsRemake + *state_.at_place;
    }
    return state_.at_page == RulesPage::fixes ? kChoices - 2 : kChoices - 1;
}

// Up and Down go through the presets, the places and the pages, Space is the click, Delete empties a place, Right goes
// back to the list. False = the key means what it means everywhere in the window.
bool RulesScreen::choice_key(const InputEvent& e) {
    const std::size_t at = marked_choice();
    switch (e.key) {
        case Key::up:
            mark_choice(at == 0 ? 0 : at - 1);
            return true;
        case Key::down:
            mark_choice(std::min(at + 1, kChoices - 1));
            return true;
        case Key::left:
            return true;
        case Key::right:
            state_.leave_choices();
            state_.note.clear();
            if (!state_.cursor) {
                move_cursor(1);
            }
            show_cursor();
            return true;
        case Key::space:
            if (state_.at_preset) {
                set_preset(*state_.at_preset);
            } else if (state_.at_place) {
                use_place(*state_.at_place);
            } else if (state_.at_page) {
                show_page(*state_.at_page);
            }
            return true;
        case Key::del:
        case Key::backspace:
            if (state_.at_place) {
                empty_place(*state_.at_place);
            }
            return true;
        default:
            return false;
    }
}

// The list was scrolled under the mark: it goes to the nearest option in sight.
void RulesScreen::cursor_in_sight() {
    std::optional<std::size_t> nearest;
    for (std::size_t v = 0; state_.cursor && v < scroller_.visible(); ++v) {
        const RulesLine* line = line_at(v);
        if (line != nullptr && !line->heading && (!nearest || line->row <= *state_.cursor)) {
            nearest = line->row;
        }
    }
    if (nearest && nearest != state_.cursor) {
        state_.cursor = nearest;
        state_.note.clear();
    }
}

// Keys: Esc back, Enter accept, arrows, Space, Tab, paging; Remake: g galaxy, o original, e the whole explanation. A
// page goes on with the last line that was seen.
Transition RulesScreen::key(const InputEvent& e) {
    if (state_.in_choices && choice_key(e)) {
        return Transition::stay();
    }
    const auto page = static_cast<std::int32_t>(scroller_.visible() - rules_list_columns(place().w));
    switch (e.key) {
        case Key::escape:
            OPENMOO2_LOG_DEBUG("ui", "rules screen: left by Escape");
            return Transition::pop();
        case Key::enter:
            return accept();
        case Key::character:
            if (e.character == 'g' || e.character == 'o') {
                return middle_button(e.character == 'g' ? kRulesGalaxy : kRulesOriginal);
            }
            if (e.character == 'e' && whole_height()) {
                return open_help();
            }
            break;
        case Key::up:
            move_cursor(-1);
            break;
        case Key::down:
            move_cursor(1);
            break;
        case Key::left:
        case Key::right:
            to_other_column(e.key == Key::right);
            break;
        case Key::space:
            // The Remake switches only what is lit (#2558), Classic the cursor's line in any case (#2689).
            if ((!whole_height() || !at_choice()) && state_.cursor && *state_.cursor < rows_.size()) {
                toggle(*rows_[*state_.cursor]);
            }
            break;
        case Key::tab:
            show_page(state_.page == RulesPage::fixes ? RulesPage::changes : RulesPage::fixes);
            break;
        case Key::page_up:
            scroller_.scroll_by(-page);
            cursor_in_sight();
            break;
        case Key::page_down:
            scroller_.scroll_by(page);
            cursor_in_sight();
            break;
        case Key::home:
            scroller_.scroll_to(0);
            cursor_in_sight();
            break;
        case Key::end:
            scroller_.scroll_to(lines_.size());
            cursor_in_sight();
            break;
        default:
            break;
    }
    return Transition::stay();
}

// Title and text of what is pointed at: preset, page or option.
RulesScreen::Explained RulesScreen::explained() const {
    const Texts& tx = texts_of(language_);
    if (state_.at_preset) {
        const auto it = std::find_if(kPresets.begin(), kPresets.end(),
                                     [&](const PresetTexts& t) { return t.preset == *state_.at_preset; });
        if (it != kPresets.end()) {
            if (it->preset == sim::RulePreset::custom && custom_) {  // the Remake only
                return {it->label.in(language_), kCustomKept.in(language_)};
            }
            return {it->label.in(language_),
                    (state_.mode == sim::RuleMode::classic ? it->classic_help : it->remake_help).in(language_)};
        }
    }
    if (state_.at_place) {
        const bool filled = places_[*state_.at_place].has_value();
        const Bilingual& words =
            state_.in_choices ? (filled ? kPlaceFilledKeys : kPlaceEmptyKeys) : (filled ? kPlaceFilled : kPlaceEmpty);
        return {kPlaceNames.at(*state_.at_place).in(language_), words.in(language_)};
    }
    if (state_.at_button) {
        const bool original = *state_.at_button == kRulesOriginal;
        const Bilingual words = original ? kOriginalHelp : galaxy_offered_ ? kGalaxyHelp : galaxy_note();
        return {original ? kOriginal.in(language_) : tx.galaxy, words.in(language_)};
    }
    if (state_.at_page) {
        return *state_.at_page == RulesPage::fixes ? Explained{tx.fixes, tx.fixes_help}
                                                   : Explained{tx.changes, tx.changes_help};
    }
    if (state_.cursor && *state_.cursor < rows_.size()) {
        const sim::RuleOptionDef& d = *rows_[*state_.cursor];
        if (const sim::RuleChoice* c = sim::rule_choice_of(d.id)) {
            return language_ == Language::german ? Explained{c->name_de, c->help_de}
                                                 : Explained{c->name_en, c->help_en};
        }
        if (const sim::GalaxySetting* setting = setting_of(d)) {
            return language_ == Language::german ? Explained{setting->name_de, setting->help_de}
                                                 : Explained{setting->name_en, setting->help_en};
        }
        return language_ == Language::german ? Explained{d.name_de, d.help_de} : Explained{d.name_en, d.help_en};
    }
    return {{}, whole_height() ? tx.point_at_remake : tx.point_at};
}

std::string RulesScreen::explained_text() const {
    const Explained e = explained();
    const auto money = [this](std::string_view ours) {  // the texts are written with BC
        return art_ ? in_money(std::string{ours}, art_->money) : std::string{ours};
    };
    std::string text = money(e.text);
    if (!at_choice() && state_.cursor && *state_.cursor < rows_.size()) {
        const sim::RuleOptionDef& d = *rows_[*state_.cursor];
        // A setting of the galaxy: what the chosen step does stands behind it.
        const sim::GalaxySetting* const setting = setting_of(d);
        const sim::RuleOptionDef* const step = setting != nullptr && !idle(d) ? chosen_step(*setting) : nullptr;
        if (step != nullptr) {
            text += std::format(" {}", money(language_ == Language::german ? step->help_de : step->help_en));
        }
        if (locked(d)) {
            return std::format("{} {}", running_mark_text(mark_(d.id)).in(language_), without_click_hint(text));
        }
        if (whole_height() && !row_is_open(d)) {
            return std::format("{} {}", kSetByCampaignHelp.in(language_), without_click_hint(text));
        }
        if (use_ == RulesUse::reading) {  // nothing can be switched now
            text = without_click_hint(std::move(text));
        }
        if (idle(d)) {
            return std::format("{} {}", kGalaxyIdle.in(language_), text);
        }
        if (const sim::ModLine* const line = mod_line(d);
            line != nullptr && by_mods_->as_wanted(*line, state_.enabled)) {
            return std::format("{} {}", set_by_mod(*line, language_), text);
        }
    }
    return text;
}

// The explanation of what is pointed at or marked, in a help box.
Transition RulesScreen::open_help() const {
    const Explained e = explained();
    if (!art_ || !art_->help || e.title.empty()) {
        return Transition::stay();
    }
    OPENMOO2_LOG_DEBUG("ui", "rules screen: help box opened");
    return Transition::push(std::make_unique<HelpBoxScreen>(art_->help, std::string{e.title}, explained_text()));
}

std::string RulesScreen::bottom_line() const {
    if (!state_.note.empty()) {
        return state_.note;
    }
    if (!at_choice() && state_.cursor && *state_.cursor < rows_.size()) {
        const sim::RuleOptionDef& d = *rows_[*state_.cursor];
        if (locked(d)) {
            return std::string{running_mark_text(mark_(d.id)).in(language_)};
        }
        if (!row_is_open(d)) {
            return std::string{kSetByCampaignHelp.in(language_)};
        }
        if (idle(d)) {
            return std::string{kGalaxyIdle.in(language_)};
        }
        const sim::GalaxySetting* const setting = setting_of(d);
        const sim::RuleOptionDef* const step = setting != nullptr ? chosen_step(*setting) : &d;
        if (step == nullptr) {
            return std::string{language_ == Language::german ? setting->line_de : setting->line_en};
        }
        if (const sim::RuleLine* line = sim::rule_line(step->id)) {
            return std::string{language_ == Language::german ? line->de : line->en};
        }
    }
    return std::string{explained().text};
}

std::vector<std::string> RulesScreen::side_notes() const {
    std::vector<std::string> out;
    if (use_ == RulesUse::reading) {
        out.push_back(reading_note());
    }
    if (std::string newer = newer_note(); !newer.empty()) {  // before the mods, right below the numbers of the pages
        out.push_back(std::move(newer));
    }
    if (!mods_.empty() && !by_mods_) {
        out.push_back(mods_note());
    }
    if (room_ && room_->lowered()) {
        out.push_back(empire_note(*room_, language_));
    }
    if (by_mods_) {  // it changes with the line that is pointed at, so nothing stands below it
        out.push_back(mods_note());
    }
    // Before a new game, as long as nothing was changed: a first player may simply go on (#1526).
    if (whole_height() && room_ && use_ == RulesUse::new_game && newer_note().empty() && !by_mods_ &&
        sim::detect_preset(registry_, state_.mode, state_.enabled) == sim::RulePreset::recommended) {
        out.emplace_back(language_ == Language::german
                             ? "\"Empfohlen\" passt für die erste Partie. Du musst hier nichts ändern."
                             : "\"Recommended\" suits a first game. You need not change anything here.");
    }
    return out;
}

// Which mods count; while a line is pointed at that one of them has set, only that one. Else how many they have set.
std::string RulesScreen::mods_note() const {
    constexpr std::size_t kMostLetters = 60;  // so that the other notes have room beside it
    if (!by_mods_) {
        return openmoo2::shortened("Mods: " + mods_, kMostLetters);
    }
    const bool de = language_ == Language::german;
    if (!at_choice() && state_.cursor && *state_.cursor < rows_.size()) {
        const sim::RuleOptionDef& d = *rows_[*state_.cursor];
        if (const sim::ModLine* const line = mod_line(d); line != nullptr && !idle(d)) {
            return by_mods_->as_wanted(*line, state_.enabled)
                       ? set_by_mod(*line, language_)
                       : std::format("{} {}", de ? "Deine Wahl gilt." : "Your choice counts.",
                                     de ? std::format("Der Mod \"{}\" will es anders.", short_name(*line))
                                        : std::format("The mod \"{}\" wants it otherwise.", short_name(*line)));
        }
    }
    const auto set = std::ranges::count_if(by_mods_->lines(), [this](const sim::ModLine& line) {
        const sim::GalaxySetting* const setting = sim::galaxy_setting_of(line.id);
        const bool dimmed = setting != nullptr && sim::galaxy_setting_idle(*setting, state_.enabled);
        return !dimmed && sim::ModSwitches::as_wanted(line, state_.enabled);
    });
    return std::format(
        "{}. {}", openmoo2::shortened("Mods: " + mods_, kMostLetters),
        de ? std::format("Sie stellen {} {} (\"Mod\" in der Liste).", set, set == 1 ? "Eintrag" : "Einträge")
           : std::format("They set {} {} (\"Mod\" in the list).", set, set == 1 ? "entry" : "entries"));
}

// Keys, buttons, scroll bar, then hover, left and right click.
Transition RulesScreen::handle(const InputEvent& e) {
    look_at_language();
    look_at_own_sets();
    if (e.type == InputEvent::Type::key_down) {
        return key(e);
    }
    const bool button_held = buttons_.active();
    if (const auto clicked = buttons_.handle(e)) {
        OPENMOO2_LOG_DEBUG("ui", "rules screen: button {} clicked", *clicked);
        if (*clicked >= kRulesGalaxy) {
            return middle_button(*clicked);
        }
        return *clicked == kRulesLeave ? Transition::pop() : accept();
    }
    if (button_held || buttons_.active()) {
        return Transition::stay();
    }
    if (scroller_.handle(e)) {
        if (e.type == InputEvent::Type::mouse_wheel) {
            point_at(e.pos);  // another option is under the pointer now
        }
        cursor_in_sight();
        return Transition::stay();
    }
    if (e.type == InputEvent::Type::mouse_move) {
        point_at(e.pos);
    } else if (e.type == InputEvent::Type::mouse_down && e.button == MouseButton::left) {
        point_at(e.pos);
        return click(e.pos);
    } else if (e.type == InputEvent::Type::mouse_down && e.button == MouseButton::right) {
        return right_click(e.pos);
    }
    return Transition::stay();
}

ClickSound RulesScreen::click_sound(render::Point at) const {
    if (buttons_.at(at)) {
        return ClickSound::button;
    }
    const bool scrolls = scroller_.scrolls() && scroller_.bar().contains(at);
    if (const auto row = row_at(at); row && idle(*rows_[*row])) {
        return ClickSound::none;
    }
    return scrolls || preset_at(at) || place_at(at) || page_at(at) || row_at(at) ? ClickSound::field : ClickSound::none;
}

// The preset column, and the pages with switched on / available counts.
void RulesScreen::draw_choices(NativePainter& painter) const {
    const ConsoleArt& art = *art_;
    const Texts& tx = texts_of(language_);
    const TextLook heading = heading_look(art.palette);
    const std::int32_t left = kLeftBoxX - closer(place().w);
    const std::int32_t right = kLeftRight - closer(place().w);
    painter.text(heading, {left + kHeadingOffset, kTop}, tx.preset);
    for (std::size_t i = 0; i < kPresets.size(); ++i) {
        const sim::RulePreset preset = kPresets[i].preset;
        if (preset == sim::RulePreset::all && state_.mode != sim::RuleMode::classic) {
            continue;
        }
        // "Custom" lights up when single options are switched. In the Remake it can be picked again afterwards.
        const bool none = preset == sim::RulePreset::custom && !custom_;
        const Look look = preset_lit(preset) ? Look::taken : (none ? Look::unavailable : Look::free);
        const render::Rect r = rules_preset_rect(i, state_.mode, place().w);
        draw_option(painter, art, {left, r.y + 2}, right, look, state_.at_preset == preset,
                    kPresets[i].label.in(language_), {}, false, whole_height());
    }
    for (std::size_t i = 0; whole_height() && i < kOwnRulePlaces; ++i) {
        const Look look = place_lit(i) ? Look::taken : (places_[i] ? Look::free : Look::unavailable);
        const render::Rect r = rules_place_rect(i, place().w);
        draw_option(painter, art, {left, r.y + 2}, right, look, state_.at_place == i, kPlaceNames[i].in(language_),
                    places_[i] ? std::string_view{} : kEmpty.in(language_), false, true);
    }
    painter.text(heading, {left + kHeadingOffset, whole_height() ? kPageTopRemake : kPageTop}, tx.rules);
    const std::size_t pages = state_.mode == sim::RuleMode::remake ? 2 : 1;
    for (std::size_t i = 0; i < pages; ++i) {
        const RulesPage page = i == 0 ? RulesPage::fixes : RulesPage::changes;
        const sim::RuleOptionKind kind = i == 0 ? sim::RuleOptionKind::fix : sim::RuleOptionKind::opt;
        std::size_t on = 0;
        std::size_t offered = 0;
        for (const sim::RuleOptionDef& d : registry_) {
            if (d.kind == kind && sim::selectable_in(d, state_.mode) && listed(d)) {
                ++offered;
                on += switched_on(d) ? 1U : 0U;
            }
        }
        const render::Rect r = rules_page_rect(i, state_.mode, place().w);
        draw_option(painter, art, {left, r.y + 2}, right, state_.page == page ? Look::taken : Look::free,
                    state_.at_page == page, i == 0 ? tx.fixes : tx.changes, std::format("{}/{}", on, offered));
    }
}

bool RulesScreen::listed(const sim::RuleOptionDef& d) {
    return sim::has_rule_line(d);
}

bool RulesScreen::idle(const sim::RuleOptionDef& d) const noexcept {
    const sim::GalaxySetting* const setting = sim::galaxy_setting_of(d.id);
    return setting != nullptr && sim::galaxy_setting_idle(*setting, state_.enabled);
}

// A setting of the galaxy is open when one of its steps is: the first one, which stands for the row, may be closed.
bool RulesScreen::row_is_open(const sim::RuleOptionDef& d) const {
    const sim::GalaxySetting* const setting = setting_of(d);
    return setting == nullptr ? is_open(d.id)
                              : std::ranges::any_of(setting->steps, [this](const sim::GalaxySettingStep& step) {
                                    return !step.id.empty() && is_open(step.id);
                                });
}

const sim::RuleOptionDef* RulesScreen::chosen_step(const sim::GalaxySetting& setting) const noexcept {
    const auto on = std::ranges::find_if(
        state_.enabled, [&setting](const std::string& id) { return sim::galaxy_setting_of(id) == &setting; });
    return on != state_.enabled.end() ? sim::find_rule_option(registry_, *on) : nullptr;
}

// On, or for a rule with several ways and a setting of the galaxy: another one than the original's.
bool RulesScreen::switched_on(const sim::RuleOptionDef& d) const {
    if (const sim::GalaxySetting* const setting = sim::galaxy_setting_of(d.id)) {
        return sim::galaxy_setting_shown(*setting, state_.enabled) != setting->original();
    }
    const sim::RuleChoice* const choice = sim::rule_choice_of(d.id);
    return choice != nullptr ? sim::rule_choice_way(*choice, state_.enabled) != 0 : has(state_.enabled, d.id);
}

// The remark behind an option.
std::string_view RulesScreen::tag_of(const sim::RuleOptionDef& d) const {
    const Texts& tx = texts_of(language_);
    if (!sim::selectable_in(d, state_.mode)) {
        return tx.planned;
    }
    if (const sim::GalaxySetting* const setting = setting_of(d)) {  // also of a running game, where it is grey
        const sim::GalaxySettingStep& step = setting->steps[sim::galaxy_setting_shown(*setting, state_.enabled)];
        return language_ == Language::german ? step.name_de : step.name_en;
    }
    if (const sim::RuleChoice* choice = sim::rule_choice_of(d.id)) {  // the same (#2461)
        const auto& way = choice->ways[sim::rule_choice_way(*choice, state_.enabled)];
        return language_ == Language::german ? way.name_de : way.name_en;
    }
    if (locked(d)) {
        return tx.locked;
    }
    if (has(newer_, d.id)) {
        return tx.is_new;
    }
    if (open_ && few_open_ && row_is_open(d)) {
        return kYourChoice.in(language_);
    }
    return state_.mode == sim::RuleMode::classic && !d.recommended ? tx.changes_gameplay : std::string_view{};
}

std::string RulesScreen::remark(const sim::RuleOptionDef& d) const {
    const std::string_view tag = tag_of(d);
    const std::string_view mine = kYourChoice.in(language_);
    const bool value = setting_of(d) != nullptr || sim::rule_choice_of(d.id) != nullptr;
    if (const sim::ModLine* const line = mod_line(d); line != nullptr && !idle(d)) {  // who has set it
        const std::string_view who = by_mods_->as_wanted(*line, state_.enabled) ? kMod : mine;
        return value ? std::format("{}: {}", who, tag) : std::string{who};
    }
    return value && open_ && few_open_ && row_is_open(d) && !tag.empty() ? std::format("{}: {}", mine, tag)
                                                                         : std::string{tag};
}

// How many recommended options the player's own choice does not know, and how to get them; empty when all are on.
std::string RulesScreen::newer_note() const {
    const bool running = use_ == RulesUse::running;
    const auto missing = std::ranges::count_if(newer_, [&](const std::string& id) {
        // Only what the player can get: a campaign or the running game may have it locked.
        return !has(state_.enabled, id) && !(by_mods_ && by_mods_->line_of(id) != nullptr) && is_open(id) &&
               (!running || mark_(id) == sim::RunningMark::open);
    });
    if (missing == 0) {
        return {};
    }
    if (running) {  // the game has them off until the player switches them on
        if (language_ == Language::german) {
            return missing == 1 ? "1 Eintrag kam nach dem Beginn dieses Spiels dazu und ist noch aus."
                                : std::format("{} Einträge kamen nach dem Beginn dieses Spiels dazu und sind noch aus.",
                                              missing);
        }
        return missing == 1 ? "1 entry came after this game was begun and is still off."
                            : std::format("{} entries came after this game was begun and are still off.", missing);
    }
    // Whoever only reads "new" takes them for switched on (#2838).
    if (state_.mode == sim::RuleMode::remake) {
        if (language_ == Language::german) {
            return missing == 1 ? "1 neuer Eintrag ist aus (\"neu\" in der Liste). \"Empfohlen\" schaltet ihn ein."
                                : std::format(
                                      "{} neue Einträge sind aus (\"neu\" in der Liste). \"Empfohlen\" schaltet "
                                      "alle ein.",
                                      missing);
        }
        return missing == 1 ? "1 new entry is off (\"new\" in the list). \"Recommended\" switches it on."
                            : std::format(
                                  "{} new entries are off (\"new\" in the list). \"Recommended\" switches them "
                                  "all on.",
                                  missing);
    }
    if (language_ == Language::german) {
        return missing == 1
                   ? "1 Eintrag ist neu seit deiner letzten Auswahl. \"Empfohlen\" schaltet ihn ein."
                   : std::format("{} Einträge sind neu seit deiner letzten Auswahl. \"Empfohlen\" schaltet alle ein.",
                                 missing);
    }
    return missing == 1
               ? "1 entry is new since your last choice. \"Recommended\" switches it on."
               : std::format("{} entries are new since your last choice. \"Recommended\" switches all of them on.",
                             missing);
}

// The visible lines of the option list.
void RulesScreen::draw_list(NativePainter& painter) const {
    const ConsoleArt& art = *art_;
    for (std::size_t v = 0; v < scroller_.visible(); ++v) {
        const RulesLine* line = line_at(v);
        if (line == nullptr) {
            continue;
        }
        const render::Rect r = rules_line_rect(v, place());
        const std::int32_t left = r.x + 2;
        const std::int32_t right = left + column_width(place().w);
        if (line->heading) {
            painter.text(heading_look(art.palette), {left + kHeadingOffset, r.y},
                         rules_group_title(*line->heading).in(language_));
            continue;
        }
        const sim::RuleOptionDef& d = *rows_[line->row];
        const bool selectable = sim::selectable_in(d, state_.mode);
        const bool dark = !selectable || idle(d);
        const Look look = dark ? Look::unavailable : (switched_on(d) ? Look::taken : Look::free);
        const sim::RuleChoice* const choice = sim::rule_choice_of(d.id);
        const sim::GalaxySetting* const setting = setting_of(d);
        const bool de = language_ == Language::german;
        const std::string_view name = setting != nullptr  ? (de ? setting->name_de : setting->name_en)
                                      : choice != nullptr ? (de ? choice->name_de : choice->name_en)
                                                          : (de ? d.name_de : d.name_en);
        const bool pointed = state_.cursor == line->row && !at_choice();
        const std::string tag = remark(d);
        std::string shown{name};
        if (whole_height()) {  // the remark is always there, no text below tells it
            const TextLook used = option_look(art.palette, look, pointed);
            constexpr std::int32_t kApart = 8;
            shown = whole_words(painter, used, shown,
                                right - left - kLabelOffset - (tag.empty() ? 0 : kApart + painter.width(used, tag)));
        }
        draw_option(painter, art, {left, r.y + 2}, right, look, pointed, shown, tag, locked(d));
    }
}

// Name, remark and up to six lines of explanation.
void RulesScreen::draw_explanation(NativePainter& painter) const {
    const ConsoleArt& art = *art_;
    const TextLook text = option_look(art.palette, Look::free, false);
    TextLook title = option_look(art.palette, Look::taken, false);
    title.font = 3;
    const Explained e = explained();
    const std::int32_t x = kLeftBoxX + kHeadingOffset;
    std::int32_t y = kHelpTop + canvas_height() - kScreenSize.h;
    const std::int32_t w = painter.text(title, {x, y}, e.title);
    // Behind the name: why a click did nothing, else the same remark as in the list.
    std::string remark = state_.note;
    if (remark.empty() && state_.cursor && !state_.at_preset && !state_.at_page) {
        const sim::RuleOptionDef& at = *rows_[*state_.cursor];
        const std::string_view tag = row_is_open(at) ? tag_of(at) : kSetByCampaign.in(language_);
        remark = tag.empty() ? std::string{} : std::format("({})", tag);
    }
    painter.text(text, {x + w + 12, y + 2}, remark);
    y += e.title.empty() ? 0 : kHelpPitch + 3;
    const auto lines = painter.wrap(text, explained_text(), kHelpWidth);
    // The lowest line belongs to the sentence about the number of empires, when they had to become fewer.
    const std::string empires = room_ && room_->lowered() ? empire_note(*room_, language_) : std::string{};
    const std::size_t room = kHelpLines - (empires.empty() ? 0U : 1U);
    for (std::size_t i = 0; i < lines.size() && i < room; ++i) {
        painter.line(text, {x, y + static_cast<std::int32_t>(i) * kHelpPitch}, lines[i]);
    }
    const auto lowest = [this](std::size_t up) {
        return kHelpTop + canvas_height() - kScreenSize.h + kHelpPitch + 3 +
               static_cast<std::int32_t>(kHelpLines - 1 - up) * kHelpPitch;
    };
    painter.text(option_look(art.palette, Look::taken, false), {x, lowest(0)}, empires);
    // Above it what is new since the player's own choice; the long text of an option needs the place.
    if (!state_.cursor || state_.at_preset || state_.at_page) {
        const TextLook note = option_look(art.palette, Look::taken, false);
        painter.text(note, {x, lowest(1)}, newer_note());
    }
}

// The one line at the bottom, and the notes at the left.
void RulesScreen::draw_bottom_line(NativePainter& painter) const {
    const ConsoleArt& art = *art_;
    const TextLook bright = option_look(art.palette, Look::taken, false);
    const std::int32_t left = kLeftBoxX + kHeadingOffset - closer(place().w);
    // Every sentence fits; one of a registry that has none is cut between two words.
    painter.text(bright, {left, rules_bottom_line_y(canvas_height())},
                 whole_words(painter, bright, bottom_line(), kRulesTextWidth));
    std::int32_t y = kNotesTop;
    for (const std::string& note : side_notes()) {
        for (const std::string& part : painter.wrap(bright, note, kLeftRight - kLeftBoxX - kHeadingOffset)) {
            if (y + kHelpPitch > rules_bottom_line_y(canvas_height())) {
                return;  // no room for more
            }
            painter.line(bright, {left, y}, part);
            y += kHelpPitch;
        }
        y += kNotesGap;
    }
}

// The line the keys stand on, for the mark's light.
MarkFields RulesScreen::mark_fields() const {
    MarkFields out;
    out.light = MarkLight::green;
    for (std::size_t v = 0;
         state_.cursor && !state_.at_preset && !state_.at_place && !state_.at_page && v < scroller_.visible(); ++v) {
        if (const RulesLine* line = line_at(v); line != nullptr && !line->heading && line->row == *state_.cursor) {
            render::Rect r = rules_line_rect(v, place());
            if (rules_line_rect(scroller_.visible() - 1, place()).x == r.x) {  // the last column: up to the scroll bar
                r.w = bar_edge(scroller_, r) - r.x;
            }
            out.chosen = r;
        }
    }
    return out;
}

// The whole screen in the look of the custom race screen.
void RulesScreen::draw(Surface& s) {
    look_at_language();
    look_at_own_sets();
    if (!art_) {
        return;
    }
    const ConsoleArt& art = *art_;
    s.set_palette(art.palette);
    s.set_pointer_images(art.pointer_images);
    s.clear_clip();
    s.fill(0);
    NativePainter painter(s, art.palette, art.fonts.get());
    const std::int32_t middle = (place().w - kScreenSize.w) / 2;
    if (wide()) {
        sides_.fit(place(), frame_rows());
    }
    if (wide() && place() != kScreenSize) {
        sides_.put_around(s, {});  // the whole frame, the window draws the rest at its places
    } else {
        sides_.paint(s);
    }
    painter.image(art.name_bar, {kNameBarAt.x + middle, kNameBarAt.y});
    const Texts& tx = texts_of(language_);
    TextLook title = heading_look(art.palette);
    title.outline = 0;
    painter.text(title, {kTitleAt.x + middle, kTitleAt.y},
                 state_.mode == sim::RuleMode::classic ? tx.title_classic : tx.title_remake, TextPlace::centre);
    draw_choices(painter);
    draw_list(painter);
    if (whole_height()) {
        draw_bottom_line(painter);
    } else {
        draw_explanation(painter);
    }
    draw_scroll_bar(s, art.scroll, scroller_);
    if (buttons_.count() > 2) {
        draw_console_slot(painter, {middle, canvas_height() - kScreenSize.h});
    }
    const auto word = [&](std::size_t button) {
        switch (button) {
            case kRulesLeave:
                return rules_leave_word(use_).in(language_);
            case kRulesOriginal:
                return kOriginal.in(language_);
            case kRulesGalaxy:
                return tx.galaxy;
            default:  // the Remake's says the pages' word over a new game too (#1519); Classic keeps its own
                return whole_height() || use_ == RulesUse::settings || use_ == RulesUse::running
                           ? page_button_word(PageButton::accept).in(language_)
                           : tx.accept;
        }
    };
    for (std::size_t i = 0; i < buttons_.count(); ++i) {
        draw_button(painter, art.button, buttons_.rect(i), word(i), buttons_.held() == i, buttons_.enabled(i));
    }
}

}  // namespace openmoo2::ui
