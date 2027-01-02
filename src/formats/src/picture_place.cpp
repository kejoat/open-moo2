// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The table of the palettes each picture is shown with, and looking a picture up in it.
#include "openmoo2/formats/picture_place.hpp"

#include <algorithm>
#include <array>

namespace openmoo2::formats {
namespace {

using Under = PaletteUnder;

// ---- groups of palette parts, by the screen that lays them down ----------------------------------------------------

constexpr std::array kMap{Under{"BUFFER0.LBX", 0, 0}};
constexpr std::array kMenu{Under{"MAINMENU.LBX", 1, 1}};
constexpr std::array kMenuLoad{Under{"MAINMENU.LBX", 21, 21}};
constexpr std::array kInvaders{Under{"ANTAROOM.LBX", 0, 0}};
constexpr std::array kCouncil{Under{"COUNCIL.LBX", 0, 0}};
constexpr std::array kNews{Under{"EVENTS.LBX", 0, 0}};
constexpr std::array kInformation{Under{"INFO.LBX", 1, 1}};
constexpr std::array kPlanetsList{Under{"PLNTSUM.LBX", 0, 0}};
constexpr std::array kColoniesList{Under{"COLSUM.LBX", 0, 0}};
constexpr std::array kBuild{Under{"COLBLDG.LBX", 0, 0}};
constexpr std::array kRaces{Under{"RACES.LBX", 0, 0}};
constexpr std::array kReport{Under{"RACERPRT.LBX", 0, 0}};
constexpr std::array kScience{Under{"SCIENCE.LBX", 0, 0}};
constexpr std::array kScore{Under{"SCORE.LBX", 0, 0}};
constexpr std::array kHall{Under{"SCORE.LBX", 15, 15}};
constexpr std::array kColony{Under{"COLONY2.LBX", 49, 49}, Under{"PLANETS.LBX", 0, 29}};
constexpr std::array kWarning{Under{"WARNING.LBX", 0, 0}};
constexpr std::array kConfirm{Under{"CONFIRM.LBX", 0, 0}};
constexpr std::array kNotice{Under{"TEXTBOX.LBX", 0, 0}};
constexpr std::array kInbox{Under{"INBOX.LBX", 0, 0}};
constexpr std::array kPopup{Under{"MAINPUPS.LBX", 52, 52}};
constexpr std::array kPopupIcons{Under{"COLONY2.LBX", 50, 50}};
constexpr std::array kShipWindow{Under{"COMBAT.LBX", 11, 11}};
constexpr std::array kResearchBox{Under{"BUFFER0.LBX", 0, 0}, Under{"TECHSEL.LBX", 14, 14}};
constexpr std::array kAdvisor{Under{"SCIENCE.LBX", 0, 0}, Under{"TECHSEL.LBX", 0, 0}};
constexpr std::array kSettings{Under{"RACEOPT.LBX", 0, 0}, Under{"NEWGAME.LBX", 1, 3}};
constexpr std::array kRaceChoice{Under{"RACEOPT.LBX", 0, 0}, Under{"RACESEL.LBX", 15, 28}};
constexpr std::array kBanners{Under{"RACEOPT.LBX", 0, 0}, Under{"RACESEL.LBX", 32, 32}};
constexpr std::array kBannersOwnRace{Under{"RACEOPT.LBX", 4, 4}, Under{"RACESEL.LBX", 32, 32}};
constexpr std::array kOwnRace{Under{"RACEOPT.LBX", 4, 4}};

// The colours of the eight empires' ships: each block of pictures has its own.
constexpr std::array kShips{Under{"SHIPS.LBX", 49, 49},   Under{"SHIPS.LBX", 99, 99},   Under{"SHIPS.LBX", 149, 149},
                            Under{"SHIPS.LBX", 199, 199}, Under{"SHIPS.LBX", 249, 249}, Under{"SHIPS.LBX", 299, 299},
                            Under{"SHIPS.LBX", 349, 349}, Under{"SHIPS.LBX", 399, 399}, Under{"SHIPS.LBX", 413, 419}};
constexpr std::array kBattleShips{Under{"CMBTSHP.LBX", 44, 44},   Under{"CMBTSHP.LBX", 89, 89},
                                  Under{"CMBTSHP.LBX", 134, 134}, Under{"CMBTSHP.LBX", 179, 179},
                                  Under{"CMBTSHP.LBX", 224, 224}, Under{"CMBTSHP.LBX", 269, 269},
                                  Under{"CMBTSHP.LBX", 314, 314}, Under{"CMBTSHP.LBX", 359, 359}};
constexpr std::array kMonsters{Under{"MONSTER.LBX", 13, 19}};
constexpr std::array kGlobes{
    Under{"CMBTPLNT.LBX", 5, 5},   Under{"CMBTPLNT.LBX", 11, 11}, Under{"CMBTPLNT.LBX", 17, 17},
    Under{"CMBTPLNT.LBX", 23, 23}, Under{"CMBTPLNT.LBX", 29, 29}, Under{"CMBTPLNT.LBX", 35, 35},
    Under{"CMBTPLNT.LBX", 41, 41}, Under{"CMBTPLNT.LBX", 47, 47}, Under{"CMBTPLNT.LBX", 53, 53},
    Under{"CMBTPLNT.LBX", 59, 59}, Under{"CMBTPLNT.LBX", 62, 62}};
constexpr std::array kRooms{Under{"DIPLOMAT.LBX", 0, 0},  Under{"DIPLOMAT.LBX", 1, 1},   Under{"DIPLOMAT.LBX", 2, 2},
                            Under{"DIPLOMAT.LBX", 3, 3},  Under{"DIPLOMAT.LBX", 4, 4},   Under{"DIPLOMAT.LBX", 5, 5},
                            Under{"DIPLOMAT.LBX", 6, 6},  Under{"DIPLOMAT.LBX", 7, 7},   Under{"DIPLOMAT.LBX", 8, 8},
                            Under{"DIPLOMAT.LBX", 9, 9},  Under{"DIPLOMAT.LBX", 10, 10}, Under{"DIPLOMAT.LBX", 11, 11},
                            Under{"DIPLOMAT.LBX", 12, 12}};

// One of a list as a group of its own.
template <std::size_t N>
constexpr std::span<const Under> one(const std::array<Under, N>& all, std::size_t k) {
    return std::span{all}.subspan(k, 1);
}

// ---- numbers that do not keep their colour, as watched (ShownWith::taken) ------------------------------------------

using Taken = NumberRange;
// The map, its boxes and the leaders screen: the colours of the planets shown, or of the ships in the fleet panel.
constexpr std::array kMapTaken{Taken{192, 255}};
// A battle: the ships of both sides, the shot that flies, the planet. The planet's own pictures keep theirs.
constexpr std::array kBattleTaken{Taken{32, 63}, Taken{96, 127}, Taken{144, 175}, Taken{224, 255}};
constexpr std::array kGlobeTaken{Taken{32, 63}, Taken{96, 127}, Taken{144, 175}};
// A globe has the 32 colours of its climate only. The encyclopedia, the charts and the notes show it with these and
// with other base palettes than the battle.
constexpr std::array kClimateTaken{Taken{0, 223}};
// Fighters and the planets of the radar: 80 to 95 become the colours of a side.
constexpr std::array kSideTaken{Taken{32, 63}, Taken{80, 127}, Taken{144, 175}, Taken{224, 255}};
constexpr std::array kDesignTaken{Taken{161, 175}, Taken{192, 239}, Taken{255, 255}};
// The ships of the empires have 1 to 31 and 192 to 223 only: the lists of the colony (build, refit) turn these into
// greys (ui::ship_icon_sprite) and leave every other number to the colours of the colony.
constexpr std::array kShipTaken{Taken{32, 191}, Taken{224, 255}};
constexpr std::array kOtherShipTaken{Taken{161, 175}};
// From here on also the numbers that hold the colours of the empires 9 to 13 (ui::EmpireScreen::spare; a test holds
// both lists together). 255: the frame round what the pointer is on.
constexpr std::array kPulseTaken{Taken{243, 243}, Taken{254, 255}};
constexpr std::array kRacesTaken{Taken{192, 206}, Taken{255, 255}};
constexpr std::array kPlanetsTaken{Taken{208, 208}, Taken{214, 214}, Taken{232, 232}, Taken{244, 244}, Taken{250, 250}};
constexpr std::array kColoniesTaken{Taken{45, 48}, Taken{61, 61}, Taken{73, 74}, Taken{254, 254}};
constexpr std::array kAudienceTaken{Taken{226, 226}, Taken{228, 228}, Taken{232, 232}, Taken{237, 237},
                                    Taken{246, 247}, Taken{249, 249}, Taken{251, 251}, Taken{254, 254}};
constexpr std::array kBannerTaken{Taken{31, 34},   Taken{39, 40},   Taken{42, 42},   Taken{94, 95},   Taken{121, 123},
                                  Taken{125, 125}, Taken{167, 167}, Taken{169, 173}, Taken{202, 205}, Taken{249, 255}};
constexpr std::array kNewsTaken{Taken{184, 247}};  // the picture of the story
// The list of saved games of several players (144 to 159), and their banners.
constexpr std::array kListTaken{Taken{144, 159}, Taken{169, 169}, Taken{171, 171}, Taken{177, 177}, Taken{181, 182},
                                Taken{186, 187}, Taken{196, 196}, Taken{199, 199}, Taken{201, 202}, Taken{208, 208},
                                Taken{212, 213}, Taken{216, 216}, Taken{220, 220}, Taken{222, 224}, Taken{226, 228},
                                Taken{242, 242}, Taken{244, 245}};
// A report and the information screens: 191 to 255 is the picture of a technology.
constexpr std::array kReportTaken{Taken{62, 63}, Taken{65, 66}, Taken{68, 69}, Taken{71, 74}, Taken{191, 255}};
constexpr std::array kInfoTaken{Taken{47, 59}, Taken{61, 62}, Taken{191, 255}};
constexpr std::array kSceneTaken{Taken{0, 191}};  // in the laboratory: the scientist, the turning picture
constexpr std::array kScientistTaken{Taken{149, 255}};
constexpr std::array kTurningTaken{Taken{0, 148}};
constexpr std::array kAdvisorTaken{Taken{0, 148}, Taken{255, 255}};
constexpr std::array kResearchTaken{Taken{192, 223}, Taken{239, 255}};
// What the portrait has left behind, and the banners.
constexpr std::array kPortraitTaken{Taken{31, 34},   Taken{39, 40},   Taken{42, 42},  Taken{94, 95},
                                    Taken{121, 123}, Taken{125, 125}, Taken{128, 255}};

// Font palettes by screen: 0 the map and its lists, 1 the colony, 3 the battle, 4 the ship design, 5 the main menu, 9
// the new game, 11 several players.
constexpr std::uint8_t kOwnColours = kNoBasePalette;

// ---- the table: by archive, then by number; the rows of one picture stand together, the usual way first -------------
constexpr std::array kPlaces{
    PicturePlace{"ANTAROOM.LBX", 1, 1, {0, kInvaders}},
    PicturePlace{"APP_PICS.LBX", 0, 0, {0, kReport, kReportTaken}},
    PicturePlace{"APP_PICS.LBX", 1, 211, {0, kScience, kSceneTaken}},
    PicturePlace{"BEAMS.LBX", 1, 152, {3, {}, kBattleTaken}},
    PicturePlace{"BLDG?.LBX", 0, 359, {1, kColony, kPulseTaken}},
    PicturePlace{"BLDG?.LBX", 0, 359, {1, kBuild, kPulseTaken}},
    PicturePlace{"BUFFER0.LBX", 0, 12, {0, kMap, kMapTaken}},
    PicturePlace{"BUFFER0.LBX", 21, 22, {0, kMap, kMapTaken}},
    PicturePlace{"BUFFER0.LBX", 33, 73, {0, kMap, kMapTaken}},
    PicturePlace{"BUFFER0.LBX", 75, 75, {0, kMap, kMapTaken}},
    PicturePlace{"BUFFER0.LBX", 77, 89, {0, kMap, kMapTaken}},
    PicturePlace{"BUFFER0.LBX", 91, 91, {0, kMap, kMapTaken}},
    PicturePlace{"BUFFER0.LBX", 92, 142, {kOwnColours, {}}},
    PicturePlace{"BUFFER0.LBX", 143, 187, {0, kMap, kMapTaken}},
    PicturePlace{"BUFFER0.LBX", 205, 287, {0, kMap, kMapTaken}},
    PicturePlace{"CMBTFGTR.LBX", 0, 79, {3, {}, kSideTaken}},
    PicturePlace{"CMBTMISL.LBX", 0, 175, {3, {}, kBattleTaken}},
    PicturePlace{"CMBTPLNT.LBX", 0, 4, {3, one(kGlobes, 0), kClimateTaken}},
    PicturePlace{"CMBTPLNT.LBX", 6, 10, {3, one(kGlobes, 1), kClimateTaken}},
    PicturePlace{"CMBTPLNT.LBX", 12, 16, {3, one(kGlobes, 2), kClimateTaken}},
    PicturePlace{"CMBTPLNT.LBX", 18, 22, {3, one(kGlobes, 3), kClimateTaken}},
    PicturePlace{"CMBTPLNT.LBX", 24, 28, {3, one(kGlobes, 4), kClimateTaken}},
    PicturePlace{"CMBTPLNT.LBX", 30, 34, {3, one(kGlobes, 5), kClimateTaken}},
    PicturePlace{"CMBTPLNT.LBX", 36, 40, {3, one(kGlobes, 6), kClimateTaken}},
    PicturePlace{"CMBTPLNT.LBX", 42, 46, {3, one(kGlobes, 7), kClimateTaken}},
    PicturePlace{"CMBTPLNT.LBX", 48, 52, {3, one(kGlobes, 8), kClimateTaken}},
    PicturePlace{"CMBTPLNT.LBX", 54, 58, {3, one(kGlobes, 9), kClimateTaken}},
    PicturePlace{"CMBTPLNT.LBX", 60, 61, {3, one(kGlobes, 10), kGlobeTaken}},
    PicturePlace{"CMBTSFX.LBX", 0, 78, {3, {}, kBattleTaken}},
    PicturePlace{"CMBTSHP.LBX", 0, 43, {3, one(kBattleShips, 0), kBattleTaken}},
    PicturePlace{"CMBTSHP.LBX", 45, 88, {3, one(kBattleShips, 1), kBattleTaken}},
    PicturePlace{"CMBTSHP.LBX", 90, 133, {3, one(kBattleShips, 2), kBattleTaken}},
    PicturePlace{"CMBTSHP.LBX", 135, 178, {3, one(kBattleShips, 3), kBattleTaken}},
    PicturePlace{"CMBTSHP.LBX", 180, 223, {3, one(kBattleShips, 4), kBattleTaken}},
    PicturePlace{"CMBTSHP.LBX", 225, 268, {3, one(kBattleShips, 5), kBattleTaken}},
    PicturePlace{"CMBTSHP.LBX", 270, 313, {3, one(kBattleShips, 6), kBattleTaken}},
    PicturePlace{"CMBTSHP.LBX", 315, 358, {3, one(kBattleShips, 7), kBattleTaken}},
    PicturePlace{"COLBLDG.LBX", 0, 6, {1, kBuild, kPulseTaken}},
    PicturePlace{"COLGCBT.LBX", 0, 21, {1, kColony, kPulseTaken}},
    PicturePlace{"COLONY.LBX", 6, 7, {1, kColony, kPulseTaken}},
    PicturePlace{"COLONY.LBX", 9, 12, {1, kColony, kPulseTaken}},
    PicturePlace{"COLONY.LBX", 9, 12, {1, kBuild, kPulseTaken}},
    PicturePlace{"COLONY.LBX", 16, 16, {1, kColony, kPulseTaken}},
    PicturePlace{"COLONY.LBX", 16, 16, {1, kBuild, kPulseTaken}},
    PicturePlace{"COLONY.LBX", 17, 18, {1, kColony, kPulseTaken}},
    PicturePlace{"COLONY2.LBX", 0, 17, {1, kColony, kPulseTaken}},
    PicturePlace{"COLONY2.LBX", 19, 26, {1, kColony, kPulseTaken}},
    PicturePlace{"COLONY2.LBX", 27, 44, {1, kColoniesList, kColoniesTaken}},
    PicturePlace{"COLONY2.LBX", 46, 48, {kOwnColours, kPopupIcons}},
    PicturePlace{"COLONY2.LBX", 49, 49, {1, kColony, kPulseTaken}},
    PicturePlace{"COLONY2.LBX", 51, 51, {kOwnColours, {}}},
    PicturePlace{"COLONY2.LBX", 52, 52, {1, kColony, kPulseTaken}},
    PicturePlace{"COLONY2.LBX", 52, 52, {1, kColoniesList, kColoniesTaken}},
    PicturePlace{"COLPUPS.LBX", 1, 2, {1, kColony, kPulseTaken}},
    PicturePlace{"COLPUPS.LBX", 4, 6, {1, kColony, kPulseTaken}},
    PicturePlace{"COLPUPS.LBX", 9, 9, {1, kColony, kPulseTaken}},
    PicturePlace{"COLPUPS.LBX", 16, 17, {1, kColony, kPulseTaken}},
    PicturePlace{"COLPUPS.LBX", 19, 22, {1, kColony, kPulseTaken}},
    PicturePlace{"COLROADS.LBX", 0, 155, {1, kColony, kPulseTaken}},
    PicturePlace{"COLSUM.LBX", 0, 20, {1, kColoniesList, kColoniesTaken}},
    PicturePlace{"COLSYSDI.LBX", 11, 60, {1, kColony, kPulseTaken}},
    PicturePlace{"COLSYSDI.LBX", 62, 65, {1, kColony, kPulseTaken}},
    PicturePlace{"COLVEGGI.LBX", 0, 103, {1, kColony, kPulseTaken}},
    PicturePlace{"COMBAT.LBX", 0, 10, {3, {}, kBattleTaken}},
    PicturePlace{"COMBAT.LBX", 5, 5, {kOwnColours, kShipWindow}},
    PicturePlace{"COMBAT.LBX", 12, 37, {3, {}, kBattleTaken}},
    PicturePlace{"COMBAT.LBX", 39, 54, {3, {}, kBattleTaken}},
    PicturePlace{"COMBAT.LBX", 55, 78, {3, {}, kSideTaken}},
    PicturePlace{"COMBAT.LBX", 87, 89, {3, {}, kBattleTaken}},
    PicturePlace{"CONFIRM.LBX", 0, 2, {kOwnColours, kConfirm}},
    PicturePlace{"COUNCIL.LBX", 1, 196, {0, kCouncil}},
    PicturePlace{"DESIGN.LBX", 0, 18, {4, {}, kDesignTaken}},
    PicturePlace{"DESIGN.LBX", 21, 71, {4, {}, kDesignTaken}},
    PicturePlace{"DIPLOMAT.LBX", 13, 14, {0, one(kRooms, 0), kAudienceTaken}},
    PicturePlace{"DIPLOMAT.LBX", 15, 16, {0, one(kRooms, 1), kAudienceTaken}},
    PicturePlace{"DIPLOMAT.LBX", 17, 18, {0, one(kRooms, 2), kAudienceTaken}},
    PicturePlace{"DIPLOMAT.LBX", 19, 20, {0, one(kRooms, 3), kAudienceTaken}},
    PicturePlace{"DIPLOMAT.LBX", 21, 22, {0, one(kRooms, 4), kAudienceTaken}},
    PicturePlace{"DIPLOMAT.LBX", 23, 24, {0, one(kRooms, 5), kAudienceTaken}},
    PicturePlace{"DIPLOMAT.LBX", 25, 26, {0, one(kRooms, 6), kAudienceTaken}},
    PicturePlace{"DIPLOMAT.LBX", 27, 28, {0, one(kRooms, 7), kAudienceTaken}},
    PicturePlace{"DIPLOMAT.LBX", 29, 30, {0, one(kRooms, 8), kAudienceTaken}},
    PicturePlace{"DIPLOMAT.LBX", 31, 32, {0, one(kRooms, 9), kAudienceTaken}},
    PicturePlace{"DIPLOMAT.LBX", 33, 34, {0, one(kRooms, 10), kAudienceTaken}},
    PicturePlace{"DIPLOMAT.LBX", 35, 36, {0, one(kRooms, 11), kAudienceTaken}},
    PicturePlace{"DIPLOMAT.LBX", 37, 38, {0, one(kRooms, 12), kAudienceTaken}},
    PicturePlace{"EVENTS.LBX", 1, 37, {0, kNews, kNewsTaken}},
    PicturePlace{"FLEET.LBX", 0, 110, {0, {}, kMapTaken}},
    PicturePlace{"FLTICONS.LBX", 0, 12, {3, {}, kBattleTaken}},
    PicturePlace{"FLTICONS.LBX", 0, 12, {kOwnColours, kShipWindow}},
    PicturePlace{"GAME.LBX", 0, 7, {0, kMap, kMapTaken}},
    PicturePlace{"GAME.LBX", 9, 18, {0, kMap, kMapTaken}},
    PicturePlace{"GAME.LBX", 20, 25, {5, kMenuLoad}},
    PicturePlace{"GAME.LBX", 27, 29, {0, kMap, kMapTaken}},
    PicturePlace{"GSTAR.LBX", 1, 11, {0, kMap, kMapTaken}},
    PicturePlace{"GSTAR.LBX", 23, 32, {1, kColoniesList, kColoniesTaken}},
    PicturePlace{"INBOX.LBX", 0, 1, {kOwnColours, kInbox}},
    PicturePlace{"INFO.LBX", 0, 25, {0, kInformation, kInfoTaken}},
    PicturePlace{"LOGO.LBX", 0, 1, {kOwnColours, {}}},
    PicturePlace{"MAINMENU.LBX", 0, 1, {5, kMenu}},
    PicturePlace{"MAINMENU.LBX", 3, 20, {5, kMenu}},
    PicturePlace{"MAINMENU.LBX", 21, 21, {5, kMenuLoad}},
    PicturePlace{"MAINPUPS.LBX", 0, 0, {0, kMap, kMapTaken}},
    PicturePlace{"MAINPUPS.LBX", 4, 20, {0, kMap, kMapTaken}},
    PicturePlace{"MAINPUPS.LBX", 48, 51, {0, {}, kMapTaken}},
    PicturePlace{"MAINPUPS.LBX", 52, 52, {kOwnColours, kPopup}},
    PicturePlace{"MAINPUPS.LBX", 53, 55, {0, kMap, kMapTaken}},
    PicturePlace{"MAINPUPS.LBX", 58, 83, {0, kMap, kMapTaken}},
    PicturePlace{"MONSTER.LBX", 0, 12, {3, kMonsters, kBattleTaken}},
    PicturePlace{"MONSTER.LBX", 20, 25, {3, kMonsters, kBattleTaken}},
    PicturePlace{"MULTIGM.LBX", 0, 14, {11, {}, kListTaken}},
    PicturePlace{"MULTIGM.LBX", 19, 21, {11, {}, kListTaken}},
    PicturePlace{"MULTIGM.LBX", 46, 149, {11, {}, kListTaken}},
    PicturePlace{"MULTIGM.LBX", 255, 260, {11, {}, kListTaken}},
    PicturePlace{"NEWGAME.LBX", 1, 28, {9, kSettings}},
    PicturePlace{"OFFICER.LBX", 0, 209, {0, {}, kMapTaken}},
    PicturePlace{"OFFICER.LBX", 210, 276, {1, kColony, kPulseTaken}},
    PicturePlace{"OFFICER.LBX", 277, 343, {3, {}, kBattleTaken}},
    PicturePlace{"PATCH13.LBX", 0, 0, {9, kOwnRace, kPortraitTaken}},
    PicturePlace{"PATCH13.LBX", 1, 1, {9, kRaceChoice}},
    PicturePlace{"PLANETS.LBX", 0, 29, {1, kColony, kPulseTaken}},
    PicturePlace{"PLNTSUM.LBX", 0, 83, {0, kPlanetsList, kPlanetsTaken}},
    PicturePlace{"RACEICON.LBX", 0, 170, {1, kColony, kPulseTaken}},
    PicturePlace{"RACEICON.LBX", 0, 170, {1, kColoniesList, kColoniesTaken}},
    PicturePlace{"RACEICON.LBX", 0, 170, {1, kBuild, kPulseTaken}},
    PicturePlace{"RACEICON.LBX", 0, 170, {kOwnColours, kPopupIcons}},
    PicturePlace{"RACEOPT.LBX", 0, 0, {9, kSettings}},
    PicturePlace{"RACEOPT.LBX", 0, 0, {9, kRaceChoice}},
    PicturePlace{"RACEOPT.LBX", 0, 0, {9, kBanners, kBannerTaken}},
    PicturePlace{"RACEOPT.LBX", 1, 6, {9, kOwnRace, kPortraitTaken}},
    PicturePlace{"RACERPRT.LBX", 0, 9, {0, kReport, kReportTaken}},
    PicturePlace{"RACES.LBX", 0, 3, {0, kRaces, kRacesTaken}},
    PicturePlace{"RACES.LBX", 5, 63, {0, kRaces, kRacesTaken}},
    PicturePlace{"RACES.LBX", 32, 58, {0, kReport, kReportTaken}},
    PicturePlace{"RACESEL.LBX", 0, 29, {9, kRaceChoice}},
    PicturePlace{"RACESEL.LBX", 32, 32, {9, kBanners, kBannerTaken}},
    PicturePlace{"RACESEL.LBX", 32, 32, {9, kBannersOwnRace, kBannerTaken}},
    PicturePlace{"RACESEL.LBX", 33, 33, {9, kRaceChoice}},
    PicturePlace{"RACESEL.LBX", 34, 137, {9, kBanners, kBannerTaken}},
    PicturePlace{"RACESEL.LBX", 34, 137, {9, kBannersOwnRace, kBannerTaken}},
    PicturePlace{"REFITPUP.LBX", 0, 4, {1, kBuild, kPulseTaken}},
    PicturePlace{"SCIENCE.LBX", 1, 2, {0, kScience, kSceneTaken}},
    PicturePlace{"SCORE.LBX", 0, 14, {0, kScore}},
    PicturePlace{"SCORE.LBX", 15, 15, {0, kHall}},
    PicturePlace{"SHIPS.LBX", 0, 48, {0, one(kShips, 0), kShipTaken}},
    PicturePlace{"SHIPS.LBX", 0, 48, {0, {}, kShipTaken}},
    PicturePlace{"SHIPS.LBX", 50, 98, {0, one(kShips, 1), kShipTaken}},
    PicturePlace{"SHIPS.LBX", 50, 98, {0, {}, kShipTaken}},
    PicturePlace{"SHIPS.LBX", 100, 148, {0, one(kShips, 2), kShipTaken}},
    PicturePlace{"SHIPS.LBX", 100, 148, {0, {}, kShipTaken}},
    PicturePlace{"SHIPS.LBX", 150, 198, {0, one(kShips, 3), kShipTaken}},
    PicturePlace{"SHIPS.LBX", 150, 198, {0, {}, kShipTaken}},
    PicturePlace{"SHIPS.LBX", 200, 248, {0, one(kShips, 4), kShipTaken}},
    PicturePlace{"SHIPS.LBX", 200, 248, {0, {}, kShipTaken}},
    PicturePlace{"SHIPS.LBX", 250, 298, {0, one(kShips, 5), kShipTaken}},
    PicturePlace{"SHIPS.LBX", 250, 298, {0, {}, kShipTaken}},
    PicturePlace{"SHIPS.LBX", 300, 348, {0, one(kShips, 6), kShipTaken}},
    PicturePlace{"SHIPS.LBX", 300, 348, {0, {}, kShipTaken}},
    PicturePlace{"SHIPS.LBX", 350, 398, {0, one(kShips, 7), kShipTaken}},
    PicturePlace{"SHIPS.LBX", 350, 398, {0, {}, kShipTaken}},
    PicturePlace{"SHIPS.LBX", 400, 448, {0, one(kShips, 8), kOtherShipTaken}},
    PicturePlace{"SPHERSFX.LBX", 0, 1, {3, {}, kBattleTaken}},
    PicturePlace{"SR_R?_??.LBX", 0, 0, {0, kScience, kScientistTaken}},
    PicturePlace{"STARBG.LBX", 0, 2, {0, kMap, kMapTaken}},
    PicturePlace{"STARBG.LBX", 6, 53, {0, kMap, kMapTaken}},
    PicturePlace{"TANM_???.LBX", 0, 0, {0, kScience, kTurningTaken}},
    PicturePlace{"TECHSEL.LBX", 0, 13, {0, kAdvisor, kAdvisorTaken}},
    PicturePlace{"TECHSEL.LBX", 14, 27, {0, kResearchBox, kResearchTaken}},
    PicturePlace{"TEXTBOX.LBX", 0, 3, {kOwnColours, kNotice}},
    PicturePlace{"TURNSUM.LBX", 0, 3, {0, kMap, kMapTaken}},
    PicturePlace{"WARNING.LBX", 0, 0, {kOwnColours, kWarning}},
};

// A to Z without the computer's language settings.
constexpr char upper(char c) noexcept {
    return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
}

// The name fits the row's, where '?' stands for one digit or letter.
bool fits(std::string_view row, std::string_view name) noexcept {
    return std::ranges::equal(row, name, [](char wanted, char given) {
        const char c = upper(given);
        return wanted == c || (wanted == '?' && ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z')));
    });
}

}  // namespace

std::span<const PicturePlace> picture_places() noexcept {
    return kPlaces;
}

std::vector<ShownWith> shown_with(std::string_view archive, std::size_t entry) {
    std::vector<ShownWith> out;
    for (const PicturePlace& p : kPlaces) {
        if (entry >= p.first && entry <= p.last && fits(p.archive, archive)) {
            out.push_back(p.shown);
        }
    }
    return out;
}

}  // namespace openmoo2::formats
