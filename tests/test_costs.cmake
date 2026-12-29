# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# The long tests, so that ctest starts them first. Written by scripts/ci/test_costs.py, do not edit by hand.
# One line: set(openmoo2_cost_<MD5 of the test's name> <seconds>)  # name. A line of a test that is gone does nothing.
# Times from: lin158.log, win158.log; the split tests (#2337, #2397): builds of their branches
set(openmoo2_cost_8ba463e8be885457d313f732031134f8 1518)  # same game: three people sit down in any order, each with his own settings (#1460)
set(openmoo2_cost_86c47866ddc05b2a1e61a3556ee504e6 1452)  # space monsters: every step is felt in every size and on every difficulty (#1760)
set(openmoo2_cost_552c79195c27a825c1933696ca8af34f 1374)  # galaxy settings: the scarce steps keep what a home is promised, whatever repairs are on (#1693)
set(openmoo2_cost_e5f1e6a59a60486ffe286a1770aed039 1069)  # older files: every line survives in a thousand disordered files
set(openmoo2_cost_80a10d59fe47c0ef9d37689d4770dad8 941)  # chart review: the chart and the game agree on every story, however it was changed
set(openmoo2_cost_40bcb18476abb5adc4fa714c3fd552d6 880)  # shot forecast: chance and damage are those of real shots
set(openmoo2_cost_0a3277a8578047669a986c1ebd5cbcc8 855)  # settings file: over two versions with another default every untouched setting gets the new one
set(openmoo2_cost_45addd7baa53e72e3f37b9741b20ff38 804)  # battle end: a save made while the end of a battle is shown goes on after it (#1118)
set(openmoo2_cost_2e3975bd22ffd26801517ad176bd8048 769)  # rules walk: long ways of steps by lot, with the file on the disk (#1686, #1687, #1690)
set(openmoo2_cost_60e913e54199c188ff76cdfbcda8e359 755)  # galaxy options: the stronger neighbour planet can be settled with the repair on (#1485)
set(openmoo2_cost_9e15dcb4b743c1594ec63126b662ab1f 667)  # space monsters: more stars have more of them, fewer stars fewer (#1760)
set(openmoo2_cost_54c2816b24578200049fe5479879ff2b 582)  # campaign ships: held ships are where they were after 50 turns in 100 galaxies (#621)
set(openmoo2_cost_074a18c2015bb46602608ff44e1d13a9 572)  # more stars: every size, step and shape can be opened, played and loaded again (#496)
set(openmoo2_cost_18384ec4240e87e53741a7240580f7a9 544)  # campaign start: what begins can be saved and loaded, for every kind of choice
set(openmoo2_cost_686b222fd044171d45e5303114d9c584 527)  # space monsters: with the repair as many as in the original, and farther apart (#1760)
set(openmoo2_cost_acd52165ec8d943878a9beae9f128b74 482)  # wide galaxy: neighbours stand as near as in the original's shape (#1430)
set(openmoo2_cost_d565bd7236c4c6f6037f5273e9bfe2e7 474)  # settings file: every setting the player changed in an older file stays
set(openmoo2_cost_c363c0e281b15ccbe24d4fe104ea3a0f 430)  # mods: a battle goes on when no shot at a missile counts
set(openmoo2_cost_c158cf9476b20d16cd803edddc22478e 428)  # larger limits: a game plays the same with longer tables of colonies and ships (#1382)
set(openmoo2_cost_152dd2ab7955e5a57893d24357e16b86 428)  # random battles by hand: none stops, loses its turn order or its save
set(openmoo2_cost_779c00115c8e9a93144d60b2459b27be 422)  # lost press: colonies list (#1507)
set(openmoo2_cost_3d1952ba6afd36f0a361c4ef8483745e 419)  # galaxy settings: very rare to abundant, every step more than the one before (#1694, #1695, #1696)
set(openmoo2_cost_f94fd0a5a0ecff44a4986dd0ba3013af 403)  # lost press: main menu, names, race and picks (#1507)
set(openmoo2_cost_b6466d7c239465d50498dcb97fc4fc63 400)  # galaxy fixes: every home has a planet nearby that can be settled (#882)
set(openmoo2_cost_43018a225df70fe25cf6d987681673fe 398)  # mods: some numbers alone at their limits
set(openmoo2_cost_28776a6bcd35de14b3e539e82aa546c4 392)  # random mods: allowed numbers give a game whose turns end, or are refused
set(openmoo2_cost_efe546806fe4fbf114950b3a007df568 390)  # mods: the economy and the leaders go by the same numbers
set(openmoo2_cost_27aed5c83c77773447ae4172508082df 386)  # galaxy fixes: a star lies in a nebula where the cloud is (#881)
set(openmoo2_cost_b09d5983418ea3572a1b05faedb92d0a 386)  # relations: such games find what 1.31 lets happen (#1714, #1715, #1718)
set(openmoo2_cost_8f495e824fc03a93c5537e7cfdf625db 386)  # waiting turn: saved again before it has been played on, it stays as it was read (#1182)
set(openmoo2_cost_c1e4b4f5732b2e0897bce9b51e07a0d5 376)  # battle save: a result box that waits shows again after loading (#548)
set(openmoo2_cost_c64bb412dc28afb03d65c1410fd2e3a7 370)  # lost press: GAME menu and options of the Remake (#1507)
set(openmoo2_cost_56e5c1691a82771fb592215ba334eeea 368)  # picture size: every screen fills the window, and what is pointed at is what is drawn there (#454)
set(openmoo2_cost_7c2d128309c25ffe68e726506561d785 362)  # information screen: a draw never moves anything, the picture follows the screen clock (#277)
set(openmoo2_cost_773c21314b766e79011809e48e3547b8 360)  # one door: the same when the first person sits elsewhere (#1722)
set(openmoo2_cost_374e4cf3fc4930a24f7180c27dfcbfe0 352)  # one door: a program that asks without end does not fill the memory (#1722)
set(openmoo2_cost_9c5cbcecd6334e401c779fa3188c7418 336)  # battle save: battles saved and loaded over and over end like battles played through (#439)
set(openmoo2_cost_abb70edc07ff72071f5ada854f6bab1e 336)  # more overlays: the figures at a star are whole up to every edge of the map
set(openmoo2_cost_53e996ed955e09de74619c862d3881c3 335)  # player copy: orders that can be taken back do the same to the copy as to the game
set(openmoo2_cost_c4f3ce27036cca5a3775b766825cfd2b 332)  # map counts: long games, counted a second time from the tables (#1814)
set(openmoo2_cost_5344046df041d81b2d56d804600935f7 331)  # wide galaxy: the outermost stars are as far from the frame on all four sides (#1683) - 11
set(openmoo2_cost_281db44456271531fa8fad77eacd9f3c 330)  # one door: the same with three people who all sit elsewhere (#1722)
set(openmoo2_cost_767eb496c6a999a0a7a27b6c013ae9f8 330)  # same game: a recording knows its build and how its news were drawn (#939, #943)
set(openmoo2_cost_0c2652f2361f70ef909c1b377a588677 328)  # same game: it does not matter who of the humans ends the turn last (#938)
set(openmoo2_cost_e546cb8865b1d8a867913750fdc84626 324)  # script room third look: exactly the characters that turn the writing or are not seen are refused
set(openmoo2_cost_8e6ab22bd658bda8d264042ad0f65abb 314)  # kept games: whatever a player does, no end of a way is lost beyond the limit (#1575) - 5
set(openmoo2_cost_92bdb93c18cf5b47055738d31f56f484 312)  # lost press: star box, its CLOSE and its title (#1507)
set(openmoo2_cost_88180aa0bcd2436b7828cf5e00b8d66b 304)  # replay: another program goes on with a recorded game (#1102)
set(openmoo2_cost_422948cd5e4471c854df6df8ceaa99e1 298)  # many empires: 40 turns of new games, straight through and saved and loaded (#585)
set(openmoo2_cost_e06dd66090493c605fe6ccdfcfcfd798 291)  # lost press: ground combat (#1507)
set(openmoo2_cost_dec0a213ba26ce647635bb1291c41b06 291)  # settings file: a changed setting keeps the default in its explanation, and its own line
set(openmoo2_cost_fb7e8aab2610c1c5938bf91a23aa018d 288)  # one door: a person at another computer plays the game of one computer, byte for byte (#1722)
set(openmoo2_cost_143002958c7a14c24263b6cd66e117c5 280)  # turns: whoever changes how they are calculated raises the number (#1102)
set(openmoo2_cost_c93207bd35dcfa98fdf7b2b19566e4f5 278)  # same game: without the repair the order of three people counts, as in the original (#1460)
set(openmoo2_cost_1ed410d3c5f15e82d82f442f09604223 262)  # damage repairs: a repaired weapon, device and shield work again in a played battle (#749, #750, #751)
set(openmoo2_cost_3202854d37e982097975c1e3b1f26a4e 259)  # save fields: every field of every region can be set, read back and touches only its own bytes
set(openmoo2_cost_df24e27717f8342c4eb04cd541556696 249)  # battle tiles: any list a player makes keeps its order, its tiles and the metal between them
set(openmoo2_cost_54d05de33753b65de79769907937cbad 242)  # app: damaged and hostile rule lines never stop the program or the running game (#936)
set(openmoo2_cost_740e1b1029b1fea48183eb3236913166 241)  # battle: the result of a boarding takes the whole click that closes it (#2053)
set(openmoo2_cost_4c04965b96438b47e990716d19ca2014 237)  # kept games: when a game was played last is told by all its saves, not by the kept one (#1122)
set(openmoo2_cost_1f42e8c45a4d9fc33c313955e396fc04 231)  # main menu: a draw never moves anything, the picture follows the screen clock (#277)
set(openmoo2_cost_bf0e8085bba9758c1fdb086d4a0c7de8 229)  # battle save: at any moment the moves give the battle as it stands (#439)
set(openmoo2_cost_b996280a540d57765d16fc258a826aa8 227)  # network game: the same with three people who all sit elsewhere (#1971)
set(openmoo2_cost_18ffc7870d470b19c95caacc6431b1dd 222)  # mods: numbers that do not go together are found in the mod (#1658)
set(openmoo2_cost_764b78055f97a2f7aae94384590ba1fd 219)  # campaign ships: a locked treaty stays, whoever wants to change it (#621)
set(openmoo2_cost_fdd3f6743642942dcb1cfeed19b55307 216)  # lost press: GAME menu and warning box (#1507)
set(openmoo2_cost_f3689af09d62cfcf4709f4176390c08a 208)  # tall colony: every point answers as at 480 rows, below the panel moved down - 11
set(openmoo2_cost_1aa7ff23e3d4b67c15abf39d5764028b 205)  # wide game: 13 empires at war, straight through and with saving and loading in between (#573)
set(openmoo2_cost_b6b4e197b3e4f8b70401af1afbe72919 200)  # wrong clock: whatever may be newer is named once, with every way to answer, and nothing is dropped - 3
set(openmoo2_cost_21af34241c481369ed342f57a34a13d7 197)  # player copy: it does not matter who sat there last, and a copy of a copy is the same
set(openmoo2_cost_decb3800b13c63208389e837442a3592 194)  # map names: never over each other, a star or the edge on crowded maps
set(openmoo2_cost_b2fd3eaf67a75b616c144b83cbcd0e50 194)  # wrong clock: whatever may be newer is named once, with every way to answer, and nothing is dropped - 1
set(openmoo2_cost_0ef391646029be7439d432399c89515b 193)  # room for ships: only games that no save of the original can hold get the longer tables (#1382)
set(openmoo2_cost_6b68bb7bab77f495ba2fb44b2b1143fc 190)  # one door: the numbers of a person are saved with the game (#1722)
set(openmoo2_cost_f4df4a366cb75887745fc0dca5f68c7c 189)  # wide galaxy: the outermost stars are as far from the frame on all four sides (#1683) - 7
set(openmoo2_cost_ee7775183ececc4fbe4c126529feecf1 188)  # wrong clock: whatever may be newer is named once, with every way to answer, and nothing is dropped - 6
set(openmoo2_cost_3d61cdf51f57a98eedcd0e032fa450ff 186)  # tall colony: every point answers as at 480 rows, below the panel moved down - 10
set(openmoo2_cost_7d7274b21fc6ce8928bc2afc968cb63a 186)  # wrong clock: whatever may be newer is named once, with every way to answer, and nothing is dropped - 4
set(openmoo2_cost_1f6d3b9708cb8124d122fd0ea0223f5a 183)  # wide galaxy: the shapes of before, the same stars and area, every size
set(openmoo2_cost_c019af695e048a5af5e07d116746b7de 182)  # wrong clock: whatever may be newer is named once, with every way to answer, and nothing is dropped - 0
set(openmoo2_cost_7afef284796668de935eab29b7c7ba27 179)  # wrong clock: whatever may be newer is named once, with every way to answer, and nothing is dropped - 2
set(openmoo2_cost_52dd4d04cbc6a9f4090ae72a9a7449d3 177)  # player copy: two games that differ in a secret give the same copy
set(openmoo2_cost_47bf4522338f71839a24a448b99d246b 176)  # player copy: what another person's orders change at once is told when the turn has run (#1617)
set(openmoo2_cost_08c473d13100c5d02db2d7bd3be9db65 176)  # tall colony: every point answers as at 480 rows, below the panel moved down - 7
set(openmoo2_cost_6ef3813123ae557cfd7e26e4b56f36a1 176)  # tall colony: every point answers as at 480 rows, below the panel moved down - 9
set(openmoo2_cost_fe8975186e43c3ecb0933a8a841509bb 175)  # tall colony: every point answers as at 480 rows, below the panel moved down - 8
set(openmoo2_cost_f909a2fef0bcaed56caf984ac25f4a3c 174)  # network game: the same over a line that loses, doubles, mixes, shortens and cuts (#1971)
set(openmoo2_cost_b0a4b6bbeca799fe76823bc9c300d7c6 174)  # wrong clock: whatever may be newer is named once, with every way to answer, and nothing is dropped - 5
set(openmoo2_cost_55bf0c64dd4165ffbfedd45564d1c969 173)  # player copy: a message of the turn summary holds no more than its sentence says
set(openmoo2_cost_22084076411b233fc06e473e7b6326bd 171)  # network game: over a good line the same game as at one computer, byte for byte (#1971)
set(openmoo2_cost_1ed464c35867bb2ff862a40fcee0c5e8 170)  # player copy: beside the game stand the rules and only his own things
set(openmoo2_cost_d5595aa8acc7c49126087d1e71e74a8b 168)  # kept games: an ended map and a running one never take each other's place (#2002) - 4
set(openmoo2_cost_0fd029499e8caeb4ab454db6ac2e9a59 168)  # tall colony: every point answers as at 480 rows, below the panel moved down - 6
set(openmoo2_cost_1485aa463f7d8b61977df40e75d84944 168)  # wrong clock: whatever may be newer is named once, with every way to answer, and nothing is dropped - 7
set(openmoo2_cost_4c7ac377176eb2751c1f4c97b7067f10 167)  # kept games: an ended map and a running one never take each other's place (#2002) - 3
set(openmoo2_cost_ee662df523b75df475fd97bbecc5ca0b 167)  # player copy: an empire that is not in the game has none
set(openmoo2_cost_e57a0c5012a328bb70cb241597271613 167)  # tactical screen: a battle ends the same way with its animations on, off and skipped
set(openmoo2_cost_ba30ee084a8cfbb529f5ee34ce188612 165)  # player copy: everybody sees the same from his copy as from the game
set(openmoo2_cost_0b902c20c8ae95c4918b86b3ced77488 163)  # kept games: an ended map and a running one never take each other's place (#2002) - 1
set(openmoo2_cost_0f5b5171f53455765ecda20525829861 163)  # kept games: an ended map and a running one never take each other's place (#2002) - 5
set(openmoo2_cost_5b288a8f19b56fb558d9b62c32168ee3 163)  # kept games: an ended map and a running one never take each other's place (#2002) - 6
set(openmoo2_cost_7332362e01cdae697805c9f17b2d7adf 162)  # kept games: an ended map and a running one never take each other's place (#2002) - 2
set(openmoo2_cost_4144e93a4a17f284de8330d4ae919d77 161)  # player copy: who has fallen gets nothing of the one who plays on
set(openmoo2_cost_aecfe33c801d09ae2685873f0cf505cd 160)  # kept games: an ended map and a running one never take each other's place (#2002) - 7
set(openmoo2_cost_0fb11b1efee00327edaba899f8970ab1 159)  # kept games: an ended map and a running one never take each other's place (#2002) - 0
set(openmoo2_cost_dd2cc3b8fc6ed61f9494fbfaa9149d79 158)  # kept games: an ended map and a running one never take each other's place (#2002) - 8
set(openmoo2_cost_408ae811984aa729ab61af5987db2a5b 157)  # wrong clock: whatever may be newer is named once, with every way to answer, and nothing is dropped - 9
set(openmoo2_cost_061c5eca24951cd2a660ffd9b7210537 156)  # kept games: an ended map and a running one never take each other's place (#2002) - 9
set(openmoo2_cost_a5a1a2db49db7b541fab240fe767dabe 156)  # wrong clock: whatever may be newer is named once, with every way to answer, and nothing is dropped - 8
set(openmoo2_cost_b3e0e3b97806bb22a91298728f626d3b 154)  # player copy: a report of the spies to the victim names one empire
set(openmoo2_cost_39c1b2ab97ea05c4bc1577bfdac875c2 153)  # space monsters: the original's way and the maps of campaigns that exist stay as they are (#1760)
set(openmoo2_cost_51d1d121494d1a2b7e3e280fd2c7fbd2 152)  # player copy: the spies another person sends in this turn are not told before it ends (#1521)
set(openmoo2_cost_b30933f7fe909cb9a75709af4e6c503f 151)  # player copy: the number for the wordings tells nothing about the luck
set(openmoo2_cost_38b58a911c13aff6b50fea819872d79b 148)  # many empires: those a galaxy holds are made (#585) - 7
set(openmoo2_cost_2a8dc3ad6654e7d662bb5e44c02ee849 142)  # player copy: the ship of a stranger that the beast took has a race and nothing else
set(openmoo2_cost_df222708aed42c58fb67a9ec5c74d49b 140)  # many empires: those a galaxy holds are made (#585) - 3
set(openmoo2_cost_4a749933d200c33d2c52f53da6e37a2f 138)  # chart: any steps in any order, then all of them back
set(openmoo2_cost_712d507201a12e4af08e4342819ed503 138)  # relations: 3 to 13 empires, people and computers, random talks, saved and loaded (#1709)
set(openmoo2_cost_a823b199d4ec9d4f4b528d5e0f86813a 120)  # rules walk: every order of the player's steps keeps what it should and nothing else (#1686, #1687, #1690) - 1
set(openmoo2_cost_a55dd45e63bb98723050fcf90378baea 120)  # rules walk: every order of the player's steps keeps what it should and nothing else (#1686, #1687, #1690) - 2
set(openmoo2_cost_87033ebff777b0b6555a979a3025cb84 120)  # rules walk: every order of the player's steps keeps what it should and nothing else (#1686, #1687, #1690) - 3
set(openmoo2_cost_29e5b7492af2f484b82d1f0e93f83841 120)  # rules walk: every order of the player's steps keeps what it should and nothing else (#1686, #1687, #1690) - 7
set(openmoo2_cost_3ca71a6ebe7e37baec3ff26c74f5721a 119)  # lost press: windows of the rules (#1507)
set(openmoo2_cost_153c9e1ade9a4eef7d10e2cca80a09fd 119)  # rules walk: every order of the player's steps keeps what it should and nothing else (#1686, #1687, #1690) - 4
set(openmoo2_cost_616077ec9fd996b838dbaf9b6a6ff467 119)  # rules walk: every order of the player's steps keeps what it should and nothing else (#1686, #1687, #1690) - 8
set(openmoo2_cost_b1dc2907055a3002f55befe0b969db82 117)  # rules walk: every order of the player's steps keeps what it should and nothing else (#1686, #1687, #1690) - 0
set(openmoo2_cost_1b9081662c20ed130cada7cae32c16d5 117)  # rules walk: every order of the player's steps keeps what it should and nothing else (#1686, #1687, #1690) - 5
set(openmoo2_cost_95af68731ab1c813ecabf19a454e89b7 117)  # rules walk: every order of the player's steps keeps what it should and nothing else (#1686, #1687, #1690) - 6
set(openmoo2_cost_9e35997bc4d45be5148ba7a742c70fbf 116)  # rules walk: every order of the player's steps keeps what it should and nothing else (#1686, #1687, #1690) - 9
set(openmoo2_cost_9bc707bd1952a5c29e6bf764a5cfc8b0 116)  # tall scenes: the landing's ground stays at the bottom, title and facts at the top
set(openmoo2_cost_230d15f502ee5fefdf82df9434d0d973 112)  # mod choice: what is switched on stays on until the player ends it, in every state of two mods (#1728) - 1
set(openmoo2_cost_dbb06dbac4fd8e2f611b198b9077ee8e 111)  # mod choice: what is switched on stays on until the player ends it, in every state of two mods (#1728) - 3
set(openmoo2_cost_d56d8c82500c5510ebb609dfd2446064 110)  # one door: whoever loses the line comes back to the same place (#1722)
set(openmoo2_cost_365573bbf4eb8b12fa12d87bb9ba1c6a 108)  # mod choice: what is switched on stays on until the player ends it, in every state of two mods (#1728) - 0
set(openmoo2_cost_996e4015c2c89510aa6e926dbcc9c8d7 107)  # mod choice: what is switched on stays on until the player ends it, in every state of two mods (#1728) - 2
set(openmoo2_cost_3d82cc3909f75055653b8e29a2c9c091 106)  # mod choice: what is switched on stays on until the player ends it, in every state of two mods (#1728) - 5
set(openmoo2_cost_42a5c15674dcd13ffa8dd47072909d53 106)  # mod choice: what is switched on stays on until the player ends it, in every state of two mods (#1728) - 9
set(openmoo2_cost_552116905eef65a4ca1fbb50d3b7fe83 104)  # mod choice: what is switched on stays on until the player ends it, in every state of two mods (#1728) - 7
set(openmoo2_cost_90c780e31f3dd7ceaeb1e28b7ce896d6 104)  # wrong clock: more old files than an entry holds do not send Continue in a circle, and real answers stay
set(openmoo2_cost_268698b652ccfe9958363129a76532e8 102)  # mod choice: what is switched on stays on until the player ends it, in every state of two mods (#1728) - 4
set(openmoo2_cost_47be333fc8243311e6c43973ee237f7a 102)  # mod choice: what is switched on stays on until the player ends it, in every state of two mods (#1728) - 8
set(openmoo2_cost_746c6aff36656b58efa0a209c9ffa754 99)  # mod choice: what is switched on stays on until the player ends it, in every state of two mods (#1728) - 6
set(openmoo2_cost_bdec887940adcb8870e8daec244f3c2b 97)  # mod limits: no sum of a design turns into its opposite, at any number a mod may write (#1984)
set(openmoo2_cost_4d813a75031604c7abe7d26726f899de 92)  # damage repairs: the speed of the animations does not change a battle (#744, #745, #748)
set(openmoo2_cost_5259cd1b990d071aac0e22954009bc2a 92)  # kept games: whatever a player does, no end of a way is lost beyond the limit (#1575) - 2
set(openmoo2_cost_72055036350aa2d7abd9c209c512aa1c 88)  # many empires: those a galaxy holds are made (#585) - 5
set(openmoo2_cost_15c01fe38b447d70e077f9ff713247a0 87)  # many empires: those a galaxy holds are made (#585) - 1
set(openmoo2_cost_2673cbbfeaf042fc84ad632063c4b3ca 87)  # network game: whoever asks without end waits, and has the limits of a turn (#1971)
set(openmoo2_cost_b16fdf19c745cae6e38b409b3a09050e 85)  # galaxy generator: the shipped tables stay far below the limits of the loops (#937)
set(openmoo2_cost_29b2b4353ff2d03ed3a5e85a45612e78 83)  # wide galaxy: the outermost stars are as far from the frame on all four sides (#1683) - 3
set(openmoo2_cost_d2e35706154f574bf72f8cc3112e70a8 82)  # kept games: whatever a player does, no end of a way is lost beyond the limit (#1575) - 1
set(openmoo2_cost_29c27042cb08a109b29ba5a168ecb358 81)  # one door: a line that loses requests and answers changes nothing (#1722)
set(openmoo2_cost_391dd7801511b048355941446dbea7ca 81)  # tall information, report and races: the frames are continued, their ends stay
set(openmoo2_cost_e3874afeff84c80c3ef4ebc04d88fd89 80)  # tall colony: every point answers as at 480 rows, below the panel moved down - 5
set(openmoo2_cost_37e49184b620c15fd3e7b9c85508f433 79)  # many empires: those a galaxy holds are made (#585) - 9
set(openmoo2_cost_d9b55324fd7fcbdbfc3d35e2a8be214f 76)  # same game: Classic keeps the original's settings that count (#939, #940)
set(openmoo2_cost_0bcb1c323b0b8db23d03fc4dac794068 75)  # colonies list: a draw never moves anything, the picture follows the screen clock (#277)
set(openmoo2_cost_4d41980466827baf4e50920c36b1a2a6 75)  # fix.galaxy.home_planet_minimum: every home system gets at least 2 planets
set(openmoo2_cost_d69260148f5e3aa5d7d0982624a539a7 75)  # kept games: whatever a player does, no end of a way is lost beyond the limit (#1575) - 3
set(openmoo2_cost_5975e5ab32de99010678ded5c25bf770 74)  # longer tables: a loaded game keeps its recording and is watched from the first turn (#1789)
set(openmoo2_cost_d2aff022ab1255311733b7ead356ffa2 73)  # tall colony: panel at the top, landscape at the bottom, sky between them
set(openmoo2_cost_58766569a29fb8ea7c715f99f59fdaba 71)  # tall colony: every point answers as at 480 rows, below the panel moved down - 4
set(openmoo2_cost_7ad811217d2e448a44e7887e2ecfa885 70)  # configuration store: every setting of the menus has a line in the file
set(openmoo2_cost_fec4bc823b91bb30a2a901d1e6ed6af3 68)  # seats: games of two and of four humans go on the same after saving and loading
set(openmoo2_cost_1faebf5891a61a5570039dbd9ac850e7 65)  # campaign ships: a weak held ship fights to the end where a free one flees (#621)
set(openmoo2_cost_0eec53377e326639bcde6f83e4371aa9 65)  # tall colony: every point answers as at 480 rows, below the panel moved down - 1
set(openmoo2_cost_f6de3e584a9e29bd34122707e48319af 65)  # tall colony: every point answers as at 480 rows, below the panel moved down - 2
set(openmoo2_cost_cf2cabd1651c7b377ff2d821a592d4e6 65)  # tall colony: every point answers as at 480 rows, below the panel moved down - 3
set(openmoo2_cost_ece2188a9e9929efad3179efe1874695 62)  # damaged turns: a game with one wrong byte is refused or played on (#1561)
set(openmoo2_cost_998a36d7a535914d1ad3fc5eb7dd195e 62)  # galaxy generator: numbers that never come to an end give an error that names the table (#937)
set(openmoo2_cost_0d43f103d0016ef87cddb536e44b42c7 62)  # many empires: those a galaxy holds are made (#585) - 8
set(openmoo2_cost_83cccabdc4186f992a309f256c426996 62)  # pipe frame: the cables of the bottom device stay with it at every width
set(openmoo2_cost_bb8edd18cfd9b04105eab0b7f2f49cd4 61)  # kept games: whatever a player does, no end of a way is lost beyond the limit (#1575) - 4
set(openmoo2_cost_7ed8267a893febfe0b37b05b6f0a3451 61)  # tall colony: every point answers as at 480 rows, below the panel moved down - 0
set(openmoo2_cost_24d7bc8730a1ee5e91bf66f76521263a 60)  # kept games: each game has a place, and of eleven the one not played for the longest time goes (#1122)
set(openmoo2_cost_62242ca78a7f98d2709be351c4342727 60)  # large empires: the weight of a victim is the whole square of its lead (#1793)
set(openmoo2_cost_8ce752c8fc1114a216c08c4688aa0420 58)  # very large fleets at a colony stand on the map with the switch, elsewhere as in the original (#1680)
set(openmoo2_cost_41155f541f9b47b142f1e864de9303ba 57)  # lost press: chain and landing scene hand it on (#1507)
set(openmoo2_cost_16071a1bcfa621d4646f53d6e9c90ea6 55)  # new game: any allowed numbers in the rule tables give a game or an error (#937)
set(openmoo2_cost_834cad1672de7740b98dc285a4d1a86a 55)  # own scene: only what moves is the original's
set(openmoo2_cost_aff73c0ce926f623b2354361bfafda24 55)  # same game: no personal setting changes a game of the Remake (#939, #940)
set(openmoo2_cost_43a3c70732ac79f23bd63edd2d1e4e91 54)  # galaxy generator: any allowed numbers give a galaxy or an error (#937)
set(openmoo2_cost_a92ed824d1026baa2f27326dc79a6e08 54)  # wide game: the same game in the original's records and in those for 13 empires (#573)
set(openmoo2_cost_d1b97d3f822a2c438dd241612e89de85 53)  # editor document: random commands with undo lead back byte for byte
set(openmoo2_cost_265814660d923807be162c381e6d71ac 53)  # kept games: without all orders a campaign's own automatic saves are no other ways (#2075)
set(openmoo2_cost_19019f564cde10a31274c48971117aa7 53)  # smoke_openmoo2_test_crash
set(openmoo2_cost_233f69231a1dcc3910c9a631dce61b71 52)  # editor, large page: no way to a canvas leaves the keys at a part that is not drawn
set(openmoo2_cost_b803dfaa3e860bfbfe1cc2bd0b043210 52)  # wide galaxy: the outermost stars are as far from the frame on all four sides (#1683) - 10
set(openmoo2_cost_36faeb690072cdcbff1d1f43398d08ee 51)  # height change: information, report and races
set(openmoo2_cost_3c0c9969e38370827bb4609a8f76e948 51)  # network game: nothing that is sent tells of the computer (#1971)
set(openmoo2_cost_7eac60f7db0469b433b69e2765da667d 50)  # channel: every message arrives once, whole and in order (#1971)
set(openmoo2_cost_98ccf09158ec8e80af1b671065cc334a 49)  # picture settings: a click lands on the dot one sees, without a look (#1551)
set(openmoo2_cost_f239e18420742c41583cf02cbf5308d2 49)  # replay: a turn with the message of 1 April is played on every day (#941)
set(openmoo2_cost_7a0b607ef2e5bc62a6c950fae1924fc7 48)  # own sounds: a piece that was left before it was ready does not hold its file
set(openmoo2_cost_658b86e68724e44a77a681367fc1a390 47)  # galaxy fixes: no wormhole without a partner (#880)
set(openmoo2_cost_036e5688f43d12c2507289442a6c7232 47)  # running rules: all open ones change at once and back, saved, loaded and watched (#1094)
set(openmoo2_cost_e4b71c6cd92bdacb608bfdbd273d2dbb 47)  # wrong clock, case B: two ways saved in the future, and a NO that holds
set(openmoo2_cost_3bc85396eeeca635760b0047c8c798f6 46)  # a second press on TURN while the turn is worked out ends no other turn, in the Remake (#1504)
set(openmoo2_cost_c42238de3c136ed96c27e4dc5350a8a2 46)  # chart page review: with six answers the one under the pointer is taken
set(openmoo2_cost_0b1eb122b7bec0ae35458c9e60dd37dc 46)  # main menu: Classic's credits rise to the title and get darker at both edges (#950)
set(openmoo2_cost_cf8b31edb27c11371b5e109eac55f786 45)  # easy levels: who counts less than the smallest empire is not raided more often (#1797)
set(openmoo2_cost_a58dda20e297ae442a4bad38577ed7f4 45)  # own scene: news, invaders and audience leave the painting open only with a picture
set(openmoo2_cost_3e6153c728753a975a400a0454251978 45)  # script room review: a turn can have any number of instructions left
set(openmoo2_cost_9ac1df8d5d3e8d225dc5b9d104ceeede 44)  # saves: a save of every turn that cannot be written costs no older one (#1110)
set(openmoo2_cost_3a263c3e65d8d74d073e8f314134d69b 43)  # many empires: those a galaxy holds are made (#585) - 6
set(openmoo2_cost_1748ffe15b8afa9b3d7696dfe4991139 42)  # more stars: 100 turns of war in the largest wide galaxy fight at the high stars too (#475)
set(openmoo2_cost_c0b5341a39c9e26b8c643e264ecfcb17 41)  # configuration store: programs that write in the same moment take nothing from each other (#1060)
set(openmoo2_cost_f5af2e2449950e95bccc80012326b0e3 41)  # own sounds: a FLAC file that is cut or damaged anywhere is refused
set(openmoo2_cost_ca34edec504f7d16361c70bf2dc68d82 41)  # saves: a damaged file is written over and kept, a save of the original never in the Remake (#574)
set(openmoo2_cost_8f692457c5736bca385597272bdf3a2d 41)  # wide scenes: both armies stand at the window's edges, the fight is the same
set(openmoo2_cost_138d14c5e13db2985936bc9b5e724e5a 40)  # editor ids: renamed everywhere, the game finds no new mistake
set(openmoo2_cost_cdd30ea7026746be0fea74dc28b447ad 40)  # tall scenes: the ground fight is the same, further down
set(openmoo2_cost_49486c399d0ad6120b2f18ee99227ab7 39)  # many empires: those a galaxy holds are made (#585) - 4
set(openmoo2_cost_16aa0f3b6676db2971b9c93b2dcd8e95 39)  # own sounds: a packed piece is unpacked bit by bit, once, and comes up when it is there
set(openmoo2_cost_40abff7fc163a3efbca928ed9fb951c3 39)  # picture size: clicks at the same pixel of the window stay on the line (#454)
set(openmoo2_cost_3696fb7734ff6496d7d9bad21459f4ae 39)  # tall battle: the same orders give the same battle at every size
set(openmoo2_cost_8ba4859410028ee2265dcffc1f2ca5b6 39)  # wide galaxy: a campaign or a game that names a shape of before gets the map of before (#1430)
set(openmoo2_cost_cd62d4698a8d72a33df6d918ed4e13ca 37)  # main menu: the Remake's credits come out from behind the frame and fade at the top
set(openmoo2_cost_78228cf12e55f510b65f7388e95522d0 37)  # many empires: those a galaxy holds are made (#585) - 2
set(openmoo2_cost_9e019ebdf091c7945018fb001c4a6893 37)  # replay: a damaged packed recording is refused (#1954)
set(openmoo2_cost_7d30656b05ba6d82c42630fd9ec11fa4 37)  # tactical: the switch for ships without a drive changes nothing in a battle with a guard (#886)
set(openmoo2_cost_527f643b4caee68b32661b5c3ffa0eeb 35)  # lost press: battle and boarding (#1507)
set(openmoo2_cost_f655634788b1876ec37a8a9a358d054a 35)  # tactical bombardment: the switches for battles let every weapon hit (#987)
set(openmoo2_cost_bf2a41d349bfa3c7b6863877cabf185b 34)  # design fill: every filled ship keeps a weapon against ships when one fits (#1607)
set(openmoo2_cost_2ab37bea44c6f3615e5e3edd87101bb3 34)  # kept games: the backups of older versions are listed, load whole and stay as they are (#556, #1122)
set(openmoo2_cost_99ccb1e0638d65c9072be97cdd0a2e54 34)  # kept games: two ways of one game, both can always be found (#1122)
set(openmoo2_cost_2aaf2d6b21822f9e0907053063864c91 34)  # one door: whoever comes back in the middle of his turn does not begin it again (#1722)
set(openmoo2_cost_14d5179e441b5ff57ef9454062e2fee9 34)  # wide build: clicks, pressed buttons and help follow the layout
set(openmoo2_cost_7d657b719d219203c4d96cc0867e1c25 33)  # lost press: fleet panel, its bar and its title (#1507)
set(openmoo2_cost_570f7aef9d1690f75b068f2b44ff1b18 32)  # kept games: two programs that save into one folder at the same moments (#1122)
set(openmoo2_cost_5333254084b46d8676ed07b7e3f1b9e5 32)  # lost press: news (#1507)
set(openmoo2_cost_e31e10e78c1d1c952e8689758d9795f6 32)  # lost press: research box, its list and the advisor (#1507)
set(openmoo2_cost_a83e4c9bf4419e270c7ddce4578317d8 32)  # own scene: the middle of the picture lies on the painting in every window
set(openmoo2_cost_5a4fd8c24c571c561d2fa43f0c27afa5 32)  # race report: a draw never moves anything, the picture follows the screen clock (#277)
set(openmoo2_cost_3bdf64d3c181e688273296f64fe386cf 31)  # diplomacy: a changed rule value is noticed by the core cases (negative control)
set(openmoo2_cost_6517a6546e5c3a44c6150f3355d2fdb7 31)  # galaxy fixes: the food world of a home lies near that home
set(openmoo2_cost_9ddbc1dd3314fed2eaf9f18b861322e5 31)  # galaxy settings: each step does what it says
set(openmoo2_cost_ffdceeeef86ecb411c2d795cbfab69a2 31)  # ground screen: a draw never moves anything, the picture follows the screen clock (#277)
set(openmoo2_cost_889c6e7c14aa056899e25a8ce1e5eeb1 31)  # lost press: planets list (#1507)
set(openmoo2_cost_be825b08f281f5aa13a12c9997c95c6d 31)  # lost press: ship design (#1507)
set(openmoo2_cost_fecdd651375b40911db025d30a090a2a 31)  # many empires: those a galaxy holds are made (#585) - 0
set(openmoo2_cost_c78b0f23b32ab8e0422cad50cce95fc2 31)  # many ships: 2000 ships sent off at once are saved, loaded and watched again (#1382)
set(openmoo2_cost_df3889fdd4b8c5d555fceac5a9593407 31)  # replay: the invaders' tables of a program that loads the game are in the recording (#1121)
set(openmoo2_cost_1816619993a3750be70a49d9f442b253 31)  # tall battle: the map is drawn down to the panel, the panel as at 480 rows
set(openmoo2_cost_004c622ea567981b418c38f506507b1b 30)  # galaxy fixes: every empire of an advanced start gets the same number of colonies
set(openmoo2_cost_e4a008e54e330132f85fdfadb82b1427 30)  # lost press: tax and freighter boxes (#1507)
