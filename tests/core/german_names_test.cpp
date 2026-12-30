// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The German names of three peoples (#1051) in made-up sentences. The names of the data are not written down here; each
// is made from our own form.
#include "openmoo2/core/german_names.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <string>

using namespace openmoo2;

namespace {

// The data's names of the races 6, 9 and 11, plural and singular.
const std::string kSix = "Klackonen", kNine = "Psilonier", kEleven = "Silikoiden";
const std::string kSingle6 = kSix.substr(0, 7), kSingle9 = kNine.substr(0, 6);
const std::string kData6 = kSingle6 + "s", kData9 = kSingle9 + "s";
const std::string kSingle11 = std::string{"Silic"} + kEleven.substr(5, 3), kData11 = kSingle11 + "en";

}  // namespace

TEST_CASE("german names: the three names of the data get their forms, every other name stays (#1051)",
          "[core][names]") {
    CHECK(natural_name(kData6) == kSix);
    CHECK(natural_name(kData9) == kNine);
    CHECK(natural_name(kData11) == kEleven);
    CHECK(natural_name(kData6, 6) == kSix);
    CHECK(natural_name(kData9, 9) == kNine);
    CHECK(natural_name(kData11, 11) == kEleven);
    // Another people's name typed for an own race, and names nobody knows.
    CHECK(natural_name(kData9, 6) == kData9);
    for (const std::string& other : {std::string{}, std::string{"Qxzvk"}, kSingle9, kNine, kData9 + "x"}) {
        CHECK(natural_name(other) == other);
    }
    CHECK(dative_name(kNine) == "Psiloniern");
    CHECK(dative_name(kSix) == kSix);
    CHECK(dative_name(kEleven) == kEleven);
    CHECK(dative_name("Qxzvk") == "Qxzvk");
}

TEST_CASE("german names: whole words in the case the sentence asks for (#1051)", "[core][names]") {
    // Plural.
    CHECK(natural_text("Die " + kData9 + " bauen.") == "Die Psilonier bauen.");
    CHECK(natural_text("Der Rat der " + kData9 + ".") == "Der Rat der Psilonier.");
    CHECK(natural_text("Krieg mit den " + kData9 + "!") == "Krieg mit den Psiloniern!");
    CHECK(natural_text("Eine Flotte von " + kData9) == "Eine Flotte von Psiloniern");
    CHECK(natural_text("Mit " + kData6 + " und " + kData11) == "Mit Klackonen und Silikoiden");
    // Singular.
    CHECK(natural_text("Der " + kSingle9 + " lacht.") == "Der Psilonier lacht.");
    CHECK(natural_text("Das Schiff des " + kData9 + ".") == "Das Schiff des Psiloniers.");
    CHECK(natural_text("Der " + kSingle6 + " sieht den " + kSingle6 + ".") == "Der Klackone sieht den Klackonen.");
    CHECK(natural_text("Ein " + kSingle11 + " hilft dem " + kSingle11 + ".") == "Ein Silikoid hilft dem Silikoiden.");
    CHECK(natural_text("Das Haus des " + kSingle6) == "Das Haus des Klackonen");
    // The first part of a word with a hyphen, as the data write adjectives; no case there.
    CHECK(natural_text("von " + kData9 + "-Schiffen, ein " + kSingle6 + "-Bau") ==
          "von Psilonier-Schiffen, ein Klackonen-Bau");
    // Parts of longer words are no names; signs of the German fonts and UTF-8 are letters.
    for (const std::string& same : {kData9 + "land", "Ep" + kData9, kData9 + "}", "\u00FC" + kData9}) {
        CHECK(natural_text(same) == same);
    }
    CHECK(natural_text("") == "");
}

TEST_CASE("german names: typed names stay, finished sentences only get the dative (#1051)", "[core][names]") {
    const std::array<std::string, 2> keep{"Alte " + kData9, ""};
    CHECK(natural_text("Die Alte " + kData9 + " treffen die " + kData9 + ".", keep) ==
          "Die Alte " + kData9 + " treffen die Psilonier.");
    // A ship may be called like a people, with any sign around it.
    const std::array<std::string, 2> ships{"*" + kData9 + "*", "(" + kSingle6 + ")"};
    CHECK(natural_text("*" + kData9 + "* und (" + kSingle6 + ") der " + kData9, ships) ==
          "*" + kData9 + "* und (" + kSingle6 + ") der Psilonier");
    CHECK(inflected_text("Bombardiert von den Psilonier.") == "Bombardiert von den Psiloniern.");
    CHECK(inflected_text("Der Botschafter der Psilonier") == "Der Botschafter der Psilonier");
    CHECK(inflected_text("vom Psilonier-Imperium, von Psilonier-Welten") ==
          "vom Psilonier-Imperium, von Psilonier-Welten");
    CHECK(inflected_text("von den " + kData9) == "von den " + kData9);
}
