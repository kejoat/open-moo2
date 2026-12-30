// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/battle_dialogs.hpp"

#include <algorithm>
#include <format>
#include <string_view>
#include <utility>

#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/battle_access.hpp"
#include "openmoo2/ui/empire_look.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/picture_remap.hpp"

namespace openmoo2::ui {
namespace {

using sim::BombingState;
using sim::ColonyPopupButton;
using sim::MindControlRefusal;
using SpritePtr = std::shared_ptr<const render::Sprite>;

constexpr std::string_view kPopups = "MAINPUPS.LBX";
constexpr std::string_view kColonyIcons = "COLONY2.LBX";
constexpr std::string_view kRaceIcons = "RACEICON.LBX";
constexpr std::string_view kPlanets = "CMBTPLNT.LBX";
constexpr std::size_t kBoxEntry = 0x4E;
constexpr std::size_t kExplosionEntry = 0x3D;
constexpr std::size_t kBioEntry = 0x49;
constexpr std::size_t kNoMindControlEntry = 0x51;
constexpr std::size_t kBombEntry = 0x2E;
constexpr std::size_t kBuildingEntry = 0x2F;
constexpr std::size_t kShieldEntry = 0x30;
constexpr std::size_t kIconPaletteEntry = 0x32;
constexpr std::size_t kPlanetsPerType = 6;  // five sizes and the palette
constexpr std::size_t kIconsPerRace = 13;
constexpr std::array<std::size_t, 4> kTroopIcon{9, 7, 6, 7};  // tanks, infantry, militia, rebels
constexpr std::size_t kBetterTankIcon = 10;
constexpr std::size_t kBetterInfantryIcon = 8;

// E string numbers.
constexpr std::size_t kETitle = 0x1CA;
constexpr std::size_t kEBuildings = 0x13;
constexpr std::size_t kEColonists = 0x14;
constexpr std::size_t kETroops = 0x0E;
constexpr std::size_t kEEstimate = 0x15;
constexpr std::size_t kEStrikes = 0x12;
constexpr std::array<std::size_t, 4> kETroopName{0x1F8, 0x14D, 0x174, 0x1BC};
constexpr std::size_t kEBetterTanks = 0xC3;
constexpr std::size_t kEBetterInfantry = 0x1AC;
constexpr std::size_t kBuildingNameFirst = 295;  // technology names

struct ButtonData {
    ColonyPopupButton button;
    std::size_t picture;
    std::size_t key;  // E string with the hot key, 0 = Escape
    std::size_t help;
};
constexpr std::array<ButtonData, 7> kButtons{{{ColonyPopupButton::cancel, 0x52, 0, 0x260},
                                              {ColonyPopupButton::bomb, 0x37, 0xC1, 0x262},
                                              {ColonyPopupButton::halt, 0x3C, 0x13C, 0x266},
                                              {ColonyPopupButton::drop_all, 0x4F, 0xA6, 0x265},
                                              {ColonyPopupButton::invade, 0x36, 0x147, 0x261},
                                              {ColonyPopupButton::mind_control, 0x50, 0x16D, 0x264},
                                              {ColonyPopupButton::destroy, 0x35, 0xFB, 0x263}}};
constexpr std::array<std::pair<MindControlRefusal, std::size_t>, 4> kRefusals{
    {{MindControlRefusal::no_mind_pick, 0x233},
     {MindControlRefusal::no_cruiser, 0x24C},
     {MindControlRefusal::officer, 0x200},
     {MindControlRefusal::owner_immune, 0x201}}};

// Layout relative to the box.
constexpr std::int32_t kRowTop = 0x32;
constexpr std::int32_t kRowPitch = 0x1E;
constexpr std::int32_t kIconX = 0x14;
constexpr std::int32_t kTextX = 0x37;
constexpr std::int32_t kRightIcon = 0x28;  // from the right edge
constexpr std::int32_t kRightText = 0x2C;
constexpr std::int32_t kTitleY = 0x14;
constexpr std::size_t kTitleFont = 3;
constexpr std::size_t kTextFont = 1;
constexpr std::array<std::uint8_t, formats::kFontColourSlots> kTextColours{0x00, 0x11, 0x13, 0, 0, 0, 0, 0};
constexpr std::int32_t kFlashSize = 32;
constexpr std::int32_t kBioSpread = 40;

std::string count_text(const std::string& format, int count, std::string_view name = {}) {
    const std::array<FormatArg, 2> args{FormatArg{static_cast<std::int32_t>(count)}, FormatArg{name}};
    return format_game_text(format, args);
}

}  // namespace

// ---- which fleet or colony to attack
// The star system popup as the choice of the target: a fleet or a colony.
// ---------------------------------------------------------------------------------
TargetDialog::TargetDialog(std::shared_ptr<const StarSystemPopupArt> art, Pick pick)
    : art_(std::move(art)), pick_(std::move(pick)) {}

std::vector<HeldButton> TargetDialog::held_buttons() const {
    const render::Point at{kArrivalReportOrigin.x + kPopupCloseButton.x, kArrivalReportOrigin.y + kPopupCloseButton.y};
    return {{.field = {at.x, at.y, kPopupCloseButton.w, kPopupCloseButton.h},
             .picture = art_->close_pressed.get(),
             .at = at,
             .still = true},
            held_everywhere()};
}

// Its planets and fleets, also those that only get a refusal, as for the mouse, then CLOSE.
MarkFields TargetDialog::mark_fields() const {
    MarkFields out = popup_mark_fields(*art_, kArrivalReportOrigin, {.ships = true});
    for (std::size_t i = 0; attackable_ && i < out.names.size(); ++i) {
        const auto name = static_cast<int>(out.names[i]);
        const bool ship = name >= kPopupShipName;
        const TargetPick pick{ship ? TargetPick::Kind::fleet : TargetPick::Kind::planet,
                              ship ? name - static_cast<int>(kPopupShipName) : name};
        if (attackable_(pick)) {
            out.first = i;
            break;
        }
    }
    out.add_button({kArrivalReportOrigin.x + kPopupCloseButton.x, kArrivalReportOrigin.y + kPopupCloseButton.y,
                    kPopupCloseButton.w, kPopupCloseButton.h});
    return out;
}

Transition TargetDialog::handle(const InputEvent& event) {
    if (event.type == InputEvent::Type::mouse_move) {
        hover_ = original_ ? popup_hover_kept(*art_, kArrivalReportOrigin, event.pos, hover_)
                           : popup_hover_at(*art_, kArrivalReportOrigin, event.pos, hover_);
        return Transition::stay();
    }
    if (event.type == InputEvent::Type::key_down && event.key == Key::escape) {
        OPENMOO2_LOG_DEBUG("ui", "battle: target choice closed, nothing picked");
        return pick_({});
    }
    if (event.type != InputEvent::Type::mouse_down || event.button != MouseButton::left) {
        return Transition::stay();
    }
    const render::Rect close{kArrivalReportOrigin.x + kPopupCloseButton.x, kArrivalReportOrigin.y + kPopupCloseButton.y,
                             kPopupCloseButton.w, kPopupCloseButton.h};
    if (close.contains(event.pos)) {
        OPENMOO2_LOG_DEBUG("ui", "battle: target choice closed, nothing picked");
        return pick_({});
    }
    const PopupHover on = popup_hover_at(*art_, kArrivalReportOrigin, event.pos, hover_);
    hover_ = original_ ? popup_hover_kept(*art_, kArrivalReportOrigin, event.pos, hover_) : on;
    if (on.ship) {
        OPENMOO2_LOG_DEBUG("ui", "battle: target chosen: fleet of side {}", art_->ships.at(*on.ship).owner);
        return pick_({TargetPick::Kind::fleet, art_->ships.at(*on.ship).owner});
    }
    if (on.planet) {
        OPENMOO2_LOG_DEBUG("ui", "battle: target chosen: planet at orbit {}", art_->planets.at(*on.planet).orbit);
        return pick_({TargetPick::Kind::planet, art_->planets.at(*on.planet).orbit});
    }
    return Transition::stay();
}

Transition TargetDialog::tick() {
    if (passes_.tick()) {
        art_->running->next_system();
        popup_advance_animation(*art_, hover_);
    }
    return Transition::stay();
}

void TargetDialog::draw(Surface& surface) {
    draw_star_system_popup(surface, *art_, kArrivalReportOrigin, art_->running->system, hover_);
    if (footer_.draw) {
        footer_.draw(surface);
    }
}

std::string TargetDialog::tooltip(render::Point at) const {
    return footer_.place && footer_.place->contains(at) ? footer_.tip : std::string{};
}

// ---- the popup over a beaten colony
// ----------------------------------------------------------------------------------
// Loads every picture and text of the popup over a beaten colony.
Expected<std::shared_ptr<const ColonyPopupArt>, std::string> load_colony_popup_art(Assets& assets,
                                                                                   const sim::ColonyPopupView& view,
                                                                                   const std::string& planet_name) {
    auto art = std::make_shared<ColonyPopupArt>();
    std::string error;
    const auto sprite = [&](std::string_view archive, std::size_t entry, std::size_t frame = 0) -> SpritePtr {
        auto s = assets.sprite(archive, entry, frame);
        if (!s) {
            error = error.empty() ? s.error() : error;
            return nullptr;
        }
        return *s;
    };
    const auto picture = [&](std::string_view archive, std::size_t entry) -> std::shared_ptr<const formats::Picture> {
        auto p = assets.picture(archive, entry);
        if (!p) {
            error = error.empty() ? p.error() : error;
            return nullptr;
        }
        return *p;
    };
    const auto frames = [&](std::size_t entry) {
        std::vector<SpritePtr> out;
        if (const auto p = picture(kPopups, entry)) {
            for (std::size_t f = 0; f < p->frame_count; ++f) {
                out.push_back(sprite(kPopups, entry, f));
            }
        }
        return out;
    };
    auto fonts = assets.fonts();
    auto strings = assets.e_strings();
    auto names = assets.shown_tech_names();
    auto notice = load_notice_box_art(assets);
    if (!fonts || !strings || !names || !notice) {
        return Unexpected<std::string>{!fonts     ? fonts.error()
                                       : !strings ? strings.error()
                                       : !names   ? names.error()
                                                  : notice.error()};
    }
    const auto text = [&](std::size_t number) -> std::string {
        auto s = (*strings)->at(number);
        if (!s) {
            error = error.empty() ? s.error().message : error;
            return {};
        }
        return std::string{*s};
    };
    art->fonts = *fonts;
    art->notice = *notice;
    art->box = sprite(kPopups, kBoxEntry);
    const std::size_t type = kPlanetsPerType * static_cast<std::size_t>(std::clamp(view.planet_type, 0, 9));
    art->planet = sprite(kPlanets, type + static_cast<std::size_t>(std::clamp(view.planet_size, 0, 4)));
    if (const auto p = picture(kPlanets, type + kPlanetsPerType - 1)) {
        art->planet_part = p->palette;
    }
    if (const auto p = picture(kColonyIcons, kIconPaletteEntry)) {
        art->icon_palette = p->palette;
    }
    art->building = sprite(kColonyIcons, kBuildingEntry);
    art->shield = sprite(kColonyIcons, kShieldEntry);
    art->bomb = sprite(kColonyIcons, kBombEntry);
    const auto troop = [&](const sim::PopupTroops& t, std::size_t k) {
        std::size_t icon = kTroopIcon.at(k);
        std::size_t name = kETroopName.at(k);
        if (k == 0 && t.better_tanks) {
            icon = kBetterTankIcon;
            name = kEBetterTanks;
        } else if (k == 1 && t.better_infantry) {
            icon = kBetterInfantryIcon;
            name = kEBetterInfantry;
        }
        return std::pair{sprite(kRaceIcons, static_cast<std::size_t>(t.race) * kIconsPerRace + icon), text(name)};
    };
    for (std::size_t k = 0; k < 4; ++k) {
        std::tie(art->defenders.at(k), art->defender_names.at(k)) = troop(view.defender, k);
    }
    std::tie(art->attacker, art->attacker_name) = troop(view.attacker, 1);
    for (std::size_t job = 0; job < art->colonists.size(); ++job) {
        art->colonists.at(job) =
            sprite(kRaceIcons, static_cast<std::size_t>(view.defender.race) * kIconsPerRace + 2 * job + 1);
    }
    for (const ButtonData& b : kButtons) {
        art->buttons[b.button] = {sprite(kPopups, b.picture, 0), sprite(kPopups, b.picture, 1)};
        art->help[b.button] = text(b.help);
        const std::string key = b.key == 0 ? std::string{} : text(b.key);
        art->keys[b.button] = key.empty() ? '\0' : key.front();
    }
    art->no_mind_control = {sprite(kPopups, kNoMindControlEntry, 0), sprite(kPopups, kNoMindControlEntry, 1)};
    for (const auto& [refusal, number] : kRefusals) {
        art->refusals[refusal] = text(number);
    }
    art->explosion = frames(kExplosionEntry);
    art->bio_cloud = frames(kBioEntry);
    const std::array<FormatArg, 1> title_args{FormatArg{std::string_view{planet_name}}};
    art->title = format_game_text(text(kETitle), title_args);
    art->buildings = text(kEBuildings);
    art->colonists_text = text(kEColonists);
    art->troops = text(kETroops);
    art->defender_name_first = assets.language() == 4;
    art->estimate = text(kEEstimate);
    art->strikes = text(kEStrikes);
    if (view.shield >= 0) {
        const std::size_t at = kBuildingNameFirst + static_cast<std::size_t>(view.shield);
        art->shield_name = at < (*names)->size() ? (**names)[at] : std::string{};
    }
    if (!error.empty()) {
        return Unexpected<std::string>{"colony popup: " + error};
    }
    return std::shared_ptr<const ColonyPopupArt>{std::move(art)};
}

namespace {

// Where button number `place` of the popup stands (counted from the bottom).
render::Rect button_rect(const ColonyPopupArt& art, ColonyPopupButton button, int place) {
    const auto it = art.buttons.find(button);
    const render::Size size = it != art.buttons.end() && it->second[0] ? it->second[0]->size : render::Size{110, 26};
    return {kColonyPopupButtonAt.x, kColonyPopupButtonAt.y - kColonyPopupButtonPitch * place, size.w, size.h};
}

}  // namespace

// Draws the popup: the planet, what the colony has, the attacker's troops and bombs, flashes and buttons.
void draw_colony_popup(Surface& surface, const ColonyPopupArt& art, const sim::ColonyPopupView& view,
                       const BombingState* bombing, const std::vector<PopupFlash>& flashes,
                       std::optional<ColonyPopupButton> pressed) {
    surface.clear_clip();
    // The planet brings its colours along. With more than eight empires they must not take the place of the new
    // empires' colours: names on the map around the box have them (#901).
    std::optional<render::Sprite> placed;
    if (art.planet_part && map_has_new_colours(surface.palette())) {
        formats::Vga6Palette palette = surface.palette();
        const PictureRemap entries = planet_colours_beside_empires(*art.planet_part, palette);
        surface.set_palette(palette);
        if (art.planet) {
            placed = remapped_sprite(*art.planet, entries);
        }
    } else if (art.planet_part) {
        surface.apply(*art.planet_part);
    }
    auto& fb = surface.pixels();
    const render::Rect& box = kColonyPopupBox;
    for (std::int32_t y = box.y + 5; y <= box.y + box.h - 10; ++y) {
        for (std::int32_t x = box.x + 5; x <= box.x + box.w - 10; ++x) {
            fb.put({x, y}, 0);
        }
    }
    if (art.box) {
        surface.draw(*art.box, {box.x, box.y});
    }
    const render::Point centre{(2 * box.x + box.w) / 2, (2 * box.y + box.h) / 2};
    if (art.planet) {
        surface.draw(placed ? *placed : *art.planet,
                     {centre.x - art.planet->size.w / 2, centre.y - art.planet->size.h / 2});
    }
    const PictureRemap remap = make_picture_remap(art.icon_palette, surface.palette());
    const auto icon = [&](const SpritePtr& sprite, std::int32_t x, std::int32_t y) {
        if (sprite) {
            surface.draw(remapped_sprite(*sprite, remap), {x, y});
        }
    };
    render::TextStyle style;
    style.colours = kTextColours;
    const auto print = [&](std::int32_t x, std::int32_t y, const std::string& text) {
        render::draw_text(fb, *art.fonts, style, {x, y}, text, nullptr);
    };
    if (!art.fonts) {
        return;
    }
    style.font = kTitleFont;
    print(centre.x - render::text_width(*art.fonts, style, art.title) / 2, box.y + kTitleY, art.title);
    style.font = kTextFont;

    // The colony on the left, one line per thing it has.
    std::int32_t y = box.y + kRowTop;
    const auto left = [&](const SpritePtr& sprite, const std::string& text) {
        icon(sprite, box.x + kIconX, y);
        print(box.x + kTextX, y, text);
        y += kRowPitch;
    };
    if (view.buildings > 0) {
        left(art.building, count_text(art.buildings, view.buildings));
    }
    if (view.shield >= 0) {
        left(art.shield, art.shield_name);
    }
    if (view.population > 0) {
        left(art.colonists.at(static_cast<std::size_t>(std::clamp(view.colonist_job, 0, 2))),
             count_text(art.colonists_text, view.population));
    }
    for (std::size_t k = 2; k-- > 0;) {
        if (view.defender.counts.at(k) > 0) {
            const int count = view.defender.counts.at(k);
            const std::string& name = art.defender_names.at(k);
            left(art.defenders.at(k),
                 art.defender_name_first ? std::format("{}: {}", name, count) : count_text(art.troops, count, name));
        }
    }
    // The attacker on the right.
    y = box.y + kRowTop;
    const auto right = [&](const SpritePtr& sprite, const std::string& text) {
        icon(sprite, box.x + box.w - kRightIcon, y);
        print(box.x + box.w - kRightText - render::text_width(*art.fonts, style, text), y, text);
        y += kRowPitch;
    };
    if (view.attacker.counts[1] > 0) {
        right(art.attacker, count_text(art.troops, view.attacker.counts[1], art.attacker_name));
    }
    if (view.bombs >= 0) {
        right(art.bomb, count_text(bombing == nullptr ? art.estimate : art.strikes, view.bombs));
    }
    const CalmFlashes calm(surface);
    for (const PopupFlash& f : flashes) {
        const auto& pictures = f.bio ? art.bio_cloud : art.explosion;
        if (f.frame < pictures.size() && pictures[f.frame]) {
            surface.draw(*pictures[f.frame], f.at);
        }
    }
    calm.soften(surface);
    const sim::ColonyPopupButtons list = sim::colony_popup_buttons(view, bombing);
    for (int k = 0; k < list.count; ++k) {
        const ColonyPopupButton b = list.list.at(static_cast<std::size_t>(k));
        const render::Rect at = button_rect(art, b, k);
        const std::size_t state = pressed == b ? 1 : 0;
        const bool refused = b == ColonyPopupButton::mind_control && view.mind_control != MindControlRefusal::none;
        const auto it = art.buttons.find(b);
        const SpritePtr sprite = refused                   ? art.no_mind_control.at(state)
                                 : it != art.buttons.end() ? it->second.at(state)
                                                           : nullptr;
        if (sprite) {
            surface.draw(*sprite, {at.x, at.y});
        }
    }
}

ColonyPopup::ColonyPopup(std::shared_ptr<const ColonyPopupArt> art, Model model)
    : art_(std::move(art)),
      model_(std::move(model)),
      view_(model_.view()),
      bombing_(model_.halted ? BombingState::halted : BombingState::falling) {}

sim::ColonyPopupButtons ColonyPopup::buttons() const {
    return sim::colony_popup_buttons(view_, model_.drop ? &bombing_ : nullptr);
}

std::optional<ColonyPopupButton> ColonyPopup::button_at(render::Point at) const {
    const sim::ColonyPopupButtons list = buttons();
    for (int k = 0; k < list.count; ++k) {
        const ColonyPopupButton b = list.list.at(static_cast<std::size_t>(k));
        if (button_rect(*art_, b, k).contains(at)) {
            return b;
        }
    }
    return std::nullopt;
}

// The buttons that are there, as one number.
std::optional<std::int64_t> ColonyPopup::binding_question() const {
    std::int64_t asked = 0;
    const sim::ColonyPopupButtons list = buttons();
    for (int k = 0; k < list.count; ++k) {
        asked = (asked * 8) + static_cast<std::int64_t>(list.list.at(static_cast<std::size_t>(k))) + 1;
    }
    return asked;
}

std::vector<HeldButton> ColonyPopup::held_buttons() const {
    std::vector<HeldButton> out;
    const sim::ColonyPopupButtons list = buttons();
    for (int k = 0; k < list.count; ++k) {
        const ColonyPopupButton b = list.list.at(static_cast<std::size_t>(k));
        const bool refused = b == ColonyPopupButton::mind_control && view_.mind_control != MindControlRefusal::none;
        const auto pictures = art_->buttons.find(b);
        const render::Rect r = button_rect(*art_, b, k);
        const render::Sprite* held = refused                           ? art_->no_mind_control[1].get()
                                     : pictures == art_->buttons.end() ? nullptr
                                                                       : pictures->second[1].get();
        out.push_back({.field = r, .picture = held, .at = {r.x, r.y}});
    }
    out.push_back(held_everywhere());
    return out;
}

MarkFields ColonyPopup::mark_fields() const {
    MarkFields out;
    const sim::ColonyPopupButtons list = buttons();
    for (int k = 0; k < list.count; ++k) {
        const ColonyPopupButton b = list.list.at(static_cast<std::size_t>(k));
        render::Rect place = button_rect(*art_, b, k);
        place.h = std::min(place.h, kColonyPopupButtonPitch);  // the pictures overlap by a row
        out.add(place, static_cast<std::int64_t>(b));
    }
    begin_mark_at(out, static_cast<std::int64_t>(ColonyPopupButton::cancel));
    return out;
}

// A notice box over the popup.
Transition ColonyPopup::notice(const std::string& text) const {
    return Transition::push(std::make_unique<NoticeBoxScreen>(art_->notice, art_->fonts, text, kNoticeTextBaseMap));
}

// A button of the popup: an answer leaves it, the others steer the bombing or show why not.
Transition ColonyPopup::press(ColonyPopupButton button) {
    static constexpr std::array<std::string_view, 7> kWords{"cancel", "bomb",         "halt",   "drop all",
                                                            "invade", "mind control", "destroy"};
    OPENMOO2_LOG_DEBUG("ui", "colony popup: button {} ({})", static_cast<int>(button),
                       kWords[static_cast<std::size_t>(button)]);
    const auto leave = [this](int answer) {
        if (model_.answer) {
            model_.answer(answer);
        }
        return Transition::pop();
    };
    switch (button) {
        case ColonyPopupButton::cancel:
            return leave(-1);
        case ColonyPopupButton::destroy:
            return leave(1);
        case ColonyPopupButton::bomb:
            if (model_.drop) {  // goes on after a halt
                bombing_ = BombingState::falling;
                return Transition::stay();
            }
            return leave(2);
        case ColonyPopupButton::invade:
            return leave(3);
        case ColonyPopupButton::mind_control:
            if (view_.mind_control != MindControlRefusal::none) {
                return notice(art_->refusals.at(view_.mind_control));
            }
            return leave(4);
        case ColonyPopupButton::halt:
            bombing_ = BombingState::halted;
            return Transition::stay();
        case ColonyPopupButton::drop_all:
            bombing_ = BombingState::all;
            return Transition::stay();
    }
    return Transition::stay();
}

// Keys press buttons, a right click shows a button's help.
Transition ColonyPopup::handle(const InputEvent& event) {
    switch (event.type) {
        case InputEvent::Type::key_down:
            if (event.key == Key::escape) {
                return press(ColonyPopupButton::cancel);
            }
            if (event.key == Key::character) {
                const sim::ColonyPopupButtons list = buttons();
                for (int k = 0; k < list.count; ++k) {
                    const ColonyPopupButton b = list.list.at(static_cast<std::size_t>(k));
                    const auto key = art_->keys.find(b);
                    if (key != art_->keys.end() && key->second != '\0' && key->second == event.character) {
                        return press(b);
                    }
                }
            }
            return Transition::stay();
        case InputEvent::Type::mouse_down: {
            const auto b = button_at(event.pos);
            if (b && event.button == MouseButton::right) {
                return notice(art_->help.at(*b));
            }
            return b && event.button == MouseButton::left ? press(*b) : Transition::stay();
        }
        case InputEvent::Type::mouse_up:
        case InputEvent::Type::mouse_move:
        case InputEvent::Type::mouse_wheel:
            return Transition::stay();
    }
    return Transition::stay();
}

// Drops the next bomb hits and places the explosion flashes.
void ColonyPopup::drop_one() {
    const int before = view_.bombs;
    const bool bio = view_.biological;
    const int left = model_.drop();
    view_ = model_.view();
    const int used = before - view_.bombs;
    OPENMOO2_LOG_TRACE("ui", "colony popup: {} bomb hits applied, {} left", used, left);
    if (left <= 0) {
        // DROP ALL ends with no hits left; a colony that is gone leaves the count as it stands.
        view_.bombs = bombing_ == BombingState::all ? 0 : view_.bombs;
        bombing_ = BombingState::finished;
    }
    const int width = art_->planet ? art_->planet->size.w : kFlashSize;
    const int spread = bio ? kBioSpread : std::max(1, 2 * std::abs(width / 2 - kFlashSize));
    const auto place = [this, spread](std::int32_t middle) {
        scatter_ = scatter_ * 1103515245U + 12345U;
        return middle - kFlashSize / 2 + static_cast<std::int32_t>((scatter_ >> 16U) % static_cast<unsigned>(spread)) -
               spread / 2;
    };
    // The last hits of a bombing show one explosion, however many they were.
    for (int k = used <= 0 ? 0 : left == 0 ? 1 : std::min(used, 5); k > 0; --k) {
        flashes_.push_back(
            {{place(kColonyPopupBox.x + kColonyPopupBox.w / 2), place(kColonyPopupBox.y + kColonyPopupBox.h / 2)},
             0,
             bio});
    }
}

// One pass: the flashes advance; falling bombs hit, DROP ALL drops them all at once.
Transition ColonyPopup::tick() {
    if (!passes_.tick()) {
        return Transition::stay();
    }
    ++pass_count_;
    for (PopupFlash& f : flashes_) {
        ++f.frame;
    }
    std::erase_if(flashes_, [this](const PopupFlash& f) { return f.frame >= art_->explosion.size(); });
    if (!model_.drop) {
        return Transition::stay();
    }
    if (bombing_ == BombingState::falling && pass_count_ % kPassesPerHit == 0) {
        drop_one();
    }
    while (bombing_ == BombingState::all) {
        drop_one();
    }
    return Transition::stay();
}

void ColonyPopup::draw(Surface& surface) {
    draw_colony_popup(surface, *art_, view_, model_.drop ? &bombing_ : nullptr, flashes_);
}

// ---- the popup that names an attacker
// ----------------------------------------------------------------------------------
AttackNoticeScreen::AttackNoticeScreen(Assets* assets, std::shared_ptr<const render::FontSet> fonts, std::string text)
    : assets_(assets), fonts_(std::move(fonts)), text_(std::move(text)) {}

Transition AttackNoticeScreen::handle(const InputEvent& event) {
    if (event.type == InputEvent::Type::key_down ||
        (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left)) {
        OPENMOO2_LOG_DEBUG("ui", "battle: attack notice closed");
        return Transition::pop();
    }
    return Transition::stay();
}

Transition AttackNoticeScreen::tick() {
    if (lights_.tick()) {
        ++light_passes_;
    }
    return Transition::stay();
}

void AttackNoticeScreen::draw(Surface& surface) {
    if (!art_ && !failed_ && assets_) {
        auto box = load_warning_box_art(*assets_, surface.palette());
        if (box) {
            art_ = *box;
        } else {
            failed_ = true;
            OPENMOO2_LOG_WARN("ui", "the attack popup has no box picture: {}", box.error());
        }
    }
    if (!art_ || !fonts_) {
        return;
    }
    // The lights step 0..6 and back, one frame per pass of the box's loop (two timer ticks, as on the other screens).
    const std::size_t phase = light_passes_ % (2 * (kWarningBoxFrames - 1));
    const std::size_t frame = phase < kWarningBoxFrames ? phase : 2 * (kWarningBoxFrames - 1) - phase;
    draw_warning_box(surface, *art_, *fonts_, text_, frame);
}

// ---- the report after an auto-resolve battle
// ----------------------------------------------------------------------------
namespace {

// The x offsets of the original's columns (the text codes of its report string), from the text area's left edge.
constexpr int kAttackerNameX = 35, kDefenderNameX = 255;
constexpr int kStartX = 0, kKilledAdvance = 25, kDefenderStartX = 227, kDefenderKilledAdvance = 21;
constexpr int kAttackerStartX = 18, kAttackerKilledX = 80, kNameX = 120, kDefenderStartCountX = 250,
              kDefenderKilledCountX = 312;
constexpr std::size_t kReportFont = 3;
constexpr std::size_t kReportTitleFont = 5;
constexpr std::int32_t kReportTextTop = 42;   // the first line's origin below the box top
constexpr std::int32_t kReportTitleTop = 11;  // the title's origin below the box top
constexpr std::int32_t kReportTitleSpacing = 2;
constexpr std::int32_t kReportBoxCentre = 320;
constexpr std::int32_t kReportCentreExtra = 2;  // the result is centred in the widest line and this (measured)

}  // namespace

std::vector<CombatReportText> combat_report_texts(const CombatReport& report) {
    std::vector<CombatReportText> out;
    out.push_back({report.attacker, 0, kAttackerNameX, false, false});
    out.push_back({report.defender, 0, kDefenderNameX, false, false});
    out.push_back({report.start, 1, kStartX, false, false});
    out.push_back({report.killed, 1, kKilledAdvance, true, false});
    out.push_back({report.start, 1, kDefenderStartX, false, false});
    out.push_back({report.killed, 1, kDefenderKilledAdvance, true, false});
    int line = 2;
    for (const CombatReportRow& row : report.rows) {
        if (!row.attacker_start.empty()) {
            out.push_back({row.attacker_start, line, kAttackerStartX, false, false});
            out.push_back({row.attacker_killed, line, kAttackerKilledX, false, false});
        }
        out.push_back({row.name, line, kNameX, false, false});
        out.push_back({row.defender_start, line, kDefenderStartCountX, false, false});
        out.push_back({row.defender_killed, line, kDefenderKilledCountX, false, false});
        ++line;
    }
    out.push_back({report.result, line + 2, 0, false, true});
    return out;
}

CombatReportScreen::CombatReportScreen(std::shared_ptr<const NoticeBoxArt> art,
                                       std::shared_ptr<const render::FontSet> fonts, CombatReport report)
    : art_(std::move(art)), fonts_(std::move(fonts)), report_(std::move(report)) {}

Transition CombatReportScreen::handle(const InputEvent& event) {
    if (event.type == InputEvent::Type::key_down ||
        (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left)) {
        OPENMOO2_LOG_DEBUG("ui", "battle: combat report closed");
        return Transition::pop();
    }
    return Transition::stay();
}

void CombatReportScreen::draw(Surface& surface) {
    if (!art_ || !fonts_) {
        return;
    }
    const std::vector<CombatReportText> texts = combat_report_texts(report_);
    int last_line = 0;
    for (const CombatReportText& t : texts) {
        last_line = std::max(last_line, t.line);
    }
    if (report_.screen_before) {
        formats::Vga6Palette palette = surface.palette();
        std::copy(report_.screen_before->begin() + kPlanetPaletteFirst, report_.screen_before->end(),
                  palette.begin() + kPlanetPaletteFirst);
        surface.set_palette(palette);
    }
    // The box holds the lines and sits like a notice of that many lines (the title is part of its top picture).
    const std::int32_t text_height = (last_line + 1) * kCombatReportLinePitch - 1;
    const NoticeLayout geo = draw_notice_frame(surface, *art_, text_height);
    render::TextStyle ts;
    ts.font = kReportFont;
    ts.colours = notice_text_ramp(*art_, surface, kNoticeTextBaseMap);
    ts.outline_style = 0;
    render::TextStyle title = ts;
    title.font = kReportTitleFont;
    title.hspace = kReportTitleSpacing;
    title.colours = notice_title_ramp(*art_, surface, kNoticeTextBaseMap);
    if (report_.black_outline) {
        title.colours[0] = 0;  // as in the bombing report
    }
    const std::int32_t title_w = render::text_width(*fonts_, title, report_.title);
    render::draw_text(surface.pixels(), *fonts_, title, {kReportBoxCentre - title_w / 2, geo.at.y + kReportTitleTop},
                      report_.title, nullptr);
    const std::int32_t top = geo.at.y + kReportTextTop;
    std::int32_t pen = 0;  // end of the previous text of the line
    int pen_line = -1;
    std::int32_t right = 0;  // end of the widest line; the result comes last
    for (const CombatReportText& t : texts) {
        if (t.text.empty()) {
            continue;
        }
        const std::int32_t y = top + t.line * kCombatReportLinePitch;
        const std::int32_t w = render::text_width(*fonts_, ts, t.text);
        std::int32_t x = kCombatReportTextLeft + t.x;
        if (t.relative && pen_line == t.line) {
            x = pen + t.x;
        }
        if (t.centred) {
            x = kCombatReportTextLeft + (right - kCombatReportTextLeft + kReportCentreExtra - w) / 2;
        }
        render::draw_text(surface.pixels(), *fonts_, ts, {x, y}, t.text, nullptr);
        pen = x + w;
        right = std::max(right, pen);
        pen_line = t.line;
    }
}

}  // namespace openmoo2::ui
