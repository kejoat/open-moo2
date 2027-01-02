// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The pictures of the campaign editor's guide (editor_screen.hpp): parts of the original's dialogs and of its map.
#include <algorithm>
#include <format>

#include "editor_parts.hpp"
#include "editor_places.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/chart_art.hpp"
#include "openmoo2/ui/editor_screen.hpp"
#include "openmoo2/ui/field_mark.hpp"
#include "openmoo2/ui/titled_box.hpp"

namespace openmoo2::ui {

using namespace editor_spot;
using namespace editor_places;
using editor::FieldKind;
using metal_list::kDim;
using metal_list::kLabel;
using Lamp = editor::Work::Lamp;

namespace {

constexpr TextLook kLook{.font = 2, .shade = {30, 30, 4}, .body = {63, 63, 24}, .hspace = 1};
constexpr TextLook kOnFrame{.font = 2, .shade = {30, 30, 34}, .body = {58, 58, 62}, .outline = 1, .hspace = 1};
constexpr TextLook kStop{.font = 2, .shade = {30, 6, 2}, .body = {63, 28, 18}, .hspace = 1};
// The homes on the map: the player's, then the opponents'. The name beside each says the same.
constexpr std::array<formats::Vga6, editor::kMostRivals + 1> kHomeColours{
    {{24, 54, 24}, {63, 30, 24}, {60, 50, 14}, {40, 44, 63}}};
constexpr formats::Vga6 kPlaceColour{54, 54, 58};
constexpr std::size_t kRacesPalette = 0;

// A dark recess with the edges of the game's own fields: dark above, light below.
void draw_recess(NativePainter& painter, render::Rect r, formats::Vga6 ground) {
    render::Framebuffer8& pixels = painter.surface().pixels();
    pixels.fill_rect(r, painter.colour({30, 30, 32}));
    pixels.fill_rect({r.x, r.y, r.w - 1, r.h - 1}, painter.colour({6, 6, 7}));
    pixels.fill_rect({r.x + 1, r.y + 1, r.w - 2, r.h - 2}, painter.colour(ground));
}

// What the open field asks.
Bilingual prompt_of(editor::Card card, FieldKind field) {
    using editor::Card;
    switch (field) {
        case FieldKind::must:
            return {"Must it be reached, or is it a gift on top?", "Muss es sein, oder ist es eine Zugabe?"};
        case FieldKind::count:
            return card == Card::hold      ? Bilingual{"How many star systems?", "Wie viele Sternsysteme?"}
                   : card == Card::survive ? Bilingual{"Until which turn?", "Bis zu welchem Spielzug?"}
                                           : Bilingual{"How much money?", "Wie viel Geld?"};
        case FieldKind::hold:
            return {"For how many turns in a row?", "Wie viele Spielzüge hintereinander?"};
        case FieldKind::until:
            return {"The last turn for it. 0 means no limit.", "Der letzte Spielzug dafür. 0 heißt ohne Grenze."};
        case FieldKind::star:
            return {"Click a star on the map, and give it a name:", "Klicke einen Stern an und gib ihm einen Namen:"};
        case FieldKind::rival:
            return {"Which opponent?", "Welcher Gegner?"};
        case FieldKind::treaty:
            return {"Which treaty?", "Welcher Vertrag?"};
        case FieldKind::none:
            break;
    }
    return {"Click a bright word to change it.", "Klicke ein helles Wort an, um es zu ändern."};
}

}  // namespace

Expected<std::shared_ptr<const EditorArt>, std::string> load_editor_art(Assets& assets) {
    auto out = std::make_shared<EditorArt>();
    auto metal = load_metal_art(assets);
    auto marks = load_tutorial_mark_art(assets);
    auto box = load_notice_box_art(assets);
    auto stars = load_star_map_art(assets);
    auto frame = load_console_frame_art(assets);
    auto palette = assets.font_palette(kRacesPalette);
    if (!metal || !marks || !box || !stars || !frame || !palette) {
        return Unexpected<std::string>{!metal   ? metal.error()
                                       : !marks ? marks.error()
                                       : !box   ? box.error()
                                       : !stars ? stars.error()
                                       : !frame ? frame.error()
                                                : palette.error()};
    }
    out->metal = std::move(*metal);
    out->marks = std::move(*marks);
    out->box = std::move(*box);
    out->stars = std::move(*stars);
    out->frame = std::move(*frame);
    // The portraits of the relations screen, in its colours.
    constexpr std::string_view kArchive = "RACES.LBX";
    constexpr std::size_t kBackground = 0, kFirstPortrait = 32;
    Surface colours;
    colours.set_palette((*palette)->colours);
    const auto background = assets.picture(kArchive, kBackground);
    if (!background) {
        return Unexpected<std::string>{background.error()};
    }
    if ((*background)->palette) {
        colours.apply(*(*background)->palette);
    }
    out->portrait_colours = colours.palette();
    for (std::size_t r = 0; r < kEditorRaces; ++r) {
        const auto portrait = assets.sprite(kArchive, kFirstPortrait + r);
        if (!portrait) {
            return Unexpected<std::string>{std::format("editor: {}", portrait.error())};
        }
        out->portraits[r] = to_pixels(**portrait);
    }
    out->chart = load_chart_art(assets, out->frame->colours, out->stars, out->portraits, out->portrait_colours);
    return std::shared_ptr<const EditorArt>{std::move(out)};
}

void EditorScreen::heard(const NativePainter& painter, const TextLook& look, std::string_view text,
                         std::int32_t room) const {
    if (heard_) {
        heard_(text, painter.width(look, text), room);
    }
}

// Lines of a text, at most so many; the place below them.
std::int32_t EditorScreen::lines(NativePainter& painter, const TextLook& look, render::Point at, std::string_view text,
                                 std::int32_t width, std::size_t most) const {
    const std::int32_t pitch = look.font == 2 ? kStatusPitch : kWordsPitch;
    const std::vector<std::string> all = painter.wrap(look, text, width);
    if (heard_) {  // too many lines count as too wide
        heard_(text, all.size() > most ? width + 1 : width, width);
    }
    for (std::size_t i = 0; i < std::min(all.size(), most); ++i) {
        std::string line = all[i];
        if (i + 1 == most && all.size() > most) {  // dots say that the text goes on (#1843)
            while (!line.empty() && painter.line_width(look, line + " ...") > width) {
                line.pop_back();
            }
            line += " ...";
        }
        painter.line(look, {at.x, at.y + static_cast<std::int32_t>(i) * pitch}, line);
    }
    return at.y + static_cast<std::int32_t>(std::min(all.size(), most)) * pitch;
}

void EditorScreen::draw_map(NativePainter& painter, render::Rect area, bool places) {
    const editor::GalaxyFacts& galaxy = work().galaxy();
    std::vector<StarMapName> names;
    for (int e = 0; e <= static_cast<int>(plan().rivals.size()); ++e) {
        const auto at = static_cast<std::size_t>(e);
        if (const int star = editor::home_of(galaxy, e); star >= 0) {
            names.push_back(
                {star, e == 0 ? say({"you", "du"}) : race_name(plan().rivals[at - 1].race), kHomeColours[at], true});
        }
    }
    for (const editor::Task& t : plan().tasks) {
        if (places && t.card == editor::Card::settle) {
            names.push_back({t.star, t.name, kPlaceColour, false});
        }
    }
    if (!console_) {
        draw_recess(painter, {area.x - 1, area.y - 1, area.w + 2, area.h + 2}, {0, 0, 0});
    }
    NativePainter stars(painter.surface(), art_->stars.colours, art_->metal->fonts.get());
    // The large page has the star field of the main screen, and larger stars where the map has room for them.
    constexpr std::int32_t kLargeMap = 300, kLargestMap = 480;
    const StarMapLook look{.larger = !console_ || area.h < kLargeMap ? std::size_t{0}
                                     : area.h < kLargestMap          ? std::size_t{1}
                                                                     : std::size_t{2},
                           .sky = console_};
    if (console_) {
        backdrop_->draw_sky(stars, art_->stars, area);
    }
    draw_star_map(stars, art_->stars, galaxy, area, names, look);
    // The place that is open, and the star the keys or the pointer are at.
    const auto mark = [&](int star) {
        const render::Point p = star_map_at(galaxy, area, star);
        draw_tutorial_mark(painter, art_->marks.get(),
                           {.kind = TutorialMarkKind::star, .place = {p.x - 11, p.y - 11, 23, 23}}, ticks_);
    };
    if (!places) {
        return;
    }
    if (const editor::Task* t = chosen_task(); t != nullptr && t->card == editor::Card::settle) {
        mark(t->star);
    }
    if (keys_ && place_->focus == kMap && cursor_star_ >= 0) {  // the keys show by light alone
        const render::Point p = star_map_at(galaxy, area, cursor_star_);
        draw_field_mark(painter.surface(), {p.x - 11, p.y - 11, 23, 23});
    } else if (!keys_ && seen_star_ >= 0) {
        mark(seen_star_);
    }
}

void EditorScreen::draw_name(NativePainter& painter) {
    painter.text(kHeading, {kLeft, 118}, say({"What is your campaign called?", "Wie heißt deine Kampagne?"}));
    const std::string more = say(
        {"You make a map of your own with a story around it. The next pages ask who plays, in which galaxy, what is "
         "to be done, and what the player reads. Everything is filled in already: change what you like, and leave "
         "the rest. You can play it at any moment.",
         "Du baust eine eigene Karte mit einer Geschichte darum. Die nächsten Seiten fragen, wer spielt, in welcher "
         "Galaxie, was zu tun ist und was der Spieler liest. Alles ist schon ausgefüllt: Ändere, was dir gefällt, "
         "und lass den Rest. Spielen kannst du jederzeit."});
    const std::int32_t below = lines(painter, kLabel, {kLeft, 186}, more, kRight - kLeft, 7);
    lines(painter, kDim, {kLeft, below + 10},
          say({"Everything is saved by itself, and every step can be taken back. A right click explains things.",
               "Alles speichert sich selbst, und jeder Schritt lässt sich zurücknehmen. Ein Rechtsklick erklärt die "
               "Dinge."}),
          kRight - kLeft, 3);
    const std::int32_t beside = kStoryOfName.x + kStoryOfName.w + 16;
    lines(painter, kDim, {beside, kStoryOfName.y - 1},
          say({"Several maps, choices and more than one ending: the whole campaign as a picture.",
               "Mehrere Karten, Entscheidungen und mehr als ein Ende: die ganze Kampagne als Bild."}),
          kRight - beside, 2);
}

void EditorScreen::draw_who(NativePainter& painter) {
    constexpr std::array<Bilingual, editor::kMostRivals + 1> kSeats{{{"The player", "Der Spieler"},
                                                                     {"First opponent", "Erster Gegner"},
                                                                     {"Second opponent", "Zweiter Gegner"},
                                                                     {"Third opponent", "Dritter Gegner"}}};
    const std::size_t seat = std::min(place_->seat, plan().rivals.size());
    for (std::size_t i = 0; i <= std::min(plan().rivals.size() + 1, editor::kMostRivals); ++i) {
        const render::Rect r = seat_rect(i);
        painter.text(i <= plan().rivals.size() ? kHeading : kDim, {r.x + 28, r.y + 2}, say(kSeats[i]));
        heard(painter, kHeading, say(kSeats[i]), r.w - 28);
    }
    const int race = seat == 0 ? plan().race : plan().rivals[seat - 1].race;
    if (race >= 0 && static_cast<std::size_t>(race) < kEditorRaces) {
        const auto r = static_cast<std::size_t>(race);
        const PixelImage& portrait = art_->portraits[r];
        draw_recess(painter, {kPortraitAt.x - 1, kPortraitAt.y - 1, portrait.size.w + 2, portrait.size.h + 2},
                    {0, 0, 0});
        NativePainter pictures(painter.surface(), art_->portrait_colours, art_->metal->fonts.get());
        pictures.image(portrait, kPortraitAt);
        if (names_) {
            lines(painter, kBright, {kAboutText.x, kAboutText.y}, names_->about[r], kAboutText.w,
                  static_cast<std::size_t>(kAboutText.h / kStatusPitch));
        }
    }
    if (seat > 0) {
        constexpr std::array<Bilingual, editor::kStrengths> kMeans{
            {{"Begins without ships and settles later.", "Beginnt ohne Schiffe und siedelt später."},
             {"Begins as in every new game.", "Beginnt wie in jedem neuen Spiel."},
             {"Has 300 BC and a colony ship more.", "Hat 300 BC und ein Kolonieschiff mehr."}}};
        lines(painter, kBright, kStrengthText, say(kMeans[static_cast<std::size_t>(plan().rivals[seat - 1].strength)]),
              kRight - kStrengthText.x, 2);
    }
}

void EditorScreen::draw_galaxy(NativePainter& painter) {
    draw_map(painter, kGalaxyMap, false);
    painter.text(kHeading, {size_rect(0).x, kTop}, say({"Size", "Größe"}));
    lines(painter, kBright, kGalaxyText, editor::galaxy_words(work().galaxy(), german()), kRight - kLeft, 3);
}

std::string EditorScreen::field_words() const {
    const bool changed = work().changes_planets_at_start(work().plan().map);
    if (seen_star_ >= 0 && !keys_) {
        return editor::star_words(work().galaxy(), seen_star_, german(), changed);
    }
    if (place_->focus == kMap && cursor_star_ >= 0) {
        return editor::star_words(work().galaxy(), cursor_star_, german(), changed);
    }
    const editor::Task* t = chosen_task();
    return t != nullptr ? say(prompt_of(t->card, place_->field)) : std::string{};
}

void EditorScreen::draw_tasks(NativePainter& painter) {
    draw_map(painter, kTaskMap, true);
    const Sentences all = sentences(places());
    // The switch in front of each goal is lit when it must be reached.
    std::string last;
    for (const Field& f : all.fields) {
        if (f.task != last) {
            last = f.task;
            const auto t = std::ranges::find(plan().tasks, f.task, &editor::Task::id);
            painter.lamp(art_->metal->switches[t->must ? 1 : 0], {kSentences.x - 28, f.rect.y});
        }
    }
    for (const HandGoal& goal : all.by_hand) {
        const editor::Task& t = plan().tasks[goal.task];
        if (t.id == place_->task) {
            painter.surface().pixels().fill_rect(goal.rect, painter.colour({4, 14, 34}));
        }
        painter.lamp(art_->metal->switches[t.must ? 1 : 0], {goal.rect.x + 2, goal.rect.y + 2});
    }
    for (const SentencePart& w : all.words) {
        painter.text(kLabel, w.at, w.text);
    }
    if (all.bottom > kSentences.y + kSentences.h + kSentencePitch) {
        heard(painter, kLabel, "goals", 0);
    }
    if (plan().tasks.empty()) {
        lines(painter, kLabel, {kSentences.x, kSentences.y},
              say({"There is nothing to do yet. Take a card below.",
                   "Noch gibt es nichts zu tun. Nimm unten eine "
                   "Zielkarte."}),
              kSentences.w, 3);
    }
    // What is open, below the map.
    const editor::Task* t = chosen_task();
    lines(painter, kBright, kFieldText, field_words(), kTaskMap.w, 2);
    if (t != nullptr) {
        if (const auto number = editor::number_of(*t, place_->field)) {
            const std::string text = place_->field == FieldKind::until && number->value == 0
                                         ? say({"no limit", "ohne"})
                                         : std::format("{}", number->value);
            const std::int32_t left = kLessButton.x + kLessButton.w, right = kMoreButton.x;
            painter.text(kLabel, {(left + right) / 2, kLessButton.y + 6}, text, TextPlace::centre);
            heard(painter, kLabel, text, right - left - 4);
        }
        if (place_->field == FieldKind::star) {
            const auto count =
                std::ranges::count_if(t->name, [](char c) { return (static_cast<unsigned char>(c) & 0xC0U) != 0x80U; });
            const std::string text = std::format("{} {} {}", count, say({"of", "von"}), campaign::kStarNameLetters);
            painter.text(kDim, {kStarNameField.x + kStarNameField.w + 8, kStarNameField.y + 5}, text);
            heard(painter, kDim, text, kTaskMap.x + kTaskMap.w - kStarNameField.x - kStarNameField.w - 8);
        }
    }
    painter.text(kHeading, kCardsText, say({"Another goal:", "Noch ein Ziel:"}));
}

void EditorScreen::draw_words(NativePainter& painter) {
    const std::string& text = area_text();
    const std::string title =
        render::utf8_to_font_text(place_->after_victory ? say({"The end", "Das Ende"}) : heading());
    // The box of the game itself, moved here.
    NoticeLayout box = titled_box_layout(static_cast<std::int32_t>(kEditorLines) * kWordsPitch - 1, BoxPlace::screen);
    box.close_at.x += kWordsBox.x - box.at.x;
    box.close_at.y += kWordsBox.y - box.at.y;
    box.at = kWordsBox;
    Surface& surface = painter.surface();
    draw_notice_frame_at(surface, *art_->box, box);
    draw_own_box_title(surface, *art_->metal->fonts, notice_text_ramp(*art_->box, surface, kNoticeTextBase), box.at,
                       title);
    const std::vector<TextLine> all = area_field(places()).all_lines(text);
    const std::size_t cursor = line_of(all, place_->edit.cursor(text));
    for (std::size_t i = first_line_; i < std::min(all.size(), first_line_ + kEditorLines); ++i) {
        draw_typed_part(
            painter, kWordsLook,
            {kWordsField.x + 4, kWordsField.y + 2 + static_cast<std::int32_t>(i - first_line_) * kWordsPitch}, text,
            place_->edit, all[i], place_->focus == kArea && i == cursor);
    }
    if (all.size() > kEditorLines) {
        const std::string more = std::format("{} / {}", std::min(first_line_ + kEditorLines, all.size()), all.size());
        painter.text(kDim, {kWordsCount.x + kWordsCount.w, kWordsCount.y}, more, TextPlace::right);
        heard(painter, kDim, more, kWordsCount.w);
    }
}

std::string EditorScreen::lamp_words() const {
    return say(editor_parts::lamp_words(work()));
}

// The line at the bottom, the lamp "saved" and the number of the page.
void EditorScreen::draw_status(NativePainter& painter) {
    const MetalPanel& panel = kEditorPanel;
    draw_metal_rule(painter, *art_->metal, panel, kStatusRule);
    std::vector<Spot> buttons;
    status_spots(buttons);
    std::int32_t right = kRight;
    for (const Spot& s : buttons) {
        right = std::min(right, s.rect.x - 8);
    }
    using Kind = editor::Advice::Kind;
    const Kind kind = work().advice().kind;
    const bool trouble = work().lamp() == Lamp::outside || work().lamp() == Lamp::not_saved;
    const TextLook& look = trouble                                ? kStop
                           : !note_.empty() || kind == Kind::fine ? kBright
                           : kind == Kind::look                   ? kLook
                                                                  : kStop;
    lines(painter, look, {kLeft, kStatusText}, status(), right - kLeft, 2);
    const std::string lamp = lamp_words();
    painter.text(trouble ? kStop : kOnFrame, {panel.at.x + 34, panel.at.y + 18}, lamp);
    heard(painter, kDim, lamp, 100);
    const std::string number =
        std::format("{} {} {}", static_cast<int>(place_->page) + 1, say({"of", "von"}), kEditorPages);
    painter.text(kOnFrame, {panel.rect().x + panel.rect().w - 34, panel.at.y + 18}, number, TextPlace::right);
}

void EditorScreen::draw_spot(NativePainter& painter, const Spot& s) {
    const MetalArt& art = *art_->metal;
    switch (s.kind) {
        case Spot::Kind::button:
            draw_socket(painter, art, s.rect);
            draw_button(painter, art.button, s.rect, s.label, held_ == s.id && inside_, s.enabled);
            break;
        case Spot::Kind::lamp: {
            const bool race = s.id >= kRace && s.id < kRace + static_cast<int>(kEditorRaces);
            if (s.id >= kHandGoal && s.id < kHandGoal + 10) {
                break;  // its sentence stands there already; draw_tasks has marked the chosen one
            }
            const bool seat = s.id >= kSeat && s.id <= kSeat + static_cast<int>(editor::kMostRivals);
            const TextLook& look = !s.enabled ? kDim : s.on ? kBright : kLabel;
            if (race) {
                painter.text(look, {s.rect.x + 4, s.rect.y + 4}, s.label);
                heard(painter, look, s.label, s.rect.w - 8);
                break;
            }
            painter.lamp(art.switches[s.on ? 1 : 0], {s.rect.x, s.rect.y + (seat ? 4 : 2)});
            painter.text(look, {s.rect.x + 28, s.rect.y + (seat ? 20 : 4)}, s.label);
            heard(painter, look, s.label, s.rect.w - 28);
            break;
        }
        case Spot::Kind::field: {
            // Blue is the chosen one; under the light of the keys its green letters could not be read on blue.
            const bool lit = keys_ && place_->focus == s.id;
            draw_recess(painter, s.rect, s.on && !lit ? formats::Vga6{4, 14, 34} : formats::Vga6{2, 7, 2});
            painter.text(kBright, {s.rect.x + 3, s.rect.y + 3}, s.label);
            break;
        }
        case Spot::Kind::text: {
            draw_recess(painter, s.rect, {0, 0, 0});
            const std::string& text = s.id == kTitle ? plan().title : chosen_task()->name;
            const FieldPlace place{{s.rect.x + 4, s.rect.y + 5}, s.rect.w - 8};
            if (place_->focus == s.id) {
                draw_typed_line(painter, kBright, place, text, place_->edit);
            } else {
                painter.text(kBright, place.at, shortened(painter, kBright, text, place.room));
            }
            break;
        }
        case Spot::Kind::area:
        case Spot::Kind::map:
        case Spot::Kind::key:
            break;  // the page has drawn them
    }
}

void EditorScreen::draw(Surface& surface) {
    follow_look();
    if (!art_ || !art_->metal) {
        return;
    }
    surface.clear_clip();
    if (console_) {
        draw_console(surface);
        return;
    }
    const MetalArt& art = *art_->metal;
    NativePainter painter(surface, art.palette, art.fonts.get());
    constexpr std::array<Bilingual, kEditorPages> kTitles{{{"A campaign of your own", "Deine eigene Kampagne"},
                                                           {"Who plays?", "Wer spielt?"},
                                                           {"The galaxy", "Die Galaxie"},
                                                           {"What is there to do?", "Was ist zu tun?"},
                                                           {"The words", "Der Text"}}};
    draw_metal_panel(painter, art, kEditorPanel, kTitles[static_cast<std::size_t>(place_->page)].in(language_), 0);
    switch (place_->page) {
        case EditorPage::name:
            draw_name(painter);
            break;
        case EditorPage::who:
            draw_who(painter);
            break;
        case EditorPage::galaxy:
            draw_galaxy(painter);
            break;
        case EditorPage::tasks:
            draw_tasks(painter);
            break;
        case EditorPage::words:
            draw_words(painter);
            break;
        case EditorPage::console:
        case EditorPage::chart:
        case EditorPage::rules:
        case EditorPage::check:
        case EditorPage::texts:
            break;  // screens of their own
    }
    draw_status(painter);
    for (const Spot& s : spots()) {
        draw_spot(painter, s);
    }
}

}  // namespace openmoo2::ui
