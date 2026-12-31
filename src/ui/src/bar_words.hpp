// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The words of the map's bottom bar, dot by dot, our own letters (#2626, sample "Deck"): one text for each row,
// '.' = metal, 'a' to 'y' = ink from 1/25 to full.
#include <array>
#include <string_view>

namespace openmoo2::ui::bar_words {

using WordRows = std::array<std::string_view, 9>;

// The long bar's words from left to right.
// clang-format off
inline constexpr std::array<WordRows, 8> kLong{{
    // COLONIES
    {{"...cqwwn....kuwvf...swi....aowwra..bwwg..uwd.fwv..pwwwwwp.aowwvi",
      "..gwwtwwh..rwvvww...wwa...cwwtwwr..jwwn.bww..nwn..wwsrrrf.wworww",
      ".bwwe.rwn.nwq..wwe.gwu....vwj.iww..rwwv.jwo..vwf.dww.....nwj..rr",
      ".owm.....bww...wwd.owm...kwr..eww..wwwwcrwg.cww..lwujjj..swwnf..",
      ".wwc.....lwp..bww..wwe...uwg..jwq.fwrrwlww..kwq..twwwwv..gwwwwu.",
      "dww......rwk..mwp.dww....wwb..uwh.nwkjwwws..rwi..wwcaa.....gqwwe",
      "eww..uwj.swn.ewwb.lwp....wwf.mwt..vwcbwwwk..wwb.hwt.....twe..ww.",
      ".wwuwwo..lwwswwg..swvrrr.uwwuwva.cwv..vwwc.gwu..pwwrrrj.twuouwj.",
      ".gvwui....pwwqc...wwwwwq.ctwwm...kwn..nwv..owm..wwwwwwg.dtwwsg.."}},
    // PLANETS
    {{"..dwwwwwwh..swi.......fwwg....wwj..dwu..owwwwww.lwwwwwww..luwwra",
      "..lwvrrwwv..wwa.......vwwj...hwwt..kwn..vwtrrrr.nrtwwrro.twrowwp",
      "..swi..iwu.gwu.......nwmwl...owwwb.swf.cww........hwt...jwr..irl",
      "..wwa..qwm.owm......dwndwo...wwtwl.ww..jwvjjjg....pwl...owwqjb..",
      ".gwwvvwwv..vwf......uw.cwq..cwvgwvgwr..rwwwwwl....wwd...cvwwwwm.",
      ".owvttsm..bww......lwumowt..kwn.wwtwj..wweaaa....dww......dlwww.",
      ".vwf......jwr.....cwwwwwwv..rwg.nwwwc.fwv........kwq...pwo..lwr.",
      "bww.......rwvrrrj.twg..cww..ww..dwww..mwwrrrrc...swi...nwwppwwc.",
      "jwr.......wwwwww.kwq....ww.fws...vwo..uwwwwww....wwa....qwwwob.."}},
    // FLEETS
    {{".nwwwwwwj.wwc....awwwwwww.awwwwwww.twwwwwww..luwwsd",
      ".swurrrrd.ww.....fwwrrrrn.fwwrrrro.rrtwwrrp.swsnvww",
      ".wwd.....hwt.....kwq......kwq........hwt...fww..crr",
      "bwwbaaa..mwo.....pwrjjjg..pwsjjjg....mwo...hwwtlf..",
      "gwwwwww..rwj.....vwwwwwn..uwwwwwo....rwj....qwwwwvc",
      "lwsjjjj..wwe.....wwdaaa...wwdaaa.....wwe.....ahpwwn",
      "qwj.....aww.....eww......dww........aww...bwwc..uwk",
      "wwe.....fwwrrrr.jwwrrrrk.iwwrrrrk...fwv....wwvoswv.",
      "ww......kwwwwww.owwwwwwk.owwwwwwk...kwq....eswwvn.."}},
    // DESIGN
    {{".mwwwwuk...jwwwwwwj.cpvwum...vwe..amvwtj...kwva..owj",
      ".nwurrwwl..lwvrrrrf.vwpowwl..wwc.atwvswwk..mwwm..qwh",
      ".pwk..iww..nwn.....hws..hrm.awwb.lwta.jww..owwwc.rwf",
      ".rwi...wwd.owrkkkf.hwwslf...cww..uwh.......qwswq.twd",
      ".twh...wwd.qwwwwwl..nwwwwuc.eww..wwc.mtttc.swguwfvwc",
      ".vwf..dww..swjbbba...agnwwo.gwu..wwd.jowwb.twdhwtwwa",
      ".wwd..pwq..uwg.....rwl..nwo.hws..swn..qwwa.vwc.swww.",
      "awwsrtwvc..vwsrrrp.kwwpowwf.jwq..gwwsuwww..wwa.ewwv.",
      "bwwwwwpc...wwwwwwt..luwwrf..lwo...gswvowv.aww...owt."}},
    // LEADERS
    {{"rwj.....wwwwwwt....qwu....iwwwwvna..ewwwwwwn.lwwwwwse...kuwwqd.",
      "pwk.....wwsrrrp...awwwg...gwwrrvws..dwwrrrrk.jwvrrtwv..kwvnrwwb",
      "owm.....vwf.......hwmwr...fwv..auwj.bww......iws...wwe.qwk..org",
      "mwn.....twokkkd...owcowd..dww...kwr.awwlkkka.gwuffiwwe.mwwqkd..",
      "lwp.....swwwwwj...vv.fwo..cww...gwu..wwwwwwe.fwwwwwwr...owwwwsc",
      "jwq.....qwlbbba..fwvmmwwa.awwb..hwu..vwgbbb..dwwijwwf....agnvwq",
      "iws.....owl......mwwwwwwk..wwc..qwp..uwf.....cww..owr..mwq..iwt",
      "gwwrrrr.nwurrrrd.uwf..fwu..wwsrtwwd..swtrrrr.awwb.cwwf.dwwrnuwn",
      "fwwwwww.lwwwwwwg.wv....swh.uwwwwsf...rwwwwwwb.wwc..owr..erwwum."}},
    // RACES
    {{"iwwwwwwl.....nwwa.....nwwui...wwwwwwwd.bqwwvn...",
      "ewwrrswwk....twwn....pwwswwp..swvrrrre.vwtnuwu..",
      ".ww...hwu....wspwc...wwh.avwi.owm......wwe..qre.",
      ".wwjffnww...ewmbwq..cww.......jwujjjj..rwwpkd...",
      ".rwwwwwwn...kwi.owe..ww.......fwwwwwwe..pwwwwve.",
      ".nwshjwwd...qwqmqwt..uwh......awwcaaa.....flvww.",
      ".iws..owt...wwwwwwwh.iwva.gww..wwd.....jwv...wwe",
      ".eww...wwi.aww...ewv..pwwswwp..swurrrrf.vwuoswwa",
      "..ww...iww.hwt....pwk..iuwwn...owwwwwwm.anvwwse."}},
    // INFO
    {{"uwg.cwwh...twe.ewwwwwww..aqwwti...",
      "pwl..wwwe..owj..wwtrrrrb.vwwswwq..",
      "jwq..twwwc.jwo..vwf.....gwwb.auwl.",
      "eww..owpwvadwt..qwmaaaa.jwt...dww.",
      ".ww..jwogwuaww..lwwwwww.gwu....vwf",
      ".vwe.dwt.iwrvwc.gwwjjjjb.wwc...uwh",
      ".qwk..ww..mwwwh.aww......nwt..cwwe",
      ".lwp..vwc..pwwm..wwd......rwwswwu.",
      ".gwu..pwh...rws..swi.......juwwpa."}},
    // CODEX
    {{".cswwqc....pwwth...mwwwwvm...fwwwwwwr.qwu..gwwf.",
      ".wwwtwwe..rwwswwo..hwwrrvwu...wwtrrrq..twr.twt..",
      "hww..iww.bwwf.bvwi.cww...rwp..vwe......avwswwg..",
      "jws......dww...gwv..wwc..awwa.qwqjjjg...cwwwu...",
      "gwu......aww....wwb.twh...twh.lwwwwwv....jwwl...",
      ".wwb......uwh...wwe.nwm...rwl.gwvaaaa....rwwwe..",
      ".nws..pws.hwwb.ewwc.iws...wwj.bww.......dwwswwb.",
      "..swwtwwh..nwwswws..dwwrrvwwa..wwtrrrr..rwv.pwv.",
      "...lvwvj....htwwp....wwwwwte...rwwwwwwe.wwi..sws"}},
}};

// The words of the 640x480 bar, on its six buttons.
inline constexpr std::array<WordRows, 6> kPainted{{
    // COLONIES
    {{"..bqwwo....juwvh...qwk.....nwwsb...wwi..swf.dww..mwwwwwr..nwwvj.",
      ".dwwswwk..pwwuwwb..wwd...avwuwwt..gwwq..ww..kwp..uwtrrrh.uwpqwwa",
      ".wwh.owq.kwt..wwi.dww....swm.eww..owww.fwr..swi.aww.....kwm..qra",
      "kwq......wwc..twh.kwq...gwv..bww..vwwwgnwk..wwb.hwwjjja.owwoh...",
      "uwg.....gwu...wwc.swi...pwl..fwv.bwwmwouwd.fwv..owwwww..dwwwwwb.",
      "wwc.....mwp..hwu..wwb...uwh..pwm.iwpewwww..mwo..wwgaaa....fowwj.",
      "wwf.pwp.mwt.awwg.fwv....uwk.gww..pwh.wwwq..uwg.bww.....owk..uwd.",
      "twwuwt..fwwtwwl..mwwrrr.nwwswwe..wwa.owwi.aww..jwwrrro.mwwoswp..",
      "bswwm....kwwtg...twwwww..pwwqb..dwu..gwwb.hwt..qwwwwwn.aqwwuj..."}},
    // PLANETS
    {{"..swwwwwq..gwu........uws....owv...swf.cwwwwwwq.wwwwwwwl.frwwui.",
      "..wwsrswwh.mwo.......jwww....uwwf..ww..iwwrrrrh.rrwwvrr.hwworwwb",
      ".dww...uwi.swi.......wtrw....wwwq.dwu..owm........twg...vwf..rrc",
      ".jwr..bwwb.wwc......owdnwd..fwuwwajwo..uwpjjjb....wwa...wwwng...",
      ".pwwvvwwo.dww......dwq.lwh..lwmpwmpwi..wwwwwwc...eww....jwwwwwe.",
      ".vwuttrj..jwr......twqmswl..rwgdwwvwc.fwvaaaa....kwq......fnwwq.",
      "aww.......pwl.....iwwwwwwp..wwa.twww..lwp........qwj...vwi..rwl.",
      "gwu.......vwurrrg.wwc..hwt.cwv..iwwr..rwvrrrr....wwd...swworwv..",
      "mwo......awwwwww.nwm...cww.iwp...wwl..wwwwwww...bww....brwwvna.."}},
    // FLEETS
    {{".hwwwwwwp.rwj.....uwwwwwwd.uwwwwww.mwwwwwwwe.iswwti.",
      ".jwvrrrrj.twg.....wwsrrrra.wwsrrrr.krrwwtrr.kwvnqwwe",
      ".mwo......wwe....awwb.....awwb........wwe...uwh..orh",
      ".ownbbba.awwb....dwwkkkkb.cwwkkkkb....wwb...uwwojc..",
      ".rwwwwwo.cww.....fwwwwwwd.fwwwwwwd...cww....fuwwwwo.",
      ".twokkkf.ewv.....iwsbbbb..hwsbbbb....ewv......dkswwf",
      ".wwe.....hws.....kwp......kwq........hwt...iwv..awwe",
      "awwb.....jwvrrrr.nwvrrrrh.mwvrrrrh...jwq...cwwsntws.",
      "cww......mwwwwww.pwwwwwwi.pwwwwwwi...mwo....gswwuma."}},
    // LEADERS
    {{"mwn.....twwwwww....mwwb...dwwwwwpb..awwwwwwr.gwwwwwuh...itwwrg.",
      "lwo.....swtrrrr....uwwk...cwwrruwua..wwsrrrn.gwwrrswwc.gwwoqwwd",
      "kwp.....rwi.......ewovu...bww...swm..wwd.....fwv...twh.nwn..lri",
      "kwq.....qwpkkke...mwflwg..awwa..hwt..wwmkkkc.ewwffhwwg.jwwqke..",
      "jwr.....pwwwwwl...uw.dwq...wwb..eww..vwwwwwg.dwwwwwws...nwwwwtd",
      "iws.....owmbbba..dwvmmwwb..wwc..fwv..uwibbb..cwwiiwwh....agmvwr",
      "hwt.....owm......mwwwwwwl..wwd..pwq..twg.....bwwa.nws..lwr..hwu",
      "gwwrrrr.nwurrrrd.uwg..ewv..vwsrtwwe..swtrrrr.awwb.cwwf.cwwrnuwn",
      "fwwwwww.mwwwwwwg.wv....swh.uwwwwsf...rwwwwwwa.wwc..owr..frwwul."}},
    // RACES
    {{"pwwwwwtg.....uwr.....cqwwre..ewwwwwwv..gswwtk..",
      "nwvrrswwc...cwwwf...avwvswwh.bwwrrrrr.ewwpowwm.",
      "kwp...rwk...jwkwr...jwua.iwwa.wwc.....jwt..frq.",
      "hwtffguwk...pwbmwf..own.......uwnkkkg.dwwtnhb..",
      "ewwwwwwvc...wv.bwr..nwn.......swwwwwr..huwwwwn.",
      "cwwiiswo...ewvmmvwf.iws.......pwmbbbb....djqwwj",
      ".wwc.ewwd..lwwwwwwr.avwi.auwk.mwn.....awwf..qwo",
      ".vwf..pwq..swh..auwf.hwwsuwva.jwvrrrrm.nwwoowwj",
      ".swh..cwwf.wwa...iwr..erwwqc..hwwwwwwt..ktwwtj."}},
    // INFO
    {{"wwa.iwwc...ww..kwwwwwwt..eswwrf...",
      "vwf.dwwva..uwd.fwwrrrrr.cwwvswwl..",
      "qwk..wwwt..pwi.aww......mwu..dwwf.",
      "lwp..uwowr.kwn..wwgaaaa.pwm...kws.",
      "gwu..pwimwofws..swwwwww.nwn...bww.",
      "bww..kwn.pwoww..nwtjjjj.fwv...awwa",
      ".wwc.fws..swwwa.iws......two..jww.",
      ".swi.aww...uwwf.cww......bvwvswwn.",
      ".nwn..wwa..awwk..wwb.......nvwwm.."}},
}};

// ZOOM, the same in both bars.
inline constexpr std::array<std::string_view, 8> kZoom{{"vvvvvvvvg.isvvvul....ktvvvtj...vvo.....pvv",
    "ooooovvv.jvvupsvvp..nvvtptvvm..vvve...evvv",
    "....qvvc.vvu...qvva.vvs...tvv..vvvt...uvvv",
    "...qvvc..vvo...jvvd.vvl...mvva.vvvvk.kvvvv",
    "..qvvc...vvo...jvvd.vvl...mvva.vvmvvevvmvv",
    ".qvvc....vvu...qvva.vvs...tvv..vvfovvvofvv",
    "svvsoooo.jvvupsvvp..nvvtptvvm..vvfavvv.fvv",
    "vvvvvvvvg.isvvvul....ktvvvtj...vvf.qvp.fvv"}};
// clang-format on

}  // namespace openmoo2::ui::bar_words
