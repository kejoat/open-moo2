// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The Remake's page LOAD (load_screen.hpp).
#include "openmoo2/ui/load_screen.hpp"

#include <algorithm>
#include <utility>

#include "metal_list.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/field_mark.hpp"
#include "save_rows.hpp"
#include "text_edit_draw.hpp"

namespace openmoo2::ui {
namespace {

using metal_list::kDim;
using metal_list::kHint;
using metal_list::kLabel;
using save_rows::draw_note;
using save_rows::scroll_rect;

// The original's menu pictures of the three kinds of games.
constexpr std::string_view kArchive = "GAME.LBX";
constexpr std::array<std::size_t, 3> kIconEntry{16, 17, 18};
constexpr std::size_t kEmptySlotString = 0x184;

// Places, from the left edge of the dark field and from its top.
constexpr std::int32_t kListHeight = 310;  // ten saves of 31 rows, as in the original's list
constexpr std::int32_t kRuleHeight = 3;
constexpr std::int32_t kNoteDown = kListHeight + 9, kNotePitch = 16;
constexpr std::int32_t kNoteInList = 40;  // a long note in an empty list
constexpr std::int32_t kTextLeft = 10;
constexpr std::int32_t kTextRight = 24;  // from the right edge: the scroll bar has its room there also when it is away
constexpr std::int32_t kScrollRight = 17;
constexpr std::int32_t kNameDown = 3, kLineDown = 17;  // the two lines of a save
constexpr std::int32_t kDateRight = 104;
constexpr std::int32_t kFolderTextLeft = 26;
// The buttons of each page: in which row, and from the panel's left edge.
struct ButtonPlace {
    LoadButton button{};
    std::int32_t row = 0, left = 0, width = 0;
};
constexpr std::int32_t kThird = 96, kHalf = 151;
constexpr std::array kGamesPlaces{
    ButtonPlace{LoadButton::rename, 0, 21, kHalf}, ButtonPlace{LoadButton::remove, 0, 185, kHalf},
    ButtonPlace{LoadButton::load, 1, 21, kThird}, ButtonPlace{LoadButton::folder, 1, 130, kThird + 1},
    ButtonPlace{LoadButton::cancel, 1, 240, kThird}};
constexpr std::array kSavesPlaces{
    ButtonPlace{LoadButton::remove, 0, 185, kHalf}, ButtonPlace{LoadButton::load, 1, 21, kThird},
    ButtonPlace{LoadButton::folder, 1, 130, kThird + 1}, ButtonPlace{LoadButton::cancel, 1, 240, kThird}};
constexpr std::array kPlacesPlaces{ButtonPlace{LoadButton::cancel, 0, 240, kThird}};
constexpr std::array kFoldersPlaces{ButtonPlace{LoadButton::open, 0, 21, kThird},
                                    ButtonPlace{LoadButton::up, 0, 130, kThird + 1},
                                    ButtonPlace{LoadButton::cancel, 0, 240, kThird}};
template <std::size_t N>
constexpr std::array<LoadButton, N> buttons_of(const std::array<ButtonPlace, N>& places) {
    std::array<LoadButton, N> out{};
    for (std::size_t i = 0; i < N; ++i) {
        out[i] = places[i].button;
    }
    return out;
}
constexpr auto kGamesButtons = buttons_of(kGamesPlaces);
constexpr auto kSavesButtons = buttons_of(kSavesPlaces);
constexpr auto kPlacesButtons = buttons_of(kPlacesPlaces);
constexpr auto kFoldersButtons = buttons_of(kFoldersPlaces);

std::span<const ButtonPlace> places_of(LoadPage page) noexcept {
    switch (page) {
        case LoadPage::games:
            return kGamesPlaces;
        case LoadPage::saves:
            return kSavesPlaces;
        case LoadPage::places:
            return kPlacesPlaces;
        case LoadPage::folders:
            return kFoldersPlaces;
    }
    return {};
}

// A playthrough: the small map, at its right the name and the lines.
constexpr render::Size kMap{100, 80};
constexpr std::int32_t kMapDown = 9, kTitleDown = 7, kLinesDown = 24, kLinePitch = 14;

// The second line of a save and the tags: the small letters of the original's list.
constexpr TextLook kSmall{.font = 1, .shade = {15, 5, 0}, .body = {52, 28, 0}, .hspace = 1};
constexpr TextLook kSmallLit{.font = 1, .shade = {18, 9, 2}, .body = {63, 46, 18}, .hspace = 1};
constexpr TextLook kLit{.font = 2,
                        .shade = {18, 9, 2},
                        .body = {63, 50, 24},
                        .outline = 4,
                        .shade_outline = formats::Vga6{18, 9, 2},
                        .hspace = 1};

// A small folder, drawn with the colours of the letters.
void draw_folder_sign(NativePainter& painter, render::Point at) {
    render::Framebuffer8& s = painter.surface().pixels();
    const std::uint8_t body = painter.colour(kLabel.body);
    s.fill_rect({at.x + 1, at.y, 4, 1}, body);
    s.fill_rect({at.x, at.y + 1, 6, 1}, body);
    s.fill_rect({at.x, at.y + 2, 11, 7}, body);
    s.fill_rect({at.x + 1, at.y + 3, 9, 1}, painter.colour(kLabel.shade));
}

}  // namespace

namespace save_rows {

render::Rect scroll_rect() noexcept {
    const render::Rect list = kLoadPanel.list();
    return {list.x + list.w - kScrollRight, list.y + 2, kScrollBarWidth, kListHeight - 4};
}

// Below the list: the path, of which the end is shown when it is too long, and the note.
void draw_note(NativePainter& painter, std::string_view path, std::string_view note, bool list_empty) {
    const render::Rect list = kLoadPanel.list();
    const std::int32_t room = list.w - 2 * kTextLeft;
    render::Point at{list.x + kTextLeft, list.y + kNoteDown};
    if (!path.empty()) {
        painter.text(kLabel, at, tail_fitting(painter, kLabel, std::string{path}, room));
        at.y += kNotePitch;
    }
    const LoadNote out = load_note(painter, !path.empty(), list_empty, note);
    if (out.in_list) {
        at.y = list.y + kNoteInList;
    }
    for (const std::string& line : out.lines) {
        painter.line(kHint, at, line);
        at.y += kNotePitch;
    }
}

char key_of(std::span<const Bilingual> words, std::size_t which, Language language) noexcept {
    std::uint32_t taken = 0;  // a bit for each letter
    for (std::size_t w = 0; w < words.size(); ++w) {
        for (const char c : words[w].in(language)) {
            const char small = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
            if (small >= 'a' && small <= 'z' && (taken >> (small - 'a') & 1U) == 0) {
                if (w == which) {
                    return small;
                }
                taken |= 1U << (small - 'a');
                break;
            }
        }
    }
    return 0;
}

render::Point name_at(std::size_t visible_row) noexcept {
    return {kLoadPanel.list().x + kTextLeft, load_row_rect(LoadPage::saves, visible_row).y + kNameDown};
}

void draw_save(NativePainter& painter, const LoadArt& art, std::size_t visible_row, const LoadLine& line, bool dark,
               bool named) {
    const render::Rect list = kLoadPanel.list();
    const std::int32_t left = list.x + kTextLeft, right = list.x + list.w - kTextRight;
    const std::int32_t y = load_row_rect(LoadPage::saves, visible_row).y;
    const bool empty = line.row.state == SaveRow::State::empty;
    const TextLook& name = line.bright && !dark ? kLit : dark || empty ? kDim : kLabel;
    const TextLook& small = line.bright && !dark ? kSmallLit : kSmall;
    const std::string& words = empty ? art.empty_line : line.row.name;
    constexpr std::int32_t kGap = 8;
    const std::int32_t room = right - left - painter.line_width(name, words) - kGap;
    if (named) {
        painter.line(name, {left, y + kNameDown}, words);
    }
    if (room > 0) {
        painter.text(small, {right, y + kNameDown + 2}, shortened(painter, small, line.tag, room), TextPlace::right);
    }
    if (empty) {
        return;
    }
    if (named) {
        painter.line(small, {left, y + kLineDown}, line.row.stardate);
        painter.line(small, {left + kDateRight, y + kLineDown}, line.row.date);
    }
    const PixelImage& icon = art.icons.at(std::min<std::size_t>(line.row.icon, art.icons.size() - 1));
    painter.image(icon, {right - icon.size.w, y + kLineDown - 2});
}

// The small map of a playthrough: its stars in their colours, a frame round those with an own colony.
// The chosen one has a bright border.
void draw_small_map(NativePainter& painter, render::Rect box, const std::vector<LoadGame::Star>& stars, bool chosen) {
    // Blue, white, yellow, orange, red, brown, black hole.
    constexpr std::array<formats::Vga6, 7> kStars{
        {{24, 36, 63}, {58, 58, 60}, {63, 58, 20}, {63, 38, 8}, {60, 14, 10}, {36, 24, 14}, {22, 18, 30}}};
    render::Framebuffer8& s = painter.surface().pixels();
    s.fill_rect(box, painter.colour(chosen ? kLabel.body : formats::Vga6{22, 22, 25}));
    s.fill_rect({box.x + 1, box.y + 1, box.w - 2, box.h - 2}, painter.colour({0, 0, 0}));
    const auto [left, right] = std::ranges::minmax(stars, {}, &LoadGame::Star::x);
    const auto [top, bottom] = std::ranges::minmax(stars, {}, &LoadGame::Star::y);
    // One scale for both directions, the galaxy in the middle.
    constexpr std::int32_t kEdge = 6;
    const std::int32_t wide = std::max(right.x - left.x, 1), high = std::max(bottom.y - top.y, 1);
    const std::int32_t room_w = box.w - 2 * kEdge, room_h = box.h - 2 * kEdge;
    const bool by_width = wide * room_h > high * room_w;
    const std::int32_t of = by_width ? room_w : room_h, per = by_width ? wide : high;
    const render::Point corner{box.x + (box.w - wide * of / per) / 2, box.y + (box.h - high * of / per) / 2};
    const auto at = [&](const LoadGame::Star& star) {
        return render::Point{corner.x + (star.x - left.x) * of / per, corner.y + (star.y - top.y) * of / per};
    };
    for (const LoadGame::Star& star : stars) {
        if (star.own) {
            const render::Point p = at(star);
            s.fill_rect({p.x - 2, p.y - 2, 6, 6}, painter.colour({12, 50, 16}));
            s.fill_rect({p.x - 1, p.y - 1, 4, 4}, painter.colour({0, 0, 0}));
        }
    }
    for (const LoadGame::Star& star : stars) {
        const render::Point p = at(star);
        s.fill_rect({p.x, p.y, 2, 2}, painter.colour(kStars.at(std::min<std::size_t>(star.colour, kStars.size() - 1))));
    }
}

void draw_field(NativePainter& painter, render::Rect box) {
    render::Framebuffer8& s = painter.surface().pixels();
    s.fill_rect(box, painter.colour({20, 20, 23}));
    s.fill_rect({box.x + 1, box.y + 1, box.w - 2, box.h - 2}, painter.colour({0, 3, 4}));
}

void light_line(NativePainter& painter, const render::Rect& line) {
    MarkFields fields;
    fields.light = MarkLight::orange;
    fields.places = {line};
    fields.lit_rows = {line};
    draw_field_mark(painter.surface(), fields, line);
    constexpr std::int32_t kEdge = 3;
    painter.surface().pixels().fill_rect({line.x, line.y, kEdge, line.h}, painter.colour(kLit.body));
}

const TextLook& lit_name() noexcept {
    return kLit;
}

void draw_rules(NativePainter& painter, const MetalArt& art, LoadPage page) {
    const LoadRows rows = load_rows(page);
    const std::int32_t top = kLoadPanel.list().y;
    for (std::int32_t n = 1; page != LoadPage::folders && n < static_cast<std::int32_t>(rows.visible); ++n) {
        draw_metal_rule(painter, art, kLoadPanel, top + n * rows.pitch - 2);
    }
    draw_metal_rule(painter, art, kLoadPanel, top + kListHeight - 1);
}

}  // namespace save_rows

LoadNote load_note(const NativePainter& painter, bool path_shown, bool list_empty, std::string_view note) {
    LoadNote out{.lines = painter.wrap(kHint, note, kLoadPanel.list().w - 2 * kTextLeft)};
    const std::size_t most = path_shown ? 1 : 2;
    if (out.lines.size() > most) {
        if (list_empty) {
            out.in_list = true;
        } else {
            out.lines.resize(most);
        }
    }
    return out;
}

Expected<std::shared_ptr<const LoadArt>, std::string> load_load_art(Assets& assets) {
    auto metal = load_metal_art(assets);
    if (!metal) {
        return Unexpected<std::string>{metal.error()};
    }
    auto art = std::make_shared<LoadArt>();
    art->metal = std::move(*metal);
    for (std::size_t i = 0; i < kIconEntry.size(); ++i) {
        const auto icon = assets.sprite(kArchive, kIconEntry.at(i), 0);
        if (!icon) {
            return Unexpected<std::string>{icon.error()};
        }
        art->icons.at(i) = to_pixels(**icon);
    }
    if (const auto strings = assets.h_strings()) {
        if (const auto text = (*strings)->at(kEmptySlotString)) {
            art->empty_line = std::string{*text};
        }
    }
    return std::shared_ptr<const LoadArt>{std::move(art)};
}

LoadRows load_rows(LoadPage page) noexcept {
    switch (page) {
        case LoadPage::games:
            return {.pitch = 103, .visible = 3};
        case LoadPage::saves:
            return {.pitch = 31, .visible = 10};
        case LoadPage::places:
            return {.pitch = 62, .visible = 5};
        case LoadPage::folders:
            return {.pitch = 17, .visible = 18};
    }
    return {};
}

render::Rect load_row_rect(LoadPage page, std::size_t visible_row) noexcept {
    const render::Rect list = kLoadPanel.list();
    const std::int32_t pitch = load_rows(page).pitch;
    const std::int32_t rule = page == LoadPage::folders ? 0 : kRuleHeight;  // the bar between two entries
    return {list.x, list.y + 1 + static_cast<std::int32_t>(visible_row) * pitch, list.w - kScrollRight - 2,
            pitch - rule};
}

render::Rect load_name_rect(std::size_t visible_row) noexcept {
    const render::Rect list = kLoadPanel.list(), row = load_row_rect(LoadPage::games, visible_row);
    const std::int32_t left = list.x + kTextLeft + kMap.w + 10;
    return {left, row.y + kTitleDown, list.x + list.w - kTextRight - left, kLinesDown - kTitleDown};
}

std::span<const LoadButton> load_buttons(LoadPage page) noexcept {
    switch (page) {
        case LoadPage::games:
            return kGamesButtons;
        case LoadPage::saves:
            return kSavesButtons;
        case LoadPage::places:
            return kPlacesButtons;
        case LoadPage::folders:
            return kFoldersButtons;
    }
    return {};
}

MetalPanel load_panel(LoadPage page) noexcept {
    MetalPanel out = kLoadPanel;
    out.rows = page == LoadPage::games || page == LoadPage::saves ? kLoadPanel.rows : 1;
    return out;
}

render::Rect load_button_rect(LoadPage page, LoadButton button) noexcept {
    for (const ButtonPlace& place : places_of(page)) {
        if (place.button == button) {
            return kLoadPanel.button(place.left + place.width / 2, place.width, place.row);
        }
    }
    return {};
}

render::Rect load_slot_field() noexcept {
    return load_button_rect(LoadPage::games, LoadButton::rename);
}

LoadScreen::LoadScreen(std::shared_ptr<const LoadArt> art, std::unique_ptr<LoadHost> host, Language language)
    : art_(std::move(art)),
      host_(std::move(host)),
      language_(language),
      scroller_(scroll_rect(), load_rows(LoadPage::saves).visible),
      buttons_(std::vector<render::Rect>{}) {
    open(host_->first_page());
}

// ---- pages --------------------------------------------------------------------------------------------------------

void LoadScreen::open(LoadPage page) {
    OPENMOO2_LOG_DEBUG("ui", "load page: page {}", static_cast<int>(page));
    page_ = page;
    host_->give_up_question();
    deleting_ = false;
    naming_.reset();
    set_buttons();
    through_games_ = through_games_ || page == LoadPage::games;
    forget_mark();
    scroller_.let_go();
    clicked_here_ = false;
    pointed_.reset();
    mark_before_.reset();
    clicked_.reset();
    scroller_.set_place(scroll_rect(), load_rows(page).visible);
    scroller_.scroll_to(0);
    refresh();
    if (const auto bright = bright_line(); bright && page == LoadPage::saves) {
        scroller_.show(*bright);
    }
    if (page == LoadPage::games && !games_.games.empty()) {
        chosen_ = std::min(chosen_, games_.games.size() - 1);  // coming back: the one he was in
        scroller_.show(chosen_);
    }
}

// What the host knows now; the lines in sight stay.
void LoadScreen::refresh() {
    switch (page_) {
        case LoadPage::games:
            games_ = host_->games();
            light_taken();
            if (!owes_taken_ && !games_.games.empty()) {
                chosen_ = std::min(chosen_, games_.games.size() - 1);  // the last one was deleted
            }
            break;
        case LoadPage::saves:
            saves_ = host_->saves();
            break;
        case LoadPage::places:
            places_ = host_->places();
            break;
        case LoadPage::folders:
            folder_ = host_->folder();
            break;
    }
    if (page_ == LoadPage::saves && saves_.gone && through_games_) {
        chosen_ = 0;  // never a page of empty slots without a word (#2095)
        owes_taken_ = false;
        open(LoadPage::games);
        return;
    }
    scroller_.set_total(line_count());
    const bool free = !deleting_ && !naming_;
    enable(LoadButton::load, free && (page_ == LoadPage::games ? !games_.games.empty() : bright_line().has_value()));
    enable(LoadButton::folder, free);
    enable(LoadButton::open, folder_.can_take);
    enable(LoadButton::up, folder_.has_parent);
    const bool any = page_ == LoadPage::games ? chosen_ < games_.games.size() && games_.games[chosen_].can_go
                                              : std::ranges::any_of(saves_.lines, &LoadLine::can_go);
    enable(LoadButton::remove, any && !naming_);
    enable(LoadButton::rename, any);
    if (deleting_ && !any) {
        choose_to_delete(false);
    }
}

// The buttons of the page that opens; none is held.
void LoadScreen::set_buttons() {
    std::vector<render::Rect> places;
    for (const LoadButton button : load_buttons(page_)) {
        places.push_back(load_button_rect(page_, button));
    }
    buttons_ = ButtonRow{std::move(places)};
}

void LoadScreen::enable(LoadButton button, bool on) {
    const auto row = load_buttons(page_);
    if (const auto at = std::ranges::find(row, button); at != row.end()) {
        buttons_.enable(static_cast<std::size_t>(at - row.begin()), on);
    }
}

// DELETE on the page of the saves: a click there loads, so what shall go is clicked after it.
void LoadScreen::choose_to_delete(bool on) {
    OPENMOO2_LOG_DEBUG("ui", "load page: a save to delete is chosen: {}", on);
    deleting_ = on;
    forget_mark();
    refresh();
}

// RENAME: the first line of the chosen playthrough becomes a field. The list stands still meanwhile.
void LoadScreen::start_naming() {
    if (chosen_ >= games_.games.size()) {
        return;
    }
    host_->give_up_question();
    scroller_.show(chosen_);
    scroller_.let_go();
    naming_ = Naming{.text = games_.games[chosen_].name};
    forget_mark();
    refresh();
    OPENMOO2_LOG_DEBUG("ui", "load page: the name of playthrough {} is typed", chosen_);
}

Transition LoadScreen::end_naming(bool keep) {
    const std::string text = std::exchange(naming_, std::nullopt)->text;
    forget_mark();
    Transition out =
        keep && text != games_.games.at(chosen_).name ? host_->rename_game(chosen_, text) : Transition::stay();
    refresh();
    return out;
}

render::Rect LoadScreen::name_field() const {
    const render::Rect line = load_name_rect(chosen_ - std::min(chosen_, scroller_.first()));
    return FieldPlace{{line.x, line.y}, line.w - 4}.field();
}

// True when the event was the field's.
bool LoadScreen::edit_name(const InputEvent& e) {
    const render::Rect line = load_name_rect(chosen_ - std::min(chosen_, scroller_.first()));
    const TextWidth width = look_width(art_ && art_->metal ? art_->metal->fonts.get() : nullptr, kLit);
    if (e.type == InputEvent::Type::key_down) {
        TextRule rule = title_rule(text_tools(), kLoadNameLetters);
        // The whole name has room in its line, so nobody sees half of it later.
        rule.room = [letters = rule.room, width, room = line.w](const std::string& text, std::size_t at,
                                                                std::string_view sign) {
            return letters(text, at, sign) && width(std::string{text}.insert(at, sign)) <= room;
        };
        return naming_->edit.key(naming_->text, e, rule, text_tools()) != TextEdit::Did::nothing;
    }
    const FieldPlace place{{line.x, line.y}, line.w - 4};
    return naming_->edit.mouse(e, place.field(), naming_->text, [&](render::Point at) {
        return typed_line_at(place, naming_->text, naming_->edit, width, at);
    });
}

// After the host was asked to delete: with or without a box, what it shows may be another thing now.
Transition LoadScreen::asked(Transition box) {
    choose_to_delete(false);
    return box;
}

// The playthrough he was in is bright again, as soon as the host knows where it stands now.
void LoadScreen::light_taken() {
    if (!owes_taken_) {
        return;
    }
    if (const auto taken = host_->taken_game(); taken && *taken < games_.games.size()) {
        owes_taken_ = false;
        chosen_ = *taken;
        scroller_.set_total(games_.games.size());
        scroller_.show(chosen_);
    }
}

std::size_t LoadScreen::line_count() const noexcept {
    switch (page_) {
        case LoadPage::games:
            return games_.games.size();
        case LoadPage::saves:
            return saves_.lines.size();
        case LoadPage::places:
            return places_.size();
        case LoadPage::folders:
            return folder_.lines.size();
    }
    return 0;
}

// The line of the saves that is lit: by the mark of the keys when there is one, else under the pointer.
std::optional<std::size_t> LoadScreen::lit_line() const noexcept {
    const std::size_t lines = saves_.lines.size();
    if (const auto mark = marked_name()) {
        return *mark >= 0 && static_cast<std::size_t>(*mark) < lines ? std::optional{static_cast<std::size_t>(*mark)}
                                                                     : std::nullopt;  // it stands on a button
    }
    return pointed_ && *pointed_ < lines ? pointed_ : std::nullopt;
}

std::optional<std::size_t> LoadScreen::meant_line() const noexcept {
    const auto lit = lit_line();
    return lit ? lit : bright_line();
}

// The playthrough the keys have gone to is the chosen one. Before everything else that may act on it: an arrow and the
// next key can come within one tick.
void LoadScreen::follow_mark() {
    if (marked_name() == mark_before_) {
        return;
    }
    mark_before_ = marked_name();
    if (page_ != LoadPage::games || naming_ || !mark_before_ || *mark_before_ < 0 ||
        static_cast<std::size_t>(*mark_before_) >= games_.games.size()) {
        return;
    }
    owes_taken_ = false;  // he has chosen
    clicked_.reset();
    if (const auto marked = static_cast<std::size_t>(*mark_before_); marked != chosen_) {
        chosen_ = marked;
        refresh();
    }
}

std::optional<std::size_t> LoadScreen::bright_line() const noexcept {
    const auto found = std::ranges::find(saves_.lines, true, &LoadLine::bright);
    return found == saves_.lines.end() ? std::nullopt
                                       : std::optional{static_cast<std::size_t>(found - saves_.lines.begin())};
}

Transition LoadScreen::tick() {
    follow_mark();
    if (host_->changed()) {
        refresh();  // never another page: the player may be about to click. One exception: a lost playthrough (#2095)
    }
    return host_->due();
}

// ---- input --------------------------------------------------------------------------------------------------------

// CANCEL, Escape and the right button: one page back.
Transition LoadScreen::back() {
    if (naming_) {
        return end_naming(false);
    }
    if (deleting_) {
        choose_to_delete(false);
        return Transition::stay();
    }
    if (page_ == LoadPage::games || (page_ == LoadPage::saves && !through_games_)) {
        return Transition::pop();
    }
    const bool from_saves = page_ == LoadPage::saves;
    open(from_saves ? LoadPage::games : page_ == LoadPage::folders ? LoadPage::places : before_places_);
    owes_taken_ = owes_taken_ || from_saves;
    light_taken();
    return Transition::stay();
}

Transition LoadScreen::load(std::size_t line) {
    Transition next = host_->load(line);
    // A box over the list, or none could be made: the running game may be saved already (#1605), the file gone (#2095).
    if (next.kind == Transition::Kind::push || next.kind == Transition::Kind::stay) {
        refresh();
    }
    return next;
}

Transition LoadScreen::press(LoadButton button) {
    const auto row = load_buttons(page_);
    const auto at = std::ranges::find(row, button);
    if (at == row.end() || !buttons_.enabled(static_cast<std::size_t>(at - row.begin()))) {
        return Transition::stay();
    }
    switch (button) {
        case LoadButton::load:
            if (page_ == LoadPage::games) {
                open_game();
            } else if (const auto meant = meant_line()) {
                return load(*meant);
            }
            break;
        case LoadButton::rename:
            if (naming_) {
                return end_naming(true);
            }
            start_naming();
            break;
        case LoadButton::remove:
            if (page_ == LoadPage::games) {
                return host_->delete_game(chosen_);
            }
            choose_to_delete(!deleting_);
            break;
        case LoadButton::folder:
            before_places_ = page_;
            open(LoadPage::places);
            break;
        case LoadButton::cancel:
            return back();
        case LoadButton::open:
            host_->take_folder();
            chosen_ = 0;
            owes_taken_ = false;  // another place
            through_games_ = false;
            open(host_->first_page());
            break;
        case LoadButton::up:
            host_->leave_folder();
            open(LoadPage::folders);
            break;
    }
    return Transition::stay();
}

Transition LoadScreen::click_row(std::size_t line) {
    switch (page_) {
        case LoadPage::games:
            break;  // click_game
        case LoadPage::saves:
            if (deleting_) {
                return saves_.lines[line].can_go ? asked(host_->delete_save(line)) : Transition::stay();
            }
            return load(line);
        case LoadPage::places:
            if (const LoadPage next = host_->take_place(line); next == LoadPage::folders) {
                open(next);
            } else {
                chosen_ = 0;
                owes_taken_ = false;  // another place
                through_games_ = false;
                open(next);
            }
            break;
        case LoadPage::folders:
            if (folder_.lines[line].kind == FolderLine::Kind::save) {
                return press(LoadButton::open);  // the player has found what he was looking for
            }
            host_->enter_folder(line);
            open(LoadPage::folders);
            break;
    }
    return Transition::stay();
}

// A click chooses a playthrough; the second one of a double click opens it, and so does a press by keys, for its mark
// has chosen already.
Transition LoadScreen::click_game(std::size_t game, const InputEvent& event) {
    const bool again = event.clicks > 1 && clicked_ == game;
    chosen_ = game;
    owes_taken_ = false;  // he has chosen
    clicked_ = game;
    refresh();  // what the buttons may do with it
    if (again || event.by_mark) {
        open_game();
    }
    return Transition::stay();
}

void LoadScreen::open_game() {
    owes_taken_ = false;
    host_->take_game(chosen_);
    open(LoadPage::saves);
}

std::optional<std::size_t> LoadScreen::row_at(render::Point at) const noexcept {
    for (std::size_t v = 0; v < scroller_.visible(); ++v) {
        const std::size_t line = scroller_.first() + v;
        if (line < line_count() && load_row_rect(page_, v).contains(at)) {
            return line;
        }
    }
    return std::nullopt;
}

Bilingual LoadScreen::word_of(LoadButton button) const noexcept {
    switch (button) {
        case LoadButton::load:
            return {"Load", "Laden"};
        case LoadButton::rename:
            return naming_ ? Bilingual{"Done", "Fertig"} : Bilingual{"Rename", "Umbenennen"};
        case LoadButton::remove:
            return {"Delete", "Löschen"};
        case LoadButton::folder:
            return {"Folder", "Ordner"};
        case LoadButton::cancel:
            return {"Cancel", "Abbrechen"};
        case LoadButton::open:
            return {"Open", "Wählen"};
        case LoadButton::up:
            return {"Up", "Höher"};
    }
    return {};
}

char LoadScreen::key_of(LoadButton button) const noexcept {
    // The old ones keep their first letter: LADEN is L, so LÖSCHEN is S.
    static constexpr std::array kOrder{LoadButton::load,   LoadButton::open,   LoadButton::up,    LoadButton::folder,
                                       LoadButton::cancel, LoadButton::rename, LoadButton::remove};
    const auto row = load_buttons(page_);
    std::vector<Bilingual> words;
    std::size_t which = 0;
    for (const LoadButton b : kOrder) {
        if (std::ranges::find(row, b) != row.end()) {
            which = b == button ? words.size() : which;
            words.push_back(word_of(b));
        }
    }
    return save_rows::key_of(words, which, language_);
}

// The mark has the arrows, Enter and the page keys; here are the letters of the buttons, Escape and Backspace.
Transition LoadScreen::key(const InputEvent& e) {
    if (e.key == Key::escape) {
        return back();
    }
    if (naming_) {
        if (e.key == Key::enter) {
            return end_naming(true);
        }
        (void)edit_name(e);
        return Transition::stay();
    }
    if (e.key == Key::backspace && page_ == LoadPage::folders) {
        return press(LoadButton::up);
    }
    if (e.repeat) {
        return Transition::stay();  // a key that is held asks nothing twice
    }
    if (e.key == Key::del) {
        // On a save that is lit the key asks about that one at once; the button has the light itself.
        const auto lit = page_ == LoadPage::saves && !deleting_ ? lit_line() : std::nullopt;
        return lit && saves_.lines[*lit].can_go ? asked(host_->delete_save(*lit)) : press(LoadButton::remove);
    }
    if (e.key == Key::function && e.number == 2) {
        return press(LoadButton::rename);
    }
    if (e.key == Key::character && !e.ctrl && !e.alt && e.character != 0) {
        for (const LoadButton b : load_buttons(page_)) {
            if (e.character == key_of(b)) {
                return press(b);
            }
        }
    }
    return Transition::stay();
}

Transition LoadScreen::handle(const InputEvent& e) {
    follow_mark();
    if (e.type == InputEvent::Type::key_down) {
        return key(e);
    }
    // The pointer takes over from the keys, which begin anew at the line that is meant then. The stack sends such a
    // movement before every click that follows keys.
    if (!e.by_mark) {
        pointed_ = row_at(e.pos);
        if (marked_name() && e.type == InputEvent::Type::mouse_move) {
            forget_mark();
            mark_before_.reset();
        }
    }
    const bool down = e.type == InputEvent::Type::mouse_down;
    const bool second = down && e.button == MouseButton::left && e.clicks > 1 && !clicked_here_;
    clicked_here_ = clicked_here_ || down;
    if (second) {
        OPENMOO2_LOG_DEBUG("ui", "load page: the second half of a double click on the page before");
        return Transition::stay();
    }
    const bool button_held = buttons_.active();
    if (const auto clicked = buttons_.handle(e)) {
        return press(load_buttons(page_)[*clicked]);
    }
    if (naming_) {
        if (button_held || buttons_.active() || edit_name(e) || !down) {
            return Transition::stay();
        }
        if (e.button == MouseButton::right) {
            return back();
        }
        // A click beside the field ends the typing, and no more.
        return e.button == MouseButton::left ? end_naming(true) : Transition::stay();
    }
    if (button_held || buttons_.active() || scroller_.handle(e) || !down) {
        return Transition::stay();
    }
    if (e.button == MouseButton::right) {
        return back();
    }
    const auto row = e.button == MouseButton::left ? row_at(e.pos) : std::nullopt;
    if (row && page_ == LoadPage::games) {
        return click_game(*row, e);
    }
    return row ? click_row(*row) : Transition::stay();
}

void LoadScreen::press_lost() {
    scroller_.let_go();
    buttons_.let_go();
    other_opens();
}

void LoadScreen::other_opens() {
    if (naming_) {
        naming_->edit.end_drag();
    }
}

ClickSound LoadScreen::click_sound(render::Point at) const {
    if (const auto b = buttons_.at(at)) {
        return buttons_.enabled(*b) ? ClickSound::button : ClickSound::none;
    }
    if (naming_) {
        return ClickSound::field;
    }
    return row_at(at) || (scroller_.scrolls() && scroller_.bar().contains(at)) ? ClickSound::field : ClickSound::none;
}

MarkFields LoadScreen::mark_fields() const {
    MarkFields out;
    if (naming_) {  // the keys are the field's
        return out;
    }
    out.light = MarkLight::orange;
    for (std::size_t v = 0; v < scroller_.visible() && scroller_.first() + v < line_count(); ++v) {
        const std::size_t line = scroller_.first() + v;
        const render::Rect row = load_row_rect(page_, v);
        if (page_ == LoadPage::games ? line == chosen_ : page_ == LoadPage::saves && line == meant_line()) {
            out.first = out.places.size();
        }
        out.add(row, static_cast<std::int64_t>(line));
        out.lit_rows.push_back(metal_line(kLoadPanel, row, &scroller_));
    }
    if (!out.places.empty()) {
        const render::Rect top = load_row_rect(page_, 0);
        const LoadRows rows = load_rows(page_);
        out.lines = static_cast<std::int32_t>(rows.visible);
        out.list = render::Rect{top.x, top.y, top.w, out.lines * rows.pitch};
    }
    for (std::size_t b = 0; b < buttons_.count(); ++b) {
        if (buttons_.enabled(b)) {
            out.add_button(buttons_.rect(b));
        }
    }
    return out;
}

std::int32_t LoadScreen::scroll_list(std::int32_t lines) {
    if (naming_) {
        return 0;
    }
    const auto before = static_cast<std::int32_t>(scroller_.first());
    scroller_.scroll_by(lines);
    return static_cast<std::int32_t>(scroller_.first()) - before;
}

bool LoadScreen::show_entry(std::int64_t name) {
    if (name < 0 || static_cast<std::size_t>(name) >= line_count()) {
        return false;
    }
    scroller_.show(static_cast<std::size_t>(name));
    return true;
}

// ---- drawing ------------------------------------------------------------------------------------------------------

void LoadScreen::draw_games(NativePainter& painter) const {
    const render::Rect list = kLoadPanel.list();
    const std::int32_t left = list.x + kTextLeft + kMap.w + 10, right = list.x + list.w - kTextRight;
    const bool empty = games_.games.empty();
    const bool note_in_list = load_note(painter, false, empty, games_.note).in_list;
    // Cut at the edge: a ruler and a campaign can have long names.
    const auto cut = [&painter](const TextLook& look, std::string text, std::int32_t room) {
        while (!text.empty() && painter.line_width(look, text) > room) {
            text.pop_back();
        }
        return text;
    };
    for (std::size_t v = 0; v < scroller_.visible(); ++v) {
        const std::int32_t y = load_row_rect(page_, v).y;
        const std::size_t i = scroller_.first() + v;
        if (i >= games_.games.size()) {
            if (!note_in_list) {
                painter.line(kDim, {list.x + kTextLeft, y + kTitleDown}, art_->empty_line);
            }
            continue;
        }
        const LoadGame& game = games_.games[i];
        const TextLook& look = i == chosen_ ? kLit : kLabel;
        const TextLook& small = i == chosen_ ? kSmallLit : kSmall;
        if (!game.stars.empty()) {
            save_rows::draw_small_map(painter, {list.x + kTextLeft, y + kMapDown, kMap.w, kMap.h}, game.stars,
                                      i == chosen_);
        }
        if (naming_ && i == chosen_) {
            const render::Rect line = load_name_rect(v);
            save_rows::draw_field(painter, {line.x - 4, line.y - 4, line.w + 3, 17});
            draw_typed_line(painter, look, {{line.x, line.y}, line.w - 4}, naming_->text, naming_->edit);
        } else {
            painter.line(look, {left, y + kTitleDown}, cut(look, game.title, right - left));
        }
        for (std::size_t n = 0; n < game.lines.size(); ++n) {
            painter.line(small, {left, y + kLinesDown + static_cast<std::int32_t>(n) * kLinePitch},
                         cut(small, game.lines[n], right - left));
        }
    }
    constexpr Bilingual kNaming{"Enter accepts the name. Esc cancels.", "Enter übernimmt den Namen. Esc bricht ab."};
    draw_note(painter, {}, naming_ ? kNaming.in(language_) : std::string_view{games_.note}, empty);
}

void LoadScreen::draw_saves(NativePainter& painter) const {
    const bool empty = saves_.lines.empty();
    const bool note_in_list = load_note(painter, false, empty, saves_.note).in_list;
    for (std::size_t v = 0; v < scroller_.visible(); ++v) {
        const std::size_t i = scroller_.first() + v;
        if (i >= saves_.lines.size()) {
            if (!note_in_list) {
                painter.line(kDim, save_rows::name_at(v), art_->empty_line);
            }
            continue;
        }
        if (!marked_name() && pointed_ == i) {
            save_rows::light_line(painter, metal_line(kLoadPanel, load_row_rect(page_, v), &scroller_));
        }
        LoadLine line = saves_.lines[i];
        line.bright = line.bright && !deleting_;
        save_rows::draw_save(painter, *art_, v, line, deleting_ && !line.can_go);
    }
    constexpr Bilingual kWhich{"Choose a save to delete. Esc cancels.",
                               "Wähle den Spielstand zum Löschen. Esc bricht ab."};
    draw_note(painter, deleting_ ? std::string_view{} : saves_.path, deleting_ ? kWhich.in(language_) : saves_.note,
              empty);
}

void LoadScreen::draw_places(NativePainter& painter) const {
    const render::Rect list = kLoadPanel.list();
    constexpr std::int32_t kAboutDown = 25, kAboutPitch = 13;
    const std::int32_t left = list.x + kTextLeft, room = list.w - kTextLeft - kTextRight;
    for (std::size_t v = 0; v < scroller_.visible() && scroller_.first() + v < places_.size(); ++v) {
        const LoadPlace& place = places_[scroller_.first() + v];
        const std::int32_t y = load_row_rect(page_, v).y;
        painter.text(kLabel, {left, y + kTitleDown}, shortened(painter, kLabel, place.title, room));
        const auto lines = painter.wrap(kSmall, place.about, room);
        for (std::size_t i = 0; i < lines.size() && i < 2; ++i) {
            painter.line(kSmall, {left, y + kAboutDown + static_cast<std::int32_t>(i) * kAboutPitch}, lines[i]);
        }
    }
    constexpr Bilingual kNote{"Where should the saved games come from? Nothing is changed there.",
                              "Woher sollen die Spielstände kommen? Dort wird nichts verändert."};
    draw_note(painter, {}, kNote.in(language_));
}

void LoadScreen::draw_folder(NativePainter& painter) const {
    const render::Rect list = kLoadPanel.list();
    constexpr std::int32_t kTextDown = 4;
    const std::int32_t left = list.x + kFolderTextLeft, room = list.w - kFolderTextLeft - kTextRight;
    for (std::size_t v = 0; v < scroller_.visible() && scroller_.first() + v < folder_.lines.size(); ++v) {
        const FolderLine& line = folder_.lines[scroller_.first() + v];
        const std::int32_t y = load_row_rect(page_, v).y;
        const bool folder = line.kind == FolderLine::Kind::folder;
        if (folder) {
            draw_folder_sign(painter, {list.x + kTextLeft, y + kTextDown + 1});
        }
        const TextLook& look = folder ? kLabel : kDim;
        painter.text(look, {left, y + kTextDown}, shortened(painter, look, line.name, room));
    }
    constexpr Bilingual kComputer{"This computer", "Dieser Computer"};
    draw_note(painter, folder_.path.empty() ? kComputer.in(language_) : std::string_view{folder_.path}, folder_.note,
              folder_.lines.empty());
}

void LoadScreen::draw(Surface& surface) {
    if (!art_ || !art_->metal) {
        return;
    }
    surface.clear_clip();
    const MetalArt& art = *art_->metal;
    NativePainter painter(surface, art.palette, art.fonts.get());
    constexpr Bilingual kGames{"Select Playthrough", "Partie wählen"}, kPlaces{"Folder", "Ordner"},
        kFolders{"Choose folder", "Ordner wählen"};
    draw_metal_panel(painter, art, load_panel(page_),
                     page_ == LoadPage::games    ? kGames.in(language_)
                     : page_ == LoadPage::saves  ? std::string_view{saves_.title}
                     : page_ == LoadPage::places ? kPlaces.in(language_)
                                                 : kFolders.in(language_),
                     0);
    // A long note in an empty list has no bars through its lines.
    const bool noted =
        (page_ == LoadPage::saves && saves_.lines.empty() && load_note(painter, false, true, saves_.note).in_list) ||
        (page_ == LoadPage::games && games_.games.empty() && load_note(painter, false, true, games_.note).in_list);
    save_rows::draw_rules(painter, art, noted ? LoadPage::folders : page_);
    switch (page_) {
        case LoadPage::games:
            draw_games(painter);
            break;
        case LoadPage::saves:
            draw_saves(painter);
            break;
        case LoadPage::places:
            draw_places(painter);
            break;
        case LoadPage::folders:
            draw_folder(painter);
            break;
    }
    draw_scroll_bar(surface, art.scroll, scroller_);
    if (page_ == LoadPage::saves) {
        const auto meant = meant_line();
        draw_socket_field(painter, art, load_slot_field(), meant ? saves_.lines[*meant].tag : std::string{});
    }
    const auto row = load_buttons(page_);
    for (std::size_t b = 0; b < row.size(); ++b) {
        draw_socket(painter, art, buttons_.rect(b));
        // DELETE stays down while the save is chosen.
        const bool down = buttons_.held() == b || (deleting_ && row[b] == LoadButton::remove);
        draw_button(painter, art.button, buttons_.rect(b), word_of(row[b]).in(language_), down, buttons_.enabled(b));
    }
}

}  // namespace openmoo2::ui
