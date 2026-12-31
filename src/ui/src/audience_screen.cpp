// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The audience scene: loading its art and texts, drawing it, and the menus and orders behind the clicks. An
// empire's request is in audience_request.cpp, the outline quirk of the messages in audience_outline.cpp.
#include "openmoo2/ui/audience_screen.hpp"

#include <algorithm>
#include <cstdlib>
#include <format>
#include <span>

#include "openmoo2/core/german_names.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/text.hpp"
#include "openmoo2/render/blend.hpp"
#include "openmoo2/render/paragraph.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/sim/log_words.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/empire_look.hpp"
#include "openmoo2/ui/guide_places.hpp"
#include "openmoo2/ui/pointer.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kDiplomat = "DIPLOMAT.LBX";
constexpr std::size_t kLastRace = 12;       // the archive holds scenes for the races 0..12
constexpr std::size_t kEntryRoom = 13;      // + 2 race: 640 x 480, 38 frames
constexpr std::size_t kEntryHologram = 14;  // + 2 race: the hologram frames, drawn over the room
constexpr std::size_t kMsgHeader = 68;      // JIMTEXT2: "<race> <title>"
constexpr std::size_t kMsgHeading = 30;     // JIMTEXT: the question, then the eight entries
constexpr std::size_t kGreeting = 0x80;     // DIPLOMS entries: greeting (+1 when the empire dislikes the viewer)
constexpr std::size_t kHeaderFont = 4;
// JIMTEXT messages of the submenus; JIMTEXT2 messages of the confirmations (docs/re/diplomacy-actions.md).
constexpr std::size_t kMsgTreatyHeading = 40, kMsgBreakHeading = 47, kMsgCancel = 46;
constexpr std::size_t kMsgCounterHeading = 74;  // and 75: the question of a counter-offer has two wordings
constexpr std::size_t kMsgAgree = 69, kMsgForgetIt = 70;
constexpr std::size_t kMsgDemandHeading = 53, kMsgGiftHeading = 63;
constexpr std::size_t kMsgExchangeHeading = 3, kMsgExchangeQuestion = 5, kMsgExchangeOffer = 47,
                      kMsgExchangeAgreed = 49;  // JIMTEXT2 (the exchange of technology)
constexpr std::size_t kMsgSystemDemand = 63, kMsgSystemGift = 55, kMsgMapHeading = 2;  // JIMTEXT2
constexpr std::size_t kMsgPreviousPage = 76, kMsgNextPage = 77, kMsgMoneyHeading = 8;  // JIMTEXT2: 8
constexpr unsigned char kOfferMarker = 0x90;  // the counter-offer's item in a reply template
constexpr unsigned char kStarMarker = 0x93;   // the star a refusal names, filled when the empire answers (#2401)
constexpr std::size_t kFirstAppName = 83;     // TECHNAME: application a is string 83 + a
constexpr std::size_t kPickPage = 11;
constexpr std::size_t kRequestPage = 8;  // the list of an empire that offers an exchange (#2041)
constexpr std::size_t kMsgWarAsk = 60, kMsgWarYes = 59, kMsgSurrenderAsk = 7, kMsgSurrenderYes = 6;
constexpr int kReplyEnds = 0x82;  // "the empire has to leave": the relations are at the bottom
constexpr int kShipsNearUs = 0x92, kColonyAttacked = 0x97;          // the refusals that name a star
constexpr int kReplyRefusal = 0x8A;                                 // plain refusal of a proposal
constexpr int kReplyDislike = 0xA8;                                 // refusal of a demand
constexpr std::array<std::uint8_t, 5> kTreatyKinds{7, 8, 3, 1, 2};  // the treaty submenu's order
constexpr std::array<std::uint8_t, 5> kBreakKinds{7, 8, 9, 1, 2};   // the break submenu's order

// Colour index of the header by the empire's colour 0..7 (the palette part's text colours).
constexpr std::array<std::uint8_t, 8> kHeaderColour{0xF3, 0xF0, 0xFD, 0xE3, 0xF5, 0xEB, 0xF4, 0xF1};
constexpr std::int32_t kHeaderY = 10;
constexpr std::int32_t kHeadingX = 10;
constexpr std::int32_t kHeadingY = 118;
constexpr std::int32_t kEntryY = 139;  // the first entry; the others follow every 21 pixels
constexpr std::int32_t kEntryPitch = 21;
// The money picker is tighter than the other menus (captured: the entries 141, 158 ... every 17 pixels, text centres).
// The map picker's heading is one pixel higher and its "cancel" two lower than the main menu's lines (captured).
constexpr std::int32_t kMapHeadingY = 117;
constexpr std::int32_t kMapEntryY = 141;
// The question about an offered system: two entries over the map, the system's lines under it (0x1C8D9).
constexpr std::int32_t kSystemHeadingY = 102, kSystemEntryY = 123;
constexpr std::int32_t kSystemNameY = 287, kSystemColonistsY = 309, kSystemPlanetPitch = 14;
constexpr std::size_t kSystemFont = 3;
constexpr std::int32_t kMoneyEntryY = 135;
constexpr std::int32_t kMoneyEntryPitch = 17;
constexpr std::int32_t kMessageCentreX = 316;
constexpr std::int32_t kMessageCentreY = 440;
constexpr std::int32_t kMessageWidth = 470;

using Colours = std::array<std::uint8_t, formats::kFontColourSlots>;

// Glyph colours: `slot0` for the first font colour, `others` for the rest.
Colours colours_of(std::uint8_t slot0, std::uint8_t others) {
    Colours c;
    c.fill(others);
    c[0] = slot0;
    return c;
}

// The columns, and the first and last pixel, that the sprite draws in each screen row.
std::array<AudienceRowChange, kScreenSize.h> changed_rows(const render::Sprite& sprite) {
    std::array<AudienceRowChange, kScreenSize.h> rows{};
    for (const render::SpriteRun& run : sprite.runs) {
        if (run.count == 0 || run.row < 0 || run.row >= kScreenSize.h) {
            continue;
        }
        AudienceRowChange& row = rows[static_cast<std::size_t>(run.row)];
        const std::int32_t last = std::min(run.column + static_cast<std::int32_t>(run.count), kScreenSize.w) - 1;
        row.first = row.last < 0 ? run.column : std::min(row.first, run.column);
        row.last = std::max(row.last, last);
        for (std::int32_t x = std::max<std::int32_t>(0, run.column); x <= last; ++x) {
            row.pixels.set(static_cast<std::size_t>(x));
        }
    }
    return rows;
}

// The scene's text style: the header font with a black outline of the given kind.
render::TextStyle style_of(const Colours& colours, unsigned outline = 0) {
    render::TextStyle s;
    s.font = kHeaderFont;
    s.colours = colours;
    s.outline_style = outline;
    s.outline_colour = 0;
    return s;
}

// One line of text at (x, y), inside the surface's clip.
void print_at(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style, std::int32_t x,
              std::int32_t y, std::string_view text) {
    const auto& clip = surface.clip();
    render::draw_text(surface.pixels(), fonts, style, {x, y}, text, clip ? &*clip : nullptr);
}

// What a menu entry or a message of the empire is, for the log (#446): our own words, never the screen's.
std::string_view audience_words(int message) noexcept {
    switch (message) {
        case 31:
            return "propose a treaty";
        case 32:
            return "end a treaty";
        case 33:
            return "demand";
        case 34:
            return "offer a gift";
        case 35:
            return "exchange technology";
        case 36:
            return "declare war";
        case 37:
            return "surrender";
        case 38:
            return "good bye";
        case 43:
            return "peace treaty";
        case kReplyEnds:
            return "the talks are over";
        case kReplyRefusal:
            return "refusal";
        default:
            return "reply of the empire";
    }
}

// Whether an answer names a star. In the data of all five languages only these two do.
constexpr bool names_star(int number) noexcept {
    return number == kShipsNearUs || number == kColonyAttacked;
}

// The counter-offer of an answer.
std::string_view counter_words(int kind) noexcept {
    switch (kind) {
        case 1:
            return "money";
        case 2:
            return "a system";
        case 3:
            return "a tribute";
        case 4:
            return "a technology";
        default:
            return "none";
    }
}

}  // namespace

std::string_view letter_of_language(unsigned language) {
    static constexpr std::array<std::string_view, 5> kLetters{"E", "G", "F", "S", "I"};
    return kLetters[std::min<std::size_t>(language, kLetters.size() - 1)];
}

std::string fill_audience_text(std::string_view text, const sim::AudienceView& view, std::string_view viewer_race,
                               std::string_view other_race) {
    std::string out;
    for (const char c : text) {
        const auto code = static_cast<unsigned char>(c);
        if (code < 0x80) {
            out += c;
            continue;
        }
        if (const auto fact = view.facts.find(code); fact != view.facts.end()) {
            out += fact->second;
            continue;
        }
        switch (code) {
            case 0x80:
                out += view.viewer_leader;
                break;
            case 0x81:
                out += viewer_race;
                break;
            case 0x82:
            case 0x86:
                out += other_race;
                break;
            case 0x83:
                out += view.leader;
                break;
            case 0x90:
            case 0x95:
                out += static_cast<char>(kOfferMarker);  // the counter-offer's item: filled when the offer is known
                break;
            case kStarMarker:
                out += c;
                break;
            default:
                break;  // the other codes need facts the read-only scene does not have
        }
    }
    return out;
}

namespace {

// The texts of a submenu level (null for the main menu).
const AudienceMenuText* menu_text(const AudienceArt& art, const AudienceState& state) {
    switch (state.level) {
        case AudienceLevel::demand:
            return &art.demand_menu;
        case AudienceLevel::gift:
            return &art.gift_menu;
        case AudienceLevel::pick:
        case AudienceLevel::exchange_ask:
        case AudienceLevel::request:
        case AudienceLevel::better:
        case AudienceLevel::system_ask:
            return &state.pick;
        case AudienceLevel::treaty:
            return &art.treaty_menu;
        case AudienceLevel::break_treaty:
            return &art.break_menu;
        case AudienceLevel::confirm_war:
            return &art.war_confirm;
        case AudienceLevel::confirm_surrender:
            return &art.surrender_confirm;
        case AudienceLevel::counter:
            return &art.counter_menu;
        case AudienceLevel::main:
            break;
    }
    return nullptr;
}

// Which entries of a submenu are usable: the proposals and endings the state allows, always the last (cancel).
bool level_entry_enabled(const sim::AudienceView& view, AudienceLevel level, std::size_t i) {
    if (level == AudienceLevel::treaty) {
        return i >= view.treaty_enabled.size() || view.treaty_enabled[i];
    }
    if (level == AudienceLevel::break_treaty) {
        return i >= view.break_enabled.size() || view.break_enabled[i];
    }
    if (level == AudienceLevel::demand) {
        return i >= view.offers.demand.size() || view.offers.demand[i];
    }
    if (level == AudienceLevel::gift) {
        return i >= view.offers.gift.size() || view.offers.gift[i];
    }
    return true;
}

// The top of an entry's text: the menus use one pitch, the money picker a tighter one.
std::int32_t entry_top(const AudienceState& state, std::size_t i) {
    const auto k = static_cast<std::int32_t>(i);
    if (state.system) {
        return kSystemEntryY + k * kEntryPitch;
    }
    if (state.map_pick) {
        return kMapEntryY + k * kEntryPitch;
    }
    return state.money_pick ? kMoneyEntryY + k * kMoneyEntryPitch : kEntryY + k * kEntryPitch;
}

// The system picker's map (docs/re/diplomacy-actions.md "The map picker"): a box with a green outline at (9, 170),
// 182 x 112 pixels, its inside dimmed to half (blend class 0), the stars as small crosses.
constexpr render::Rect kMapBox{9, 170, 182, 112};
constexpr std::int32_t kMapHitRadius = 4;  // Remake: a click takes the candidate star within this many pixels

// Palette indices of the picker's star crosses (centre, arms) by the empire colour number (0..7), then the white
// pair of a star nobody shows as held (8) and the pair of a kind 6 star (9). Colours 0, 1, 2, 3, 4, 6 and both white
// pairs were matched against captures (the scene palette part), 7 too; 5 is a hypothesis (the next entries of the
// table's colour ramps).
constexpr std::array<std::array<std::uint8_t, 2>, 10> kMapStarColours{{{242, 243},
                                                                       {239, 240},
                                                                       {238, 252},
                                                                       {229, 227},
                                                                       {233, 245},
                                                                       {236, 235},
                                                                       {231, 244},
                                                                       {241, 235},
                                                                       {227, 225},
                                                                       {234, 233}}};

// The system pickers' map: dimmed box, green outline, one cross per star in its empire's colour.
void draw_map_box(Surface& surface, const sim::AudienceView& view) {
    render::Framebuffer8& fb = surface.pixels();
    if (const render::BlendTable* table = surface.blend_table()) {
        for (std::int32_t y = kMapBox.y + 1; y < kMapBox.y + kMapBox.h - 1; ++y) {
            for (std::int32_t x = kMapBox.x + 1; x < kMapBox.x + kMapBox.w - 1; ++x) {
                fb.put({x, y}, table->apply(0, fb.at({x, y})));
            }
        }
    }
    const std::uint8_t outline = render::closest_colour(surface.palette(), 0, 27, 0);
    for (std::int32_t x = kMapBox.x; x < kMapBox.x + kMapBox.w; ++x) {
        fb.put({x, kMapBox.y}, outline);
        fb.put({x, kMapBox.y + kMapBox.h - 1}, outline);
    }
    for (std::int32_t y = kMapBox.y; y < kMapBox.y + kMapBox.h; ++y) {
        fb.put({kMapBox.x, y}, outline);
        fb.put({kMapBox.x + kMapBox.w - 1, y}, outline);
    }
    for (const sim::AudienceStarDot& dot : view.star_dots) {
        constexpr std::size_t kNobody = 8, kBlackHole = 9;
        const auto colour = sim::picture_colour(dot.colour);
        const auto& c =
            kMapStarColours[colour ? std::min<std::size_t>(*colour, kNobody) : (dot.colour < 0 ? kNobody : kBlackHole)];
        std::uint8_t centre = c[0];
        std::uint8_t arm = c[1];
        if (colour && is_new_colour(*colour)) {  // the header's tone in the middle, a darker one around it
            const EmpireInk ink(surface.palette(), kAudienceEmpires, *colour);
            centre = ink(kHeaderColour[ink.row()]);
            arm = ink(kMapStarColours[ink.row()][1]);
        }
        fb.put({dot.x, dot.y}, centre);
        for (const render::Point d : {render::Point{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
            fb.put({dot.x + d.x, dot.y + d.y}, arm);
        }
        if (colour) {
            draw_empire_sign(surface, {dot.x, dot.y}, *colour);
        }
    }
}

}  // namespace

Expected<std::shared_ptr<const AudienceArt>, std::string> load_audience_art(Assets& assets,
                                                                            const sim::AudienceView& view) {
    auto art = std::make_shared<AudienceArt>();
    const std::size_t race = std::min<std::size_t>(view.race, kLastRace);
    const auto fail = [](const std::string& what) {
        OPENMOO2_LOG_WARN("ui", "audience scene not loaded: {}", what);
        return Unexpected<std::string>{std::format("audience scene: {}", what)};
    };
    if (auto picture = assets.picture(kDiplomat, race)) {  // the small icons carry the scene's palette
        art->palette = (*picture)->palette;
        art->pointer_images = pointer_of_picture(assets, kDiplomat, race);
    } else {
        return fail(picture.error());
    }
    // The room frames are drawn over each other, then the hologram frames over the finished room.
    render::Framebuffer8 canvas(kScreenSize);
    for (std::size_t f = 0; f < kAudienceEntranceFrames; ++f) {
        auto sprite = assets.sprite(kDiplomat, kEntryRoom + 2 * race, f);
        if (!sprite) {
            return fail(sprite.error());
        }
        render::draw_sprite(canvas, **sprite, {0, 0}, nullptr);
        art->entrance.push_back(canvas);
        art->entrance_changes.push_back(changed_rows(**sprite));
    }
    // The hologram over a second room without one equal pixel: where both pictures agree the hologram has drawn.
    render::Framebuffer8 other_room(kScreenSize);
    for (std::int32_t y = 0; y < kScreenSize.h; ++y) {
        for (std::int32_t x = 0; x < kScreenSize.w; ++x) {
            other_room.put({x, y}, static_cast<std::uint8_t>(255 - canvas.at({x, y})));
        }
    }
    constexpr std::uint8_t kNever = 255;
    art->hologram_since.assign(static_cast<std::size_t>(kScreenSize.w * kScreenSize.h), kNever);
    // Every picture of the loop; hologram_since notes per pixel the first one that covers it.
    for (std::size_t n = 0; n < kAudienceLoopPictures; ++n) {
        const std::size_t f = n < kAudienceLoopFrames ? n : n - kAudienceLoopFrames + 1;
        auto sprite = assets.sprite(kDiplomat, kEntryHologram + 2 * race, f);
        if (!sprite) {
            return fail(sprite.error());
        }
        if (f == 0) {
            art->still = art->entrance.front();
            render::draw_sprite(art->still, **sprite, {0, 0}, nullptr);
        }
        render::draw_sprite(canvas, **sprite, {0, 0}, nullptr);
        render::draw_sprite(other_room, **sprite, {0, 0}, nullptr);
        for (std::int32_t y = 0; y < kScreenSize.h; ++y) {
            for (std::int32_t x = 0; x < kScreenSize.w; ++x) {
                std::uint8_t& since = art->hologram_since[static_cast<std::size_t>(y * kScreenSize.w + x)];
                if (since == kNever && canvas.at({x, y}) == other_room.at({x, y})) {
                    since = static_cast<std::uint8_t>(n);
                }
            }
        }
        art->loop.push_back(canvas);
        art->loop_changes.push_back(changed_rows(**sprite));
    }
    if (auto fonts = assets.fonts()) {
        art->fonts = *fonts;
        if (auto blends = assets.blend_colours()) {
            art->blend_colours = *blends;
        }
    } else {
        return fail(fonts.error());
    }

    // Names of the two races (the placeholders of the texts): those of the empires' records, not of the string table
    // (verified: a save of another language or a named custom race keeps its own).
    const std::string& viewer_race = view.viewer_race_name;
    const std::string& other_race = view.race_name;
    const auto message = [&](std::string_view archive, std::size_t number) -> Expected<std::string, std::string> {
        return assets.language_message(archive, number);
    };
    // The header, the question and the main menu's entries.
    auto header = message("JIMTEXT2.LBX", kMsgHeader);
    auto heading = message("JIMTEXT.LBX", kMsgHeading);
    if (!header || !heading) {
        return fail(!header ? header.error() : heading.error());
    }
    // A sentence with the names in the case it asks for (#1051).
    const auto said = [&](std::string_view text, const sim::AudienceView& with) {
        std::string out = fill_audience_text(text, with, viewer_race, other_race);
        return assets.natural_names() ? inflected_text(out) : out;
    };
    sim::AudienceView header_view = view;
    header_view.facts.clear();  // the header comes from another text file, whose codes mean other things
    art->header = said(*header, header_view);
    art->heading = *heading;
    for (std::size_t i = 0; i < std::min(view.entry_count, sim::kAudienceEntries); ++i) {
        auto entry = message("JIMTEXT.LBX", view.messages[i]);
        if (!entry) {
            return fail(entry.error());
        }
        art->entries[i] = *entry;
    }

    // The submenus and confirmations (a missing text only leaves that level empty).
    const auto menu_of = [&](std::string_view archive, std::size_t ask,
                             const std::vector<std::pair<std::string_view, std::size_t>>& items) {
        AudienceMenuText menu;
        if (auto h = message(archive, ask)) {
            menu.heading = *h;
        }
        for (const auto& [from, n] : items) {
            if (auto t = message(from, n)) {
                menu.entries.push_back(*t);
            }
        }
        return menu;
    };
    const std::string_view jim = "JIMTEXT.LBX", jim2 = "JIMTEXT2.LBX";
    art->treaty_menu =
        menu_of(jim, kMsgTreatyHeading, {{jim, 41}, {jim, 42}, {jim, 43}, {jim, 44}, {jim, 45}, {jim, kMsgCancel}});
    art->break_menu =
        menu_of(jim, kMsgBreakHeading, {{jim, 48}, {jim, 49}, {jim, 50}, {jim, 51}, {jim, 52}, {jim, kMsgCancel}});
    art->war_confirm = menu_of(jim2, kMsgWarAsk, {{jim2, kMsgWarYes}, {jim, kMsgCancel}});
    art->surrender_confirm = menu_of(jim2, kMsgSurrenderAsk, {{jim2, kMsgSurrenderYes}, {jim, kMsgCancel}});
    art->counter_menu = menu_of(jim, kMsgCounterHeading, {{jim, kMsgAgree}, {jim, kMsgForgetIt}});
    if (auto t = message(jim, kMsgCounterHeading + 1)) {
        art->counter_heading_2 = *t;
    }
    art->demand_menu = menu_of(jim, kMsgDemandHeading,
                               {{jim, 54},
                                {jim, 55},
                                {jim, 56},
                                {jim, 57},
                                {jim, 58},
                                {jim, 59},
                                {jim, 60},
                                {jim, 61},
                                {jim, 62},
                                {jim, kMsgCancel}});
    art->gift_menu =
        menu_of(jim, kMsgGiftHeading, {{jim, 64}, {jim, 65}, {jim, 66}, {jim, 67}, {jim, 68}, {jim, kMsgCancel}});
    for (std::size_t k = 0; k < 3; ++k) {
        if (auto t = message(jim, 71 + k)) {
            art->demand_pick_headings[k] = *t;
        }
    }
    // The other prompts and words; a missing one stays empty.
    if (auto t = message(jim2, kMsgMoneyHeading)) {
        art->money_heading = *t;
    }
    if (auto t = message(jim2, kMsgMapHeading)) {
        art->map_heading = *t;
    }
    if (auto t = message(jim2, 72)) {
        art->offer_tribute_text = *t;  // "<percent> tribute treaty": code 0x82 = the percent
    }
    if (auto t = message(jim2, 58)) {
        art->offer_system_text = *t;  // "<star> system": code 0x81 = the star name
    }
    if (auto t = message(jim2, kMsgSystemDemand)) {
        art->system_demand_heading = *t;
    }
    if (auto t = message(jim2, kMsgSystemGift)) {
        art->system_gift_heading = *t;
    }
    if (auto t = message(jim2, kMsgExchangeHeading)) {
        art->exchange_heading = *t;
    }
    if (auto t = message(jim2, kMsgExchangeQuestion)) {
        art->exchange_question = *t;
    }
    if (auto t = message(jim2, kMsgExchangeOffer)) {
        art->exchange_offer = *t;
    }
    if (auto t = message(jim2, kMsgExchangeAgreed)) {
        art->exchange_agreed = *t;
    }
    for (const auto& [number, text] :
         std::initializer_list<std::pair<std::size_t, std::string*>>{{4, &art->exchange_answer_heading},
                                                                     {48, &art->exchange_wanted},
                                                                     {50, &art->exchange_refused},
                                                                     {51, &art->better_wanted},
                                                                     {9, &art->accept_heading}}) {
        if (auto t = message(jim2, number)) {
            *text = *t;
        }
    }
    art->better_menu = menu_of(jim2, 54, {{jim2, 52}, {jim2, 53}, {jim2, 64}, {jim, kMsgCancel}});
    if (auto t = message(jim, kMsgPreviousPage)) {
        art->previous_page = *t;
    }
    if (auto t = message(jim, kMsgNextPage)) {
        art->next_page = *t;
    }
    if (auto t = message(jim, kMsgCancel)) {
        art->cancel = *t;
    }
    if (auto names = assets.shown_tech_names()) {
        art->tech_names = **names;
    }

    // The greeting (or the refusal): one of the alternative wordings of a diplomacy message entry.
    const std::size_t number = view.talks ? kGreeting + (view.dislikes ? 1 : 0) : view.refusal_message;
    const auto entry = load_diplomacy_message(assets, static_cast<int>(number));
    if (!entry) {
        return fail(entry.error());
    }
    art->friendly[static_cast<int>(number)] = entry->flag != 0;
    if (entry->used_slots > 0) {
        sim::Rng rng(view.greeting_wording);
        const std::size_t slot = view.statement && view.pick
                                     ? *view.pick % entry->used_slots
                                     : rng.rnd(static_cast<std::uint32_t>(entry->used_slots)) - 1;
        art->message = said(entry->slots[slot], view);
    }
    // The replies the proposals and answers can have: the messages 0x42 and 0x82..0xAF with their wordings; the two
    // greetings before them can come back after a demand in Classic.
    for (std::size_t n = 0x42; n <= 0xAF; ++n) {
        if (n > 0x42 && n < kGreeting) {
            continue;
        }
        const auto parsed = load_diplomacy_message(assets, static_cast<int>(n));
        if (parsed) {
            art->friendly[static_cast<int>(n)] = parsed->flag != 0;
        }
        for (std::size_t k = 0; parsed && k < parsed->used_slots; ++k) {
            // In what an empire says 0x86 is a star, too; only in the header it is the race. An answer that has no star
            // to name loses the code here (texts of a mod), so that no mark stays on the screen.
            std::string text = parsed->slots[k];
            std::ranges::replace(text, static_cast<char>(0x86), static_cast<char>(kStarMarker));
            if (!names_star(static_cast<int>(n))) {
                std::erase(text, static_cast<char>(kStarMarker));
            }
            art->replies[static_cast<int>(n)].push_back(said(text, view));
        }
    }
    if (view.request.message != 0) {
        if (auto error = add_audience_request(assets, view, viewer_race, other_race, *art)) {
            return fail(std::move(*error));
        }
    }
    OPENMOO2_LOG_DEBUG("ui", "audience art: race {}, {} menu entries, talks {}, message {}, request message {}", race,
                       view.entry_count, view.talks, number, view.request.message);
    return std::shared_ptr<const AudienceArt>{std::move(art)};
}

std::uint8_t audience_wordings(Assets& assets, std::size_t message) {
    const auto entry = load_diplomacy_message(assets, static_cast<int>(message));
    return entry ? entry->used_slots : std::uint8_t{0};
}

namespace {

// The greeting wrapped to the message width, in the bottom box's style.
render::ParagraphLayout message_layout(const render::FontSet& fonts, const std::string& message) {
    render::ParagraphStyle ps;
    ps.font = kHeaderFont;
    ps.colours[0] = colours_of(0xF8, 0xFD);
    ps.outline_style = 4;
    ps.outline_colour = 0;
    return render::layout_paragraph(fonts, ps, message, kMessageWidth);
}

// Top row of the block, centred on kMessageCentreY.
std::int32_t message_top(const render::ParagraphLayout& layout) {
    return kMessageCentreY - (layout.height() + 1) / 2;
}

// One line of the message, centred, drawn inside `part` only.
void draw_message_line(render::Framebuffer8& fb, const render::FontSet& fonts, const render::ParagraphLayout& layout,
                       std::size_t line, std::int32_t y, const render::ClipRect& part) {
    render::ParagraphLayout one = layout;
    one.lines = {layout.lines[line]};
    std::int32_t w = 0;
    for (const auto& run : layout.lines[line].runs) {
        render::TextStyle ts = style_of(colours_of(0xF8, 0xFD));  // (width only)
        ts.hspace = layout.style.hspace;
        w += render::text_width(fonts, ts, run.text);
    }
    render::draw_paragraph(fb, fonts, one, {kMessageCentreX - w / 2, y}, &part);
}

// Left edge of the message box, down to a multiple of 4.
constexpr std::int32_t kMessageLeft = (kMessageCentreX - kMessageWidth / 2) / 4 * 4;

// The outline of a message in the row above its first line.
AudienceColumns outline_above(const render::FontSet& fonts, const render::ParagraphLayout& layout) {
    AudienceColumns out;
    constexpr std::uint8_t kBlank = 1;
    render::Framebuffer8 strip({kScreenSize.w, 2}, kBlank);
    draw_message_line(strip, fonts, layout, 0, 1, {0, 0, kScreenSize.w - 1, 0});
    for (std::int32_t x = 0; x < kScreenSize.w; ++x) {
        out[static_cast<std::size_t>(x)] = strip.at({x, 0}) != kBlank;
    }
    return out;
}

// The message at the bottom: wrapped, every line centred, the block centred vertically. The original marks the
// rectangle from the left edge of its box and from its first row on, so the outline left of the box is missing, and the
// row above the first line shows only what other things marked there (`audience_outline`).
void draw_message(Surface& surface, const AudienceArt& art, const AudienceState& state) {
    const render::FontSet& fonts = *art.fonts;
    struct Shown {
        std::int32_t first = 0, last = 0, top = 0;
        bool blank = false;
        AudienceColumns outline{};
    };
    std::vector<Shown> shown;
    const auto add = [&](const std::string& message, std::int32_t first, std::int32_t last) {
        const auto layout = message_layout(fonts, message.empty() ? art.message : message);
        Shown one{
            .first = first, .last = last, .top = message_top(layout), .blank = message == " " || layout.lines.empty()};
        if (!one.blank) {
            one.outline = outline_above(fonts, layout);
        }
        shown.push_back(one);
        return layout;
    };
    for (const AudiencePastMessage& past : state.past) {
        (void)add(past.message, past.first, past.last);
    }
    const auto layout = add(state.message, 0, state.message_frames);
    const std::int32_t top = shown.back().blank ? kScreenSize.h : shown.back().top;
    std::vector<std::int32_t> rows;
    for (const Shown& one : shown) {
        if (!one.blank && one.top - 1 < top && std::ranges::find(rows, one.top - 1) == rows.end()) {
            rows.push_back(one.top - 1);
        }
    }
    for (const std::int32_t row : rows) {
        AudienceColumns columns;
        if (state.empty_room || state.still) {  // nothing moves: the whole screen was copied with the message
            columns = row == top - 1 ? shown.back().outline : AudienceColumns{};
        } else {
            std::vector<AudienceRowText> texts;
            for (const Shown& one : shown) {
                const bool covers = !one.blank && one.top <= row;
                const bool outlined = !one.blank && one.top - 1 == row;
                texts.push_back({.first = one.first,
                                 .last = one.last,
                                 .covers = covers,
                                 .left = kMessageLeft,
                                 .outline = outlined ? one.outline : AudienceColumns{}});
            }
            columns = audience_outline(art, state, row, texts);
        }
        for (std::int32_t x = 0; x < kScreenSize.w; ++x) {
            if (columns[static_cast<std::size_t>(x)]) {
                surface.pixels().put({x, row}, 0);
            }
        }
    }
    if (shown.back().blank) {
        return;
    }
    for (std::size_t i = 0; i < layout.lines.size(); ++i) {
        draw_message_line(surface.pixels(), fonts, layout, i, top + static_cast<std::int32_t>(i) * layout.pitch,
                          {kMessageLeft, top, kScreenSize.w - 1, kScreenSize.h - 1});
    }
}

}  // namespace

namespace {

// A click ended the entrance early: around the hologram the room is still the one of entrance frame `room`.
void draw_cut_room(render::Framebuffer8& out, const AudienceArt& art, std::size_t room, std::size_t loop) {
    if (room >= art.entrance.size() || art.hologram_since.empty()) {
        return;
    }
    for (std::int32_t y = 0; y < kScreenSize.h; ++y) {
        for (std::int32_t x = 0; x < kScreenSize.w; ++x) {
            if (art.hologram_since[static_cast<std::size_t>(y * kScreenSize.w + x)] > loop) {
                out.put({x, y}, art.entrance[room].at({x, y}));
            }
        }
    }
}

}  // namespace

// The room with the hologram, without any text.
void draw_audience_room(render::Framebuffer8& out, const AudienceArt& art, const AudienceState& state) {
    const auto entrance = static_cast<std::int32_t>(kAudienceEntranceFrames);
    const std::int32_t frame = std::max<std::int32_t>(0, state.frame);
    const render::Framebuffer8* picture = nullptr;
    std::size_t loop = 0;
    if (state.empty_room) {
        picture = art.entrance.empty() ? nullptr : &art.entrance.front();
    } else if (state.still && frame >= entrance) {
        picture = &art.still;
    } else if (frame < entrance) {
        if (static_cast<std::size_t>(frame) < art.entrance.size()) {
            picture = &art.entrance[static_cast<std::size_t>(frame)];
        }
    } else if (!art.loop.empty()) {
        loop = audience_loop_picture(frame - entrance) % art.loop.size();
        picture = &art.loop[loop];
    }
    if (picture) {
        out.blit(*picture, {0, 0});
        if (picture != &art.still && frame >= entrance && state.room < entrance - 1) {
            draw_cut_room(out, art, static_cast<std::size_t>(state.room), loop);
        }
    } else {
        out.fill(0);
    }
}

// The room at rest is the entrance's first picture. The ambassador is half transparent, the lamp and the light at his
// feet are not: measured with the room's own lines in the pictures of all 13 races (docs/design/own-pictures.md).
ScenePainting audience_painting(const AudienceArt& art) {
    ScenePainting out;
    Surface colours;
    if (art.palette) {
        colours.apply(*art.palette);
    }
    out.colours = colours.rgb_palette();
    if (!art.entrance.empty()) {
        out.still = art.entrance.front();
    }
    for (const render::Framebuffer8& picture : art.loop) {
        add_moving(out.moving, out, picture);
    }
    out.moving.resize(static_cast<std::size_t>(kScreenSize.w) * static_cast<std::size_t>(kScreenSize.h), 0);
    out.shine = 0.62;
    out.solid_from = 320;
    out.sides = OwnSides::fading;  // its slanted pillars would become a V (#2618)
    out.holes = hole_colours(out.colours);
    return out;
}

TrueScene audience_scene(OwnScene& own, const SceneFrame& frame, const AudienceArt& art, const AudienceState& state) {
    if (!own.fit(frame, [&art] { return audience_painting(art); })) {
        return {};
    }
    render::Framebuffer8 room(kScreenSize);
    draw_audience_room(room, art, state);
    // While the room fills, and in one that stays empty, only what is there now is the original's.
    return own.paint(room, !state.empty_room && state.frame >= static_cast<std::int32_t>(kAudienceEntranceFrames));
}

// The whole scene: room, header, menu, map picker, offered system and message.
void draw_audience(Surface& surface, const AudienceArt& art, const sim::AudienceView& view, const AudienceState& state,
                   std::optional<std::uint8_t> hole) {
    surface.clear_clip();
    if (art.blend_colours) {
        surface.set_blend_colours(*art.blend_colours);
    }
    surface.set_pointer_images(art.pointer_images);
    if (art.palette) {
        surface.apply(*art.palette);
    }
    if (is_new_colour(view.colour) ||
        std::ranges::any_of(view.star_dots, [](const auto& dot) { return dot.colour >= sim::kFirstNewPicture; })) {
        add_empire_colours(surface, kAudienceEmpires);
    }
    if (hole) {
        surface.fill(*hole);
    } else {
        draw_audience_room(surface.pixels(), art, state);
    }
    if ((state.frame < static_cast<std::int32_t>(kAudienceEntranceFrames) && !state.empty_room) || !art.fonts) {
        return;  // no texts while the room still builds up
    }
    const render::FontSet& fonts = *art.fonts;

    // The header: centred at the top in the empire's colour; slot 0 of the glyphs is black.
    const EmpireInk header_ink(surface.palette(), kAudienceEmpires, view.colour);
    const render::TextStyle header = style_of(colours_of(0, header_ink(kHeaderColour[header_ink.row()])), 1);
    print_at(surface, fonts, header, 320 - render::text_width(fonts, header, art.header) / 2, kHeaderY, art.header);

    if (!state.closing && (view.talks || state.level != AudienceLevel::main)) {
        const render::TextStyle normal = style_of(colours_of(0xF8, 0xFD));
        const render::TextStyle chosen = style_of(colours_of(0xFA, 0xFF));
        const render::TextStyle dim = style_of(colours_of(0xF8, 0xFA));
        const AudienceMenuText* sub = menu_text(art, state);
        // The map picker's lines carry a one pixel shadow (lower right) in the dim green (captured).
        const auto shadowed = [&](render::TextStyle style) {
            if (state.map_pick) {
                style.outline_style = 1;
                style.outline_colour = 0xF8;
            }
            return style;
        };
        const std::string& heading = sub == nullptr ? art.heading
                                     : state.level == AudienceLevel::counter && state.second_heading
                                         ? art.counter_heading_2
                                         : sub->heading;
        print_at(surface, fonts, shadowed(normal), kHeadingX,
                 state.system ? kSystemHeadingY : (state.map_pick ? kMapHeadingY : kHeadingY), heading);
        const std::size_t count =
            sub != nullptr ? sub->entries.size() : std::min(view.entry_count, sim::kAudienceEntries);
        for (std::size_t i = 0; i < count; ++i) {
            const bool usable = sub != nullptr ? level_entry_enabled(view, state.level, i) : view.enabled[i];
            const render::TextStyle& style =
                !usable ? dim : (static_cast<std::int32_t>(i) == state.selected ? chosen : normal);
            print_at(surface, fonts, shadowed(style), kHeadingX, entry_top(state, i),
                     sub != nullptr ? sub->entries[i] : art.entries[i]);
        }
    }

    if (state.map_pick || state.system) {
        draw_map_box(surface, view);
    }
    if (state.system) {
        render::TextStyle line = style_of(state.system->home ? colours_of(0xFA, 0xFF) : colours_of(0xF8, 0xFD));
        line.outline_style = 1;  // the shadow of the map picker's lines
        line.outline_colour = 0xF8;
        print_at(surface, fonts, line, kHeadingX, kSystemNameY, state.system->name);
        std::int32_t y = kSystemColonistsY;
        line.font = kSystemFont;
        print_at(surface, fonts, line, kHeadingX, y, state.system->colonists);
        for (const std::string& planet : state.system->planets) {
            y += kSystemPlanetPitch;
            print_at(surface, fonts, line, kHeadingX, y, planet);
        }
    }

    draw_message(surface, art, state);
}

AudienceScreen::AudienceScreen(sim::AudienceView view, std::shared_ptr<const AudienceArt> art)
    : view_(std::move(view)), art_(std::move(art)) {
    shown_message_ = view_.talks ? static_cast<int>(kGreeting) + (view_.dislikes ? 1 : 0) : view_.refusal_message;
    note_mood(shown_message_);
    if (!view_.talks && !view_.statement) {
        state_.empty_room = true;
        state_.frame = static_cast<std::int32_t>(kAudienceEntranceFrames);
    }
    state_.closing = view_.request.message != 0;  // (no menu before the request)
    reset_menu();
    OPENMOO2_LOG_DEBUG(
        "ui", "audience opens: empire {}, race {}, talks {}, statement {}, request message {}, {} entries",
        view_.empire, view_.race, view_.talks, view_.statement, view_.request.message, view_.entry_count);
}

// The mood of message `number` chooses the music; the other texts of the scene leave it as it is, as in the original.
void AudienceScreen::note_mood(int number) {
    if (const auto it = art_->friendly.find(number); it != art_->friendly.end()) {
        hostile_words_ = !it->second;
    }
}

// Number of entries of the menu shown now.
std::size_t AudienceScreen::entry_count() const {
    if (const AudienceMenuText* sub = menu_text(*art_, state_)) {
        return sub->entries.size();
    }
    return std::min(view_.entry_count, sim::kAudienceEntries);
}

// True when entry `i` of the shown menu can be chosen.
bool AudienceScreen::entry_enabled(std::size_t i) const {
    return state_.level == AudienceLevel::main ? view_.enabled[i] : level_entry_enabled(view_, state_.level, i);
}

// The help records for the menu shown now (none while the room builds up).
ScreenHelp AudienceScreen::help() const {
    if (state_.frame < static_cast<std::int32_t>(kAudienceEntranceFrames)) {
        return {};
    }
    constexpr std::array<std::int16_t, 8> kFull{567, 568, 569, 570, 571, 572, 573, 574};
    constexpr std::array<std::int16_t, 4> kRestricted{578, 572, 573, 574};
    constexpr std::array<std::int16_t, 6> kTreaty{576, 577, 578, 579, 580, 613};
    constexpr std::array<std::int16_t, 6> kBreak{582, 583, 584, 585, 586, 613};
    constexpr std::array<std::int16_t, 10> kDemand{588, 589, 590, 591, 592, 593, 594, 595, 596, 613};
    constexpr std::array<std::int16_t, 6> kGift{598, 599, 600, 601, 602, 613};
    const auto menu = [this](std::span<const std::int16_t> records) {
        return help::audience(records, entry_top(state_, 0), kEntryPitch, art_->fonts->faces[kHeaderFont].height);
    };
    switch (state_.level) {
        case AudienceLevel::main:
            if (!view_.talks) {
                break;
            }
            return view_.entry_count == kRestricted.size() ? menu(kRestricted) : menu(kFull);
        case AudienceLevel::treaty:
            return menu(kTreaty);
        case AudienceLevel::break_treaty:
            return menu(kBreak);
        case AudienceLevel::demand:
            return menu(kDemand);
        case AudienceLevel::gift:
            return menu(kGift);
        case AudienceLevel::confirm_war:
            return help::whole_screen(614);
        case AudienceLevel::confirm_surrender:
            return help::whole_screen(612);
        case AudienceLevel::pick:
            if (state_.map_pick) {
                return help::whole_screen(pick_is_demand_ ? 609 : 616);
            }
            if (state_.money_pick) {
                return help::whole_screen(615);
            }
            break;
        case AudienceLevel::counter:
        case AudienceLevel::better:
        case AudienceLevel::system_ask:
        case AudienceLevel::exchange_ask:
        case AudienceLevel::request:
            break;
    }
    return help::whole_screen(help::kAudience);
}

std::int32_t audience_mark_width(const AudienceArt& art, const std::vector<std::string>& lines, std::int32_t most) {
    constexpr std::int32_t kBeside = 10;
    if (!art.fonts) {
        return most;
    }
    const render::TextStyle style = style_of(colours_of(0, 0));
    std::int32_t widest = 0;
    for (const std::string& line : lines) {
        widest = std::max(widest, render::text_width(*art.fonts, style, line));
    }
    return widest > 0 ? std::min(widest + kBeside, most) : most;
}

// The clickable rectangle of entry `i`: as wide as the original's whatever its text, one row over the text and down to
// the first row of the next entry.
render::Rect AudienceScreen::entry_field(std::size_t i) const {
    const std::int32_t top = entry_top(state_, i);
    if (state_.map_pick) {
        return {15, top - 2, 143, 24};  // the one line over the small map
    }
    return {kHeadingX, top - 1, 246, (state_.money_pick ? kMoneyEntryPitch : kEntryPitch) + 1};
}

// The rectangle the letters of entry `i` fill: a text is drawn on a small picture and its edges are looked up there.
render::Rect AudienceScreen::entry_words(std::size_t i) const {
    const AudienceMenuText* sub = menu_text(*art_, state_);
    const std::string& text = sub != nullptr ? sub->entries.at(i) : art_->entries.at(i);
    const render::TextStyle style = style_of(colours_of(1, 1));
    const render::Size room{render::text_width(*art_->fonts, style, text) + 2,
                            art_->fonts->faces[kHeaderFont].height + 2};
    const render::Rect words = letters_place(room, {kHeadingX, entry_top(state_, i)}, [&](render::Framebuffer8& drawn) {
        render::draw_text(drawn, *art_->fonts, style, {0, 0}, text, nullptr);
    });
    return words.empty() ? entry_field(i) : words;  // an empty text has no letters
}

// Two entries share a row: the upper one has it, as the first field of the original's table.
std::int32_t AudienceScreen::entry_at(render::Point at) const {
    for (std::size_t i = 0; i < entry_count(); ++i) {
        if (entry_field(i).contains(at)) {
            return static_cast<std::int32_t>(i);
        }
    }
    return -1;
}

// The entry under the pointer is highlighted, else the first usable one of the shown menu.
void AudienceScreen::reset_menu(bool same_list) {
    if (!same_list) {
        forget_mark();
    }
    state_.selected = 0;
    for (std::size_t i = 0; i < entry_count(); ++i) {
        if (entry_enabled(i)) {
            state_.selected = static_cast<std::int32_t>(i);
            break;
        }
    }
    select_under_pointer();
}

// Highlights the usable entry under the pointer, if any.
void AudienceScreen::select_under_pointer() {
    if (const std::int32_t i = entry_at(pointer_); i >= 0 && entry_enabled(static_cast<std::size_t>(i))) {
        state_.selected = i;
    }
}

// Shows the empire's answer to the last order in its words.
void AudienceScreen::show_reply(const sim::CommandResult& result) {
    if (std::holds_alternative<sim::ExchangeTech>(last_order_) && result.answer == 1) {
        state_.message = art_->exchange_agreed;
        shown_message_ = 0;
        return;
    }
    int number = result.reply;
    int star = names_star(number) && result.offer_kind == 0 ? result.offer_star : -1;
    const bool direct =
        std::holds_alternative<sim::Demand>(last_order_) || std::holds_alternative<sim::OfferGift>(last_order_);
    if (direct) {
        if (number == 0) {
            // Classic repeats the last message, even a yes to an earlier demand.
            number = remake_input() ? kReplyDislike : shown_message_;
            star = remake_input() ? -1 : shown_star_;
        }
    } else if (number == 0 || (number == shown_message_ && (!remake_input() || result.answer != 1))) {
        number = kReplyRefusal;
    }
    show_message(number, result.reply_wording, nullptr, star);
}

// Shows a message of the empire in the wording the generator picks; `offer` fills the item of a counter-offer, `star`
// the star a refusal is about.
void AudienceScreen::show_message(int number, std::uint32_t wording, const sim::CommandResult* offer, int star) {
    const auto it = art_->replies.find(number);
    if (it == art_->replies.end() || it->second.empty()) {
        OPENMOO2_LOG_WARN("ui", "audience: no wording for message {}, the one on screen stays", number);
        return;
    }
    sim::Rng rng(wording);
    const std::string& text = it->second[rng.rnd(static_cast<std::uint32_t>(it->second.size())) - 1];
    state_.message = offer != nullptr ? with_offer(text, *offer) : names_star(number) ? with_star(text, star) : text;
    shown_message_ = number;
    shown_star_ = star;
    note_mood(number);
    OPENMOO2_LOG_DEBUG("ui", "audience: the empire says message {} ({})", number, audience_words(number));
}

// True when the order first goes to the human on the other side; `then` gets it with his answer.
bool AudienceScreen::ask_human(const sim::Command& command, std::function<void(const sim::Command&)> then) {
    if (!handlers_.ask_human || command.consent) {
        return false;
    }
    return ask_human_entry(command, {}, [command, then = std::move(then)](int entry) {
        sim::Command answered = command;
        answered.consent = entry == 0;
        then(answered);
    });
}

// The same with the number of the chosen entry (a better offer and the exchange's pick need more than yes or no).
bool AudienceScreen::ask_human_entry(const sim::Command& command, const std::vector<std::uint16_t>& choices,
                                     std::function<void(int)> then) {
    if (!handlers_.ask_human || command.consent) {
        return false;
    }
    other_side_ =
        handlers_.ask_human(command, choices, pointer_, [this, then = std::move(then)](int entry, render::Point at) {
            OPENMOO2_LOG_DEBUG("ui", "audience: the other human answered with entry {}", entry);
            pointer_ = at;
            restart_scene();  // the scene changes back: a new one, as the other side's was
            then(entry);
            state_.past.clear();  // it starts with the new words
            tracked_message_ = state_.message;
            state_.message_frames = 0;
        });
    OPENMOO2_LOG_DEBUG("ui", "audience: order {} goes to the human of empire {} first: {}", command.order.index(),
                       view_.empire, other_side_ != nullptr);
    if (other_side_ != nullptr) {
        sides_changed();
    }
    return other_side_ != nullptr;
}

// Tells the app that a new scene starts for the other side.
void AudienceScreen::sides_changed() {
    if (handlers_.sides_changed) {
        view_.hostile_theme = handlers_.sides_changed();
    }
}

// The scene as it opens when the sides change: the room at its first picture, the hologram from its first frame.
void AudienceScreen::restart_scene() {
    state_.frame = static_cast<std::int32_t>(kAudienceEntranceFrames);
    state_.room = 0;
    state_.cut = true;
    state_.restarted = true;
    state_.message_frames = 0;
    state_.past.clear();
    state_.pointer.clear();
    ticks_ = 0;
    tracked_message_.clear();
    sides_changed();
}

// Sends a command and shows what came of it. `ends`: the audience is over afterwards (war, surrender).
void AudienceScreen::send_and_show(const sim::Command& command, bool ends) {
    if (ask_human(command, [this, ends](const sim::Command& answered) { send_and_show(answered, ends); })) {
        return;
    }
    const sim::CommandResult result = handlers_.send(command, false);
    OPENMOO2_LOG_INFO("ui", "audience: {} to empire {}: {}, {}, counter-offer {} ({})", sim::order_words(command),
                      view_.empire, result.ok() ? "sent" : "refused by the rules",
                      result.answer == 1 ? "accepted" : "not accepted", counter_words(result.offer_kind),
                      result.message);
    last_order_ = command.order;
    pending_.reset();
    state_.money_pick = false;
    state_.level = AudienceLevel::main;
    if (!result.ok()) {
        reset_menu();
        return;
    }
    show_reply(result);
    if (handlers_.refresh) {
        if (auto view = handlers_.refresh()) {
            // The exchange lines stay as the audience has them until a command builds them again.
            view->offers.exchange = result.exchange_lines ? *result.exchange_lines : view_.offers.exchange;
            std::erase_if(view->offers.exchange, [&](const auto& line) {
                return std::ranges::find(result.exchange_lines_gone, line.first) != result.exchange_lines_gone.end();
            });
            if (view->entry_count == sim::kAudienceEntries) {  // (the restricted menu has no exchange)
                constexpr auto kExchange = static_cast<std::size_t>(sim::AudienceEntry::exchange_tech);
                constexpr auto kDemand = static_cast<std::size_t>(sim::AudienceEntry::demand);  // off only in a war
                view->enabled[kExchange] =
                    view->enabled[kDemand] &&
                    (handlers_.ask_human ? !view->offers.demand_techs.empty() && !view->offers.gift_techs.empty()
                                         : !view->offers.exchange.empty());
            }
            view->hostile_theme = view_.hostile_theme;  // drawn once, when the scene opened
            view_ = std::move(*view);
        }
    }
    if (!view_.talks && !ends) {  // the relations fell to the bottom: after this reply the empire ends the talks
        last_words_ = true;
        wording_ = result.farewell_wording.value_or(result.reply_wording);
        ends = true;
    }
    state_.closing = ends;
    reset_menu();
}

// The item of a counter-offer as the original's text decoder writes it (code 0x90): a tribute treaty (the percent),
// a technology, "<n> BC" or a star system; the first one that is set wins, in that order.
std::string AudienceScreen::offer_item(const sim::CommandResult& offer) const {
    const auto replace = [](std::string text, char code, const std::string& with) {
        std::string out;
        for (const char c : text) {
            if (c == code) {
                out += with;
            } else if (static_cast<unsigned char>(c) < 0x80) {
                out += c;
            }
        }
        return out;
    };
    if (offer.offer_kind == 3 && offer.offer_tribute != 0) {
        return replace(art_->offer_tribute_text, static_cast<char>(0x82), std::to_string(offer.offer_tribute * 5));
    }
    if (offer.offer_kind == 4) {
        const std::size_t at = kFirstAppName + static_cast<std::size_t>(offer.offer_tech);
        return at < art_->tech_names.size() ? art_->tech_names[at] : std::format("#{}", offer.offer_tech);
    }
    if (offer.offer_kind == 1) {
        return std::format("{} BC", offer.offer_bc);
    }
    if (offer.offer_kind == 2) {
        const auto star = static_cast<std::size_t>(offer.offer_star & 0xFF);
        return replace(art_->offer_system_text, static_cast<char>(0x81),
                       star < view_.star_names.size() ? view_.star_names[star] : std::format("#{}", star));
    }
    return {};
}

// Puts the offered item where the message has the offer marker.
std::string AudienceScreen::with_offer(const std::string& text, const sim::CommandResult& offer) const {
    std::string out;
    for (const char c : text) {
        if (static_cast<unsigned char>(c) == kOfferMarker) {
            out += offer_item(offer);
        } else {
            out += c;
        }
    }
    return out;
}

// Puts the star's name where the message has the star marker; nothing for no star.
std::string AudienceScreen::with_star(const std::string& text, int star) const {
    const auto at = static_cast<std::size_t>(star);
    std::string out;
    for (const char c : text) {
        if (static_cast<unsigned char>(c) != kStarMarker) {
            out += c;
        } else if (star >= 0 && at < view_.star_names.size()) {
            out += view_.star_names[at];
        }
    }
    return out;
}

// A treaty proposal: when the empire answers with a counter-offer the question comes first.
void AudienceScreen::propose(std::uint8_t kind) {
    const sim::Command command{
        .player = view_.viewer,
        .order = sim::ProposeTreaty{.other = view_.empire, .kind = kind, .accept_counter = false}};
    if (handlers_.ask_human) {  // a human makes no counter-offer by himself, but may ask for more
        if (!ask_human_entry(command, {}, [this, command](int entry) {
                if (entry == 2) {
                    begin_better(command);
                    return;
                }
                sim::Command answered = command;
                answered.consent = entry == 0;
                send_and_show(answered, false);
            })) {
            send_and_show(command, false);
        }
        return;
    }
    const sim::CommandResult preview = handlers_.send(command, true);
    OPENMOO2_LOG_DEBUG("ui", "audience: treaty {} ({}) proposed to empire {}: counter-offer kind {}", kind,
                       sim::treaty_words(kind), view_.empire, preview.offer_kind);
    if (preview.ok() && preview.offer_kind != 0 && !art_->counter_menu.entries.empty()) {
        pending_ = command;
        show_message(0xAA, preview.offer_wording, &preview);  // "we will agree if you ..."
        state_.level = AudienceLevel::counter;
        state_.second_heading = preview.offer_heading == 1;
        reset_menu();
        return;
    }
    send_and_show(command, false);
}

// The list of a demand (an empire, a technology) or gift (a technology, an amount): the values and their labels.
void AudienceScreen::open_pick(bool demand, std::uint8_t kind) {
    pick_is_demand_ = demand;
    pick_is_exchange_ = false;
    pick_kind_ = kind;
    pick_values_.clear();
    pick_labels_.clear();
    pick_page_ = 0;
    const auto tech_label = [&](std::uint16_t app) {
        const std::size_t at = kFirstAppName + app;
        return at < art_->tech_names.size() ? art_->tech_names[at] : std::format("#{}", app);
    };
    const auto system_label = [&](std::uint8_t star) {
        return star < view_.star_names.size() ? view_.star_names[star] : std::format("#{}", star);
    };
    const auto with_leader = [&](const std::string& text) {
        std::string out;
        for (const char c : text) {
            if (static_cast<unsigned char>(c) == 0x80 || static_cast<unsigned char>(c) == 0x84) {
                out += view_.leader;
            } else if (static_cast<unsigned char>(c) < 0x80) {
                out += c;
            }
        }
        return out;
    };
    if (demand && kind == 7) {
        pick_heading_ = with_leader(art_->system_demand_heading);
        for (const std::uint8_t s : view_.offers.demand_systems) {
            pick_values_.push_back(s);
            pick_labels_.push_back(system_label(s));
        }
    } else if (!demand && kind == 3) {
        pick_heading_ = with_leader(art_->system_gift_heading);
        for (const std::uint8_t s : view_.offers.gift_systems) {
            pick_values_.push_back(s);
            pick_labels_.push_back(system_label(s));
        }
    } else if (demand && kind <= 2) {
        pick_heading_ = art_->demand_pick_headings[kind];
        for (const std::uint8_t e : view_.offers.demand_empires[kind]) {
            pick_values_.push_back(e);
            pick_labels_.push_back(e < view_.empire_names.size() ? view_.empire_names[e] : std::format("#{}", e));
        }
    } else if (demand) {
        pick_heading_ = art_->demand_menu.heading;
        for (const std::uint16_t t : view_.offers.demand_techs) {
            pick_values_.push_back(t);
            pick_labels_.push_back(tech_label(t));
        }
    } else if (kind == 2) {
        constexpr std::size_t kBetterTechs = 8;  // the list of a better offer has one short page (0x1BD5B)
        pick_heading_ = art_->gift_menu.heading;
        for (const std::uint16_t t : view_.offers.gift_techs) {
            if (better_ && pick_values_.size() == kBetterTechs) {
                break;
            }
            pick_values_.push_back(t);
            pick_labels_.push_back(tech_label(t));
        }
    } else {
        pick_heading_ = art_->money_heading;
        for (const std::int32_t m : view_.offers.gift_money) {
            pick_values_.push_back(m);
            pick_labels_.push_back(std::format("{} BC", m));
        }
    }
    OPENMOO2_LOG_DEBUG("ui", "audience: pick list (demand {}, kind {}) with {} values", demand, kind,
                       pick_values_.size());
    state_.level = AudienceLevel::pick;
    state_.money_pick = !demand && kind == 4;
    state_.map_pick = false;
    if (((demand && kind == 7) || (!demand && kind == 3)) && !view_.star_dots.empty()) {
        // The original picks the system on a map of the galaxy: the question is the heading, the prompt the message.
        state_.map_pick = true;
        state_.message = pick_heading_;
        pick_heading_ = art_->map_heading;
        pick_page_ = 0;
        AudienceMenuText& menu = state_.pick;
        menu.heading = pick_heading_;
        menu.entries = {"  " + art_->cancel};
        page_values_ = {-3};
        reset_menu();
        state_.selected = -1;  // the map picker's "cancel" is not highlighted until the pointer is over it (captured)
        select_under_pointer();
        return;
    }
    fill_pick_page();
}

// A click on the map: the candidate star within reach of the pointer is picked (the others do nothing).
void AudienceScreen::map_clicked(render::Point at) {
    if (original_map_) {  // the first star of the table whose field has the pointer, also one that cannot be chosen
        for (std::size_t i = 0; i < view_.star_dots.size(); ++i) {
            const sim::AudienceStarDot& dot = view_.star_dots[i];
            if (render::Rect{dot.field_x, dot.field_y, 6, 6}.contains(at)) {
                const auto star = static_cast<std::int32_t>(i);
                if (std::ranges::find(pick_values_, star) != pick_values_.end()) {
                    pick_star(star);
                }
                return;
            }
        }
        return;
    }
    std::int32_t best = -1;
    std::int32_t best_distance = kMapHitRadius + 1;
    for (const std::int32_t star : pick_values_) {
        if (star < 0 || static_cast<std::size_t>(star) >= view_.star_dots.size()) {
            continue;
        }
        const sim::AudienceStarDot& dot = view_.star_dots[static_cast<std::size_t>(star)];
        const std::int32_t d = std::max(std::abs(dot.x - at.x), std::abs(dot.y - at.y));
        if (d < best_distance) {
            best_distance = d;
            best = star;
        }
    }
    if (best < 0) {
        OPENMOO2_LOG_DEBUG("ui", "audience: map click at {},{}: no candidate star near", at.x, at.y);
        return;
    }
    pick_star(best);
}

// The star of the small map is chosen.
void AudienceScreen::pick_star(std::int32_t star) {
    OPENMOO2_LOG_DEBUG("ui", "audience: map click picks star {}", star);
    state_.map_pick = false;
    page_values_ = {star};
    pick_chosen(0);
}

// The exchange of technology: the picker lists the technologies the empire gives (view_.offers.exchange, in the
// original's order); a pick with a partner technology asks "is it a trade", a line the empire is not interested in is
// sent at once.
void AudienceScreen::open_exchange() {
    pick_is_demand_ = false;
    pick_is_exchange_ = true;
    pick_values_.clear();
    pick_labels_.clear();
    pick_page_ = 0;
    pick_heading_ = art_->exchange_heading;
    if (handlers_.ask_human) {  // another human: every technology he may take (the answer chooses what he gets for it)
        for (const std::uint16_t t : view_.offers.demand_techs) {
            const std::size_t at = kFirstAppName + t;
            pick_values_.push_back(t);
            pick_labels_.push_back(at < art_->tech_names.size() ? art_->tech_names[at] : std::format("#{}", t));
        }
    }
    for (std::size_t k = 0; k < view_.offers.exchange.size() && !handlers_.ask_human; ++k) {
        const std::size_t at = kFirstAppName + view_.offers.exchange[k].first;
        pick_values_.push_back(static_cast<std::int32_t>(k));
        pick_labels_.push_back(at < art_->tech_names.size() ? art_->tech_names[at]
                                                            : std::format("#{}", view_.offers.exchange[k].first));
    }
    OPENMOO2_LOG_DEBUG("ui", "audience: exchange list with {} technologies", pick_values_.size());
    state_.level = AudienceLevel::pick;
    state_.money_pick = false;
    fill_pick_page();
}

// A line of the exchange list (computer empire): sends it, or asks "is it a trade" first.
void AudienceScreen::exchange_picked(std::size_t line) {
    if (line >= view_.offers.exchange.size()) {
        return;
    }
    const auto [take, give] = view_.offers.exchange[line];
    const sim::Command command{.player = view_.viewer,
                               .order = sim::ExchangeTech{.other = view_.empire, .give = give, .take = take}};
    if (give == 0) {  // the empire has nothing it wants for it: its reply comes at once
        send_and_show(command, false);
        return;
    }
    ask_exchange(take, give);
}

// "Is it a trade": the offer in words, agree or forget it.
void AudienceScreen::ask_exchange(std::uint16_t take, std::uint16_t give) {
    const auto name = [&](std::uint16_t app) {
        const std::size_t at = kFirstAppName + app;
        return at < art_->tech_names.size() ? art_->tech_names[at] : std::format("#{}", app);
    };
    std::string text;
    for (const char c : art_->exchange_offer) {
        switch (static_cast<unsigned char>(c)) {
            case 0x80:
                text += view_.leader;
                break;
            case 0x85:
                text += name(take);
                break;
            case 0x83:
                text += name(give);
                break;
            default:
                if (static_cast<unsigned char>(c) < 0x80) {
                    text += c;
                }
                break;
        }
    }
    exchange_pair_ = {take, give};
    OPENMOO2_LOG_DEBUG("ui", "audience: asks whether application {} for {} is a trade", take, give);
    state_.message = text;
    shown_message_ = 0;
    state_.pick = {art_->exchange_question, art_->counter_menu.entries};  // agree, forget it
    state_.level = AudienceLevel::exchange_ask;
    reset_menu();
}

// One page of the list: "previous page" first (after the first page), the items, "next page", then cancel.
void AudienceScreen::fill_pick_page(bool turned) {
    AudienceMenuText& menu = state_.pick;
    menu.heading = pick_heading_;
    menu.entries.clear();
    page_values_.clear();
    const std::size_t lines = state_.level == AudienceLevel::request ? kRequestPage : kPickPage;
    const std::size_t first = pick_page_ * lines;
    if (pick_page_ > 0) {
        menu.entries.push_back(art_->previous_page);
        page_values_.push_back(-1);
    }
    for (std::size_t k = first; k < std::min(first + lines, pick_values_.size()); ++k) {
        menu.entries.push_back("  " + pick_labels_[k]);  // the menu texts start with two blanks, so do the items
        page_values_.push_back(pick_values_[k]);
    }
    if (first + lines < pick_values_.size()) {
        menu.entries.push_back(art_->next_page);
        page_values_.push_back(-2);
    }
    // (the request of an empire ends with the words of the counter-offer's refusal)
    const bool request = state_.level == AudienceLevel::request && !art_->counter_menu.entries.empty();
    menu.entries.push_back(request ? art_->counter_menu.entries.back() : art_->cancel);
    page_values_.push_back(-3);
    reset_menu(turned);
}

// An entry of the pick list: turns the page, cancels, or goes on with the chosen value.
void AudienceScreen::pick_chosen(std::size_t entry) {
    if (entry >= page_values_.size()) {
        return;
    }
    const std::int32_t value = page_values_[entry];
    OPENMOO2_LOG_DEBUG("ui", "audience: pick entry {} (value {})", entry, value);
    if (value == -1 || value == -2) {
        pick_page_ += value == -2 ? 1 : static_cast<std::size_t>(-1);
        fill_pick_page(true);
        other_line_ += entry < page_values_.size() && page_values_[entry] == value ? 0 : 1;
        return;
    }
    if (value == -3 && better_) {
        decline_better();
        return;
    }
    if (value == -3) {
        state_.money_pick = false;
        state_.map_pick = false;
        state_.level = AudienceLevel::main;  // not the menu the list came from
        reset_menu();
        return;
    }
    if (better_) {
        finish_better(value);
        return;
    }
    if (pick_is_exchange_) {
        if (handlers_.ask_human) {
            exchange_human(static_cast<std::uint16_t>(value));
        } else {
            exchange_picked(static_cast<std::size_t>(value));
        }
        return;
    }
    const std::uint8_t other = view_.empire;
    if (pick_is_demand_) {
        send_and_show(
            {.player = view_.viewer,
             .order = sim::Demand{.other = other, .kind = pick_kind_, .target = static_cast<std::uint16_t>(value)}},
            false);
    } else {
        send_and_show(
            {.player = view_.viewer,
             .order = sim::OfferGift{.other = other, .kind = pick_kind_, .amount = static_cast<std::uint16_t>(value)}},
            false);
    }
}

// The human who was proposed to wants more: the proposer says what he adds (docs/re/hotseat.md).
void AudienceScreen::begin_better(const sim::Command& proposal) {
    better_ = proposal;
    std::string text;  // (code 0x80 is the one who asked for more)
    for (const char c : art_->better_wanted) {
        if (static_cast<unsigned char>(c) == 0x80) {
            text += view_.leader;
        } else if (static_cast<unsigned char>(c) < 0x80) {
            text += c;
        }
    }
    state_.message = text;
    shown_message_ = 0;
    // Only what he can give has a line (0x1BD5B), money as in the gift menu with more than 100 BC; with nothing to
    // give the proposal is refused at once.
    const AudienceMenuText& all = art_->better_menu;
    const std::array<std::pair<std::uint8_t, bool>, 3> kinds{{{std::uint8_t{3}, !view_.offers.gift_systems.empty()},
                                                              {std::uint8_t{2}, !view_.offers.gift_techs.empty()},
                                                              {std::uint8_t{4}, view_.offers.gift[4]}}};
    state_.pick = {all.heading, {}};
    better_kinds_.clear();
    for (std::size_t i = 0; i < kinds.size() && i < all.entries.size(); ++i) {
        if (kinds.at(i).second) {
            better_kinds_.push_back(kinds.at(i).first);
            state_.pick.entries.push_back(all.entries[i]);
        }
    }
    OPENMOO2_LOG_DEBUG("ui", "audience: a better offer is wanted, {} kinds of gift possible", better_kinds_.size());
    if (better_kinds_.empty()) {
        decline_better();
        return;
    }
    state_.pick.entries.push_back(all.entries.back());
    state_.level = AudienceLevel::better;
    reset_menu();
}

// Drops the map, money and system parts of the pick level.
void AudienceScreen::leave_pick() {
    state_.money_pick = false;
    state_.map_pick = false;
    state_.system.reset();
}

// The old scene has faded out: the question about the system opens, without a fade-in.
void AudienceScreen::renewed() {
    if (const auto offer = std::exchange(system_offer_, std::nullopt)) {
        ask_system(*offer);
    }
}

// He offers nothing more: the other human's refusal, without another change of sides.
void AudienceScreen::decline_better() {
    OPENMOO2_LOG_DEBUG("ui", "audience: nothing added to the offer, it is refused");
    sim::Command proposal = *better_;
    better_.reset();
    other_answers_.reset();  // the one who asked sits at the computer again (#691)
    leave_pick();
    proposal.consent = false;
    send_and_show(proposal, false);
}

// The other human is asked about a system (0x1A1FD). The original changes the sides, but draws the ambassador the first
// human saw again, not the first human's, and does not change back after the answer. With fix.ui.system_question_side
// the question has the right picture (`AudienceSystem::asks`); no draw and no answer changes.
void AudienceScreen::ask_system(const sim::Command& proposal) {
    restart_scene();
    leave_pick();
    better_ = proposal;
    OPENMOO2_LOG_DEBUG("ui", "audience: the other human is asked about star {}",
                       std::get<sim::ProposeTreaty>(proposal.order).pay_value);
    state_.system = handlers_.describe_system(std::get<sim::ProposeTreaty>(proposal.order).pay_value);
    state_.pick = {state_.system->heading, {state_.system->accept, state_.system->reject}};
    state_.message = state_.system->question;
    tracked_message_ = state_.message;
    shown_message_ = 0;
    state_.level = AudienceLevel::system_ask;
    reset_menu();
}

// The added gift is chosen: asks the human again with the richer proposal.
void AudienceScreen::finish_better(std::int32_t value) {
    sim::Command proposal = *better_;
    better_.reset();
    auto& order = std::get<sim::ProposeTreaty>(proposal.order);
    order.pay_kind = pick_kind_ == 4 ? 1 : (pick_kind_ == 3 ? 2 : 4);
    order.pay_value = static_cast<std::uint16_t>(value);
    OPENMOO2_LOG_DEBUG("ui", "audience: better offer adds kind {} value {}", order.pay_kind, order.pay_value);
    if (order.pay_kind == 2 && handlers_.describe_system) {
        other_answers_ = handlers_.other_answers ? handlers_.other_answers() : nullptr;
        system_offer_ = proposal;  // asked after the fade-out (`renewed`); the picture stays as it is until then
        return;
    }
    leave_pick();
    if (!ask_human_entry(proposal, {}, [this, proposal](int entry) {
            sim::Command answered = proposal;
            answered.consent = entry == 0;
            send_and_show(answered, false);
        })) {
        send_and_show(proposal, false);
    }
}

// The exchange with a human: he picks what he wants for it; cancelling leaves the words he was shown on screen.
void AudienceScreen::exchange_human(std::uint16_t take) {
    const sim::Command command{.player = view_.viewer,
                               .order = sim::ExchangeTech{.other = view_.empire, .give = 0, .take = take}};
    const std::vector<std::uint16_t> choices = view_.offers.gift_techs;
    if (!ask_human_entry(command, choices, [this, take, choices](int entry) {
            if (entry < 0 || static_cast<std::size_t>(entry) >= choices.size()) {
                const std::size_t at = kFirstAppName + take;
                std::string text;
                for (const char c : art_->exchange_wanted) {
                    if (static_cast<unsigned char>(c) == 0x80) {
                        text += view_.viewer_leader;
                    } else if (static_cast<unsigned char>(c) == 0x85) {
                        text += at < art_->tech_names.size() ? art_->tech_names[at] : std::format("#{}", take);
                    } else if (static_cast<unsigned char>(c) < 0x80) {
                        text += c;
                    }
                }
                state_.message = text;
                shown_message_ = 0;
                state_.level = AudienceLevel::main;
                reset_menu();
                return;
            }
            ask_exchange(take, choices[static_cast<std::size_t>(entry)]);
        })) {
        state_.level = AudienceLevel::main;
        reset_menu();
    }
}

// A menu entry was chosen: opens a submenu or list, or sends the order.
void AudienceScreen::choose(std::size_t entry) {
    static constexpr std::array<std::string_view, 13> kLevels{
        "main menu",     "treaty menu",       "end-treaty menu",    "war question", "surrender question",
        "counter-offer", "better offer",      "system question",    "demand menu",  "gift menu",
        "pick list",     "exchange question", "answer to a request"};
    OPENMOO2_LOG_DEBUG(
        "ui", "audience: entry {} chosen in the {}{}{}", entry, kLevels[static_cast<std::size_t>(state_.level)],
        state_.level == AudienceLevel::main ? ": " : "",
        state_.level == AudienceLevel::main ? audience_words(view_.messages[entry]) : std::string_view{});
    const bool asks_first = state_.level == AudienceLevel::main &&
                            (view_.messages[entry] == 36 || view_.messages[entry] == 37);  // war, surrender
    if (!asks_first && state_.level != AudienceLevel::better) {  // (the words about a better offer stay)
        state_.message = " ";  // a click on any other menu entry clears the message line (captured)
    }
    const std::uint8_t other = view_.empire;
    const auto player = view_.viewer;
    switch (state_.level) {
        case AudienceLevel::main: {
            // The entries are told apart by their message: the restricted menu has fewer and other ones.
            switch (view_.messages[entry]) {
                case 31:
                    state_.level = AudienceLevel::treaty;
                    reset_menu();
                    break;
                case 32:
                    state_.level = AudienceLevel::break_treaty;
                    reset_menu();
                    break;
                case 36:
                    state_.level = AudienceLevel::confirm_war;
                    reset_menu();
                    break;
                case 37:
                    state_.level = AudienceLevel::confirm_surrender;
                    reset_menu();
                    break;
                case 33:
                    state_.level = AudienceLevel::demand;
                    reset_menu();
                    break;
                case 34:
                    state_.level = AudienceLevel::gift;
                    reset_menu();
                    break;
                case 43:  // the restricted menu's peace treaty
                    propose(3);
                    break;
                case 35:
                    open_exchange();
                    break;
                default:
                    break;
            }
            break;
        }
        case AudienceLevel::treaty:
            if (entry < kTreatyKinds.size()) {
                propose(kTreatyKinds[entry]);
            } else {
                state_.level = AudienceLevel::main;
                reset_menu();
            }
            break;
        case AudienceLevel::break_treaty:
            if (entry < kBreakKinds.size()) {
                send_and_show(
                    {.player = player, .order = sim::BreakTreaty{.other = other, .which = kBreakKinds[entry]}}, false);
            } else {
                state_.level = AudienceLevel::main;
                reset_menu();
            }
            break;
        case AudienceLevel::confirm_war:
            if (entry == 0) {
                send_and_show({.player = player, .order = sim::DeclareWar{.other = other, .at_once = true}}, true);
            } else {
                state_.level = AudienceLevel::main;
                reset_menu();
            }
            break;
        case AudienceLevel::confirm_surrender:
            if (entry == 0) {
                // The original says nothing more: the scene closes at once.
                const sim::Command command{.player = player, .order = sim::Surrender{.other = other}};
                if (!ask_human(command, [this](const sim::Command& answered) {
                        leave_ = handlers_.send(answered, false).ok();  // the next tick ends the scene
                    })) {
                    leave_ = handlers_.send(command, false).ok();
                }
                state_.level = AudienceLevel::main;
                reset_menu();
            } else {
                state_.level = AudienceLevel::main;
                reset_menu();
            }
            break;
        case AudienceLevel::demand:
            if (entry >= art_->demand_menu.entries.size() - 1) {
                state_.level = AudienceLevel::main;
                reset_menu();
            } else if (entry <= 2 || entry == 6 || entry == 7) {
                open_pick(true, static_cast<std::uint8_t>(entry));
            } else {
                send_and_show(
                    {.player = player, .order = sim::Demand{.other = other, .kind = static_cast<std::uint8_t>(entry)}},
                    false);
            }
            break;
        case AudienceLevel::gift:
            if (entry >= art_->gift_menu.entries.size() - 1) {
                state_.level = AudienceLevel::main;
                reset_menu();
            } else if (entry == 2 || entry == 3 || entry == 4) {
                open_pick(false, static_cast<std::uint8_t>(entry));
            } else {
                send_and_show({.player = player,
                               .order = sim::OfferGift{.other = other, .kind = static_cast<std::uint8_t>(entry)}},
                              false);
            }
            break;
        case AudienceLevel::pick:
            pick_chosen(entry);
            break;
        case AudienceLevel::exchange_ask:
            if (entry == 0) {
                const auto [take, give] = exchange_pair_;
                sim::Command command{.player = player,
                                     .order = sim::ExchangeTech{.other = other, .give = give, .take = take}};
                if (handlers_.ask_human) {
                    command.consent = true;  // he chose what he gives for it
                }
                send_and_show(command, false);
            } else {
                // "forget it": nothing changes; the original's message line is empty, with a human it says so
                state_.message = handlers_.ask_human ? art_->exchange_refused : " ";
                shown_message_ = 0;
                state_.level = AudienceLevel::main;
                reset_menu();
            }
            break;
        case AudienceLevel::better:
            if (better_ && entry < better_kinds_.size()) {
                open_pick(false, better_kinds_[entry]);
            } else if (better_) {
                decline_better();
            }
            break;
        case AudienceLevel::system_ask:
            if (better_) {
                sim::Command command = *std::exchange(better_, std::nullopt);
                command.consent = entry == 0;
                leave_pick();
                other_answers_.reset();
                send_and_show(command, false);
            }
            break;
        case AudienceLevel::counter:
            if (pending_) {
                sim::Command command = *pending_;
                std::get<sim::ProposeTreaty>(command.order).accept_counter = entry == 0;
                send_and_show(command, false);
            }
            break;
        case AudienceLevel::request:  // (answered in request_event)
            break;
    }
}

// An event of the scene; opens the other human's screen when an order waits for one.
Transition AudienceScreen::handle(const InputEvent& event) {
    Transition result = react(event);
    if (other_side_) {
        // The original fades the scene out; the other side's stands there at once (#291, recorded).
        return Transition::push(std::move(other_side_)).fading(true, false);
    }
    if (system_offer_) {
        return Transition::renew().fading(true, false);
    }
    result.fade_out = result.kind == Transition::Kind::pop;  // the original fades the scene out when it ends
    return result;
}

// True until the hologram comes. The original's loop (0x17C07) looks for a click before each of its 38 steps, the first
// of which draws the second picture: a click during the last picture still ends the entrance and does nothing else.
bool AudienceScreen::entrance_runs() const noexcept {
    return !state_.cut && state_.frame < static_cast<std::int32_t>(kAudienceEntranceFrames);
}

// The room stays as far as it has been drawn; the hologram comes at once.
void AudienceScreen::skip_entrance() {
    if (entrance_runs()) {
        state_.room = state_.frame;
        state_.frame = static_cast<std::int32_t>(kAudienceEntranceFrames) - 1;
        state_.cut = true;
    }
}

// Keys and clicks: skip the entrance, leave, back out of a submenu, or choose an entry.
Transition AudienceScreen::react(const InputEvent& event) {
    const auto entrance = static_cast<std::int32_t>(kAudienceEntranceFrames);
    // The right button does nothing in the original's field over everything (docs/re/input-fields.md, #2406); the
    // middle one was not tried.
    if (!remake_input() && !lines_act() && event.type == InputEvent::Type::mouse_down &&
        event.button != MouseButton::left) {
        return Transition::stay();
    }
    if (view_.request.message != 0) {
        return request_event(event);
    }
    if (view_.statement || state_.empty_room) {
        if (event.type != InputEvent::Type::key_down && event.type != InputEvent::Type::mouse_down) {
            return Transition::stay();
        }
        if (!entrance_runs()) {
            OPENMOO2_LOG_DEBUG("ui", "audience closes");
            return Transition::pop();
        }
        skip_entrance();  // a click or key skips the entrance
        return Transition::stay();
    }
    if (state_.closing && (event.type == InputEvent::Type::key_down ||
                           (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left))) {
        if (last_words_) {
            OPENMOO2_LOG_DEBUG("ui", "audience: the empire's last words");
            last_words_ = false;
            show_message(kReplyEnds, wording_);
            return Transition::stay();
        }
        OPENMOO2_LOG_DEBUG("ui", "audience closes: its end was announced");
        return Transition::pop();  // the audience was announced to be over
    }
    if (event.type == InputEvent::Type::key_down) {
        if (entrance_runs()) {
            skip_entrance();  // a key skips the entrance
            return Transition::stay();
        }
        if (event.key == Key::function && !escape_leaves_ && state_.level == AudienceLevel::main) {
            OPENMOO2_LOG_DEBUG("ui", "audience closes: function key, as Good Bye in the original");
            return Transition::pop();
        }
        if (event.key == Key::escape && escape_leaves_) {
            if (state_.level == AudienceLevel::counter && pending_ && handlers_.send) {
                choose(1);  // "forget it": the empire was asked, so the proposal counts
                return Transition::stay();
            }
            if (state_.level != AudienceLevel::main && state_.level != AudienceLevel::counter) {
                if (better_) {
                    decline_better();
                    return Transition::stay();
                }
                OPENMOO2_LOG_DEBUG("ui", "audience: escape backs out of menu level {}", static_cast<int>(state_.level));
                state_.money_pick = false;
                state_.map_pick = false;
                // The question goes with its menu, as after "forget it" (#2580).
                state_.message = " ";
                if (state_.level == AudienceLevel::exchange_ask) {
                    state_.message = handlers_.ask_human ? art_->exchange_refused : " ";
                    shown_message_ = 0;
                }
                state_.level = AudienceLevel::main;  // back out of a submenu
                reset_menu();
                return Transition::stay();
            }
            OPENMOO2_LOG_DEBUG("ui", "audience closes: escape");
            return Transition::pop();
        }
    }
    if (event.type == InputEvent::Type::mouse_move || event.type == InputEvent::Type::mouse_down) {
        pointer_ = event.pos;
        const bool menu =
            !state_.closing && (view_.talks || state_.level != AudienceLevel::main) && state_.frame >= entrance;
        const std::int32_t under = menu ? entry_at(event.pos) : -1;
        if (const auto i = static_cast<std::size_t>(under); under >= 0 && entry_enabled(i)) {
            state_.selected = under;
            if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left) {
                if (state_.level == AudienceLevel::main &&
                    i + 1 == entry_count()) {  // the last entry of both menus: "good bye"
                    OPENMOO2_LOG_DEBUG("ui", "audience closes: good bye");
                    return Transition::pop();
                }
                if (handlers_.send) {
                    choose(i);
                }
                return leave_ ? Transition::pop() : Transition::stay();
            }
        }
        if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left && state_.map_pick &&
            handlers_.send && kMapBox.contains(event.pos)) {
            map_clicked(event.pos);
            return Transition::stay();
        }
        if (event.type == InputEvent::Type::mouse_down && entrance_runs()) {
            skip_entrance();  // a click skips the entrance
        }
    }
    return Transition::stay();
}

// The lines that can be chosen sound like a button; dim ones and the room are silent (docs/re/game-audio.md, #1827).
ClickSound AudienceScreen::click_sound(render::Point at) const {
    const std::vector<HeldButton> lines = lines_act() ? held_buttons() : std::vector<HeldButton>{};
    const auto line = std::ranges::find_if(lines, [at](const HeldButton& b) { return b.field.contains(at); });
    return line == lines.end() ? ClickSound::none : line->field == kMapBox ? ClickSound::field : ClickSound::button;
}

// A greeting, a report or an empty room have no lines; a request has them once it is open.
bool AudienceScreen::lines_act() const noexcept {
    if (entrance_runs() || view_.statement || state_.empty_room || state_.closing) {
        return false;
    }
    return view_.request.message != 0 ? question_open() : view_.talks || state_.level != AudienceLevel::main;
}

// Each menu is a question of its own, so is the request of the other empire. A turned page of a list is a new one when
// another entry has come to the clicked line (#2272); the same page line may be clicked on and on.
std::optional<std::int64_t> AudienceScreen::binding_question() const {
    if (!lines_act()) {
        return std::nullopt;
    }
    constexpr std::int64_t kRequested = 100, kPage = 1000;
    return (view_.request.message != 0 ? kRequested : static_cast<std::int64_t>(state_.level)) + (kPage * other_line_);
}

// The lines of the menus and the small map wait for the release, as every field of the original. Without lines Classic
// has one field over everything, as there (the entrance, a greeting, a statement, a refusal, a reply; for the last
// words of an audience it is assumed; docs/re/input-fields.md, #2406).
std::vector<HeldButton> AudienceScreen::held_buttons() const {
    std::vector<HeldButton> out;
    if (!lines_act()) {
        if (!remake_input()) {
            out.push_back(held_everywhere());
        }
        return out;
    }
    const bool request = view_.request.message != 0;
    for (std::size_t i = 0; i < entry_count(); ++i) {
        if (request || entry_enabled(i)) {
            out.push_back({.field = entry_field(i)});
        }
    }
    if (!request && state_.map_pick && handlers_.send) {
        out.push_back({.field = kMapBox});
    }
    return out;
}

MarkFields AudienceScreen::mark_fields() const {
    MarkFields out;
    if (!lines_act() || held_buttons().empty()) {
        return out;  // the entrance, words without a menu
    }
    out.light = MarkLight::green;
    const bool request = view_.request.message != 0;
    const bool list = state_.level == AudienceLevel::pick || (request && !page_values_.empty());
    // A line by what it stands for, so that the mark stays on "next page" when the page is turned.
    constexpr std::int64_t kFirstName = 10;
    const auto name_of = [&](std::size_t i) {
        return kFirstName + (list && i < page_values_.size() ? std::int64_t{page_values_[i]} : static_cast<int>(i));
    };
    const std::int32_t pitch = state_.money_pick ? kMoneyEntryPitch : kEntryPitch;
    const AudienceMenuText* sub = menu_text(*art_, state_);
    const std::int32_t width = audience_mark_width(
        *art_, sub != nullptr ? sub->entries : std::vector(art_->entries.begin(), art_->entries.end()),
        entry_field(0).w);
    for (std::size_t i = 0; i < entry_count(); ++i) {
        const bool leaves = state_.level == AudienceLevel::main && i + 1 == entry_count();
        if (!request && (!entry_enabled(i) || (!handlers_.send && !leaves))) {
            continue;
        }
        render::Rect line = entry_field(i);
        line.h = std::min(line.h, pitch);  // the last row is the next line's, too
        line.w = std::min(line.w, width);
        const std::int64_t name = name_of(i);
        // The letters stand at the head of the field: the light has them in its middle (#2432).
        constexpr std::int32_t kCapitals = 12;
        out.add_line(line, name, (line.h - kCapitals) / 2 - (entry_top(state_, i) - line.y));
        if (list && (name == kFirstName - 1 || name == kFirstName - 2)) {
            out.steps.push_back(line);
            (name == kFirstName - 1 ? out.page_up : out.page_down) = line;
        }
    }
    switch (state_.level) {
        case AudienceLevel::confirm_war:
        case AudienceLevel::confirm_surrender:
        case AudienceLevel::break_treaty:  // no question follows
        case AudienceLevel::counter:
        case AudienceLevel::exchange_ask:
        case AudienceLevel::system_ask:
        case AudienceLevel::request:
            out.first = out.places.empty() ? 0 : out.places.size() - 1;
            break;
        case AudienceLevel::main:
        case AudienceLevel::treaty:
        case AudienceLevel::better:
        case AudienceLevel::demand:
        case AudienceLevel::gift:
        case AudienceLevel::pick:
            break;
    }
    if (request || !state_.map_pick || !handlers_.send) {
        return out;
    }
    // The stars of the small map that can be chosen; of two on one pixel the mouse gets the first one, too.
    const std::size_t lines = out.places.size();
    for (const std::int32_t star : pick_values_) {
        if (star < 0 || static_cast<std::size_t>(star) >= view_.star_dots.size()) {
            continue;
        }
        const sim::AudienceStarDot& dot = view_.star_dots[static_cast<std::size_t>(star)];
        const render::Rect place{dot.x - kMapHitRadius, dot.y - kMapHitRadius, 2 * kMapHitRadius + 1,
                                 2 * kMapHitRadius + 1};
        if (kMapBox.contains(render::Point{dot.x, dot.y}) && std::ranges::find(out.places, place) == out.places.end()) {
            out.add(place, kFirstName + star);
        }
    }
    out.first = out.places.size() > lines ? lines : 0;
    return out;
}

void AudienceScreen::stand_still() {
    state_.still = true;
    state_.frame = static_cast<std::int32_t>(kAudienceEntranceFrames);
}

bool AudienceScreen::next_frame(std::int32_t& clock) noexcept {
    constexpr std::int32_t kClockPerScreenTick = 18207;  // 18.2065 Hz x 1000: the clock ticks of one 1/60 s
    constexpr std::int32_t kClockPerFrame = 2 * 60000;   // two 18.2 Hz ticks in the same unit
    clock += kClockPerScreenTick;
    if (clock < kClockPerFrame) {
        return false;
    }
    clock -= kClockPerFrame;
    return true;
}

// One screen tick: the next picture of the entrance or of the loop.
Transition AudienceScreen::tick() {
    if (leave_ && handlers_.ask_human) {
        OPENMOO2_LOG_DEBUG("ui", "audience closes after the surrender");
        return Transition::pop().fading(true, false);
    }
    if (state_.still || state_.empty_room) {
        return Transition::stay();
    }
    if (!next_frame(ticks_)) {
        return Transition::stay();
    }
    track_message();
    ++state_.message_frames;
    for (AudiencePastMessage& past : state_.past) {
        ++past.first;
        ++past.last;
    }
    ++state_.frame;
    return Transition::stay();
}

// When the message changed, keeps the old one as past: parts of its outline can stay.
void AudienceScreen::track_message() {
    if (state_.message != tracked_message_) {
        state_.past.push_back({tracked_message_, 1, state_.message_frames + 1});
        tracked_message_ = state_.message;
        state_.message_frames = 0;
    }
}

void AudienceScreen::draw(Surface& surface) {
    track_message();
    const OwnScene& own = own_shown();
    const std::optional<std::uint8_t> hole = own.shown() ? std::optional{own.hole()} : std::nullopt;
    if (!other_scene()) {
        draw_audience(surface, *art_, view_, state_, hole);
        return;
    }
    sim::AudienceView asked = view_;  // the map stays, the name at the top is the asker's
    asked.colour = state_.system->asks_colour;
    draw_audience(surface, art_shown(), asked, state_, hole);
}

}  // namespace openmoo2::ui
